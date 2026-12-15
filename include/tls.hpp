#pragma once

#include <openssl/ssl.h>

#include <cstddef>
#include <string>

// Describes the latest OpenSSL error and clears the error queue.
std::string tls_error_string();

// Certificate, key and minimum TLS version. Created once and shared by all workers.
class TlsContext {
public:
    // Throws std::runtime_error if the certificate or key can't be loaded.
    TlsContext(const std::string& cert_file, const std::string& key_file);
    ~TlsContext();

    TlsContext(const TlsContext&) = delete;
    TlsContext& operator=(const TlsContext&) = delete;

    SSL_CTX* get() const { return ctx_; }

private:
    SSL_CTX* ctx_ = nullptr;
};

enum class TlsIo {
    Ok,       // bytes were read
    Closed,   // peer closed cleanly
    Timeout,  // socket timeout
    Error     // connection is unusable
};

// One TLS session on an accepted socket. It does not own the fd; the caller closes it.
// Use each connection from one thread only.
class TlsConnection {
public:
    TlsConnection(SSL_CTX* ctx, int fd);
    ~TlsConnection();

    TlsConnection(const TlsConnection&) = delete;
    TlsConnection& operator=(const TlsConnection&) = delete;

    bool ok() const { return ssl_ != nullptr; }

    bool handshake();

    // Reads up to len decrypted bytes; n is the number read.
    TlsIo read(char* buf, std::size_t len, std::size_t& n);

    // Sends all of data.
    bool write_all(const std::string& data);

    // Sends close_notify. Also called by the destructor.
    void shutdown();

private:
    SSL* ssl_ = nullptr;
    bool handshaken_ = false;
    bool fatal_ = false;  // after a fatal error, skip SSL_shutdown
};
