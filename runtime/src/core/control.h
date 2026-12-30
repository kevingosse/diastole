// What the agent's tools can ask a running app: the control pipe's requests, without the pipe.
#pragma once

#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "contract.h"
#include "json.h"
#include "session.h"
#include "store.h"

namespace dia {

class ControlHost {
 public:
  struct Window {
    double width = 0, height = 0;  // CSS pixels
    double scale = 1;
    const char* backend = "web";  // what draws the UI on screen: "web" or "engine"
  };
  virtual Window window() = 0;

  // Of the app and everything that draws its UI.
  struct Usage {
    double cpu_ms = 0;     // since the start
    double memory_mb = 0;  // private memory in RAM
  };
  virtual Usage usage() = 0;

  // The current values of all streams, in the contract's order.
  virtual std::vector<float> stream_values() = 0;
  virtual double now() = 0;
  virtual void call_after(double ms, std::function<void()> task) = 0;

 protected:
  ~ControlHost() = default;
};

class Control {
 public:
  // Takes one line without the line break. May be called at once or much later, but only once.
  using Reply = std::function<void(std::string line)>;

  Control(ControlHost& host, Session& session, DataStore& store, const Contract& contract, std::string app_id);

  // One request, one JSON object. Everything runs on the session's thread.
  void handle(std::string_view line, Reply reply);

 private:
  ControlHost& host_;
  Session& session_;
  DataStore& store_;
  const Contract& contract_;
  const std::string app_id_;
};

}  // namespace dia
