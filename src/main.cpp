#include <csignal>
#include <cstdlib>
#include <iostream>
#include <string>

#include "kv_store.h"
#include "server.h"

namespace {
netkv::Server* g_server = nullptr;

void handle_signal(int) {
  if (g_server) g_server->stop();
}

struct Args {
  int port = 7070;
  size_t num_shards = 8;
  size_t capacity_per_shard = 50000;
  size_t threads = 16;
  std::string snapshot_path = "netkv.snapshot";
  int snapshot_interval_seconds = 30;
};

Args parse_args(int argc, char** argv) {
  Args args;
  for (int i = 1; i < argc; ++i) {
    std::string flag = argv[i];
    auto next = [&](const char* name) -> std::string {
      if (i + 1 >= argc) {
        std::cerr << "missing value for " << name << std::endl;
        std::exit(1);
      }
      return argv[++i];
    };

    if (flag == "--port") args.port = std::stoi(next("--port"));
    else if (flag == "--shards") args.num_shards = std::stoul(next("--shards"));
    else if (flag == "--capacity-per-shard") args.capacity_per_shard = std::stoul(next("--capacity-per-shard"));
    else if (flag == "--threads") args.threads = std::stoul(next("--threads"));
    else if (flag == "--snapshot-path") args.snapshot_path = next("--snapshot-path");
    else if (flag == "--snapshot-interval") args.snapshot_interval_seconds = std::stoi(next("--snapshot-interval"));
    else if (flag == "--help") {
      std::cout <<
        "Usage: netkv-server [options]\n"
        "  --port <n>                  listen port (default 7070)\n"
        "  --shards <n>                number of LRU shards (default 8)\n"
        "  --capacity-per-shard <n>    max keys per shard (default 50000)\n"
        "  --threads <n>               worker thread pool size (default 16)\n"
        "  --snapshot-path <path>      snapshot file (default netkv.snapshot)\n"
        "  --snapshot-interval <sec>   seconds between snapshots, 0 disables (default 30)\n";
      std::exit(0);
    } else {
      std::cerr << "unknown flag: " << flag << " (--help for usage)" << std::endl;
      std::exit(1);
    }
  }
  return args;
}
}  // namespace

int main(int argc, char** argv) {
  Args args = parse_args(argc, argv);

  netkv::KVStore store(args.num_shards, args.capacity_per_shard);

  std::cout << "loading snapshot from " << args.snapshot_path << " (if present)..."
            << std::endl;
  store.load_snapshot(args.snapshot_path);
  std::cout << "loaded " << store.stats().total_keys << " keys" << std::endl;

  netkv::Server server(args.port, store, args.threads, args.snapshot_path,
                       args.snapshot_interval_seconds);
  g_server = &server;
  std::signal(SIGINT, handle_signal);
  std::signal(SIGTERM, handle_signal);

  try {
    server.run();
  } catch (const std::exception& e) {
    std::cerr << "fatal: " << e.what() << std::endl;
    return 1;
  }

  std::cout << "shutting down, saving final snapshot..." << std::endl;
  store.save_snapshot(args.snapshot_path);
  return 0;
}
