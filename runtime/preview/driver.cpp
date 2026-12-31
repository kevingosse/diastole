#include "driver.h"

#include <algorithm>
#include <cstdio>
#include <thread>
#include <utility>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#else
#include <unistd.h>
#endif

namespace dia::preview {

namespace {

constexpr double kHelloMs = 5000;  // the same limits as in the runtime
constexpr double kMountMs = 3000;
constexpr double kLoadErrorMs = 250;  // after an error while loading, hello isn't likely to come any more
constexpr double kAnswerMs = 30000;

int read_some(char* into, unsigned size) {
#ifdef _WIN32
  return _read(0, into, size);
#else
  return static_cast<int>(read(0, into, size));
#endif
}

void write_line(std::string line) {
  line += '\n';
  std::fwrite(line.data(), 1, line.size(), stdout);
  std::fflush(stdout);
}

Json take(Json& list) { return std::exchange(list, Json::array()); }

}  // namespace

// ---- requests -------------------------------------------------------------------------------------------------------

void Driver::start() {
#ifdef _WIN32
  _setmode(0, _O_BINARY);
  _setmode(1, _O_BINARY);
#endif
  std::thread([this] { read_input(); }).detach();
}

void Driver::read_input() {
  std::string pending;
  char chunk[16384];
  const auto add = [this](std::string line) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (!line.empty()) host_.post([this, line = std::move(line)] { add_line(line); });
  };
  for (int n; (n = read_some(chunk, sizeof chunk)) > 0;) {
    pending.append(chunk, static_cast<size_t>(n));
    size_t start = 0;
    for (size_t end; (end = pending.find('\n', start)) != std::string::npos; start = end + 1) add(pending.substr(start, end - start));
    pending.erase(0, start);
  }
  add(std::move(pending));
  host_.post([this] {
    ended_ = true;
    next();
  });
}

void Driver::add_line(const std::string& line) {
  Json request;
  std::string why;
  if (!parse_json(line, request, &why) || !request.is_object())
    return write_line(to_json(Json::object().set("id", Json()).set("ok", false).set("error", "not a JSON object: " + why)));
  queue_.push_back(std::move(request));
  next();
}

void Driver::next() {
  if (busy_) return;
  if (queue_.empty()) {
    if (ended_) host_.quit();
    return;
  }
  request_ = std::move(queue_.front());
  queue_.pop_front();
  busy_ = true;
  ++turn_;

  const std::string op = request_.text("op");
  if (op == "open") return open();
  if (op == "close") {
    close();
    return done();
  }
  if (op == "log") return done(Json::object().set("log", take(log_)));
  if (op == "calls") return done(Json::object().set("calls", take(calls_)));

  const bool known = op == "eval" || op == "mouse" || op == "key" || op == "text" || op == "capture";
  if (!known) return fail("unknown op '" + op + "'");
  if (phase_ == Phase::kLost) return fail(lost_why_);
  if (phase_ != Phase::kRunning) return fail("no UI is open");
  limit(std::clamp(request_.num("timeout", kAnswerMs), 1.0, 600000.0));
  if (op == "eval") return eval();
  if (op == "mouse") return mouse();
  if (op == "key") return key();
  if (op == "text") return page_->type(request_.text("text"), finish());
  capture();
}

void Driver::answer(bool ok, Json fields) {
  host_.start_timer(0);
  Json out = Json::object();
  const Json* id = request_.find("id");
  out.set("id", id ? *id : Json());
  out.set("ok", ok);
  if (fields.is_object())
    for (JsonMember& m : fields.members()) out.members().push_back(std::move(m));
  write_line(to_json(out));
  busy_ = false;
  // Not right here: the next request may close the page, and we may be inside one of its callbacks.
  host_.post([this] { next(); });
}

void Driver::fail(std::string why) {
  Json fields = Json::object().set("error", std::move(why));
  if (request_.text("op") == "open") fields.set("log", take(log_));
  answer(false, std::move(fields));
}

Page::Done Driver::finish() {
  return [this, turn = turn_](std::string error) {
    if (turn != turn_ || !busy_) return;
    if (error.empty()) done();
    else fail(std::move(error));
  };
}

void Driver::time_is_up() {
  if (!busy_) return;
  switch (phase_) {
    case Phase::kStarting:
      // An earlier UI may have blocked the browser, with requests in an endless loop for example.
      host_.end_browser();
      if (!std::exchange(second_try_, true)) return load();
      return fail_open("the web view didn't start");
    case Phase::kLoading:
      return fail_open(load_error_.empty() ? "no hello within 5 s: the UI's script didn't load, or never got to the end"
                                           : "the UI's script failed while loading: " + load_error_);
    case Phase::kMounting: return fail_open("not mounted within 3 s after start: the script is stuck, or waits for something");
    default: return fail("no answer in time: the UI's script is stuck, or the promise is still pending");
  }
}

// ---- open and close -------------------------------------------------------------------------------------------------

void Driver::open() {
  close();
  std::string error;
  Page::Options options;
  options.package = Package::read(path_from_utf8(request_.text("package")), error);
  if (!options.package) return fail(error);

  options.width = 1200;
  options.height = 800;
  if (const Json* size = request_.find("size"); size && size->is_array() && size->items().size() == 2 && size->items()[0].is_number() &&
                                                size->items()[1].is_number()) {
    options.width = size->items()[0].number();
    options.height = size->items()[1].number();
  }
  options.scale = request_.num("scale", 1);
  if (!(options.width >= 1 && options.height >= 1 && options.scale >= 0.25 && options.scale <= 8 && options.width * options.scale <= 16384 &&
        options.height * options.scale <= 16384))
    return fail("bad size or scale");
  options.background = static_cast<uint32_t>(request_.num("background", 0xFFFFFF));
  options.init = request_.text("init");
  options_ = std::move(options);
  second_try_ = false;
  load();
}

void Driver::load() {
  page_.reset();
  phase_ = Phase::kStarting;
  page_ = host_.open_page(options_, *this);
  if (phase_ == Phase::kStarting) limit(host_.patience());  // or it failed right there
}

void Driver::close() {
  page_.reset();
  meter_ = FloodMeter();
  flooded_ = false;
  phase_ = Phase::kClosed;
  log_ = Json::array();
  calls_ = Json::array();
  buttons_ = 0;
  held_ = 0;
  load_error_.clear();
}

// The page stays until the next request, but it's of no use any more.
void Driver::fail_open(std::string why) {
  phase_ = Phase::kLost;
  lost_why_ = why;
  fail(std::move(why));
}

void Driver::start_ui() {
  phase_ = Phase::kMounting;
  limit(kMountMs);
  post_streams();
  Json message = Json::object();
  const Json* data = request_.find("data");
  const Json* state = request_.find("state");
  message.set("t", "start");
  message.set("data", data && data->is_object() ? *data : Json::object());
  message.set("state", state ? *state : Json());
  message.set("reason", "preview");
  page_->post(to_json(message));
}

void Driver::post_streams() {
  const Json* streams = request_.find("streams");
  if (!streams || !streams->is_object() || streams->members().empty()) return;
  std::vector<float> values;
  Json layout = Json::object();
  for (const JsonMember& m : streams->members()) {
    if (!m.value.is_array()) continue;
    const size_t offset = values.size();
    for (const Json& v : m.value.items()) values.push_back(v.is_number() ? static_cast<float>(v.number()) : 0.0f);
    layout.set(m.key, Json::array().push(uint64_t{offset}).push(uint64_t{values.size() - offset}));
  }
  page_->post_streams(values, layout);
}

// ---- what the page does ---------------------------------------------------------------------------------------------

void Driver::page_loading() {
  phase_ = Phase::kLoading;
  limit(kHelloMs);
}

void Driver::page_lost(std::string why) {
  if (page_) page_->stop();  // it may still be at work
  const bool opening = phase_ == Phase::kStarting || phase_ == Phase::kLoading || phase_ == Phase::kMounting;
  if (busy_ && opening) return fail_open(std::move(why));
  phase_ = Phase::kLost;
  lost_why_ = "the UI is gone: " + why;
  if (busy_) fail(lost_why_);
}

void Driver::add_log(const char* level, std::string text) {
  if (log_.items().size() < 1000) log_.push(Json::object().set("l", level).set("m", std::move(text)));
}

void Driver::page_message(std::string text) {
  if (flooded_) return;
  if (meter_.add(text.size(), host_.now())) {
    flooded_ = true;
    return page_lost("it flooded the app with messages");
  }
  Json m;
  std::string why;
  if (!parse_json(text, m, &why) || !m.is_object()) return add_log("error", "the UI sent something that isn't a message: " + why);
  const std::string type = m.text("t");
  if (type == "log") {
    const std::string level = m.text("l");
    add_log(level == "error" || level == "warn" ? level.c_str() : "info", m.text("m"));
  } else if (type == "_warn") {
    add_log("warn", m.text("m"));
  } else if (type == "_error") {
    // Once it has said hello, the UI reports its own errors.
    if (phase_ != Phase::kLoading) return;
    if (load_error_.empty()) load_error_ = m.text("m");
    add_log("error", m.text("m"));
    limit(kLoadErrorMs);
  } else if (type == "hello") {
    if (phase_ == Phase::kLoading) start_ui();
  } else if (type == "mounted") {
    if (phase_ != Phase::kMounting) return;
    phase_ = Phase::kRunning;
    done(Json::object().set("marks", m.num("marks")).set("ms", m.num("ms")).set("log", take(log_)));
  } else if (type == "call") {
    on_call(m);
  } else if (type == "fatal") {
    const std::string message = m.text("m");
    if (phase_ == Phase::kLoading || phase_ == Phase::kMounting) return fail_open("the UI gave up: " + message);
    add_log("error", "fatal: " + message);
  } else if (type == "blank") {
    add_log("error", "the UI went blank");
  }
}

void Driver::on_call(const Json& m) {
  const Json* args = m.find("a");
  calls_.push(Json::object().set("m", m.text("m")).set("a", args && args->is_array() ? *args : Json::array()));
  const Json* id = m.find("id");
  if (!id) return;
  // There is no app here. The kit can bring prepared answers, by command name.
  const Json* answers = prepared_answers();
  const Json* value = answers ? answers->find(m.text("m")) : nullptr;
  Json reply = Json::object().set("t", value ? "ret" : "fail").set("id", *id);
  if (value) reply.set("v", *value);
  else reply.set("e", "the preview has no app behind it");
  page_->post(to_json(reply));
}

const Json* Driver::prepared_answers() {
  if (request_.text("op") == "open") {
    const Json* answers = request_.find("answers");
    answers_ = answers ? *answers : Json();
  }
  return answers_.is_object() ? &answers_ : nullptr;
}

// ---- input, scripts, captures ---------------------------------------------------------------------------------------

void Driver::eval() {
  page_->eval(request_.text("js"), [this, turn = turn_](Json value, std::string error) {
    if (turn != turn_ || !busy_) return;
    if (error.empty()) done(Json::object().set("value", std::move(value)));
    else fail(std::move(error));
  });
}

void Driver::mouse() {
  const std::string type = request_.text("type");
  const std::string button = request_.text("button", "left");
  Mouse m;
  m.type = type == "down" ? Mouse::Type::kDown : type == "up" ? Mouse::Type::kUp : type == "wheel" ? Mouse::Type::kWheel : Mouse::Type::kMove;
  if (m.type == Mouse::Type::kMove && type != "move") return fail("mouse 'type' must be move, down, up or wheel");
  m.x = request_.num("x");
  m.y = request_.num("y");
  m.button = button == "right" ? 2 : button == "middle" ? 4 : 1;
  if (m.type == Mouse::Type::kDown) buttons_ |= m.button;
  if (m.type == Mouse::Type::kUp) buttons_ &= ~m.button;
  m.buttons = buttons_;
  m.clicks = static_cast<int>(request_.num("clicks", 1));
  m.dx = request_.num("dx");
  m.dy = request_.num("dy");
  m.modifiers = held_ | parse_modifiers(request_.find("mods"));
  page_->mouse(m, finish());
}

void Driver::key() {
  const std::string type = request_.text("type");
  if (type != "down" && type != "up") return fail("key 'type' must be down or up");
  KeyStroke s;
  s.down = type == "down";
  s.name = request_.text("key");
  s.key = find_key(s.name);
  held_ = s.down ? held_ | s.key.modifier : held_ & ~s.key.modifier;
  s.modifiers = held_ | parse_modifiers(request_.find("mods"));
  page_->key(s, finish());
}

void Driver::capture() {
  std::optional<std::array<double, 4>> clip;
  if (const Json* c = request_.find("clip"); c && c->is_array() && c->items().size() == 4) {
    clip.emplace();
    for (size_t i = 0; i < 4; ++i) (*clip)[i] = c->items()[i].is_number() ? c->items()[i].number() : 0;
  }
  page_->capture(path_from_utf8(request_.text("path")), clip, finish());
}

}  // namespace dia::preview
