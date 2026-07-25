#!/usr/bin/env bash
# Quick smoke test: builds the project, starts the server, exercises every
# command over a real socket via netkv-cli, then tears down.
set -euo pipefail

cd "$(dirname "$0")/.."

echo "==> Building..."
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release > /dev/null
cmake --build build -j"$(nproc)" > /dev/null

echo "==> Running unit tests..."
./build/netkv-tests

echo "==> Starting server on port 17070..."
rm -f /tmp/netkv_smoke.snapshot
./build/netkv-server --port 17070 --snapshot-path /tmp/netkv_smoke.snapshot &
SERVER_PID=$!
sleep 1

cleanup() {
  kill -INT "$SERVER_PID" 2>/dev/null || true
  wait "$SERVER_PID" 2>/dev/null || true
}
trap cleanup EXIT

CLI="./build/netkv-cli --port 17070"

echo "==> PING"
$CLI PING | grep -q "PONG"

echo "==> SET/GET"
$CLI SET smoke-key smoke-value | grep -q "OK"
$CLI GET smoke-key | grep -q "smoke-value"

echo "==> DEL"
$CLI DEL smoke-key | grep -q ":1"

echo "==> INCR"
$CLI INCR smoke-counter | grep -q ":1"
$CLI INCR smoke-counter | grep -q ":2"

echo "All smoke tests passed."
