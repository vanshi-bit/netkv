#pragma once

#include <chrono>
#include <list>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace netkv {

using Clock = std::chrono::steady_clock;
using TimePoint = Clock::time_point;

struct StoreStats {
  size_t total_keys = 0;
  size_t shard_count = 0;
  size_t capacity_per_shard = 0;
};

// A single LRU-evicting shard: fixed capacity, O(1) get/put via a doubly
// linked list (recency order) + hash map of key -> list iterator.
// Thread-safe on its own; NetKV shards a key space across many of these
// so concurrent clients touching different keys don't contend on one lock.
class LRUShard {
 public:
  explicit LRUShard(size_t capacity);

  // Returns true and fills value_out if the key exists and isn't expired.
  // Marks the key as most-recently-used on a hit.
  bool get(const std::string& key, std::string* value_out);

  // Inserts/overwrites a key. Evicts the least-recently-used entry if the
  // shard is at capacity and this is a new key.
  void put(const std::string& key, const std::string& value,
           std::optional<TimePoint> expiry);

  bool del(const std::string& key);

  // Sets a TTL (in seconds from now) on an existing key. Returns false if
  // the key doesn't exist.
  bool expire(const std::string& key, int seconds);

  // Atomically increments an integer-valued key (creating it at 0 if
  // absent). Returns the new value. Throws std::invalid_argument if the
  // existing value isn't a valid integer.
  long long incr(const std::string& key);

  // Removes any expired keys. Returns how many were swept.
  size_t sweep_expired();

  size_t size();

  // Snapshot of all live (non-expired) entries, for persistence.
  // second element of the tuple is expiry as epoch seconds, or -1 if none.
  std::vector<std::tuple<std::string, std::string, long long>> snapshot();

  void load_entry(const std::string& key, const std::string& value,
                   std::optional<TimePoint> expiry);

 private:
  struct Entry {
    std::string key;
    std::string value;
    std::optional<TimePoint> expiry;
  };

  bool is_expired(const Entry& e) const;
  void touch(std::list<Entry>::iterator it);
  void evict_if_needed();

  std::mutex mutex_;
  size_t capacity_;
  std::list<Entry> items_;  // front = most recently used
  std::unordered_map<std::string, std::list<Entry>::iterator> index_;
};

// Sharded key-value store: hashes each key to one of N independent LRU
// shards. This bounds lock contention under concurrent load compared to a
// single global mutex over one big map.
class KVStore {
 public:
  KVStore(size_t num_shards, size_t capacity_per_shard);

  bool get(const std::string& key, std::string* value_out);
  void put(const std::string& key, const std::string& value,
           std::optional<int> ttl_seconds = std::nullopt);
  bool del(const std::string& key);
  bool expire(const std::string& key, int seconds);
  long long incr(const std::string& key);

  StoreStats stats();

  void save_snapshot(const std::string& path);
  void load_snapshot(const std::string& path);

  // Runs sweep_expired() on every shard. Intended to be called
  // periodically from a background thread.
  size_t sweep_all_expired();

 private:
  LRUShard& shard_for(const std::string& key);

  std::vector<std::unique_ptr<LRUShard>> shards_;
  size_t capacity_per_shard_;
};

}  // namespace netkv
