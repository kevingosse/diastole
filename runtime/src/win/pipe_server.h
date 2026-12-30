// A named pipe that only the current user can open. Text lines in both directions, several clients at a time.
#pragma once

#include "util.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace dia::win {

class PipeServer {
 public:
  // Called from the server's own thread.
  using OnLine = std::function<void(uint64_t client, std::string line)>;

  // Null, with a reason, if the pipe can't be created.
  static std::unique_ptr<PipeServer> start(const std::string& name, OnLine on_line, std::string& error);
  // Closes all connections and waits for the thread, which never waits for anybody.
  ~PipeServer();

  // Any thread. Does nothing if the client is gone.
  void send(uint64_t client, std::string line);

 private:
  class Worker;
  explicit PipeServer(std::unique_ptr<Worker> worker);
  std::unique_ptr<Worker> worker_;
};

}  // namespace dia::win
