#include "static_file_handler.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <unordered_map>

namespace fs = std::filesystem;

namespace {

int hex_value(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

}  // namespace

StaticFileHandler::StaticFileHandler(const std::string& document_root) {
    std::error_code ec;
    root_ = fs::canonical(document_root, ec);  // absolute, with ".." and symlinks resolved
    if (ec) return;
    ok_ = fs::is_directory(root_, ec) && !ec;
}

bool StaticFileHandler::url_decode(const std::string& in, std::string& out) {
    out.clear();
    for (std::size_t i = 0; i < in.size(); ++i) {
        if (in[i] == '%') {
            if (i + 2 >= in.size()) return false;
            int hi = hex_value(in[i + 1]);
            int lo = hex_value(in[i + 2]);
            if (hi < 0 || lo < 0) return false;
            out.push_back(static_cast<char>(hi * 16 + lo));
            i += 2;
        } else {
            out.push_back(in[i]);
        }
    }
    return true;
}

std::string StaticFileHandler::mime_type(const fs::path& p) {
    static const std::unordered_map<std::string, std::string> types = {
        {".html", "text/html; charset=utf-8"},
        {".htm",  "text/html; charset=utf-8"},
        {".css",  "text/css; charset=utf-8"},
        {".js",   "application/javascript; charset=utf-8"},
        {".json", "application/json"},
        {".txt",  "text/plain; charset=utf-8"},
        {".png",  "image/png"},
        {".jpg",  "image/jpeg"},
        {".jpeg", "image/jpeg"},
        {".svg",  "image/svg+xml"},
        {".ico",  "image/x-icon"},
    };

    std::string ext = p.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

    auto it = types.find(ext);
    return it == types.end() ? "application/octet-stream" : it->second;
}

HttpResponse StaticFileHandler::handle(const HttpRequest& req) const {
    if (!ok_) return HttpResponse::make(500, "500 Internal Server Error\n");

    // Drop the query string.
    std::string target = req.path;
    std::size_t cut = target.find_first_of("?#");
    if (cut != std::string::npos) target.resize(cut);

    // Decode before checking, so "%2e%2e" is treated as "..".
    std::string decoded;
    if (!url_decode(target, decoded)) return HttpResponse::make(400, "400 Bad Request\n");
    if (decoded.find('\0') != std::string::npos) return HttpResponse::make(400, "400 Bad Request\n");

    // Remove leading slashes; joining an absolute path would replace the root.
    std::size_t start = decoded.find_first_not_of('/');
    std::string rel_str = (start == std::string::npos) ? "" : decoded.substr(start);

    if (rel_str.empty() || rel_str.back() == '/') rel_str += "index.html";

    // Resolve "..", "." and symlinks.
    std::error_code ec;
    fs::path candidate = fs::weakly_canonical(root_ / rel_str, ec);
    if (ec) return HttpResponse::make(404, "404 Not Found\n");

    // The resolved path must still be inside the root. Use 404, not 403,
    // so we don't reveal what exists outside it.
    fs::path rel = candidate.lexically_relative(root_);
    if (rel.empty() || *rel.begin() == "..") {
        return HttpResponse::make(404, "404 Not Found\n");
    }

    if (!fs::is_regular_file(candidate, ec) || ec) {
        return HttpResponse::make(404, "404 Not Found\n");
    }

    std::ifstream file(candidate, std::ios::binary);
    if (!file) return HttpResponse::make(500, "500 Internal Server Error\n");

    std::uintmax_t size = fs::file_size(candidate, ec);
    if (ec) return HttpResponse::make(500, "500 Internal Server Error\n");

    std::string body(static_cast<std::size_t>(size), '\0');
    file.read(body.data(), static_cast<std::streamsize>(size));
    body.resize(static_cast<std::size_t>(file.gcount()));

    HttpResponse resp = HttpResponse::make(200, std::move(body), mime_type(candidate));
    resp.headers["X-Content-Type-Options"] = "nosniff";
    return resp;
}
