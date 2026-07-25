#pragma once

#include <optional>
#include <string>

namespace netkv {

// NetKV speaks a small line-based text protocol (deliberately simple,
// loosely inspired by Redis's RESP):
//
//   Client sends one command per line, "\n"-terminated:
//     SET <key> <value...>     (value is the rest of the line, may contain spaces)
//     GET <key>
//     DEL <key>
//     EXPIRE <key> <seconds>
//     INCR <key>
//     STATS
//     PING
//
//   Server replies with one line:
//     +OK                reply to a successful command with no data
//     +PONG              reply to PING
//     $<value>           bulk reply (GET hit)
//     $-1                nil reply (GET miss)
//     :<n>               integer reply (DEL/INCR/STATS)
//     -ERR <message>     error

struct Command {
  std::string verb;  // uppercased
  std::string key;
  std::string value;  // only set for SET; raw remainder of the line
  bool valid = false;
};

Command parse_command(const std::string& line);

std::string reply_ok();
std::string reply_pong();
std::string reply_bulk(const std::optional<std::string>& value);
std::string reply_integer(long long n);
std::string reply_error(const std::string& message);

}  // namespace netkv
