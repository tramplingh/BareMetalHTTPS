#pragma once

#include <map>
#include <string>

const char* reason_phrase(int status);

struct HttpResponse {
    int status = 200;
    std::string content_type = "text/plain";
    std::string body;
    std::map<std::string, std::string> headers;  // extra headers, e.g. Allow

    // Set by the server just before sending.
    bool keep_alive = false;
    int keep_alive_timeout = 0;
    int keep_alive_max = 0;

    // Builds the bytes sent on the wire.
    std::string serialize() const;

    static HttpResponse make(int status, std::string body,
                             std::string content_type = "text/plain");
};
