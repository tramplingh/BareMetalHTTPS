# https-server

A multithreaded HTTP/1.1 server over TLS (HTTPS), written from scratch in C++17 on POSIX sockets and OpenSSL. It is a learning-focused systems project: small enough to read end to end, with every piece (parser, thread pool, router, TLS wrapper, logger, config loader) written by hand.

**Highlights**

- TCP server built directly on `socket` / `bind` / `listen` / `accept`
- Hand-written HTTP/1.1 request parser with strict validation and size limits
- Fixed-size thread pool with a bounded task queue
- TLS via OpenSSL (TLS 1.2+); no custom cryptography
- Static file serving with MIME types and path-traversal protection
- Small router with correct `404` / `405` + `Allow` behavior
- Keep-alive with request pipelining support, idle timeouts, and per-connection caps
- Thread-safe request logging with log-injection protection
- Validated key=value configuration file

## Architecture

```text
Client
  │  HTTPS
  ▼
accept() thread ──► bounded task queue
                          │
          ┌───────────────┼───────────────┐
       Worker 1        Worker 2   ...   Worker N
          │
          ▼
   TLS handshake + decrypt (OpenSSL)
          │
          ▼
   HTTP parser  ──► 400 / 408 / 413 / 431 / 501 / 505 on malformed input
          │
          ▼
        Router
          ├── POST /echo        (echo handler)
          ├── GET  /            (index.html)
          └── GET  <other>      (static file handler, confined to document_root)
          │
          ▼
   HttpResponse ──► encrypt ──► Client   (loop for keep-alive)
```

The accept thread only accepts and enqueues. The TLS handshake, parsing, routing, and response all happen on a worker, so one slow client cannot stall `accept()`.

## Project structure

```text
https-server/
├── include/
│   ├── config.hpp              # Config struct + loader
│   ├── http_parser.hpp         # parse_http_request(), limits
│   ├── http_request.hpp        # HttpRequest, keep-alive rules
│   ├── http_response.hpp       # HttpResponse + serialization
│   ├── logger.hpp              # thread-safe Logger
│   ├── router.hpp              # (method, path) -> handler
│   ├── static_file_handler.hpp # file serving + traversal protection
│   ├── thread_pool.hpp         # bounded worker pool
│   └── tls.hpp                 # RAII wrappers over OpenSSL
├── src/                        # matching .cpp files + main.cpp
├── tests/                      # unit tests (dependency-free harness in test_util.hpp)
├── benchmarks/                 # bench.sh (wrk driver) + results.md
├── www/                        # sample site: index.html, about.html, style.css, test.txt
├── cert/                       # server.crt / server.key (generated locally, git-ignored)
├── CMakeLists.txt
├── config.conf                 # server configuration
└── README.md
```

## Requirements

- Linux (POSIX sockets)
- A C++17 compiler (g++ 9+ recommended, for `<filesystem>`)
- CMake 3.14+
- OpenSSL 1.1.1+ with development headers
  - Debian/Ubuntu: `sudo apt install build-essential cmake libssl-dev openssl`
- Optional, for benchmarking: [`wrk`](https://github.com/wg/wrk)

## Build

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

This produces `build/https_server` and the test executables. Without CMake:

```bash
g++ -std=c++17 -O2 -Wall -Wextra -pthread -Iinclude src/*.cpp -o https_server -lssl -lcrypto
```

## Test

```bash
ctest --test-dir build --output-on-failure
```

Five suites cover the parser (including incremental arrival, pipelining, malformed input and limits), the router (404 vs 405, `Allow`, fallback, exceptions), the thread pool (concurrency, bounded queue, shutdown draining, exception safety), the config loader and logger helpers, and the static file handler (MIME types and path-traversal attempts, including encoded, absolute and symlink escapes). The tests use a small header-only harness, so there is nothing to download.

## Generate a development certificate

The private key is deliberately not committed (see `.gitignore`). Create a self-signed certificate:

```bash
mkdir -p cert
openssl req -x509 -newkey rsa:2048 -nodes \
  -keyout cert/server.key -out cert/server.crt -days 365 \
  -subj "/CN=localhost" \
  -addext "subjectAltName=DNS:localhost,IP:127.0.0.1"
chmod 600 cert/server.key
```

## Run

From the project root (relative paths in the config resolve from the current directory):

```bash
./build/https_server config.conf
```

With no argument it reads `./config.conf`. Stop it with Ctrl+C: the server drains queued connections and joins its worker threads before exiting.

Try it:

```bash
curl -k https://localhost:8443/                              # -k: accept the self-signed cert
curl --cacert cert/server.crt https://localhost:8443/        # verify against our own cert instead
curl -k -X POST -d "hello" https://localhost:8443/echo       # echoes "hello"
```

## Configuration

`config.conf` uses one `key=value` per line. Lines starting with `#` are comments. Unknown keys, duplicate keys, and out-of-range values are errors reported with a line number. Missing keys use the defaults below, and the effective values are logged at startup.

| Key | Default | Range | Meaning |
|---|---|---|---|
| `port` | `8443` | 1–65535 | TCP port to listen on (ports below 1024 need root) |
| `threads` | `4` | 1–256 | Worker threads |
| `document_root` | `./www` | – | Directory served as the website |
| `certificate` | `./cert/server.crt` | – | TLS certificate (PEM) |
| `private_key` | `./cert/server.key` | – | TLS private key (PEM) |
| `max_queue` | `256` | 1–100000 | Connections allowed to wait for a free worker; beyond this they are dropped |
| `io_timeout_sec` | `5` | 1–300 | Per read/write timeout, also the keep-alive idle timeout |
| `max_requests_per_connection` | `100` | 1–100000 | Requests served per keep-alive connection before closing |

## Routes

| Request | Behavior |
|---|---|
| `GET /` | Serves `index.html` |
| `POST /echo` | Responds with the request body |
| `GET <any other path>` | Serves a file from `document_root` (query string ignored) |
| Wrong method on a known path | `405 Method Not Allowed` with an `Allow` header |
| Unknown or unreadable file | `404 Not Found` |

Status codes the server can produce: `200`, `400`, `404`, `405`, `408`, `413`, `431`, `500`, `501`, `505`.

## Logging

One line per request, in UTC:

```text
[2026-11-04T05:59:03.123Z] 127.0.0.1 GET /index.html 200 1240B 2.1ms
```

Fields: timestamp, client address, method, path, status, response body size, and processing time (from the moment the request is fully received until the response is written; waiting on the client is excluded). Requests that could not be parsed are logged with `-` for method and path. Server events use `[INFO]`, `[WARN]` and `[ERROR]` lines.

Access logging has a large effect on throughput, because every request writes a line while holding a global mutex. The benchmarks below discard the access log, so they should not be compared with a run that writes every request to a file or terminal.

## Design notes

**Thread pool.** A fixed number of workers pull tasks from a mutex-protected queue using a `std::condition_variable` (predicate form, to handle spurious wakeups). Tasks run outside the lock. The queue is bounded; when it is full the connection is dropped instead of letting memory grow. Shutdown drains queued work and joins every worker.

**HTTP parser.** `parse_http_request` returns `Complete`, `Incomplete`, or `Error` and reports how many bytes it consumed, which is what makes keep-alive and pipelining correct on a byte stream. It validates the request line, header syntax, `Host` for HTTP/1.1, and `Content-Length` (digits only, conflicting duplicates rejected). `Transfer-Encoding` (chunked) is rejected with `501`.

**Keep-alive.** HTTP/1.1 connections are persistent unless `Connection: close`; HTTP/1.0 closes unless `Connection: keep-alive`. Leftover bytes after a request are kept for the next one. The server always closes after a parse error or a `5xx`, once a connection reaches `max_requests_per_connection`, and during shutdown.

**TLS.** `TlsContext` holds the certificate, key, and a TLS 1.2 minimum, and is shared read-only across workers. `TlsConnection` is one session per client, used by a single thread. The handshake runs on the worker with socket timeouts applied.

**Resource safety.** Sockets are owned by an RAII guard and TLS sessions by `TlsConnection`, so descriptors and sessions are released on every exit path: client disconnect, invalid request, TLS error, or server error.

## Security considerations

- **Path traversal.** The request path is percent-decoded first, then leading slashes are stripped, the result is joined to the document root and canonicalized (resolving `..` and symlinks), and the final path must still lie inside the canonical root and be a regular file. Escapes return `404` so the server does not confirm what exists outside the root.
- **Resource limits.** Headers are limited to 8 KiB and 100 fields, bodies to 1 MiB. A per-request deadline of 10 seconds (in addition to per-read timeouts) mitigates slowloris-style clients.
- **Log injection.** Client-controlled values (method, path) are escaped (`\xHH`) and truncated before logging, so a client cannot forge log lines or inject terminal escape codes.
- **TLS.** TLS 1.2 or newer only. The development certificate is self-signed, so clients must trust it explicitly; `curl -k` disables verification and should only be used locally.
- **Secrets.** The private key is git-ignored. Restrict its permissions (`chmod 600`).
- **SIGPIPE.** Ignored process-wide, because OpenSSL writes would otherwise kill the server when a client disconnects mid-response.

## Benchmarking

`benchmarks/bench.sh` automates the whole comparison with [`wrk`](https://github.com/wg/wrk):

```bash
./benchmarks/bench.sh | tee benchmarks/latest.md
```

For each worker count (1, 2, 4, 8) it starts a fresh Release server, runs `wrk -t4 -c64 -d30s --latency` against `GET /`, and records requests/sec, average latency and p99 latency, once with keep-alive and once with `Connection: close` (a full TCP + TLS handshake per request). Settings are overridable (`DURATION`, `CONNS`, `THREAD_COUNTS`, ...). It also prints the CPU, OS, compiler, OpenSSL and wrk versions, and keeps the raw wrk output in `benchmarks/raw/`. See `benchmarks/results.md` for methodology notes.

### Results

Measured on an Intel Core i5-13450HX (16 logical cores) under WSL2 (Linux 6.18), g++ 15.2.0 Release build, OpenSSL 3.5.5, wrk 4.1.0. Client and server ran on the same machine. Load: `wrk -t4 -c64 -d30s --latency` against `GET /`, with the access log discarded.

**Keep-alive** (connections reused)

| Worker threads | Requests/sec | Avg latency | p99 latency |
|---|---|---|---|
| 1 | 13,546 | 62 µs | 164 µs |
| 2 | 23,481 | 76 µs | 159 µs |
| 4 | 41,591 | 88 µs | 151 µs |
| 8 | 74,199 | 103 µs | 163 µs |

**New TCP + TLS handshake per request** (`Connection: close`)

| Worker threads | Requests/sec | Avg latency | p99 latency |
|---|---|---|---|
| 1 | 2,244 | 101 µs | 286 µs |
| 2 | 4,650 | 101 µs | 282 µs |
| 4 | 7,496 | 200 µs | 575 µs |
| 8 | 9,178 | 444 µs | 1.49 ms |

**How to read these numbers**

- **Treat throughput as the headline figure.** The latency columns are the time wrk sees from writing a request to receiving the response. wrk starts that timer after the connection (and TLS handshake) is established, so the handshake itself is not included, even in the `Connection: close` table.
- **The latency columns are not per-client tail latency under load.** With 64 connections and at most 8 workers, only as many connections as workers are served at a time (see the second observation below). The p99 therefore mostly reflects the service time of the active connections, not how long every one of the 64 clients waits for its turn.

Observations:

- **Handshakes dominate the cost.** With one worker, keep-alive handles about 6x more requests per second than a new connection per request (13.5k vs 2.2k).
- **Keep-alive scales close to linearly**: 5.5x from 1 to 8 workers (1.7x–1.8x per doubling). Each worker serves one connection at a time, so only as many connections as workers are active while the rest wait. Average requests in flight (req/s × avg latency) match the worker count (0.8, 1.8, 3.6, 7.6 for 1, 2, 4, 8 workers) even though wrk opens 64 connections, and with only 8 connections the 8-worker server was no slower (93.1k req/s). This measures how many connections are served in parallel, not how many clients the server can hold (see Known limitations).
- **With a handshake per request, scaling flattens**: 4.1x at 8 workers (2.07x, 1.61x, 1.22x per doubling), and p99 latency grows from 0.29 ms to 1.49 ms. Likely causes (not profiled): the handshake is CPU-heavy, and wrk's own TLS work shares the CPU.
- **Results vary between runs**: within about 2% in `Connection: close` mode and by up to about 15% in keep-alive mode, so treat them as approximate.


## Known limitations

- **One thread per active connection.** With keep-alive, an idle connection occupies a worker until its idle timeout. A few idle clients can therefore starve a small pool. Event-driven designs (`epoll`) avoid this and are intentionally out of scope.
- **Whole files are read into memory** before sending; large files are not streamed.
- **Single global log mutex.** Simple and safe, but it serializes logging under very high request rates.
- **Overload handling.** When the queue is full the connection is dropped, because a proper `503` would need a TLS handshake on the accept thread.
- IPv4 only; no chunked request bodies; no `HEAD`, range requests, or caching headers.

## Out of scope

HTTP/2 and HTTP/3, WebSockets, databases, load balancing, custom cryptography, complex caching, and an async/event-driven core. The goal is a finished, understandable systems project rather than a framework.

## Roadmap

- [x] Unit tests (parser, router, thread pool, config, static files)
- [x] CMake build
- [x] Benchmark results (`benchmarks/results.md`)

## License

MIT