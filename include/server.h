#pragma once

#include <atomic>
#include <string>
#include <thread>

#include "kv_store.h"
#include "thread_pool.h"

namespace netkv {

class Server {
 public:
  Server(int port, KVStore& store, size_t thread_pool_size,
         std::string snapshot_path, int snapshot_interval_seconds);
  ~Server();

  // Binds, listens, and blocks accepting connections until stop() is
  // called (e.g. from a signal handler).
  void run();

  void stop();

 private:
  void handle_client(int client_fd);
  std::string dispatch(const std::string& line);
  void background_maintenance();

  int port_;
  KVStore& store_;
  ThreadPool pool_;
  std::string snapshot_path_;
  int snapshot_interval_seconds_;

  std::atomic<bool> running_{true};
  int listen_fd_ = -1;
  std::thread maintenance_thread_;
};

}  // namespace netkv
