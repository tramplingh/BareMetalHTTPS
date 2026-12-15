#pragma once

#include <functional>
#include <map>
#include <string>

#include "http_request.hpp"
#include "http_response.hpp"

using Handler = std::function<HttpResponse(const HttpRequest&)>;

// Maps (method, path) to a handler. Paths match exactly; the query string is ignored.
//
//   path and method registered      -> run the handler
//   path registered, other method   -> 405 with an Allow header
//   unknown path, GET               -> fallback handler (static files), if set
//   unknown path, other method      -> 405 "Allow: GET" if a fallback is set
//   otherwise                       -> 404
//
// A handler that throws produces a 500.
// Add all routes before starting worker threads; after that the router is read-only.
class Router {
public:
    void add(const std::string& method, const std::string& path, Handler handler);

    void set_get_fallback(Handler handler);

    HttpResponse route(const HttpRequest& req) const;

    // "/a?x=1#top" -> "/a"
    static std::string strip_query(const std::string& target);

private:
    std::map<std::string, std::map<std::string, Handler>> routes_;  // path -> method -> handler
    Handler get_fallback_;
};
