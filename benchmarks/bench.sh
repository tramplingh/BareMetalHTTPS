#!/usr/bin/env bash
# Benchmarks the server with 1, 2, 4 and 8 worker threads using wrk.
#
#   ./benchmarks/bench.sh
#   DURATION=10s CONNS=64 ./benchmarks/bench.sh
#
# Build first (cmake -S . -B build && cmake --build build -j) and run from the project root.
# Raw wrk output goes to benchmarks/raw/. A Markdown report is printed to stdout.

set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

BIN="${BIN:-./build/https_server}"
PORT="${PORT:-18443}"
DURATION="${DURATION:-30s}"
CONNS="${CONNS:-64}"
WRK_THREADS="${WRK_THREADS:-4}"
URL_PATH="${URL_PATH:-/}"
THREAD_COUNTS="${THREAD_COUNTS:-1 2 4 8}"
RAW_DIR="benchmarks/raw"

command -v wrk >/dev/null || { echo "wrk not found. Install it (e.g. 'sudo apt install wrk') and retry." >&2; exit 1; }
[[ -x "$BIN" ]] || { echo "$BIN not found. Build first: cmake -S . -B build && cmake --build build -j" >&2; exit 1; }
[[ -f cert/server.crt && -f cert/server.key ]] || { echo "cert/server.crt|key missing. See README ('Generate a development certificate')." >&2; exit 1; }

mkdir -p "$RAW_DIR"
TMP_CONF="$(mktemp)"
SERVER_PID=""
cleanup() {
  [[ -n "$SERVER_PID" ]] && kill "$SERVER_PID" 2>/dev/null && wait "$SERVER_PID" 2>/dev/null || true
  rm -f "$TMP_CONF"
}
trap cleanup EXIT

start_server() {
  local threads="$1"
  cat > "$TMP_CONF" <<EOF
port=$PORT
threads=$threads
document_root=./www
certificate=./cert/server.crt
private_key=./cert/server.key
max_queue=1024
io_timeout_sec=5
max_requests_per_connection=100000
EOF
  # Discard the access log so printing doesn't affect the results.
  "$BIN" "$TMP_CONF" >/dev/null 2>&1 &
  SERVER_PID=$!
  for _ in $(seq 1 50); do
    curl -ks -o /dev/null "https://127.0.0.1:$PORT/" && return 0
    sleep 0.1
  done
  echo "server failed to start" >&2
  exit 1
}

stop_server() {
  kill "$SERVER_PID" 2>/dev/null || true
  wait "$SERVER_PID" 2>/dev/null || true
  SERVER_PID=""
}

# Reads one value from wrk output: metric <file> rps|avg|p99|errs
metric() {
  case "$2" in
    rps) awk '/Requests\/sec:/ {print $2}' "$1" ;;
    avg) awk '/^ +Latency/ && !/Distribution/ {print $2; exit}' "$1" ;;
    p99) awk '/ 99%/ {print $2}' "$1" ;;
    errs) awk '/Non-2xx|Socket errors/ {printf "%s ", $0}' "$1" ;;
  esac
}

# run_mode <label> [extra wrk args...]
run_mode() {
  local label="$1"; shift
  echo
  echo "### $label"
  echo
  echo "| Threads | Requests/sec | Avg latency | p99 latency | Notes |"
  echo "|---|---|---|---|---|"
  for t in $THREAD_COUNTS; do
    start_server "$t"
    wrk -t"$WRK_THREADS" -c"$CONNS" -d"$DURATION" --latency "$@" "https://127.0.0.1:$PORT$URL_PATH" \
      > "$RAW_DIR/${label// /_}_threads${t}.txt" 2>&1 || true
    stop_server
    f="$RAW_DIR/${label// /_}_threads${t}.txt"
    printf "| %s | %s | %s | %s | %s |\n" "$t" "$(metric "$f" rps)" "$(metric "$f" avg)" "$(metric "$f" p99)" "$(metric "$f" errs)"
  done
}

echo "## Environment"
echo
echo "- Date: $(date -u +%Y-%m-%d)"
echo "- CPU: $(grep -m1 'model name' /proc/cpuinfo | cut -d: -f2 | xargs) ($(nproc) logical cores)"
echo "- OS: $(uname -sr)"
echo "- Compiler: $(c++ --version | head -1)"
echo "- OpenSSL: $(openssl version)"
echo "- wrk: $(wrk --version 2>&1 | head -1)"
echo "- Load: wrk -t$WRK_THREADS -c$CONNS -d$DURATION against https://127.0.0.1:$PORT$URL_PATH"

run_mode "keep-alive"
run_mode "new connection per request" -H "Connection: close"

echo
echo "Raw wrk output saved in $RAW_DIR/"
