#pragma once

#include <cstddef>
#include <iosfwd>
#include <mutex>
#include <string>

// Thread-safe logger. Each line is built first, then written under a lock,
// so lines from different threads never mix.
//
//   [2026-10-16T05:59:03.123Z] 127.0.0.1 GET /index.html 200 1240B 2.1ms
//   [2026-10-16T05:59:03.123Z] [INFO] message
class Logger {
public:
    explicit Logger(std::ostream& out);

    void info(const std::string& message);
    void warn(const std::string& message);
    void error(const std::string& message);

    // `bytes` is the response body size. Use "-" for method/path if parsing failed.
    void request(const std::string& client, const std::string& method,
                 const std::string& path, int status, std::size_t bytes,
                 double elapsed_ms);

    // UTC, e.g. "2026-10-16T05:59:03.123Z".
    static std::string timestamp();

    // Escapes control characters and truncates, so a client can't forge log lines.
    static std::string sanitize(const std::string& text, std::size_t max_len = 200);

private:
    void write_line(const std::string& line);

    std::ostream& out_;
    std::mutex mutex_;
};
