// A very small HTTP/1.1 server bound to 127.0.0.1, used by the web UI mode.
//
// It only has to serve one local browser, so a thread per connection with a
// blocking recv() is plenty.  Everything the UI needs is exposed as JSON over
// the /api/ endpoints; the front-end itself is plain HTML/CSS/JS embedded in
// the executable.
#pragma once

#include <functional>
#include <string>

namespace ipsaudio {

struct HttpRequest {
    std::string method;
    std::string path;   // percent-decoded, without the query string
    std::string query;  // raw query string (may be empty)
    std::string body;
    std::string headers;  // raw header block, used by header()
    std::string header(const std::string& name) const;
    std::string param(const std::string& name) const;  // from the query string
    bool has_header(const std::string& name) const;
};

struct HttpResponse {
    int status = 200;
    std::string content_type = "application/json; charset=utf-8";
    std::string body;
    bool close = false;
};

using HttpHandler = std::function<HttpResponse(const HttpRequest&)>;

// Starts listening on 127.0.0.1 and returns the port that was actually bound
// (0 on failure).  The handler runs on the connection thread.
int http_listen(HttpHandler handler, std::string* err, int port = 0);

// Blocks until stop() is called (or the process exits).
void http_serve_forever();
void http_stop();

// Small helpers shared by the API handlers.
std::string json_escape(const std::string& s);
std::string url_decode(const std::string& s);

}  // namespace ipsaudio