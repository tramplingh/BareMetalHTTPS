#include "logger.hpp"

#include <chrono>
#include <cstdio>
#include <ctime>
#include <ostream>

Logger::Logger(std::ostream& out) : out_(out) {}

std::string Logger::timestamp() {
    using namespace std::chrono;

    const auto now = system_clock::now();
    const auto ms = duration_cast<milliseconds>(now.time_since_epoch()) % 1000;
    const std::time_t secs = system_clock::to_time_t(now);

    std::tm tm{};
    gmtime_r(&secs, &tm);  // thread-safe, unlike gmtime()

    char date[32];
    std::strftime(date, sizeof(date), "%Y-%m-%dT%H:%M:%S", &tm);

    char out[48];
    std::snprintf(out, sizeof(out), "%s.%03dZ", date, static_cast<int>(ms.count()));
    return out;
}

std::string Logger::sanitize(const std::string& text, std::size_t max_len) {
    std::string out;
    out.reserve(text.size() < max_len ? text.size() : max_len);

    for (unsigned char c : text) {
        if (out.size() >= max_len) {
            out += "...";
            break;
        }
        if (c == '\\') {
            out += "\\\\";
        } else if (c >= 0x20 && c < 0x7F) {
            out.push_back(static_cast<char>(c));
        } else {
            char esc[8];
            std::snprintf(esc, sizeof(esc), "\\x%02X", c);
            out += esc;
        }
    }
    return out;
}

void Logger::write_line(const std::string& line) {
    std::lock_guard<std::mutex> lock(mutex_);
    out_ << line << std::endl;  // endl flushes
}

void Logger::info(const std::string& message) {
    write_line("[" + timestamp() + "] [INFO] " + message);
}

void Logger::warn(const std::string& message) {
    write_line("[" + timestamp() + "] [WARN] " + message);
}

void Logger::error(const std::string& message) {
    write_line("[" + timestamp() + "] [ERROR] " + message);
}

void Logger::request(const std::string& client, const std::string& method,
                     const std::string& path, int status, std::size_t bytes,
                     double elapsed_ms) {
    char timing[32];
    std::snprintf(timing, sizeof(timing), "%.1fms", elapsed_ms);

    std::string line = "[" + timestamp() + "] " + client + " " +
                       sanitize(method, 16) + " " + sanitize(path) + " " +
                       std::to_string(status) + " " + std::to_string(bytes) + "B " + timing;

    write_line(line);
}
