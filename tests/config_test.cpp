// Tests for the config loader and the logger helpers.

#include <sstream>
#include <stdexcept>
#include <string>

#include "config.hpp"
#include "logger.hpp"
#include "test_util.hpp"

namespace {

Config parse_text(const std::string& text) {
    std::istringstream in(text);
    return Config::parse(in, "test.conf");
}

// Returns the error message, or "" if parsing succeeded.
std::string parse_error(const std::string& text) {
    try {
        parse_text(text);
    } catch (const std::runtime_error& e) {
        return e.what();
    }
    return "";
}

}  // namespace

TEST(empty_config_uses_defaults) {
    Config c = parse_text("");
    CHECK_EQ(c.port, 8443);
    CHECK_EQ(c.threads, static_cast<std::size_t>(4));
    CHECK_EQ(c.document_root, std::string("./www"));
    CHECK_EQ(c.max_requests_per_connection, 100);
}

TEST(parses_all_keys) {
    Config c = parse_text(
        "port=9000\nthreads=8\ndocument_root=./site\ncertificate=./a.crt\nprivate_key=./a.key\n"
        "max_queue=10\nio_timeout_sec=3\nmax_requests_per_connection=7\n");
    CHECK_EQ(c.port, 9000);
    CHECK_EQ(c.threads, static_cast<std::size_t>(8));
    CHECK_EQ(c.document_root, std::string("./site"));
    CHECK_EQ(c.certificate, std::string("./a.crt"));
    CHECK_EQ(c.private_key, std::string("./a.key"));
    CHECK_EQ(c.max_queue, static_cast<std::size_t>(10));
    CHECK_EQ(c.io_timeout_sec, 3);
    CHECK_EQ(c.max_requests_per_connection, 7);
}

TEST(comments_blank_lines_whitespace_and_crlf) {
    Config c = parse_text("# comment\r\n\r\n   port =  9001  \r\n\t# indented comment\r\nthreads=2\r\n");
    CHECK_EQ(c.port, 9001);
    CHECK_EQ(c.threads, static_cast<std::size_t>(2));
}

TEST(value_may_contain_equals_and_hash) {
    Config c = parse_text("document_root=./a=b#c\n");
    CHECK_EQ(c.document_root, std::string("./a=b#c"));
}

TEST(errors_include_file_and_line_number) {
    std::string err = parse_error("port=8443\nthread=8\n");
    CHECK(err.find("test.conf:2:") == 0);
    CHECK(err.find("unknown key 'thread'") != std::string::npos);
}

TEST(rejects_bad_integers) {
    CHECK(!parse_error("port=80x\n").empty());
    CHECK(!parse_error("port=\n").empty());
    CHECK(!parse_error("port=abc\n").empty());
    CHECK(!parse_error("port=99999999999999999999\n").empty());
    CHECK(!parse_error("port=8 0\n").empty());
}

TEST(rejects_out_of_range_values) {
    CHECK(!parse_error("port=0\n").empty());
    CHECK(!parse_error("port=65536\n").empty());
    CHECK(!parse_error("threads=0\n").empty());
    CHECK(!parse_error("threads=257\n").empty());
    CHECK(!parse_error("io_timeout_sec=0\n").empty());
    CHECK(parse_error("port=65535\nthreads=256\n").empty());  // limits are valid
}

TEST(rejects_structural_problems) {
    CHECK(!parse_error("justtext\n").empty());
    CHECK(!parse_error("=5\n").empty());
    CHECK(!parse_error("port=1\nport=2\n").empty());      // duplicate key
    CHECK(!parse_error("document_root=\n").empty());       // empty path
}

TEST(load_reports_missing_file) {
    bool threw = false;
    try {
        Config::load("/definitely/not/here.conf");
    } catch (const std::runtime_error&) {
        threw = true;
    }
    CHECK(threw);
}

// ---------- Logger ----------

TEST(sanitize_escapes_control_characters_to_prevent_log_forging) {
    CHECK_EQ(Logger::sanitize("/a\nFAKE LOG LINE"), std::string("/a\\x0AFAKE LOG LINE"));
    CHECK_EQ(Logger::sanitize("/\x1b[31mred"), std::string("/\\x1B[31mred"));
    CHECK_EQ(Logger::sanitize("a\\b"), std::string("a\\\\b"));
    CHECK_EQ(Logger::sanitize("/ok/path.html"), std::string("/ok/path.html"));
}

TEST(sanitize_truncates_long_values) {
    std::string out = Logger::sanitize(std::string(500, 'a'), 50);
    CHECK(out.size() <= 53);
    CHECK(out.size() >= 50);
    CHECK(out.substr(out.size() - 3) == "...");
}

TEST(timestamp_has_iso_8601_utc_millisecond_format) {
    std::string t = Logger::timestamp();  // 2026-12-15T12:34:56.789Z
    CHECK_EQ(t.size(), static_cast<std::size_t>(24));
    CHECK_EQ(t[4], '-');
    CHECK_EQ(t[10], 'T');
    CHECK_EQ(t[19], '.');
    CHECK_EQ(t[23], 'Z');
}

TEST(request_line_format) {
    std::ostringstream out;
    Logger logger(out);
    logger.request("127.0.0.1", "GET", "/index.html", 200, 1240, 2.14);
    const std::string line = out.str();
    CHECK(line.find("] 127.0.0.1 GET /index.html 200 1240B 2.1ms\n") != std::string::npos);
    CHECK(line[0] == '[');
}

int main() { return testing_util::run_all_tests(); }
