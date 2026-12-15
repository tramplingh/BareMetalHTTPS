#include "config.hpp"

#include <charconv>
#include <filesystem>
#include <fstream>
#include <istream>
#include <set>
#include <stdexcept>
#include <system_error>

namespace {

std::string trim(const std::string& s) {
    const char* ws = " \t\r\n";
    std::size_t b = s.find_first_not_of(ws);
    if (b == std::string::npos) return "";
    std::size_t e = s.find_last_not_of(ws);
    return s.substr(b, e - b + 1);
}

[[noreturn]] void fail(const std::string& source, int line, const std::string& message) {
    throw std::runtime_error(source + ":" + std::to_string(line) + ": " + message);
}

// The whole value must be a number in range ("8x" and "" are rejected).
long parse_int(const std::string& source, int line, const std::string& key,
               const std::string& value, long lo, long hi) {
    long out = 0;
    const char* first = value.data();
    const char* last = first + value.size();
    auto [ptr, ec] = std::from_chars(first, last, out);

    if (value.empty() || ec != std::errc() || ptr != last || out < lo || out > hi) {
        fail(source, line, key + " must be an integer between " + std::to_string(lo) + " and " +
                               std::to_string(hi) + ", got '" + value + "'");
    }
    return out;
}

std::string parse_nonempty(const std::string& source, int line, const std::string& key,
                           const std::string& value) {
    if (value.empty()) fail(source, line, key + " must not be empty");
    return value;
}

}  // namespace

Config Config::parse(std::istream& in, const std::string& source) {
    Config cfg;
    std::set<std::string> seen;
    std::string raw;
    int line_no = 0;

    while (std::getline(in, raw)) {
        ++line_no;
        const std::string line = trim(raw);

        // Only full-line comments, because '#' can appear in paths.
        if (line.empty() || line[0] == '#') continue;

        const std::size_t eq = line.find('=');
        if (eq == std::string::npos) {
            fail(source, line_no, "expected key=value, got '" + line + "'");
        }

        const std::string key = trim(line.substr(0, eq));
        const std::string value = trim(line.substr(eq + 1));

        if (key.empty()) fail(source, line_no, "missing key before '='");
        if (!seen.insert(key).second) fail(source, line_no, "duplicate key '" + key + "'");

        if (key == "port") {
            cfg.port = static_cast<int>(parse_int(source, line_no, key, value, 1, 65535));
        } else if (key == "threads") {
            cfg.threads = static_cast<std::size_t>(parse_int(source, line_no, key, value, 1, 256));
        } else if (key == "document_root") {
            cfg.document_root = parse_nonempty(source, line_no, key, value);
        } else if (key == "certificate") {
            cfg.certificate = parse_nonempty(source, line_no, key, value);
        } else if (key == "private_key") {
            cfg.private_key = parse_nonempty(source, line_no, key, value);
        } else if (key == "max_queue") {
            cfg.max_queue = static_cast<std::size_t>(parse_int(source, line_no, key, value, 1, 100000));
        } else if (key == "io_timeout_sec") {
            cfg.io_timeout_sec = static_cast<int>(parse_int(source, line_no, key, value, 1, 300));
        } else if (key == "max_requests_per_connection") {
            cfg.max_requests_per_connection =
                static_cast<int>(parse_int(source, line_no, key, value, 1, 100000));
        } else {
            // Unknown keys are errors so typos don't go unnoticed.
            fail(source, line_no, "unknown key '" + key + "'");
        }
    }

    return cfg;
}

Config Config::load(const std::string& path) {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec) || ec) {
        throw std::runtime_error("cannot read config file '" + path + "'");
    }
    std::ifstream file(path);
    if (!file) throw std::runtime_error("cannot open config file '" + path + "'");
    return parse(file, path);
}
