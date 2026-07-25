#include <atomic>
#include <chrono>
#include <cstdio>
#include <iostream>
#include <thread>
#include <vector>

#include "kv_store.h"

namespace {

int g_failures = 0;

#define CHECK(cond)                                                     \
  do {                                                                  \
    if (!(cond)) {                                                      \
      std::cerr << "FAIL: " << #cond << " (line " << __LINE__ << ")"    \
                << std::endl;                                           \
      ++g_failures;                                                     \
    }                                                                    \
  } while (0)

void test_basic_set_get() {
  netkv::KVStore store(4, 100);
  store.put("name", "vanshi");
  std::string out;
  CHECK(store.get("name", &out));
  CHECK(out == "vanshi");
  CHECK(!store.get("missing", &out));
  std::cout << "test_basic_set_get done" << std::endl;
}

void test_del() {
  netkv::KVStore store(4, 100);
  store.put("a", "1");
  CHECK(store.del("a"));
  CHECK(!store.del("a"));  // already gone
  std::string out;
  CHECK(!store.get("a", &out));
  std::cout << "test_del done" << std::endl;
}

void test_ttl_expiry() {
  netkv::KVStore store(4, 100);
  store.put("temp", "gone-soon", /*ttl_seconds=*/1);
  std::string out;
  CHECK(store.get("temp", &out));
  std::this_thread::sleep_for(std::chrono::milliseconds(1200));
  CHECK(!store.get("temp", &out));
  std::cout << "test_ttl_expiry done" << std::endl;
}

void test_expire_command() {
  netkv::KVStore store(4, 100);
  store.put("k", "v");
  CHECK(store.expire("k", 1));
  CHECK(!store.expire("nonexistent", 5));
  std::string out;
  CHECK(store.get("k", &out));
  std::this_thread::sleep_for(std::chrono::milliseconds(1200));
  CHECK(!store.get("k", &out));
  std::cout << "test_expire_command done" << std::endl;
}

void test_incr() {
  netkv::KVStore store(4, 100);
  CHECK(store.incr("counter") == 1);
  CHECK(store.incr("counter") == 2);
  CHECK(store.incr("counter") == 3);

  store.put("word", "not-a-number");
  bool threw = false;
  try {
    store.incr("word");
  } catch (const std::invalid_argument&) {
    threw = true;
  }
  CHECK(threw);
  std::cout << "test_incr done" << std::endl;
}

void test_lru_eviction() {
  // Single shard so eviction order is deterministic and easy to reason about.
  netkv::KVStore store(1, 2);
  store.put("a", "1");
  store.put("b", "2");
  // Touch "a" so "b" becomes the least-recently-used.
  std::string out;
  store.get("a", &out);

  store.put("c", "3");  // should evict "b", not "a"

  CHECK(store.get("a", &out));
  CHECK(!store.get("b", &out));
  CHECK(store.get("c", &out));
  std::cout << "test_lru_eviction done" << std::endl;
}

void test_concurrent_incr() {
  netkv::KVStore store(4, 100);
  constexpr int kThreads = 8;
  constexpr int kIncrementsPerThread = 2000;

  std::vector<std::thread> threads;
  for (int i = 0; i < kThreads; ++i) {
    threads.emplace_back([&store] {
      for (int j = 0; j < kIncrementsPerThread; ++j) {
        store.incr("shared-counter");
      }
    });
  }
  for (auto& t : threads) t.join();

  std::string out;
  CHECK(store.get("shared-counter", &out));
  CHECK(out == std::to_string(kThreads * kIncrementsPerThread));
  std::cout << "test_concurrent_incr done (final value: " << out << ")"
            << std::endl;
}

void test_snapshot_roundtrip() {
  const std::string path = "/tmp/netkv_test_snapshot.bin";

  {
    netkv::KVStore store(4, 100);
    store.put("alpha", "1");
    store.put("beta", "2");
    store.put("with-ttl", "3", /*ttl_seconds=*/60);
    store.save_snapshot(path);
  }

  netkv::KVStore restored(4, 100);
  restored.load_snapshot(path);

  std::string out;
  CHECK(restored.get("alpha", &out) && out == "1");
  CHECK(restored.get("beta", &out) && out == "2");
  CHECK(restored.get("with-ttl", &out) && out == "3");

  std::remove(path.c_str());
  std::cout << "test_snapshot_roundtrip done" << std::endl;
}

}  // namespace

int main() {
  test_basic_set_get();
  test_del();
  test_ttl_expiry();
  test_expire_command();
  test_incr();
  test_lru_eviction();
  test_concurrent_incr();
  test_snapshot_roundtrip();

  if (g_failures > 0) {
    std::cerr << g_failures << " check(s) failed." << std::endl;
    return 1;
  }
  std::cout << "All tests passed." << std::endl;
  return 0;
}
