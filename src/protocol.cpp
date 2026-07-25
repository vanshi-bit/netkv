#include "protocol.h"

#include <algorithm>
#include <cctype>
#include <sstream>

namespace netkv {

namespace {
std::string to_upper(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(),
                  [](unsigned char c) { return std::toupper(c); });
  return s;
}

std::string rstrip(const std::string& s) {
  size_t end = s.find_last_not_of("\r\n \t");
  return end == std::string::npos ? "" : s.substr(0, end + 1);
}
}  // namespace

Command parse_command(const std::string& raw_line) {
  Command cmd;
  std::string line = rstrip(raw_line);
  if (line.empty()) return cmd;

  std::istringstream iss(line);
  std::string verb;
  iss >> verb;
  if (verb.empty()) return cmd;

  cmd.verb = to_upper(verb);

  if (cmd.verb == "PING" || cmd.verb == "STATS") {
    cmd.valid = true;
    return cmd;
  }

  std::string key;
  iss >> key;
  if (key.empty()) return cmd;  // GET/DEL/INCR/EXPIRE/SET all need a key
  cmd.key = key;

  if (cmd.verb == "SET") {
    // Value is everything after "SET <key> ", spaces and all.
    std::string rest;
    std::getline(iss, rest);
    // getline includes the leading space that separated key from value.
    size_t start = rest.find_first_not_of(' ');
    cmd.value = (start == std::string::npos) ? "" : rest.substr(start);
    if (cmd.value.empty()) return cmd;  // SET requires a value
  }

  cmd.valid = true;
  return cmd;
}

std::string reply_ok() { return "+OK\r\n"; }

std::string reply_pong() { return "+PONG\r\n"; }

std::string reply_bulk(const std::optional<std::string>& value) {
  if (!value.has_value()) return "$-1\r\n";
  return "$" + *value + "\r\n";
}

std::string reply_integer(long long n) {
  return ":" + std::to_string(n) + "\r\n";
}

std::string reply_error(const std::string& message) {
  return "-ERR " + message + "\r\n";
}

}  // namespace netkv
