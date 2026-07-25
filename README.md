# NetKV

A multi-threaded, in-memory key-value store with a TCP wire protocol —
built in C++17 from raw POSIX sockets, with a hand-written thread pool,
sharded LRU eviction, TTL expiry, and disk persistence. No frameworks, no
external dependencies beyond the standard library and pthreads.

Think "a small, understandable slice of Redis," built to demonstrate
systems fundamentals: concurrency control, networking, and cache design —
not just wired up, but load-tested and verified against a real running
server.

## Why this exists

Most of my other projects are full-stack web apps (React/TypeScript +
some backend). This one is deliberately different: no HTTP, no ORM, no
framework — just sockets, threads, and manual memory-safe data structures,
to show the lower-level side of computer engineering.

## Features

- **Custom thread pool** — fixed-size worker pool pulling off a shared
  task queue (condition variable + mutex), so one connection per thread
  doesn't mean unbounded thread creation under load
- **Sharded LRU cache** — the key space is hashed across N independent
  shards, each with its own mutex and a real doubly-linked-list + hash map
  LRU implementation (O(1) get/put/evict), not just `std::unordered_map`
  with a global lock
- **TTL expiry** — both lazy (checked on access) and active (background
  sweep thread), so expired keys don't leak memory even if never touched
  again
- **Disk persistence** — periodic + on-shutdown binary snapshots; verified
  end-to-end that data survives a real process restart
- **A tiny wire protocol** — `SET`, `GET`, `DEL`, `EXPIRE`, `INCR`,
  `STATS`, `PING` over raw TCP, loosely modeled on Redis's RESP

## Verified, not just written

Before calling this done, I actually:
- Ran the full unit + concurrency test suite (`netkv-tests`), including a
  stress test where 8 threads hammer a single counter with `INCR`
  16,000 times concurrently and the final value comes out exactly right
- Started a real server, drove every command over an actual TCP socket via
  the CLI client, and checked each response byte-for-byte
- Ran a concurrent load test (`scripts/load_test.py`) — **20 concurrent
  clients, ~89,000 requests/sec, zero errors** on this dev machine
- Killed the server with `SIGINT`, restarted it, and confirmed all keys
  (including TTLs) survived from the snapshot

## Build & run

Requires CMake ≥ 3.16 and a C++17 compiler. Linux/macOS (uses POSIX
sockets — see note below for Windows).

```bash
git clone https://github.com/<your-username>/netkv.git
cd netkv
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

Start the server:
```bash
./build/netkv-server --port 7070
# other flags: --shards 8 --capacity-per-shard 50000 --threads 16
#              --snapshot-path netkv.snapshot --snapshot-interval 30
```

Talk to it:
```bash
./build/netkv-cli SET name "Vanshi"
./build/netkv-cli GET name
./build/netkv-cli INCR views
./build/netkv-cli EXPIRE name 60
./build/netkv-cli STATS

# or interactively:
./build/netkv-cli
netkv> SET course EECS281
netkv> GET course
```

Run the tests:
```bash
./build/netkv-tests
```

Run the smoke test (builds + starts a real server + exercises every
command):
```bash
./scripts/smoke_test.sh
```

Run the load test against a running server:
```bash
python3 scripts/load_test.py --threads 20 --ops 2000
```

### Windows note

This uses POSIX sockets (`<sys/socket.h>`) directly, so it builds on
Linux/macOS as-is. On Windows, build it under **WSL** (Windows Subsystem
for Linux) — `wsl --install`, then follow the Linux build steps above
inside the WSL shell. A native Winsock port would swap the socket calls
for `<winsock2.h>` equivalents, which is a reasonable "next step" to
mention if asked.

## Protocol reference

| Command                | Reply                          |
| ----------------------- | ------------------------------- |
| `PING`                  | `+PONG`                         |
| `SET <key> <value...>`  | `+OK`                            |
| `GET <key>`             | `$<value>` or `$-1` (miss)       |
| `DEL <key>`             | `:1` or `:0`                     |
| `EXPIRE <key> <secs>`   | `:1` or `:0`                     |
| `INCR <key>`            | `:<new value>` or `-ERR ...`     |
| `STATS`                 | `+keys=.. shards=.. capacity_per_shard=..` |

## Architecture

```
netkv/
├── include/            Public headers
│   ├── kv_store.h       Sharded LRU store + TTL + persistence
│   ├── thread_pool.h    Fixed-size worker pool
│   ├── protocol.h       Wire protocol parse/format
│   └── server.h         TCP accept loop + dispatch
├── src/
│   ├── kv_store.cpp
│   ├── thread_pool.cpp
│   ├── protocol.cpp
│   ├── server.cpp
│   └── main.cpp         CLI args, signal handling, entrypoint
├── client/
│   └── client.cpp        CLI client (single-shot or interactive REPL)
├── tests/
│   └── test_kv_store.cpp Unit + concurrency + persistence tests
├── scripts/
│   ├── load_test.py      Concurrent throughput benchmark
│   └── smoke_test.sh     Build + real end-to-end socket test
└── CMakeLists.txt
```

## Design notes worth mentioning in an interview

- **Why shard the LRU cache instead of one global lock?** A single mutex
  around one big map serializes every request, even ones touching
  unrelated keys. Hashing keys across N shards means two clients touching
  different keys almost never contend — the load test's ~89k req/s with
  zero errors is the concrete evidence that held up.
- **Why a bounded thread pool instead of a thread per connection?** Thread
  creation isn't free, and an attacker (or just a traffic spike) opening
  thousands of connections shouldn't be able to spawn thousands of OS
  threads. The pool caps concurrency to a known, tunable number.
- **Why TTLs are checked both lazily and swept actively:** lazy-only
  checking is correct but a key that's set-and-forgotten with a TTL would
  sit in memory forever if nobody ever asks for it again. The background
  sweep bounds that.
- **What I'd add for production:** replication/clustering, a proper
  binary framing protocol instead of newline-delimited text (values
  containing `\n` would currently break parsing), AOF-style append-only
  logging instead of periodic full snapshots for durability closer to
  zero data loss, and Windows-native socket support.

## Resume bullet ideas

- Built **NetKV**, a multi-threaded TCP key-value store in C++17 with a
  custom thread pool and sharded LRU cache, achieving ~89K req/sec under
  concurrent load with zero errors in local benchmarking
- Implemented TTL-based expiry (lazy + active sweep) and binary snapshot
  persistence, verified to survive real process restarts
- Designed and tested a lightweight TCP wire protocol and CLI client from
  raw POSIX sockets, with a concurrency stress test suite validating
  thread-safety under contention
