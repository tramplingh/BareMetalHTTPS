# Benchmark results

**Status: not measured yet.** This file is intentionally empty of numbers. Run the benchmark on your
own machine and paste the output below; do not publish figures you did not measure.

## How to run

```bash
sudo apt install wrk                      # or build from https://github.com/wg/wrk
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j
# generate cert/server.crt and cert/server.key first (see README)
./benchmarks/bench.sh | tee benchmarks/latest.md
```

`bench.sh` starts a fresh server for each thread count (1, 2, 4, 8), runs `wrk` against `GET /`, and
prints a Markdown table with requests/sec, average latency, and p99 latency. It does this twice:

1. **keep-alive**: connections are reused, so the TLS handshake cost is paid once per connection.
2. **new connection per request** (`Connection: close`): every request pays a full TCP + TLS handshake.

Tunables (environment variables): `DURATION` (default `30s`), `CONNS` (default `64`),
`WRK_THREADS` (default `4`), `THREAD_COUNTS` (default `1 2 4 8`), `URL_PATH` (default `/`), `PORT`.

## Methodology notes

- Benchmark a **Release** build. A Debug build measures the compiler flags, not the server.
- Client and server share the machine, so they compete for CPU. Note the core count; with few cores,
  more server threads than cores will not help and may hurt.
- The access log is discarded during the benchmark; logging to a terminal would dominate the cost.
- Run each configuration more than once and report a representative run. Look at the raw files in
  `benchmarks/raw/` if a number looks odd (for example socket errors or non-2xx responses).
- Keep-alive caveat: with a thread-per-connection design, `-c` greater than the worker count means
  some connections wait for a free worker until another closes. That is expected and is the
  effect being measured, not a bug.

## Results

<!-- Paste the output of bench.sh here. Example layout:

## Environment
- Date: ...
- CPU: ...

### keep-alive

| Threads | Requests/sec | Avg latency | p99 latency | Notes |
|---|---|---|---|---|
| 1 | | | | |
| 2 | | | | |
| 4 | | | | |
| 8 | | | | |

### new connection per request

(same table)
-->

## Analysis

Write this after measuring. Questions worth answering from your own data:

- How does throughput scale from 1 to 8 threads, and where does it stop improving? Compare with your core count.
- Why does `Connection: close` cost so much more per request than keep-alive?
- What does p99 latency show that the average hides?
- With `-c64` and only a few workers under keep-alive, what happens to the connections that are waiting?
