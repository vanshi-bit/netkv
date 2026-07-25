#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cstring>
#include <iostream>
#include <sstream>
#include <string>

namespace {

int connect_to(const std::string& host, int port) {
  int fd = socket(AF_INET, SOCK_STREAM, 0);
  if (fd < 0) {
    std::cerr << "socket() failed" << std::endl;
    std::exit(1);
  }

  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(static_cast<uint16_t>(port));
  if (inet_pton(AF_INET, host.c_str(), &addr.sin_addr) <= 0) {
    std::cerr << "invalid host: " << host << std::endl;
    std::exit(1);
  }

  if (connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
    std::cerr << "could not connect to " << host << ":" << port << std::endl;
    std::exit(1);
  }
  return fd;
}

std::string send_command(int fd, const std::string& line) {
  std::string out = line + "\n";
  send(fd, out.data(), out.size(), 0);

  char buf[65536];
  ssize_t n = recv(fd, buf, sizeof(buf), 0);
  if (n <= 0) return "(connection closed)";
  return std::string(buf, static_cast<size_t>(n));
}

}  // namespace

int main(int argc, char** argv) {
  std::string host = "127.0.0.1";
  int port = 7070;
  int arg_start = 1;

  if (argc > 1 && std::string(argv[1]) == "--host") {
    host = argv[2];
    arg_start = 3;
  }
  if (argc > arg_start + 1 && std::string(argv[arg_start]) == "--port") {
    port = std::stoi(argv[arg_start + 1]);
    arg_start += 2;
  }

  int fd = connect_to(host, port);

  // Single-shot mode: netkv-cli SET foo bar
  if (argc > arg_start) {
    std::ostringstream oss;
    for (int i = arg_start; i < argc; ++i) {
      if (i > arg_start) oss << ' ';
      oss << argv[i];
    }
    std::cout << send_command(fd, oss.str());
    close(fd);
    return 0;
  }

  // Interactive REPL mode
  std::cout << "netkv-cli connected to " << host << ":" << port
            << " (Ctrl+D to exit)\n";
  std::string line;
  while (true) {
    std::cout << "netkv> " << std::flush;
    if (!std::getline(std::cin, line)) break;
    if (line.empty()) continue;
    std::cout << send_command(fd, line);
  }

  close(fd);
  return 0;
}
