// The part of diastole-preview that is the same on every system. JSON lines in, JSON lines out, see docs/architecture.md.
//
// It plays the runtime's part (hello, start, mounted) with data from the request instead of an app. Requests run one after
// the other, in order. It ends when its input does.
#pragma once

#include <deque>
#include <functional>
#include <memory>
#include <string>

#include "../src/core/flood.h"
#include "../src/core/json.h"
#include "page.h"

namespace dia::preview {

class Driver final : Page::Client {
 public:
  explicit Driver(Host& host) : host_(host) {}

  // Reads the requests, in a thread of its own.
  void start();
  void time_is_up();
  // Before the message loop goes away.
  void close_page() { page_.reset(); }

 private:
  enum class Phase { kClosed, kStarting, kLoading, kMounting, kRunning, kLost };

  void read_input();  // that thread
  void add_line(const std::string& line);

  void next();
  void limit(double ms) { host_.start_timer(ms); }
  void answer(bool ok, Json fields);
  void done(Json fields = {}) { answer(true, std::move(fields)); }
  void fail(std::string why);
  // For what a page answers. Too late, and nobody waits for it any more.
  Page::Done finish();

  void open();
  void load();
  void close();
  void fail_open(std::string why);
  void start_ui();
  void post_streams();

  void page_loading() override;
  void page_message(std::string text) override;
  void page_lost(std::string why) override;
  void on_call(const Json& message);
  const Json* prepared_answers();
  void add_log(const char* level, std::string text);

  void eval();
  void mouse();
  void key();
  void capture();

  Host& host_;
  std::unique_ptr<Page> page_;
  Page::Options options_;
  bool second_try_ = false;

  std::deque<Json> queue_;
  Json request_, answers_;
  bool busy_ = false, ended_ = false;
  uint64_t turn_ = 0;

  FloodMeter meter_;
  bool flooded_ = false;

  Phase phase_ = Phase::kClosed;
  std::string lost_why_, load_error_;
  Json log_ = Json::array(), calls_ = Json::array();
  int buttons_ = 0, held_ = 0;
};

}  // namespace dia::preview
