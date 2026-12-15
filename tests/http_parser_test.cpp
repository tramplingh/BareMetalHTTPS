// Tests for the HTTP parser and request validation.

#include <string>

#include "http_parser.hpp"
#include "http_request.hpp"
#include "test_util.hpp"

namespace {

ParseResult parse(const std::string& raw, HttpRequest& req) { return parse_http_request(raw, req); }

void expect_error(const std::string& raw, int code) {
    HttpRequest req;
    ParseResult r = parse(raw, req);
    CHECK(r.status == ParseStatus::Error);
    CHECK_EQ(r.error_code, code);
}

}  // namespace

// ---------- valid requests ----------

TEST(parses_simple_get) {
    const std::string raw = "GET /index.html HTTP/1.1\r\nHost: localhost\r\n\r\n";
    HttpRequest req;
    ParseResult r = parse(raw, req);
    CHECK(r.status == ParseStatus::Complete);
    CHECK_EQ(req.method, std::string("GET"));
    CHECK_EQ(req.path, std::string("/index.html"));
    CHECK_EQ(req.version, std::string("HTTP/1.1"));
    CHECK_EQ(req.header("host"), std::string("localhost"));
    CHECK_EQ(req.body, std::string(""));
    CHECK_EQ(r.consumed, raw.size());
}

TEST(header_names_are_case_insensitive_and_values_trimmed) {
    HttpRequest req;
    ParseResult r = parse("GET / HTTP/1.1\r\nHOST:   example.com  \r\nX-Custom:\tv\r\n\r\n", req);
    CHECK(r.status == ParseStatus::Complete);
    CHECK_EQ(req.header("host"), std::string("example.com"));
    CHECK_EQ(req.header("x-custom"), std::string("v"));
}

TEST(parses_post_with_body) {
    const std::string raw = "POST /echo HTTP/1.1\r\nHost: x\r\nContent-Length: 5\r\n\r\nhello";
    HttpRequest req;
    ParseResult r = parse(raw, req);
    CHECK(r.status == ParseStatus::Complete);
    CHECK_EQ(req.method, std::string("POST"));
    CHECK_EQ(req.body, std::string("hello"));
    CHECK_EQ(r.consumed, raw.size());
}

TEST(http_1_0_does_not_require_host) {
    HttpRequest req;
    ParseResult r = parse("GET / HTTP/1.0\r\n\r\n", req);
    CHECK(r.status == ParseStatus::Complete);
}

TEST(query_string_is_kept_in_path) {
    HttpRequest req;
    ParseResult r = parse("GET /a?x=1 HTTP/1.1\r\nHost: x\r\n\r\n", req);
    CHECK(r.status == ParseStatus::Complete);
    CHECK_EQ(req.path, std::string("/a?x=1"));
}

// ---------- partial requests ----------

TEST(incomplete_until_blank_line) {
    HttpRequest req;
    CHECK(parse("GET / HTTP/1.1\r\nHost: x\r\n", req).status == ParseStatus::Incomplete);
    CHECK(parse("", req).status == ParseStatus::Incomplete);
    CHECK(parse("GET / HT", req).status == ParseStatus::Incomplete);
}

TEST(incomplete_until_body_fully_arrives) {
    const std::string head = "POST /echo HTTP/1.1\r\nHost: x\r\nContent-Length: 10\r\n\r\n";
    HttpRequest req;
    CHECK(parse(head, req).status == ParseStatus::Incomplete);
    CHECK(parse(head + "12345", req).status == ParseStatus::Incomplete);
    ParseResult r = parse(head + "1234567890", req);
    CHECK(r.status == ParseStatus::Complete);
    CHECK_EQ(req.body, std::string("1234567890"));
}

TEST(every_prefix_of_a_valid_request_is_incomplete_not_error) {
    const std::string raw = "POST /echo HTTP/1.1\r\nHost: x\r\nContent-Length: 3\r\n\r\nabc";
    for (std::size_t n = 0; n < raw.size(); ++n) {
        HttpRequest req;
        ParseResult r = parse(raw.substr(0, n), req);
        CHECK(r.status == ParseStatus::Incomplete);
    }
    HttpRequest req;
    CHECK(parse(raw, req).status == ParseStatus::Complete);
}

// ---------- pipelined requests ----------

TEST(pipelined_requests_report_consumed_bytes) {
    const std::string first = "GET /a HTTP/1.1\r\nHost: x\r\n\r\n";
    const std::string second = "POST /b HTTP/1.1\r\nHost: x\r\nContent-Length: 2\r\n\r\nhi";
    std::string buf = first + second;

    HttpRequest req1;
    ParseResult r1 = parse(buf, req1);
    CHECK(r1.status == ParseStatus::Complete);
    CHECK_EQ(req1.path, std::string("/a"));
    CHECK_EQ(r1.consumed, first.size());

    buf.erase(0, r1.consumed);

    HttpRequest req2;
    ParseResult r2 = parse(buf, req2);
    CHECK(r2.status == ParseStatus::Complete);
    CHECK_EQ(req2.path, std::string("/b"));
    CHECK_EQ(req2.body, std::string("hi"));
    CHECK_EQ(r2.consumed, second.size());
}

// ---------- malformed requests ----------

TEST(rejects_malformed_request_line) {
    expect_error("GARBAGE\r\n\r\n", 400);
    expect_error("GET /only-two-parts\r\n\r\n", 400);
}

TEST(rejects_invalid_method) {
    expect_error("G@T / HTTP/1.1\r\nHost: x\r\n\r\n", 400);
}

TEST(rejects_bad_request_target) {
    expect_error("GET noslash HTTP/1.1\r\nHost: x\r\n\r\n", 400);
    expect_error("GET http://evil/ HTTP/1.1\r\nHost: x\r\n\r\n", 400);
}

TEST(rejects_unsupported_http_versions) {
    expect_error("GET / HTTP/2.0\r\nHost: x\r\n\r\n", 505);
    expect_error("GET / HTTP/0.9\r\nHost: x\r\n\r\n", 505);
    expect_error("GET / FTP/1.1\r\nHost: x\r\n\r\n", 400);
}

TEST(http_1_1_requires_host) {
    expect_error("GET / HTTP/1.1\r\n\r\n", 400);
}

TEST(rejects_malformed_headers) {
    expect_error("GET / HTTP/1.1\r\nHost: x\r\nNoColonHere\r\n\r\n", 400);
    expect_error("GET / HTTP/1.1\r\nHost: x\r\n: empty-name\r\n\r\n", 400);
    expect_error("GET / HTTP/1.1\r\nHost : x\r\n\r\n", 400);  // space before colon
}

// ---------- Content-Length validation ----------

TEST(rejects_invalid_content_length) {
    expect_error("POST / HTTP/1.1\r\nHost: x\r\nContent-Length: abc\r\n\r\n", 400);
    expect_error("POST / HTTP/1.1\r\nHost: x\r\nContent-Length: -1\r\n\r\n", 400);
    expect_error("POST / HTTP/1.1\r\nHost: x\r\nContent-Length: +5\r\n\r\n", 400);
    expect_error("POST / HTTP/1.1\r\nHost: x\r\nContent-Length: 1 2\r\n\r\n", 400);
    expect_error("POST / HTTP/1.1\r\nHost: x\r\nContent-Length: 99999999999999999999\r\n\r\n", 400);
}

TEST(rejects_conflicting_content_length) {
    expect_error("POST / HTTP/1.1\r\nHost: x\r\nContent-Length: 3\r\nContent-Length: 4\r\n\r\nabcd", 400);
}

TEST(allows_identical_duplicate_content_length) {
    HttpRequest req;
    ParseResult r = parse("POST / HTTP/1.1\r\nHost: x\r\nContent-Length: 3\r\nContent-Length: 3\r\n\r\nabc", req);
    CHECK(r.status == ParseStatus::Complete);
    CHECK_EQ(req.body, std::string("abc"));
}

TEST(rejects_oversized_body) {
    expect_error("POST / HTTP/1.1\r\nHost: x\r\nContent-Length: " + std::to_string(MAX_BODY_BYTES + 1) +
                     "\r\n\r\n",
                 413);
}

TEST(rejects_chunked_transfer_encoding) {
    expect_error("POST / HTTP/1.1\r\nHost: x\r\nTransfer-Encoding: chunked\r\n\r\n", 501);
}

// ---------- resource limits ----------

TEST(rejects_huge_headers_even_before_the_blank_line) {
    std::string raw = "GET / HTTP/1.1\r\nHost: x\r\nX-Big: " + std::string(MAX_HEADER_BYTES + 100, 'a');
    expect_error(raw, 431);  // rejected even without the blank line
}

TEST(rejects_too_many_headers) {
    std::string raw = "GET / HTTP/1.1\r\nHost: x\r\n";
    for (std::size_t i = 0; i < MAX_HEADER_COUNT + 5; ++i) raw += "X-" + std::to_string(i) + ": v\r\n";
    raw += "\r\n";
    expect_error(raw, 431);
}

// ---------- keep-alive ----------

namespace {
bool keep_alive_for(const std::string& version, const std::string& connection_header) {
    HttpRequest req;
    req.version = version;
    if (!connection_header.empty()) req.headers["connection"] = connection_header;
    return req.wants_keep_alive();
}
}  // namespace

TEST(keep_alive_defaults_by_version) {
    CHECK(keep_alive_for("HTTP/1.1", ""));
    CHECK(!keep_alive_for("HTTP/1.0", ""));
}

TEST(keep_alive_explicit_headers) {
    CHECK(!keep_alive_for("HTTP/1.1", "close"));
    CHECK(!keep_alive_for("HTTP/1.1", "CLOSE"));
    CHECK(keep_alive_for("HTTP/1.0", "keep-alive"));
    CHECK(keep_alive_for("HTTP/1.0", "Keep-Alive"));
}

TEST(keep_alive_token_lists_and_close_wins) {
    CHECK(keep_alive_for("HTTP/1.0", "keep-alive, Upgrade"));
    CHECK(!keep_alive_for("HTTP/1.1", "keep-alive, close"));
    CHECK(!keep_alive_for("HTTP/1.1", " close "));
}

int main() { return testing_util::run_all_tests(); }
