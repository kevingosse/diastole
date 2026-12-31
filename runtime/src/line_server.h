// Where the agent's tools connect: a named pipe on Windows, a Unix socket on macOS. Only the current user can open it. Text
// lines in both directions, several clients at a time.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace dia {

class LineServer {
 public:
  // Called from the server's own thread.
  using OnLine = std::function<void(uint64_t client, std::string line)>;

  // Null, with a reason, if it can't be opened. Each system has its own.
  static std::unique_ptr<LineServer> start(const std::string& app_id, OnLine on_line, std::string& error);

  // Closes all connections and waits for the thread, which never waits for anybody.
  virtual ~LineServer() = default;

  // What clients connect to, as Node's net.connect() takes it.
  virtual const std::string& address() const = 0;

  // Any thread. Does nothing if the client is gone.
  virtual void send(uint64_t client, std::string line) = 0;
};

// Clients that take more are thrown out.
constexpr size_t kMaxLine = 16u << 20;
constexpr size_t kMaxClients = 16;

}  // namespace dia
