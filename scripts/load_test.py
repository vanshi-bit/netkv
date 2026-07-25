#!/usr/bin/env python3
"""
Concurrent load test for netkv-server.

Spins up N client threads, each doing M SET/GET/INCR ops against a shared
key space, and reports throughput. Useful for demonstrating the sharded
locking actually helps under concurrent load, and as a "hey I benchmarked
this" resume talking point.

Usage:
    python3 scripts/load_test.py --host 127.0.0.1 --port 7070 --threads 20 --ops 2000
"""
import argparse
import socket
import threading
import time


def send_command(sock: socket.socket, line: str) -> str:
    sock.sendall((line + "\n").encode())
    return sock.recv(65536).decode()


def worker(host: str, port: int, ops: int, worker_id: int, results: list, idx: int):
    sock = socket.create_connection((host, port))
    errors = 0
    for i in range(ops):
        key = f"loadtest:{worker_id}:{i % 50}"
        try:
            send_command(sock, f"SET {key} value-{i}")
            send_command(sock, f"GET {key}")
            if i % 10 == 0:
                send_command(sock, f"INCR loadtest:counter:{worker_id}")
        except Exception:
            errors += 1
    sock.close()
    results[idx] = errors


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=7070)
    parser.add_argument("--threads", type=int, default=20)
    parser.add_argument("--ops", type=int, default=2000)
    args = parser.parse_args()

    results = [0] * args.threads
    threads = []

    start = time.time()
    for i in range(args.threads):
        t = threading.Thread(
            target=worker, args=(args.host, args.port, args.ops, i, results, i)
        )
        threads.append(t)
        t.start()
    for t in threads:
        t.join()
    elapsed = time.time() - start

    # Each loop iteration does 2 or 3 round trips (SET + GET, +INCR every 10th).
    total_ops = args.threads * args.ops * 2 + args.threads * (args.ops // 10)
    total_errors = sum(results)

    print(f"threads={args.threads} ops_per_thread={args.ops}")
    print(f"total requests: {total_ops}")
    print(f"elapsed: {elapsed:.2f}s")
    print(f"throughput: {total_ops / elapsed:.0f} req/sec")
    print(f"errors: {total_errors}")


if __name__ == "__main__":
    main()
