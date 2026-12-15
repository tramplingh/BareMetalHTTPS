// Tests for StaticFileHandler: serving files and blocking path traversal.
//
// Each test builds this layout in a temp directory:
//   <tmp>/secret.txt        outside the document root, must never be served
//   <tmp>/www/              the document root (index.html, style.css, data.bin, sub/index.html)
//   <tmp>/www/evil-link     symlink to ../secret.txt

#include <unistd.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>

#include "http_request.hpp"
#include "static_file_handler.hpp"
#include "test_util.hpp"

namespace fs = std::filesystem;

namespace {

struct Fixture {
    fs::path base;
    fs::path www;
    std::string binary;

    Fixture() {
        char tmpl[] = "/tmp/https_server_test_XXXXXX";
        char* made = mkdtemp(tmpl);
        if (!made) throw std::runtime_error("mkdtemp failed");
        base = fs::canonical(made);
        www = base / "www";
        fs::create_directories(www / "sub");

        write(base / "secret.txt", "TOP-SECRET");
        write(www / "index.html", "<h1>home</h1>");
        write(www / "style.css", "body{}");
        write(www / "sub" / "index.html", "<h1>sub</h1>");
        write(www / "STYLE2.CSS", "x");

        for (int i = 0; i < 256; ++i) binary.push_back(static_cast<char>(i));
        write(www / "data.bin", binary);

        std::error_code ec;
        fs::create_symlink("../secret.txt", www / "evil-link", ec);
    }

    ~Fixture() {
        std::error_code ec;
        fs::remove_all(base, ec);
    }

    static void write(const fs::path& p, const std::string& content) {
        std::ofstream f(p, std::ios::binary);
        f << content;
    }

    HttpResponse get(const std::string& path) const {
        StaticFileHandler handler(www.string());
        HttpRequest req;
        req.method = "GET";
        req.path = path;
        req.version = "HTTP/1.1";
        return handler.handle(req);
    }
};

bool leaks_secret(const HttpResponse& r) { return r.body.find("TOP-SECRET") != std::string::npos; }

}  // namespace

TEST(serves_files_with_mime_types) {
    Fixture fx;
    HttpResponse r = fx.get("/style.css");
    CHECK_EQ(r.status, 200);
    CHECK_EQ(r.body, std::string("body{}"));
    CHECK(r.content_type.rfind("text/css", 0) == 0);
    CHECK_EQ(r.headers["X-Content-Type-Options"], std::string("nosniff"));
}

TEST(root_and_directories_serve_index_html) {
    Fixture fx;
    CHECK_EQ(fx.get("/").body, std::string("<h1>home</h1>"));
    CHECK_EQ(fx.get("/sub/").body, std::string("<h1>sub</h1>"));
}

TEST(query_string_is_ignored) {
    Fixture fx;
    CHECK_EQ(fx.get("/style.css?v=2").status, 200);
    CHECK_EQ(fx.get("/style.css#top").status, 200);
}

TEST(missing_file_and_directory_without_slash_are_404) {
    Fixture fx;
    CHECK_EQ(fx.get("/nope.html").status, 404);
    CHECK_EQ(fx.get("/sub").status, 404);  // directory, not a file
}

TEST(binary_files_are_byte_exact) {
    Fixture fx;
    HttpResponse r = fx.get("/data.bin");
    CHECK_EQ(r.status, 200);
    CHECK_EQ(r.body, fx.binary);
    CHECK_EQ(r.content_type, std::string("application/octet-stream"));
}

TEST(mime_type_table) {
    CHECK(StaticFileHandler::mime_type("a.html").rfind("text/html", 0) == 0);
    CHECK(StaticFileHandler::mime_type("a.css").rfind("text/css", 0) == 0);
    CHECK(StaticFileHandler::mime_type("a.js").rfind("application/javascript", 0) == 0);
    CHECK_EQ(StaticFileHandler::mime_type("a.png"), std::string("image/png"));
    CHECK_EQ(StaticFileHandler::mime_type("a.jpg"), std::string("image/jpeg"));
    CHECK(StaticFileHandler::mime_type("a.txt").rfind("text/plain", 0) == 0);
    CHECK_EQ(StaticFileHandler::mime_type("a.PNG"), std::string("image/png"));  // extension is case-insensitive
    CHECK_EQ(StaticFileHandler::mime_type("a.unknown"), std::string("application/octet-stream"));
    CHECK_EQ(StaticFileHandler::mime_type("noextension"), std::string("application/octet-stream"));
}

// ---------- path traversal ----------

TEST(dot_dot_traversal_is_blocked) {
    Fixture fx;
    for (const char* p : {"/../secret.txt", "/../../secret.txt", "/sub/../../secret.txt",
                          "/./../secret.txt", "/sub/../../../../../../etc/passwd"}) {
        HttpResponse r = fx.get(p);
        CHECK(!leaks_secret(r));
        CHECK_EQ(r.status, 404);
    }
}

TEST(percent_encoded_traversal_is_blocked) {
    Fixture fx;
    for (const char* p : {"/%2e%2e/secret.txt", "/%2E%2E/secret.txt", "/%2e%2e%2fsecret.txt",
                          "/..%2fsecret.txt", "/sub/%2e%2e/%2e%2e/secret.txt"}) {
        HttpResponse r = fx.get(p);
        CHECK(!leaks_secret(r));
        CHECK(r.status == 404 || r.status == 400);
    }
}

TEST(absolute_paths_cannot_replace_the_root) {
    Fixture fx;
    // A naive join would turn "//etc/passwd" into the absolute path /etc/passwd.
    HttpResponse r = fx.get("//etc/passwd");
    CHECK_EQ(r.status, 404);
    CHECK(r.body.find("root:") == std::string::npos);

    HttpResponse r2 = fx.get("/" + (fx.base / "secret.txt").string());
    CHECK(!leaks_secret(r2));
    CHECK_EQ(r2.status, 404);
}

TEST(null_bytes_and_bad_escapes_are_400) {
    Fixture fx;
    CHECK_EQ(fx.get("/style.css%00.png").status, 400);
    CHECK_EQ(fx.get("/%zz").status, 400);
    CHECK_EQ(fx.get("/%4").status, 400);
}

TEST(symlink_escaping_the_root_is_blocked) {
    Fixture fx;
    if (!fs::is_symlink(fx.www / "evil-link")) return;  // symlinks not supported here
    HttpResponse r = fx.get("/evil-link");
    CHECK(!leaks_secret(r));
    CHECK_EQ(r.status, 404);
}

TEST(url_decode_helper) {
    std::string out;
    CHECK(StaticFileHandler::url_decode("a%20b%2Fc", out));
    CHECK_EQ(out, std::string("a b/c"));
    CHECK(!StaticFileHandler::url_decode("%", out));
    CHECK(!StaticFileHandler::url_decode("%g1", out));
}

TEST(invalid_document_root_is_reported_and_requests_fail_safely) {
    StaticFileHandler handler("/definitely/not/a/dir");
    CHECK(!handler.ok());
    HttpRequest req;
    req.method = "GET";
    req.path = "/";
    CHECK_EQ(handler.handle(req).status, 500);
}

int main() { return testing_util::run_all_tests(); }
