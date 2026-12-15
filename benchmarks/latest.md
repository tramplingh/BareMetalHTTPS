## Environment

- Date: 2026-12-15
- CPU: 13th Gen Intel(R) Core(TM) i5-13450HX (16 logical cores)
- OS: Linux 6.18.33.1-microsoft-standard-WSL2
- Compiler: c++ (Ubuntu 15.2.0-16ubuntu1) 15.2.0
- OpenSSL: OpenSSL 3.5.5 27 Jan 2026 (Library: OpenSSL 3.5.5 27 Jan 2026)
- wrk: wrk debian/4.1.0-4build3 [epoll] Copyright (C) 2012 Will Glozer
- Load: wrk -t4 -c64 -d30s against https://127.0.0.1:18443/

### keep-alive

| Threads | Requests/sec | Avg latency | p99 latency | Notes |
|---|---|---|---|---|
| 1 | 13545.97 | 62.17us | 164.00us |  |
| 2 | 23481.13 | 75.83us | 159.00us |  |
| 4 | 41590.89 | 87.60us | 151.00us |  |
| 8 | 74199.13 | 102.88us | 163.00us |  |

### new connection per request

| Threads | Requests/sec | Avg latency | p99 latency | Notes |
|---|---|---|---|---|
| 1 | 2243.87 | 100.52us | 286.00us |  |
| 2 | 4650.48 | 100.89us | 282.00us |  |
| 4 | 7495.67 | 200.33us | 575.00us |  |
| 8 | 9177.73 | 444.41us | 1.49ms |  |

Raw wrk output saved in benchmarks/raw/
