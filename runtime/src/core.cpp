#include "core.h"

#include <algorithm>
#include <utility>

#include "core/json.h"
#include "diastole_core.h"

namespace dia {

namespace {

// If the core fails more often than this in a minute, it isn't started again.
constexpr int kMostCrashes = 5;

const uint8_t* bytes(std::string_view s) { return reinterpret_cast<const uint8_t*>(s.data()); }
std::string text(const uint8_t* at, size_t size) { return {reinterpret_cast<const char*>(at), size}; }

// The core passes texts to a function, because it can't return them.
void take_text(uint64_t out, const uint8_t* at, size_t size) { *reinterpret_cast<std::string*>(out) = text(at, size); }
constexpr auto address_of = [](auto* p) { return reinterpret_cast<uint64_t>(p); };

// Why the last call failed. The core says so itself, unless the reason is a mistake in it.
std::string crash_or(std::string why) { return dia_core_last_trap_code() == 0 ? std::move(why) : std::string("internal error: ") + dia_core_last_trap_msg(); }

}  // namespace

// ---- the desk -------------------------------------------------------------------------------------------------------

std::shared_ptr<Desk> Desk::open(std::string_view contract, bool check, std::string& error) {
  std::shared_ptr<Desk> desk(new Desk);
  error.clear();
  desk->handle_ = dia_core_open(bytes(contract), contract.size(), check, address_of(&take_text), address_of(&error));
  if (!desk->handle_) {
    error = crash_or(error);
    return nullptr;
  }
  dia_core_stream_layout(desk->handle_, address_of(&take_text), address_of(&desk->stream_layout_));
  Json layout;
  if (!parse_json(desk->stream_layout_, layout) || !layout.find("streams")) {
    error = "internal error: the core doesn't tell where the streams are";
    return nullptr;
  }
  for (const auto& s : layout.find("streams")->members()) {
    const auto& place = s.value.items();
    desk->streams_.push_back({s.key, static_cast<size_t>(place.at(1).number()), static_cast<size_t>(place.at(0).number())});
    desk->stream_floats_ += desk->streams_.back().length;
  }
  return desk;
}

Desk::~Desk() {
  if (handle_) dia_core_close(handle_);
}

const Desk::Stream* Desk::find_stream(std::string_view name) const {
  const auto it = std::find_if(streams_.begin(), streams_.end(), [&](const Stream& s) { return s.name == name; });
  return it == streams_.end() ? nullptr : &*it;
}

bool Desk::set(std::string_view path, std::string_view json, bool& changed, std::string& error) { return change(path, json, 0, -1, changed, error); }

bool Desk::splice(std::string_view path, size_t index, size_t remove, std::string_view json_array, bool& changed, std::string& error) {
  return change(path, json_array, index, static_cast<int64_t>(std::min<size_t>(remove, INT64_MAX)), changed, error);
}

// Long values take a while to read, so other threads don't have to wait for that.
bool Desk::change(std::string_view path, std::string_view json, uint64_t index, int64_t remove, bool& changed, std::string& error) {
  changed = false;
  error.clear();
  const auto say = address_of(&take_text), me = address_of(&error);
  const uint64_t wish = dia_core_read_change(bytes(path), path.size(), bytes(json), json.size(), index, remove, say, me);
  uint32_t done = 0;
  if (wish) {
    std::lock_guard lock(mutex_);
    done = dia_core_change(handle_, wish, say, me);
  }
  if (!done) error = crash_or(std::move(error));
  changed = done == 2;
  return done != 0;
}

bool Desk::reply(uint64_t call_id, std::string_view json, std::string& error) {
  error.clear();
  const auto say = address_of(&take_text), me = address_of(&error);
  const uint64_t value = dia_core_read_answer(bytes(json), json.size(), say, me);
  uint32_t done = 0;
  if (value) {
    std::lock_guard lock(mutex_);
    done = dia_core_reply(handle_, call_id, value, nullptr, 0, say, me);
  }
  if (!done) error = crash_or(std::move(error));
  return done != 0;
}

bool Desk::fail(uint64_t call_id, std::string_view message, std::string& error) {
  error.clear();
  std::lock_guard lock(mutex_);
  if (dia_core_reply(handle_, call_id, 0, bytes(message), message.size(), address_of(&take_text), address_of(&error))) return true;
  error = crash_or(std::move(error));
  return false;
}

// ---- the session ----------------------------------------------------------------------------------------------------

Core::Core(CoreHost& host, std::shared_ptr<Desk> desk, Config config) : host_(host), desk_(std::move(desk)), config_(std::move(config)) {
  begin(config_.fresh);
}

Core::~Core() {
  uis_.clear();
  std::lock_guard lock(desk_->mutex_);
  if (handle_) dia_core_end(handle_);
}

void Core::begin(bool fresh) {
  // Everything the core wants done waits here until its call is over, because it can't be called again before that.
  constexpr auto take_note = [](uint64_t me, uint32_t what, uint32_t flag, uint64_t ui, uint64_t number, double value, const uint8_t* t, size_t t_size,
                                const uint8_t* more, size_t more_size) {
    reinterpret_cast<Core*>(me)->effects_.push_back({what, flag != 0, ui, number, value, text(t, t_size), text(more, more_size)});
  };
  void (*const effect)(uint64_t, uint32_t, uint32_t, uint64_t, uint64_t, double, const uint8_t*, size_t, const uint8_t*, size_t) = take_note;
  // The app's other threads must not wait for a disk.
  constexpr auto open_gate = [](uint64_t me, uint32_t open) {
    auto& lock = reinterpret_cast<Core*>(me)->lock_;
    open ? lock.unlock() : lock.lock();
  };
  void (*const gate)(uint64_t, uint32_t) = open_gate;
  const Config& c = config_;
  ++run_;
  std::lock_guard lock(desk_->mutex_);
  handle_ = dia_core_begin(desk_->handle_, bytes(c.data_folder), c.data_folder.size(), bytes(c.builtin_ui), c.builtin_ui.size(), bytes(c.app_id),
                           c.app_id.size(), fresh, c.use_engine, address_of(effect), address_of(gate), address_of(this));
}

// Every way into the session: tells it about something, then does what it wants done.
template <class F>
uint32_t Core::enter(F&& call) {
  if (!handle_) return 0;
  const double now = host_.now();
  uint32_t result = 0;
  std::string why;
  lock_ = std::unique_lock(desk_->mutex_);
  result = call(now);
  if (!result) why = crash_or("the session is gone");
  lock_ = {};  // after a mistake in the core it may be open already
  if (!result) start_again(why);
  if (working_) return result;  // what this one leads to waits its turn
  struct Work {
    bool& on;
    ~Work() { on = false; }
  } work{working_ = true};
  while (!effects_.empty()) {
    Effect next = std::move(effects_.front());
    effects_.pop_front();
    carry_out(next);
  }
  return result;
}

// There is a mistake in the core, and maybe the UI on screen knows how to trigger it. For the new session this looks as if
// the app had crashed: the library counts how often that happens with a UI, and picks another one.
void Core::start_again(const std::string& why) {
  effects_.clear();
  host_.set_alarm(kNever);
  std::map<uint64_t, std::unique_ptr<Ui>> old;
  old.swap(uis_);
  on_screen_ = 0;
  const double now = host_.now();
  crashes_ = now - last_crash_ > 60000 ? 1 : crashes_ + 1;
  last_crash_ = now;
  begin(false);
  std::string note = to_json(Json("the runtime made a mistake and starts the UI again: " + why));
  host_.emit({EventType::kLog, 0, "error", std::move(note)});
  if (crashes_ <= kMostCrashes) launch();
}

Core::Ui* Core::find(uint64_t number) const {
  const auto it = uis_.find(number);
  return it == uis_.end() ? nullptr : it->second.get();
}

Surface* Core::surface() const {
  const Ui* const ui = find(on_screen_);
  return ui ? ui->surface.get() : nullptr;
}

void Core::carry_out(Effect& e) {
  // The numbers of Do in session.blood.
  enum { kCreate = 1, kDestroy, kStop, kSend, kStreams, kAskBrowser, kAfterPaint, kAwake, kCapture, kMeasure, kShow, kEndBrowser, kAlarm, kEmit, kAnswer, kAskUsage };
  const uint64_t run = run_, n = e.number;
  switch (e.what) {
    case kEndBrowser: return host_.end_browser();
    case kAlarm: return host_.set_alarm(e.value);
    case kEmit: return host_.emit({static_cast<EventType>(e.ui), n, std::move(e.text), std::move(e.more)});
    case kAnswer: return host_.answer(n, std::move(e.text));
    case kAskUsage:
      if (e.value <= 0) return ask_usage(n);
      return host_.call_after(e.value, [this, run, n] {
        if (run == run_) ask_usage(n);
      });
    case kCreate: {
      const Ui* const twin = n ? find(n) : nullptr;
      auto fresh = std::make_unique<Ui>(*this, e.ui);
      fresh->package = twin ? twin->package : Package::from_table(std::move(e.text), e.more);
      Ui& ui = *uis_.emplace(e.ui, std::move(fresh)).first->second;
      auto surface = host_.create_surface(ui.package, e.flag, ui);
      if (run != run_) return;
      ui.surface = std::move(surface);
      const bool in_browser = ui.surface->in_browser();
      const double limit = host_.start_limit();
      enter([&](double now) { return dia_core_created(handle_, now, e.ui, in_browser, limit); });
      return;
    }
    default: break;
  }

  Ui* const ui = find(e.ui);
  if (!ui || !ui->surface) return;
  Surface& surface = *ui->surface;
  switch (e.what) {
    case kDestroy: {
      const auto gone = std::move(uis_.at(e.ui));
      uis_.erase(e.ui);
      if (on_screen_ == e.ui) on_screen_ = 0;
      return;
    }
    case kStop: return surface.stop();
    case kSend: return surface.send(e.text);
    case kStreams: return surface.send_streams();
    case kAwake: return surface.set_awake(e.flag);
    case kAskBrowser:
      return surface.ask_browser([this, run, n] {
        if (run == run_) enter([&](double now) { return dia_core_browser_answered(handle_, now, n); });
      });
    case kAfterPaint:
      return surface.after_paint([this, run, n, who = e.ui] {
        if (run == run_) enter([&](double now) { return dia_core_painted(handle_, now, who, n); });
      });
    case kCapture:
      return surface.capture(e.text, [this, run, n](std::string error) {
        if (run == run_) enter([&](double now) { return dia_core_captured(handle_, now, n, bytes(error), error.size()); });
      });
    case kMeasure:
      return surface.measure(e.value, [this, run, n](std::vector<double> frames, std::string error) {
        if (run == run_) enter([&](double now) { return dia_core_measured(handle_, now, n, frames.data(), frames.size(), bytes(error), error.size()); });
      });
    case kShow: {
      const Ui* const before = n ? find(n) : nullptr;
      on_screen_ = e.ui;
      host_.show(surface, before ? before->surface.get() : nullptr);
      enter([&](double now) { return dia_core_arrived(handle_, now); });
      return;
    }
    default: return;
  }
}

void Core::ask_usage(uint64_t number) {
  const CoreHost::Usage u = host_.usage();
  enter([&](double now) { return dia_core_usage(handle_, now, number, u.cpu_ms, u.memory_mb, u.asleep); });
}

void Core::Ui::surface_loading() {
  core.enter([&](double now) { return dia_core_loading(core.handle_, now, number); });
}
void Core::Ui::surface_message(std::string text) {
  core.enter([&](double now) { return dia_core_message(core.handle_, now, number, bytes(text), text.size()); });
}
void Core::Ui::surface_lost(Loss loss, std::string why) {
  core.enter([&](double now) { return dia_core_lost(core.handle_, now, number, static_cast<uint32_t>(loss), bytes(why), why.size()); });
}

void Core::launch() {
  enter([&](double now) { return dia_core_launch(handle_, now); });
}
void Core::push(std::string_view path) {
  enter([&](double now) { return dia_core_push(handle_, now, bytes(path), path.size(), 0, nullptr, 0); });
}
bool Core::rollback(std::string_view why) {
  return enter([&](double now) { return dia_core_rollback(handle_, now, bytes(why), why.size(), 0, nullptr, 0); }) == 1;
}
void Core::reset(std::string_view why) {
  enter([&](double now) { return dia_core_reset(handle_, now, bytes(why), why.size(), 0, nullptr, 0); });
}
void Core::rescue() {
  enter([&](double now) { return dia_core_rescue(handle_, now); });
}
void Core::close() {
  enter([&](double now) { return dia_core_shut(handle_, now); });
}
void Core::set_visible(bool visible) {
  enter([&](double now) { return dia_core_set_visible(handle_, now, visible); });
}
void Core::flush() {
  enter([&](double now) { return dia_core_flush(handle_, now); });
}
void Core::flush_answers() {
  enter([&](double now) { return dia_core_flush_answers(handle_, now); });
}
void Core::tick() {
  enter([&](double now) { return dia_core_tick(handle_, now); });
}
void Core::warn(std::string_view text) {
  enter([&](double now) { return dia_core_warn(handle_, now, bytes(text), text.size()); });
}
void Core::break_for_tests() {
  enter([&](double now) { return dia_core_break(handle_, now); });
}
void Core::control(uint64_t client, std::string_view line) {
  const CoreHost::Window w = host_.window();
  const std::string_view backend = w.backend;
  const std::vector<float> streams = host_.stream_values();
  enter([&](double now) {
    return dia_core_control(handle_, now, client, bytes(line), line.size(), w.width, w.height, w.scale, bytes(backend), backend.size(), streams.data(),
                            streams.size());
  });
}

}  // namespace dia
