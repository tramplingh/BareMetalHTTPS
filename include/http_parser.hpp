#pragma once

#include <cstddef>
#include <string>

#include "http_request.hpp"

constexpr std::size_t MAX_HEADER_BYTES = 8 * 1024;
constexpr std::size_t MAX_HEADER_COUNT = 100;
constexpr std::size_t MAX_BODY_BYTES = 1024 * 1024;

enum class ParseStatus {
    Complete,    // a full request was parsed
    Incomplete,  // need more bytes
    Error        // malformed: reply with error_code and close
};

struct ParseResult {
    ParseStatus status = ParseStatus::Incomplete;
    int error_code = 400;      // used when status is Error
    std::string error_msg;
    std::size_t consumed = 0;  // bytes used by the request (Complete only)
};

// Parses one request from the start of buf. Safe to call again as more bytes arrive.
ParseResult parse_http_request(const std::string& buf, HttpRequest& out);
