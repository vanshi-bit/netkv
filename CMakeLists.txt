cmake_minimum_required(VERSION 3.16)
project(netkv CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

set(CMAKE_CXX_FLAGS_RELEASE "-O2")
add_compile_options(-Wall -Wextra)

find_package(Threads REQUIRED)

include_directories(include)

# ---- Core library (shared by server + tests) ----
add_library(netkv_core
  src/kv_store.cpp
  src/thread_pool.cpp
  src/protocol.cpp
)
target_link_libraries(netkv_core PUBLIC Threads::Threads)

# ---- Server ----
add_executable(netkv-server src/main.cpp src/server.cpp)
target_link_libraries(netkv-server PRIVATE netkv_core)

# ---- CLI client ----
add_executable(netkv-cli client/client.cpp)
target_link_libraries(netkv-cli PRIVATE Threads::Threads)

# ---- Tests ----
enable_testing()
add_executable(netkv-tests tests/test_kv_store.cpp)
target_link_libraries(netkv-tests PRIVATE netkv_core)
add_test(NAME netkv-tests COMMAND netkv-tests)
