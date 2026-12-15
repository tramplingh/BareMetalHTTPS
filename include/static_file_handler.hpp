#pragma once

#include <filesystem>
#include <string>

#include "http_request.hpp"
#include "http_response.hpp"

// Serves files from a document root and never leaves it.
class StaticFileHandler {
public:
    explicit StaticFileHandler(const std::string& document_root);

    // False if the document root is missing or not a directory.
    bool ok() const { return ok_; }

    HttpResponse handle(const HttpRequest& req) const;

    // Content-Type from the file extension; unknown types are application/octet-stream.
    static std::string mime_type(const std::filesystem::path& p);

    // Decodes %XX. Returns false on a bad escape such as "%zz".
    static bool url_decode(const std::string& in, std::string& out);

private:
    std::filesystem::path root_;  // canonical absolute path
    bool ok_ = false;
};
