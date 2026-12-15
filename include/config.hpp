#pragma once

#include <cstddef>
#include <iosfwd>
#include <string>

// Server settings read from config.conf. Missing keys keep these defaults.
struct Config {
    int port = 8443;
    std::size_t threads = 4;
    std::string document_root = "./www";
    std::string certificate = "./cert/server.crt";
    std::string private_key = "./cert/server.key";

    std::size_t max_queue = 256;            // connections allowed to wait for a worker
    int io_timeout_sec = 5;                 // read/write timeout and keep-alive idle timeout
    int max_requests_per_connection = 100;  // keep-alive limit

    // Throws std::runtime_error ("file:line: message") on any problem.
    static Config load(const std::string& path);

    // Parses from a stream, so tests can pass a std::istringstream.
    static Config parse(std::istream& in, const std::string& source_name);
};
