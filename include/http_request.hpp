#pragma once

#include <cctype>
#include <string>
#include <unordered_map>

struct HttpRequest {
    std::string method;   // "GET", "POST", ...
    std::string path;     // request target, including any query string
    std::string version;  // "HTTP/1.1"
    std::unordered_map<std::string, std::string> headers;  // names are lowercase
    std::string body;

    // Returns "" if the header is missing. `name` must be lowercase.
    std::string header(const std::string& name) const {
        auto it = headers.find(name);
        return it == headers.end() ? std::string{} : it->second;
    }

    // HTTP/1.1 stays open unless "Connection: close".
    // HTTP/1.0 closes unless "Connection: keep-alive".
    bool wants_keep_alive() const {
        const std::string value = header("connection");
        bool has_close = false;
        bool has_keep_alive = false;

        std::size_t pos = 0;
        while (pos <= value.size()) {
            std::size_t comma = value.find(',', pos);
            std::string token = value.substr(pos, comma == std::string::npos ? std::string::npos
                                                                             : comma - pos);
            std::size_t b = token.find_first_not_of(" \t");
            std::size_t e = token.find_last_not_of(" \t");
            token = (b == std::string::npos) ? "" : token.substr(b, e - b + 1);
            for (char& c : token) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

            if (token == "close") has_close = true;
            else if (token == "keep-alive") has_keep_alive = true;

            if (comma == std::string::npos) break;
            pos = comma + 1;
        }

        if (has_close) return false;
        return version == "HTTP/1.1" ? true : has_keep_alive;
    }
};
