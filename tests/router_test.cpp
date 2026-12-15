// Tests for the Router.

#include <stdexcept>
#include <string>

#include "http_request.hpp"
#include "http_response.hpp"
#include "router.hpp"
#include "test_util.hpp"

namespace {

HttpRequest make_request(const std::string& method, const std::string& path) {
    HttpRequest r;
    r.method = method;
    r.path = path;
    r.version = "HTTP/1.1";
    return r;
}

Router make_router() {
    Router router;
    router.add("GET", "/", [](const HttpRequest&) { return HttpResponse::make(200, "home"); });
    router.add("POST", "/echo", [](const HttpRequest& r) { return HttpResponse::make(200, r.body); });
    router.add("GET", "/both", [](const HttpRequest&) { return HttpResponse::make(200, "get"); });
    router.add("POST", "/both", [](const HttpRequest&) { return HttpResponse::make(200, "post"); });
    return router;
}

}  // namespace

TEST(dispatches_by_method_and_path) {
    Router router = make_router();
    CHECK_EQ(router.route(make_request("GET", "/")).body, std::string("home"));

    HttpRequest post = make_request("POST", "/echo");
    post.body = "payload";
    CHECK_EQ(router.route(post).body, std::string("payload"));

    CHECK_EQ(router.route(make_request("GET", "/both")).body, std::string("get"));
    CHECK_EQ(router.route(make_request("POST", "/both")).body, std::string("post"));
}

TEST(query_string_is_ignored_for_matching) {
    Router router = make_router();
    CHECK_EQ(router.route(make_request("GET", "/?x=1")).status, 200);
    CHECK_EQ(router.route(make_request("POST", "/echo?a=b#frag")).status, 200);
}

TEST(wrong_method_on_known_path_is_405_with_allow) {
    Router router = make_router();

    HttpResponse r = router.route(make_request("GET", "/echo"));
    CHECK_EQ(r.status, 405);
    CHECK_EQ(r.headers["Allow"], std::string("POST"));

    HttpResponse r2 = router.route(make_request("DELETE", "/both"));
    CHECK_EQ(r2.status, 405);
    CHECK_EQ(r2.headers["Allow"], std::string("GET, POST"));
}

TEST(unknown_path_without_fallback_is_404) {
    Router router = make_router();
    CHECK_EQ(router.route(make_request("GET", "/nope")).status, 404);
    CHECK_EQ(router.route(make_request("POST", "/nope")).status, 404);
}

TEST(get_fallback_handles_unknown_get_paths) {
    Router router = make_router();
    router.set_get_fallback([](const HttpRequest& r) { return HttpResponse::make(200, "file:" + r.path); });

    CHECK_EQ(router.route(make_request("GET", "/style.css")).body, std::string("file:/style.css"));
}

TEST(non_get_on_fallback_path_is_405_allow_get) {
    Router router = make_router();
    router.set_get_fallback([](const HttpRequest&) { return HttpResponse::make(200, "file"); });

    HttpResponse r = router.route(make_request("POST", "/style.css"));
    CHECK_EQ(r.status, 405);
    CHECK_EQ(r.headers["Allow"], std::string("GET"));
}

TEST(registered_routes_take_priority_over_fallback) {
    Router router = make_router();
    router.set_get_fallback([](const HttpRequest&) { return HttpResponse::make(200, "fallback"); });
    CHECK_EQ(router.route(make_request("GET", "/")).body, std::string("home"));
}

TEST(handler_exception_becomes_500) {
    Router router;
    router.add("GET", "/boom", [](const HttpRequest&) -> HttpResponse { throw std::runtime_error("boom"); });
    router.add("GET", "/weird", [](const HttpRequest&) -> HttpResponse { throw 42; });

    CHECK_EQ(router.route(make_request("GET", "/boom")).status, 500);
    CHECK_EQ(router.route(make_request("GET", "/weird")).status, 500);
}

TEST(strip_query_helper) {
    CHECK_EQ(Router::strip_query("/a?x=1"), std::string("/a"));
    CHECK_EQ(Router::strip_query("/a#top"), std::string("/a"));
    CHECK_EQ(Router::strip_query("/a"), std::string("/a"));
    CHECK_EQ(Router::strip_query("/a?x=1#top"), std::string("/a"));
}

TEST(response_serialization_has_correct_framing) {
    HttpResponse r = HttpResponse::make(404, "nope");
    const std::string wire = r.serialize();
    CHECK(wire.rfind("HTTP/1.1 404 Not Found\r\n", 0) == 0);
    CHECK(wire.find("Content-Length: 4\r\n") != std::string::npos);
    CHECK(wire.find("Connection: close\r\n") != std::string::npos);
    CHECK(wire.size() >= 4 && wire.substr(wire.size() - 8) == "\r\n\r\nnope");

    r.keep_alive = true;
    r.keep_alive_timeout = 5;
    r.keep_alive_max = 7;
    const std::string ka = r.serialize();
    CHECK(ka.find("Connection: keep-alive\r\n") != std::string::npos);
    CHECK(ka.find("Keep-Alive: timeout=5, max=7\r\n") != std::string::npos);
}

int main() { return testing_util::run_all_tests(); }
