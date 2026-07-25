#include "kv_store.h"

#include <fstream>
#include <functional>
#include <stdexcept>

namespace netkv {

// ---------------- LRUShard ----------------

LRUShard::LRUShard(size_t capacity) : capacity_(capacity) {}

bool LRUShard::is_expired(const Entry& e) const {
  return e.expiry.has_value() && Clock::now() >= *e.expiry;
}

void LRUShard::touch(std::list<Entry>::iterator it) {
  items_.splice(items_.begin(), items_, it);
}

void LRUShard::evict_if_needed() {
  while (items_.size() > capacity_) {
    auto& lru = items_.back();
    index_.erase(lru.key);
    items_.pop_back();
  }
}

bool LRUShard::get(const std::string& key, std::string* value_out) {
  std::lock_guard<std::mutex> lock(mutex_);
  auto found = index_.find(key);
  if (found == index_.end()) return false;

  if (is_expired(*found->second)) {
    items_.erase(found->second);
    index_.erase(found);
    return false;
  }

  touch(found->second);
  *value_out = found->second->value;
  return true;
}

void LRUShard::put(const std::string& key, const std::string& value,
                    std::optional<TimePoint> expiry) {
  std::lock_guard<std::mutex> lock(mutex_);
  auto found = index_.find(key);
  if (found != index_.end()) {
    found->second->value = value;
    found->second->expiry = expiry;
    touch(found->second);
    return;
  }

  items_.push_front(Entry{key, value, expiry});
  index_[key] = items_.begin();
  evict_if_needed();
}

bool LRUShard::del(const std::string& key) {
  std::lock_guard<std::mutex> lock(mutex_);
  auto found = index_.find(key);
  if (found == index_.end()) return false;
  items_.erase(found->second);
  index_.erase(found);
  return true;
}

bool LRUShard::expire(const std::string& key, int seconds) {
  std::lock_guard<std::mutex> lock(mutex_);
  auto found = index_.find(key);
  if (found == index_.end() || is_expired(*found->second)) return false;
  found->second->expiry = Clock::now() + std::chrono::seconds(seconds);
  return true;
}

long long LRUShard::incr(const std::string& key) {
  std::lock_guard<std::mutex> lock(mutex_);
  auto found = index_.find(key);

  if (found == index_.end() || is_expired(*found->second)) {
    if (found != index_.end()) {
      items_.erase(found->second);
      index_.erase(found);
    }
    items_.push_front(Entry{key, "1", std::nullopt});
    index_[key] = items_.begin();
    evict_if_needed();
    return 1;
  }

  long long current;
  try {
    size_t pos;
    current = std::stoll(found->second->value, &pos);
    if (pos != found->second->value.size()) throw std::invalid_argument("");
  } catch (const std::exception&) {
    throw std::invalid_argument("value is not an integer");
  }

  current += 1;
  found->second->value = std::to_string(current);
  touch(found->second);
  return current;
}

size_t LRUShard::sweep_expired() {
  std::lock_guard<std::mutex> lock(mutex_);
  size_t swept = 0;
  for (auto it = items_.begin(); it != items_.end();) {
    if (is_expired(*it)) {
      index_.erase(it->key);
      it = items_.erase(it);
      ++swept;
    } else {
      ++it;
    }
  }
  return swept;
}

size_t LRUShard::size() {
  std::lock_guard<std::mutex> lock(mutex_);
  return items_.size();
}

std::vector<std::tuple<std::string, std::string, long long>>
LRUShard::snapshot() {
  std::lock_guard<std::mutex> lock(mutex_);
  std::vector<std::tuple<std::string, std::string, long long>> out;
  out.reserve(items_.size());
  for (auto& e : items_) {
    if (is_expired(e)) continue;
    long long remaining = -1;
    if (e.expiry.has_value()) {
      auto diff = std::chrono::duration_cast<std::chrono::seconds>(
                      *e.expiry - Clock::now())
                      .count();
      remaining = diff > 0 ? diff : 0;
    }
    out.emplace_back(e.key, e.value, remaining);
  }
  return out;
}

void LRUShard::load_entry(const std::string& key, const std::string& value,
                           std::optional<TimePoint> expiry) {
  std::lock_guard<std::mutex> lock(mutex_);
  items_.push_front(Entry{key, value, expiry});
  index_[key] = items_.begin();
  evict_if_needed();
}

// ---------------- KVStore ----------------

KVStore::KVStore(size_t num_shards, size_t capacity_per_shard)
    : capacity_per_shard_(capacity_per_shard) {
  shards_.reserve(num_shards);
  for (size_t i = 0; i < num_shards; ++i) {
    shards_.push_back(std::make_unique<LRUShard>(capacity_per_shard));
  }
}

LRUShard& KVStore::shard_for(const std::string& key) {
  size_t h = std::hash<std::string>{}(key);
  return *shards_[h % shards_.size()];
}

bool KVStore::get(const std::string& key, std::string* value_out) {
  return shard_for(key).get(key, value_out);
}

void KVStore::put(const std::string& key, const std::string& value,
                   std::optional<int> ttl_seconds) {
  std::optional<TimePoint> expiry;
  if (ttl_seconds.has_value()) {
    expiry = Clock::now() + std::chrono::seconds(*ttl_seconds);
  }
  shard_for(key).put(key, value, expiry);
}

bool KVStore::del(const std::string& key) { return shard_for(key).del(key); }

bool KVStore::expire(const std::string& key, int seconds) {
  return shard_for(key).expire(key, seconds);
}

long long KVStore::incr(const std::string& key) {
  return shard_for(key).incr(key);
}

StoreStats KVStore::stats() {
  StoreStats s;
  s.shard_count = shards_.size();
  s.capacity_per_shard = capacity_per_shard_;
  for (auto& shard : shards_) s.total_keys += shard->size();
  return s;
}

size_t KVStore::sweep_all_expired() {
  size_t total = 0;
  for (auto& shard : shards_) total += shard->sweep_expired();
  return total;
}

// Binary snapshot format, repeated for each entry:
//   uint32 key_len | key bytes | uint32 value_len | value bytes | int64 ttl_remaining_seconds (-1 = none)
void KVStore::save_snapshot(const std::string& path) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if (!out) throw std::runtime_error("could not open snapshot file for writing");

  for (auto& shard : shards_) {
    for (auto& [key, value, ttl] : shard->snapshot()) {
      uint32_t klen = static_cast<uint32_t>(key.size());
      uint32_t vlen = static_cast<uint32_t>(value.size());
      int64_t ttl64 = static_cast<int64_t>(ttl);

      out.write(reinterpret_cast<const char*>(&klen), sizeof(klen));
      out.write(key.data(), klen);
      out.write(reinterpret_cast<const char*>(&vlen), sizeof(vlen));
      out.write(value.data(), vlen);
      out.write(reinterpret_cast<const char*>(&ttl64), sizeof(ttl64));
    }
  }
}

void KVStore::load_snapshot(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return;  // no snapshot yet — fine on first run

  while (true) {
    uint32_t klen = 0;
    in.read(reinterpret_cast<char*>(&klen), sizeof(klen));
    if (!in) break;

    std::string key(klen, '\0');
    in.read(key.data(), klen);

    uint32_t vlen = 0;
    in.read(reinterpret_cast<char*>(&vlen), sizeof(vlen));
    std::string value(vlen, '\0');
    in.read(value.data(), vlen);

    int64_t ttl64 = -1;
    in.read(reinterpret_cast<char*>(&ttl64), sizeof(ttl64));
    if (!in) break;

    std::optional<TimePoint> expiry;
    if (ttl64 >= 0) {
      expiry = Clock::now() + std::chrono::seconds(ttl64);
    }
    shard_for(key).load_entry(key, value, expiry);
  }
}

}  // namespace netkv
