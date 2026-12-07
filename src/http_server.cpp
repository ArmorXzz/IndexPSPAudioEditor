#include "http_server.hpp"

#include <winsock2.h>
#include <ws2tcpip.h>

#include <atomic>
#include <chrono>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <thread>
#include <vector>

#include "log.hpp"

#pragma comment(lib, "ws2_32.lib")

namespace ipsaudio {
namespace {

SOCKET g_listen = INVALID_SOCKET;
std::atomic<bool> g_stop{false};
std::atomic<bool> g_stop_event{false};
HttpHandler g_handler;

std::string lower(std::string s) {
    for (char& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

std::string trim(const std::string& s) {
    std::size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\r' || s[a] == '\n' || s[a] == '\t')) ++a;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\r' || s[b - 1] == '\n' || s[b - 1] == '\t')) --b;
    return s.substr(a, b - a);
}

bool send_all(SOCKET s, const char* p, std::size_t n) {
    while (n > 0) {
        const int k = ::send(s, p, (int)n, 0);
        if (k <= 0) return false;
        p += k;
        n -= (std::size_t)k;
    }
    return true;
}

std::string read_request(SOCKET s, HttpRequest* req) {
    std::string buf;
    char tmp[8192];
    std::size_t header_end = std::string::npos;
    while (buf.size() < 64 * 1024 * 1024) {
        const int k = ::recv(s, tmp, sizeof(tmp), 0);
        if (k <= 0) return buf;
        buf.append(tmp, (std::size_t)k);
        header_end = buf.find("\r\n\r\n");
        if (header_end != std::string::npos) break;
    }
    if (header_end == std::string::npos) return buf;

    const std::string head = buf.substr(0, header_end);
    std::size_t line_end = head.find("\r\n");
    const std::string first = head.substr(0, line_end == std::string::npos ? head.size() : line_end);
    const std::size_t s1 = first.find(' ');
    const std::size_t s2 = (s1 == std::string::npos) ? std::string::npos : first.find(' ', s1 + 1);
    if (s1 == std::string::npos || s2 == std::string::npos) return buf;
    req->method = first.substr(0, s1);
    const std::string target = first.substr(s1 + 1, s2 - s1 - 1);
    const std::size_t q = target.find('?');
    req->path = url_decode(q == std::string::npos ? target : target.substr(0, q));
    req->query = (q == std::string::npos) ? std::string() : target.substr(q + 1);

    req->headers = head.substr(line_end + 2);

    std::size_t content_length = 0;
    if (req->has_header("content-length")) {
        content_length = (std::size_t)std::strtoull(req->header("content-length").c_str(), nullptr, 10);
    }
    std::string body = buf.substr(header_end + 4);
    while (body.size() < content_length) {
        const int k = ::recv(s, tmp, sizeof(tmp), 0);
        if (k <= 0) break;
        body.append(tmp, (std::size_t)k);
    }
    req->body = body.substr(0, content_length ? content_length : body.size());
    return buf;
}

void serve_conn(SOCKET c) {
    HttpRequest req;
    read_request(c, &req);
    HttpResponse res;
    if (req.method.empty()) {
        res.status = 400;
        res.body = "{\"error\":\"bad request\"}";
    } else {
        try {
            res = g_handler ? g_handler(req) : HttpResponse{500, "text/plain", "no handler", true};
        } catch (const std::exception& e) {
            res.status = 500;
            res.content_type = "application/json; charset=utf-8";
            res.body = "{\"error\":\"" + json_escape(e.what()) + "\"}";
        }
    }
    char head[512];
    const char* reason = res.status == 200   ? "OK"
                         : res.status == 204 ? "No Content"
                         : res.status == 400 ? "Bad Request"
                         : res.status == 404 ? "Not Found"
                         : res.status == 500 ? "Internal Server Error"
                                             : "OK";
    const int n = std::snprintf(head, sizeof(head),
                                "HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\n"
                                "Cache-Control: no-store\r\nConnection: close\r\n\r\n",
                                res.status, reason, res.content_type.c_str(), res.body.size());
    send_all(c, head, (std::size_t)(n > 0 ? n : 0));
    if (!res.body.empty()) send_all(c, res.body.data(), res.body.size());
    ::shutdown(c, SD_SEND);
    ::closesocket(c);
}

}  // namespace

std::string HttpRequest::header(const std::string& name) const {
    const std::string want = lower(name) + ":";
    std::size_t p = 0;
    const std::string h = headers;
    while (p < h.size()) {
        std::size_t e = h.find("\r\n", p);
        if (e == std::string::npos) e = h.size();
        const std::string line = h.substr(p, e - p);
        const std::string low = lower(line);
        if (low.compare(0, want.size(), want) == 0) return trim(line.substr(want.size()));
        p = e + 2;
    }
    return std::string();
}

bool HttpRequest::has_header(const std::string& name) const { return !header(name).empty(); }

std::string HttpRequest::param(const std::string& name) const {
    std::size_t p = 0;
    while (p <= query.size()) {
        std::size_t e = query.find('&', p);
        if (e == std::string::npos) e = query.size();
        const std::string kv = query.substr(p, e - p);
        const std::size_t eq = kv.find('=');
        const std::string k = url_decode(eq == std::string::npos ? kv : kv.substr(0, eq));
        if (k == name) return eq == std::string::npos ? std::string() : url_decode(kv.substr(eq + 1));
        if (e == query.size()) break;
        p = e + 1;
    }
    return std::string();
}

int http_listen(HttpHandler handler, std::string* err, int port) {
    g_handler = std::move(handler);
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        if (err) *err = "WSAStartup failed";
        return 0;
    }
    g_listen = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (g_listen == INVALID_SOCKET) {
        if (err) *err = "socket() failed";
        return 0;
    }
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(static_cast<unsigned short>(port));  // 0 = let the OS pick
    if (::bind(g_listen, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        if (err) *err = "bind() failed";
        return 0;
    }
    if (::listen(g_listen, 16) != 0) {
        if (err) *err = "listen() failed";
        return 0;
    }
    int len = sizeof(addr);
    if (::getsockname(g_listen, reinterpret_cast<sockaddr*>(&addr), &len) != 0) {
        if (err) *err = "getsockname() failed";
        return 0;
    }
    const int bound = ntohs(addr.sin_port);
    std::thread([] {
        while (!g_stop.load()) {
            SOCKET c = ::accept(g_listen, nullptr, nullptr);
            if (c == INVALID_SOCKET) {
                if (g_stop.load()) break;
                continue;
            }
            std::thread(serve_conn, c).detach();
        }
    }).detach();
    logf("http: listening on 127.0.0.1:%d", bound);
    std::printf("web: http://127.0.0.1:%d/\n", bound);
    std::fflush(stdout);
    return bound;
}

void http_serve_forever() {
    while (!g_stop_event.load()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(120));
    }
}

void http_stop() {
    g_stop_event.store(true);
    g_stop.store(true);
    if (g_listen != INVALID_SOCKET) {
        ::closesocket(g_listen);
        g_listen = INVALID_SOCKET;
    }
}

std::string json_escape(const std::string& s) {
    std::string o;
    o.reserve(s.size() + 8);
    for (unsigned char c : s) {
        switch (c) {
            case '"': o += "\\\""; break;
            case '\\': o += "\\\\"; break;
            case '\n': o += "\\n"; break;
            case '\r': o += "\\r"; break;
            case '\t': o += "\\t"; break;
            default:
                if (c < 0x20) {
                    char b[8];
                    std::snprintf(b, sizeof(b), "\\u%04x", c);
                    o += b;
                } else {
                    o += (char)c;
                }
        }
    }
    return o;
}

std::string url_decode(const std::string& s) {
    std::string o;
    o.reserve(s.size());
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size()) {
            const auto hex = [](char c) {
                if (c >= '0' && c <= '9') return c - '0';
                if (c >= 'a' && c <= 'f') return c - 'a' + 10;
                if (c >= 'A' && c <= 'F') return c - 'A' + 10;
                return 0;
            };
            o += (char)((hex(s[i + 1]) << 4) | hex(s[i + 2]));
            i += 2;
        } else if (s[i] == '+') {
            o += ' ';
        } else {
            o += s[i];
        }
    }
    return o;
}

}  // namespace ipsaudio