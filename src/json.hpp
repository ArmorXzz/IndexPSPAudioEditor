// IndexPSPAudioEditor - small dependency-free JSON value + base64 helpers used
// by the "stage & restore" snapshot files (all state in one human-readable
// UTF-8 .json document; binary blobs are stored as base64 strings).
#pragma once
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace ipsaudio {
namespace json {

class Value {
public:
    enum class Type { Null, Bool, Number, String, Array, Object };

    Value() = default;

    static Value null() { return Value(); }
    static Value boolean(bool b) {
        Value v;
        v.type_ = Type::Bool;
        v.bool_ = b;
        return v;
    }
    static Value number(double n) {
        Value v;
        v.type_ = Type::Number;
        v.num_ = n;
        return v;
    }
    static Value string(std::string s) {
        Value v;
        v.type_ = Type::String;
        v.str_ = std::move(s);
        return v;
    }
    static Value array() {
        Value v;
        v.type_ = Type::Array;
        return v;
    }
    static Value object() {
        Value v;
        v.type_ = Type::Object;
        return v;
    }

    Type type() const { return type_; }
    bool is_null() const { return type_ == Type::Null; }
    bool is_bool() const { return type_ == Type::Bool; }
    bool is_number() const { return type_ == Type::Number; }
    bool is_string() const { return type_ == Type::String; }
    bool is_array() const { return type_ == Type::Array; }
    bool is_object() const { return type_ == Type::Object; }

    bool as_bool(bool def = false) const { return type_ == Type::Bool ? bool_ : def; }
    double as_number(double def = 0.0) const { return type_ == Type::Number ? num_ : def; }
    int as_int(int def = 0) const {
        return type_ == Type::Number ? (int)std::llround(num_) : def;
    }
    const std::string& as_string() const {
        static const std::string empty;
        return type_ == Type::String ? str_ : empty;
    }

    // --- array access ---
    std::vector<Value>& items() { return arr_; }
    const std::vector<Value>& items() const { return arr_; }
    Value& push(Value v) {
        arr_.push_back(std::move(v));
        return *this;
    }

    // --- object access ---
    std::vector<std::pair<std::string, Value>>& members() { return obj_; }
    const std::vector<std::pair<std::string, Value>>& members() const { return obj_; }
    Value& set(const std::string& key, Value v);
    const Value* find(const std::string& key) const;
    Value* find(const std::string& key);

    // Convenience getters (with defaults) on an object.
    std::string str(const std::string& key, const std::string& def = "") const;
    double num(const std::string& key, double def = 0.0) const;
    int integer(const std::string& key, int def = 0) const;
    bool flag(const std::string& key, bool def = false) const;

    // Serialises the value.  indent < 0 = compact single line, otherwise
    // pretty-printed with that many spaces per level.
    std::string dump(int indent = -1) const;

    // Parses a complete JSON document.  Returns false with a message in *err.
    static bool parse(const std::string& text, Value* out, std::string* err = nullptr);

private:
    Type type_ = Type::Null;
    bool bool_ = false;
    double num_ = 0.0;
    std::string str_;
    std::vector<Value> arr_;
    std::vector<std::pair<std::string, Value>> obj_;
};

// ---- base64 (standard alphabet, '=' padding) ----
std::string b64_encode(const uint8_t* data, size_t n);
std::string b64_encode(const std::vector<uint8_t>& data);
bool b64_decode(const std::string& text, std::vector<uint8_t>* out);

// ---- implementation (header-only) ----
namespace detail {

inline void append_utf8(std::string& out, unsigned cp) {
    if (cp < 0x80) {
        out.push_back((char)cp);
    } else if (cp < 0x800) {
        out.push_back((char)(0xC0 | (cp >> 6)));
        out.push_back((char)(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
        out.push_back((char)(0xE0 | (cp >> 12)));
        out.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back((char)(0x80 | (cp & 0x3F)));
    } else {
        out.push_back((char)(0xF0 | (cp >> 18)));
        out.push_back((char)(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back((char)(0x80 | (cp & 0x3F)));
    }
}

inline void dump_string(std::string& out, const std::string& s) {
    out.push_back('"');
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", (unsigned)c);
                    out += buf;
                } else {
                    out.push_back((char)c);
                }
        }
    }
    out.push_back('"');
}

inline void dump_number(std::string& out, double n) {
    if (!std::isfinite(n)) {
        out += "0";
        return;
    }
    if (std::fabs(n - std::round(n)) < 1e-9 && std::fabs(n) < 1e15) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%lld", (long long)std::llround(n));
        out += buf;
        return;
    }
    char buf[48];
    std::snprintf(buf, sizeof(buf), "%.12g", n);
    out += buf;
}

struct Parser {
    const std::string& t;
    size_t p = 0;
    std::string err;

    explicit Parser(const std::string& text) : t(text) {}

    void ws() {
        while (p < t.size()) {
            const char c = t[p];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                ++p;
            } else {
                break;
            }
        }
    }
    bool fail(const char* what) {
        if (err.empty()) {
            char buf[64];
            std::snprintf(buf, sizeof(buf), "%s (at byte %zu)", what, p);
            err = buf;
        }
        return false;
    }
    bool parse_hex4(unsigned* u) {
        if (p + 4 > t.size()) return fail("truncated \\u escape");
        unsigned v = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = t[p++];
            v <<= 4;
            if (c >= '0' && c <= '9') v |= (unsigned)(c - '0');
            else if (c >= 'a' && c <= 'f') v |= (unsigned)(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') v |= (unsigned)(c - 'A' + 10);
            else return fail("bad \\u escape");
        }
        *u = v;
        return true;
    }
    bool str(std::string* out) {
        if (p >= t.size() || t[p] != '"') return fail("expected string");
        ++p;
        out->clear();
        while (p < t.size()) {
            const unsigned char c = (unsigned char)t[p++];
            if (c == '"') return true;
            if (c != '\\') {
                out->push_back((char)c);
                continue;
            }
            if (p >= t.size()) return fail("truncated escape");
            const char e = t[p++];
            switch (e) {
                case '"': out->push_back('"'); break;
                case '\\': out->push_back('\\'); break;
                case '/': out->push_back('/'); break;
                case 'b': out->push_back('\b'); break;
                case 'f': out->push_back('\f'); break;
                case 'n': out->push_back('\n'); break;
                case 'r': out->push_back('\r'); break;
                case 't': out->push_back('\t'); break;
                case 'u': {
                    unsigned cp = 0;
                    if (!parse_hex4(&cp)) return false;
                    if (cp >= 0xD800 && cp <= 0xDBFF && p + 2 <= t.size() && t[p] == '\\' &&
                        t[p + 1] == 'u') {
                        const size_t save = p;
                        p += 2;
                        unsigned lo = 0;
                        if (parse_hex4(&lo) && lo >= 0xDC00 && lo <= 0xDFFF) {
                            cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                        } else {
                            p = save;
                        }
                    }
                    append_utf8(*out, cp);
                    break;
                }
                default: return fail("bad escape");
            }
        }
        return fail("unterminated string");
    }
    bool value(Value* out, int depth = 0) {
        if (depth > 64) return fail("nesting too deep");
        ws();
        if (p >= t.size()) return fail("unexpected end of input");
        const char c = t[p];
        if (c == '{') {
            ++p;
            *out = Value::object();
            ws();
            if (p < t.size() && t[p] == '}') {
                ++p;
                return true;
            }
            for (;;) {
                ws();
                std::string key;
                if (!str(&key)) return false;
                ws();
                if (p >= t.size() || t[p] != ':') return fail("expected ':'");
                ++p;
                Value v;
                if (!value(&v, depth + 1)) return false;
                out->set(key, std::move(v));
                ws();
                if (p < t.size() && t[p] == ',') {
                    ++p;
                    continue;
                }
                if (p < t.size() && t[p] == '}') {
                    ++p;
                    return true;
                }
                return fail("expected ',' or '}'");
            }
        }
        if (c == '[') {
            ++p;
            *out = Value::array();
            ws();
            if (p < t.size() && t[p] == ']') {
                ++p;
                return true;
            }
            for (;;) {
                Value v;
                if (!value(&v, depth + 1)) return false;
                out->push(std::move(v));
                ws();
                if (p < t.size() && t[p] == ',') {
                    ++p;
                    continue;
                }
                if (p < t.size() && t[p] == ']') {
                    ++p;
                    return true;
                }
                return fail("expected ',' or ']'");
            }
        }
        if (c == '"') {
            std::string s;
            if (!str(&s)) return false;
            *out = Value::string(std::move(s));
            return true;
        }
        if (t.compare(p, 4, "true") == 0) {
            p += 4;
            *out = Value::boolean(true);
            return true;
        }
        if (t.compare(p, 5, "false") == 0) {
            p += 5;
            *out = Value::boolean(false);
            return true;
        }
        if (t.compare(p, 4, "null") == 0) {
            p += 4;
            *out = Value::null();
            return true;
        }
        if (c == '-' || (c >= '0' && c <= '9')) {
            const char* begin = t.c_str() + p;
            char* end = nullptr;
            const double d = std::strtod(begin, &end);
            if (end == begin) return fail("bad number");
            p += (size_t)(end - begin);
            *out = Value::number(d);
            return true;
        }
        return fail("unexpected character");
    }
};

}  // namespace detail

inline Value& Value::set(const std::string& key, Value v) {
    if (type_ != Type::Object) {
        type_ = Type::Object;
        obj_.clear();
    }
    for (auto& m : obj_) {
        if (m.first == key) {
            m.second = std::move(v);
            return *this;
        }
    }
    obj_.emplace_back(key, std::move(v));
    return *this;
}

inline const Value* Value::find(const std::string& key) const {
    if (type_ != Type::Object) return nullptr;
    for (const auto& m : obj_)
        if (m.first == key) return &m.second;
    return nullptr;
}

inline Value* Value::find(const std::string& key) {
    if (type_ != Type::Object) return nullptr;
    for (auto& m : obj_)
        if (m.first == key) return &m.second;
    return nullptr;
}

inline std::string Value::str(const std::string& key, const std::string& def) const {
    const Value* v = find(key);
    return (v && v->is_string()) ? v->as_string() : def;
}

inline double Value::num(const std::string& key, double def) const {
    const Value* v = find(key);
    return (v && v->is_number()) ? v->as_number() : def;
}

inline int Value::integer(const std::string& key, int def) const {
    const Value* v = find(key);
    return (v && v->is_number()) ? v->as_int() : def;
}

inline bool Value::flag(const std::string& key, bool def) const {
    const Value* v = find(key);
    return (v && v->is_bool()) ? v->as_bool() : def;
}

inline void dump_value(std::string& out, const Value& v, int indent, int level) {
    const auto nl = [&]() {
        if (indent >= 0) {
            out.push_back('\n');
            out.append((size_t)(indent * level), ' ');
        }
    };
    switch (v.type()) {
        case Value::Type::Null: out += "null"; break;
        case Value::Type::Bool: out += v.as_bool() ? "true" : "false"; break;
        case Value::Type::Number: detail::dump_number(out, v.as_number()); break;
        case Value::Type::String: detail::dump_string(out, v.as_string()); break;
        case Value::Type::Array: {
            const auto& items = v.items();
            if (items.empty()) {
                out += "[]";
                break;
            }
            out.push_back('[');
            for (size_t i = 0; i < items.size(); ++i) {
                if (i) out.push_back(',');
                if (indent >= 0) {
                    out.push_back('\n');
                    out.append((size_t)(indent * (level + 1)), ' ');
                }
                dump_value(out, items[i], indent, level + 1);
            }
            nl();
            out.push_back(']');
            break;
        }
        case Value::Type::Object: {
            const auto& members = v.members();
            if (members.empty()) {
                out += "{}";
                break;
            }
            out.push_back('{');
            for (size_t i = 0; i < members.size(); ++i) {
                if (i) out.push_back(',');
                if (indent >= 0) {
                    out.push_back('\n');
                    out.append((size_t)(indent * (level + 1)), ' ');
                }
                detail::dump_string(out, members[i].first);
                out.push_back(':');
                if (indent >= 0) out.push_back(' ');
                dump_value(out, members[i].second, indent, level + 1);
            }
            nl();
            out.push_back('}');
            break;
        }
    }
}

inline std::string Value::dump(int indent) const {
    std::string out;
    dump_value(out, *this, indent, 0);
    return out;
}

inline bool Value::parse(const std::string& text, Value* out, std::string* err) {
    detail::Parser parser(text);
    Value v;
    if (!parser.value(&v)) {
        if (err) *err = parser.err.empty() ? "invalid JSON" : parser.err;
        return false;
    }
    parser.ws();
    if (parser.p != text.size()) {
        if (err) *err = "trailing characters after the JSON document";
        return false;
    }
    if (out) *out = std::move(v);
    return true;
}

inline std::string b64_encode(const uint8_t* data, size_t n) {
    static const char* kTbl =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((n + 2) / 3) * 4);
    size_t i = 0;
    while (i + 3 <= n) {
        const unsigned v = ((unsigned)data[i] << 16) | ((unsigned)data[i + 1] << 8) |
                           (unsigned)data[i + 2];
        out.push_back(kTbl[(v >> 18) & 63]);
        out.push_back(kTbl[(v >> 12) & 63]);
        out.push_back(kTbl[(v >> 6) & 63]);
        out.push_back(kTbl[v & 63]);
        i += 3;
    }
    if (i + 1 == n) {
        const unsigned v = (unsigned)data[i] << 16;
        out.push_back(kTbl[(v >> 18) & 63]);
        out.push_back(kTbl[(v >> 12) & 63]);
        out += "==";
    } else if (i + 2 == n) {
        const unsigned v = ((unsigned)data[i] << 16) | ((unsigned)data[i + 1] << 8);
        out.push_back(kTbl[(v >> 18) & 63]);
        out.push_back(kTbl[(v >> 12) & 63]);
        out.push_back(kTbl[(v >> 6) & 63]);
        out.push_back('=');
    }
    return out;
}

inline std::string b64_encode(const std::vector<uint8_t>& data) {
    return b64_encode(data.empty() ? nullptr : data.data(), data.size());
}

inline bool b64_decode(const std::string& text, std::vector<uint8_t>* out) {
    if (!out) return false;
    out->clear();
    int vals[4];
    int n = 0;
    int pad = 0;
    for (unsigned char c : text) {
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') continue;
        int v = -1;
        if (c >= 'A' && c <= 'Z') v = c - 'A';
        else if (c >= 'a' && c <= 'z') v = c - 'a' + 26;
        else if (c >= '0' && c <= '9') v = c - '0' + 52;
        else if (c == '+') v = 62;
        else if (c == '/') v = 63;
        else if (c == '=') v = 64;
        else return false;
        if (v == 64) {
            ++pad;
            if (pad > 2) return false;
            vals[n++] = 0;
        } else {
            if (pad) return false;
            vals[n++] = v;
        }
        if (n == 4) {
            const unsigned x = ((unsigned)vals[0] << 18) | ((unsigned)vals[1] << 12) |
                               ((unsigned)vals[2] << 6) | (unsigned)vals[3];
            out->push_back((uint8_t)((x >> 16) & 0xFF));
            if (pad < 2) out->push_back((uint8_t)((x >> 8) & 0xFF));
            if (pad < 1) out->push_back((uint8_t)(x & 0xFF));
            n = 0;
            pad = 0;
        }
    }
    return n == 0;
}

}  // namespace json
}  // namespace ipsaudio
