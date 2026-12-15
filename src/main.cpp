// Multithreaded HTTPS server.
//
// Build:  cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j
// Run:    ./build/https_server config.conf   (reads ./config.conf if no argument is given)
// Test:   curl -k https://localhost:8443/

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <chrono>
#include <csignal>
#include <cerrno>
#include <cstring>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>

#include "config.hpp"
#include "http_parser.hpp"
#include "http_request.hpp"
#include "http_response.hpp"
#include "logger.hpp"
#include "router.hpp"
#include "static_file_handler.hpp"
#include "thread_pool.hpp"
#include "tls.hpp"

constexpr int BACKLOG = 128;
constexpr const char* DEFAULT_CONFIG_PATH = "config.conf";

// Max time for one request to fully arrive. Stops clients that send a byte at a time.
constexpr int REQUEST_DEADLINE_SEC = 10;

// Set on Ctrl+C / SIGTERM so the main loop can exit.
volatile std::sig_atomic_t g_running = 1;
void on_signal(int) { g_running = 0; }

// Closes the socket when it goes out of scope, on every exit path.
class FdGuard {
public:
    explicit FdGuard(int fd) : fd_(fd) {}
    ~FdGuard() { if (fd_ >= 0) ::close(fd_); }
    FdGuard(const FdGuard&) = delete;
    FdGuard& operator=(const FdGuard&) = delete;

private:
    int fd_;
};

// Reads into `buf` until it holds one full request, or the parser reports an error.
// `buf` is kept between calls because the client may already have sent the next request.
// Returns false if the connection should be dropped silently (peer gone, I/O error,
// or an idle keep-alive connection timing out).
bool read_request(TlsConnection& tls, std::string& buf, HttpRequest& req,
                  ParseResult& result, bool idle_close_ok) {
    using clock = std::chrono::steady_clock;
    char chunk[4096];

    bool started = !buf.empty();
    clock::time_point request_start = clock::now();

    while (true) {
        result = parse_http_request(buf, req);
        if (result.status != ParseStatus::Incomplete) return true;

        if (started && clock::now() - request_start > std::chrono::seconds(REQUEST_DEADLINE_SEC)) {
            result.status = ParseStatus::Error;
            result.error_code = 408;
            result.error_msg = "request took too long";
            return true;
        }

        std::size_t n = 0;
        switch (tls.read(chunk, sizeof(chunk), n)) {
            case TlsIo::Ok:
                if (!started) {
                    started = true;
                    request_start = clock::now();
                }
                buf.append(chunk, n);
                break;
            case TlsIo::Timeout:
                // An idle keep-alive connection just closes quietly.
                if (buf.empty() && idle_close_ok) return false;
                result.status = ParseStatus::Error;
                result.error_code = 408;
                result.error_msg = "request timed out";
                return true;
            case TlsIo::Closed:
            case TlsIo::Error:
                return false;
        }
    }
}

// Runs on a worker thread and serves one connection until it should close.
void handle_client(int client_fd, const std::string& client_ip, const Config& cfg,
                   const Router& router, Logger& logger, SSL_CTX* ctx) {
    // Destroyed in reverse order: tls (close_notify) first, then the socket.
    FdGuard fd_guard(client_fd);

    // The timeouts also cover the TLS handshake.
    timeval tv{};
    tv.tv_sec = cfg.io_timeout_sec;
    setsockopt(client_fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(client_fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

    TlsConnection tls(ctx, client_fd);
    if (!tls.ok() || !tls.handshake()) {
        logger.warn(client_ip + " TLS handshake failed: " + tls_error_string());
        return;
    }

    std::string buf;  // bytes received but not yet parsed

    for (int served = 0; served < cfg.max_requests_per_connection; ++served) {
        HttpRequest req;
        ParseResult result;

        if (!read_request(tls, buf, req, result, /*idle_close_ok=*/served > 0)) return;

        // Timing starts once the request is fully received.
        const auto started = std::chrono::steady_clock::now();

        HttpResponse resp;
        bool keep_alive = false;
        std::string log_method = "-";
        std::string log_path = "-";

        if (result.status == ParseStatus::Error) {
            // After a bad request we can't tell where the next one starts, so close.
            resp = HttpResponse::make(result.error_code, result.error_msg + "\n");
        } else {
            buf.erase(0, result.consumed);

            resp = router.route(req);
            log_method = req.method;
            log_path = req.path;

            keep_alive = req.wants_keep_alive()
                      && resp.status < 500
                      && g_running
                      && served + 1 < cfg.max_requests_per_connection;
        }

        resp.keep_alive = keep_alive;
        if (keep_alive) {
            resp.keep_alive_timeout = cfg.io_timeout_sec;
            resp.keep_alive_max = cfg.max_requests_per_connection - served - 1;
        }

        const bool sent = tls.write_all(resp.serialize());

        const double elapsed_ms =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
        logger.request(client_ip, log_method, log_path, resp.status, resp.body.size(), elapsed_ms);

        if (!sent) {
            logger.warn(client_ip + " write failed (client disconnected mid-response?)");
            return;
        }
        if (!keep_alive) return;
    }
}

int main(int argc, char** argv) {
    Logger logger(std::cout);

    if (argc > 2) {
        std::cerr << "usage: " << argv[0] << " [config.conf]\n";
        return 2;
    }
    const std::string config_path = (argc == 2) ? argv[1] : DEFAULT_CONFIG_PATH;

    Config cfg;
    try {
        cfg = Config::load(config_path);
    } catch (const std::exception& e) {
        logger.error(std::string("config error: ") + e.what());
        return 1;
    }

    // No SA_RESTART, so a blocked accept() returns EINTR and the loop can stop.
    struct sigaction sa{};
    sa.sa_handler = on_signal;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;
    sigaction(SIGINT, &sa, nullptr);
    sigaction(SIGTERM, &sa, nullptr);

    // Writing to a closed socket would otherwise kill the process with SIGPIPE.
    struct sigaction ign{};
    ign.sa_handler = SIG_IGN;
    sigemptyset(&ign.sa_mask);
    sigaction(SIGPIPE, &ign, nullptr);

    StaticFileHandler files(cfg.document_root);
    if (!files.ok()) {
        logger.error("document_root '" + cfg.document_root + "' does not exist or is not a directory");
        return 1;
    }

    std::unique_ptr<TlsContext> tls_ctx_ptr;
    try {
        tls_ctx_ptr = std::make_unique<TlsContext>(cfg.certificate, cfg.private_key);
    } catch (const std::exception& e) {
        logger.error(std::string("TLS setup failed: ") + e.what());
        logger.error("generate a certificate first (see the README)");
        return 1;
    }
    SSL_CTX* ssl_ctx = tls_ctx_ptr->get();

    // Routes are added before any worker thread starts.
    Router router;

    router.add("GET", "/", [&files](const HttpRequest& r) { return files.handle(r); });

    router.add("POST", "/echo", [](const HttpRequest& r) {
        return HttpResponse::make(200, r.body);
    });

    // Any other GET is a static file.
    router.set_get_fallback([&files](const HttpRequest& r) { return files.handle(r); });

    int listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (listen_fd < 0) {
        logger.error(std::string("socket() failed: ") + std::strerror(errno));
        return 1;
    }

    int opt = 1;
    setsockopt(listen_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(static_cast<uint16_t>(cfg.port));

    if (bind(listen_fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
        logger.error("bind() to port " + std::to_string(cfg.port) + " failed: " + std::strerror(errno));
        close(listen_fd);
        return 1;
    }
    if (listen(listen_fd, BACKLOG) < 0) {
        logger.error(std::string("listen() failed: ") + std::strerror(errno));
        close(listen_fd);
        return 1;
    }

    // Declared last so it is destroyed first: workers finish before the objects they use go away.
    ThreadPool pool(cfg.threads, cfg.max_queue);

    logger.info("config: " + config_path);
    logger.info("listening on port " + std::to_string(cfg.port) + " with " +
                std::to_string(cfg.threads) + " worker threads, queue " + std::to_string(cfg.max_queue));
    logger.info("serving '" + cfg.document_root + "', io_timeout " + std::to_string(cfg.io_timeout_sec) +
                "s, max " + std::to_string(cfg.max_requests_per_connection) + " requests/connection");

    while (g_running) {
        sockaddr_in client_addr{};
        socklen_t client_len = sizeof(client_addr);
        int client_fd = accept(listen_fd, reinterpret_cast<sockaddr*>(&client_addr), &client_len);
        if (client_fd < 0) {
            if (errno == EINTR) continue;
            logger.error(std::string("accept() failed: ") + std::strerror(errno));
            break;
        }

        char ip_buf[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &client_addr.sin_addr, ip_buf, sizeof(ip_buf));
        std::string client_ip = ip_buf;

        // This thread only accepts; a worker does the TLS handshake and everything else.
        bool queued = pool.enqueue([client_fd, client_ip, &cfg, &router, &logger, ssl_ctx] {
            handle_client(client_fd, client_ip, cfg, router, logger, ssl_ctx);
        });

        if (!queued) {
            // Queue full. A proper 503 would need a TLS handshake here, so just drop it.
            logger.warn(client_ip + " queue full, dropping connection");
            close(client_fd);
        }
    }

    logger.info("shutting down");
    close(listen_fd);
    return 0;  // ~ThreadPool finishes queued work and joins the workers
}
