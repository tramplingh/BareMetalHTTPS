#include "router.hpp"

#include <exception>
#include <utility>

namespace {

HttpResponse method_not_allowed(const std::string& allow) {
    HttpResponse r = HttpResponse::make(405, "405 Method Not Allowed\n");
    r.headers["Allow"] = allow;
    return r;
}

std::string allow_list(const std::map<std::string, Handler>& methods) {
    std::string out;
    for (const auto& entry : methods) {
        if (!out.empty()) out += ", ";
        out += entry.first;
    }
    return out;
}

}  // namespace

std::string Router::strip_query(const std::string& target) {
    std::size_t cut = target.find_first_of("?#");
    return cut == std::string::npos ? target : target.substr(0, cut);
}

void Router::add(const std::string& method, const std::string& path, Handler handler) {
    routes_[path][method] = std::move(handler);
}

void Router::set_get_fallback(Handler handler) {
    get_fallback_ = std::move(handler);
}

HttpResponse Router::route(const HttpRequest& req) const {
    try {
        const std::string path = strip_query(req.path);

        auto path_it = routes_.find(path);
        if (path_it != routes_.end()) {
            const auto& methods = path_it->second;
            auto method_it = methods.find(req.method);
            if (method_it != methods.end()) return method_it->second(req);
            return method_not_allowed(allow_list(methods));
        }

        if (get_fallback_) {
            if (req.method == "GET") return get_fallback_(req);
            return method_not_allowed("GET");
        }

        return HttpResponse::make(404, "404 Not Found\n");
    } catch (const std::exception&) {
        return HttpResponse::make(500, "500 Internal Server Error\n");
    } catch (...) {
        return HttpResponse::make(500, "500 Internal Server Error\n");
    }
}
