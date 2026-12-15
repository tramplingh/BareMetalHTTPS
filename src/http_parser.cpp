#include "http_parser.hpp"

#include <algorithm>
#include <cctype>
#include <utility>

namespace {

ParseResult fail(int code, std::string msg) {
    ParseResult r;
    r.status = ParseStatus::Error;
    r.error_code = code;
    r.error_msg = std::move(msg);
    return r;
}

ParseResult incomplete() { return ParseResult{}; }

std::string to_lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

std::string trim(const std::string& s) {
    std::size_t b = s.find_first_not_of(" \t");
    if (b == std::string::npos) return "";
    std::size_t e = s.find_last_not_of(" \t");
    return s.substr(b, e - b + 1);
}

// Characters allowed in a method or header name.
bool is_token(const std::string& s) {
    if (s.empty()) return false;
    static const std::string extra = "!#$%&'*+-.^_`|~";
    for (unsigned char c : s) {
        if (!std::isalnum(c) && extra.find(static_cast<char>(c)) == std::string::npos) {
            return false;
        }
    }
    return true;
}

// Digits only, at most 9 of them (no sign, no spaces, no overflow).
bool parse_content_length(const std::string& v, std::size_t& out) {
    if (v.empty() || v.size() > 9) return false;
    for (unsigned char c : v) {
        if (!std::isdigit(c)) return false;
    }
    out = static_cast<std::size_t>(std::stoull(v));
    return true;
}

}  // namespace

ParseResult parse_http_request(const std::string& buf, HttpRequest& out) {
    // 1. Wait for the end of the headers.
    std::size_t header_end = buf.find("\r\n\r\n");
    if (header_end == std::string::npos) {
        if (buf.size() > MAX_HEADER_BYTES) return fail(431, "headers too large");
        return incomplete();
    }
    if (header_end > MAX_HEADER_BYTES) return fail(431, "headers too large");

    const std::string head = buf.substr(0, header_end);

    // 2. Request line: METHOD TARGET VERSION
    std::size_t line_end = head.find("\r\n");
    const std::string request_line = head.substr(0, line_end);

    std::size_t sp1 = request_line.find(' ');
    std::size_t sp2 = (sp1 == std::string::npos) ? std::string::npos
                                                 : request_line.find(' ', sp1 + 1);
    if (sp1 == std::string::npos || sp2 == std::string::npos) {
        return fail(400, "malformed request line");
    }

    HttpRequest req;
    req.method = request_line.substr(0, sp1);
    req.path = request_line.substr(sp1 + 1, sp2 - sp1 - 1);
    req.version = request_line.substr(sp2 + 1);

    if (!is_token(req.method)) return fail(400, "invalid method");
    if (req.path.empty() || req.path[0] != '/' || req.path.find(' ') != std::string::npos) {
        return fail(400, "invalid request target");
    }
    if (req.version.rfind("HTTP/", 0) != 0) return fail(400, "invalid HTTP version");
    if (req.version != "HTTP/1.1" && req.version != "HTTP/1.0") {
        return fail(505, "HTTP version not supported");
    }

    // 3. Headers: Name: value
    std::size_t pos = (line_end == std::string::npos) ? head.size() : line_end + 2;
    while (pos < head.size()) {
        std::size_t next = head.find("\r\n", pos);
        std::string line = (next == std::string::npos) ? head.substr(pos)
                                                       : head.substr(pos, next - pos);
        pos = (next == std::string::npos) ? head.size() : next + 2;

        std::size_t colon = line.find(':');
        if (colon == std::string::npos || colon == 0) return fail(400, "malformed header");

        std::string name = line.substr(0, colon);
        if (!is_token(name)) return fail(400, "invalid header name");  // also rejects "Name :"
        name = to_lower(std::move(name));
        std::string value = trim(line.substr(colon + 1));

        // Two different Content-Length values can be used to smuggle requests.
        auto existing = req.headers.find(name);
        if (name == "content-length" && existing != req.headers.end() && existing->second != value) {
            return fail(400, "conflicting Content-Length");
        }

        req.headers[name] = std::move(value);
        if (req.headers.size() > MAX_HEADER_COUNT) return fail(431, "too many headers");
    }

    if (req.version == "HTTP/1.1" && req.headers.find("host") == req.headers.end()) {
        return fail(400, "missing Host header");
    }

    // Chunked bodies are not supported.
    if (req.headers.count("transfer-encoding")) {
        return fail(501, "Transfer-Encoding not supported");
    }

    // 4. Body, sized by Content-Length.
    std::size_t content_length = 0;
    auto cl = req.headers.find("content-length");
    if (cl != req.headers.end()) {
        if (!parse_content_length(cl->second, content_length)) {
            return fail(400, "invalid Content-Length");
        }
        if (content_length > MAX_BODY_BYTES) return fail(413, "body too large");
    }

    const std::size_t body_start = header_end + 4;
    if (buf.size() < body_start + content_length) return incomplete();

    req.body = buf.substr(body_start, content_length);

    out = std::move(req);
    ParseResult done;
    done.status = ParseStatus::Complete;
    done.consumed = body_start + content_length;
    return done;
}
