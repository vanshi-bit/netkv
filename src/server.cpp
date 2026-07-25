#include "server.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cstring>
#include <iostream>
#include <sstream>

#include "protocol.h"

namespace netkv {

Server::Server(int port, KVStore& store, size_t thread_pool_size,
               std::string snapshot_path, int snapshot_interval_seconds)
    : port_(port),
      store_(store),
      pool_(thread_pool_size),
      snapshot_path_(std::move(snapshot_path)),
      snapshot_interval_seconds_(snapshot_interval_seconds) {}

Server::~Server() {
  stop();
  if (maintenance_thread_.joinable()) maintenance_thread_.join();
}

void Server::stop() {
  running_ = false;
  if (listen_fd_ != -1) {
    shutdown(listen_fd_, SHUT_RDWR);
    close(listen_fd_);
    listen_fd_ = -1;
  }
}

void Server::run() {
  listen_fd_ = socket(AF_INET, SOCK_STREAM, 0);
  if (listen_fd_ < 0) throw std::runtime_error("socket() failed");

  int opt = 1;
  setsockopt(listen_fd_, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_addr.s_addr = INADDR_ANY;
  addr.sin_port = htons(static_cast<uint16_t>(port_));

  if (bind(listen_fd_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
    throw std::runtime_error("bind() failed on port " + std::to_string(port_) +
                              ": " + std::strerror(errno));
  }

  if (listen(listen_fd_, /*backlog=*/128) < 0) {
    throw std::runtime_error("listen() failed");
  }

  std::cout << "netkv-server listening on port " << port_ << std::endl;

  maintenance_thread_ = std::thread([this] { background_maintenance(); });

  while (running_) {
    sockaddr_in client_addr{};
    socklen_t client_len = sizeof(client_addr);
    int client_fd =
        accept(listen_fd_, reinterpret_cast<sockaddr*>(&client_addr),
               &client_len);

    if (client_fd < 0) {
      if (!running_) break;  // shutdown() during accept() lands here
      continue;
    }

    pool_.submit([this, client_fd] { handle_client(client_fd); });
  }
}

void Server::handle_client(int client_fd) {
  std::string buffer;
  char chunk[4096];

  while (running_) {
    ssize_t n = recv(client_fd, chunk, sizeof(chunk), 0);
    if (n <= 0) break;  // client closed, or error

    buffer.append(chunk, static_cast<size_t>(n));

    size_t newline;
    while ((newline = buffer.find('\n')) != std::string::npos) {
      std::string line = buffer.substr(0, newline);
      buffer.erase(0, newline + 1);

      std::string response = dispatch(line);
      if (send(client_fd, response.data(), response.size(), 0) < 0) {
        close(client_fd);
        return;
      }
    }
  }

  close(client_fd);
}

std::string Server::dispatch(const std::string& line) {
  Command cmd = parse_command(line);
  if (!cmd.valid) {
    return reply_error("malformed command");
  }

  if (cmd.verb == "PING") {
    return reply_pong();
  }

  if (cmd.verb == "SET") {
    store_.put(cmd.key, cmd.value);
    return reply_ok();
  }

  if (cmd.verb == "GET") {
    std::string value;
    if (store_.get(cmd.key, &value)) return reply_bulk(value);
    return reply_bulk(std::nullopt);
  }

  if (cmd.verb == "DEL") {
    bool removed = store_.del(cmd.key);
    return reply_integer(removed ? 1 : 0);
  }

  if (cmd.verb == "EXPIRE") {
    // cmd.key holds the key; seconds is expected as the next token, which
    // parse_command doesn't split out for EXPIRE, so recover it here.
    std::istringstream iss(line);
    std::string verb, key, seconds_str;
    iss >> verb >> key >> seconds_str;
    if (seconds_str.empty()) return reply_error("EXPIRE requires a seconds argument");
    try {
      int seconds = std::stoi(seconds_str);
      bool ok = store_.expire(key, seconds);
      return reply_integer(ok ? 1 : 0);
    } catch (const std::exception&) {
      return reply_error("invalid seconds value");
    }
  }

  if (cmd.verb == "INCR") {
    try {
      long long result = store_.incr(cmd.key);
      return reply_integer(result);
    } catch (const std::invalid_argument& e) {
      return reply_error(e.what());
    }
  }

  if (cmd.verb == "STATS") {
    StoreStats s = store_.stats();
    return "+keys=" + std::to_string(s.total_keys) +
           " shards=" + std::to_string(s.shard_count) +
           " capacity_per_shard=" + std::to_string(s.capacity_per_shard) +
           "\r\n";
  }

  return reply_error("unknown command '" + cmd.verb + "'");
}

void Server::background_maintenance() {
  int elapsed_since_snapshot = 0;
  while (running_) {
    std::this_thread::sleep_for(std::chrono::seconds(1));
    if (!running_) break;

    store_.sweep_all_expired();

    if (snapshot_interval_seconds_ > 0) {
      if (++elapsed_since_snapshot >= snapshot_interval_seconds_) {
        elapsed_since_snapshot = 0;
        try {
          store_.save_snapshot(snapshot_path_);
        } catch (const std::exception& e) {
          std::cerr << "snapshot failed: " << e.what() << std::endl;
        }
      }
    }
  }
}

}  // namespace netkv
