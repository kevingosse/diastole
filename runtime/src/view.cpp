#include "view.h"

#include <algorithm>

#include "core/json.h"

namespace dia {

namespace {

// An app that changes data all the time, from other threads maybe, gets at most this many messages to the UI per frame.
constexpr double kFrameMs = 16;
constexpr int kMaxFlushes = 4;

constexpr char kClosed[] = "the view is closed";

}  // namespace

// ---- opening and closing --------------------------------------------------------------------------------------------

View::View(Config config) : config_(std::move(config)), stream_values_(config_.desk->stream_floats()) {}

void View::begin() {
  std::string note;
#ifdef DIA_WITH_ENGINE
  if (config_.may_choose && !config_.use_engine) {
    if (const std::string why = browser_problem(); !why.empty()) {
      note = "Diastole's own engine draws the UI, because " + why;
      config_.use_engine = true;
    }
  }
#else
  if (std::exchange(config_.use_engine, false)) note = "this version comes without Diastole's own engine, so web views draw the UIs";
#endif
  core_ = std::make_unique<Core>(static_cast<CoreHost&>(*this), config_.desk,
                                 Core::Config{path_to_utf8(config_.data_folder), config_.builtin_ui, config_.app_id, config_.fresh, config_.use_engine});
  if (!note.empty()) core_->warn(note);
  if (!config_.use_engine) prepare_browser();
  if (config_.allow_push) open_control();
  post([this] { core_->launch(); });
}

void View::open_control() {
  std::string error;
  server_ = LineServer::start(
      config_.app_id, [this](uint64_t client, std::string line) { post([this, client, line = std::move(line)] { core_->control(client, line); }); }, error);
  if (server_) announcement_ = std::make_unique<Announcement>(config_.app_id, server_->address(), window_title());
  else emit({EventType::kLog, 0, "warn", to_json(Json("the control pipe isn't available: " + error))});
}

void View::answer(uint64_t client, std::string line) {
  if (server_) server_->send(client, std::move(line));
}

void View::close() {
  {
    std::unique_lock lock(life_);
    if (std::exchange(closed_, true)) return;
  }
  if (core_) core_->close();
  announcement_.reset();
  server_.reset();  // from here on no other thread of ours knows this object
  core_.reset();    // and with it all surfaces
  end_platform();
  timers_.clear();
  std::lock_guard lock(tasks_mutex_);
  tasks_.clear();
}

// ---- place and focus ------------------------------------------------------------------------------------------------

Size View::page_size() const { return bounds_.width > 0 && bounds_.height > 0 ? Size{bounds_.width, bounds_.height} : Size{1200, 800}; }

void View::set_bounds(const Bounds& bounds) {
  if (closed_) return;
  const bool resized = bounds.width != bounds_.width || bounds.height != bounds_.height;
  place_container(bounds);
  if (bounds.width <= 0 || bounds.height <= 0) return;
  bounds_ = bounds;
  if (resized)
    for (ViewSurface* s : surfaces_) s->resize(page_size());
}

void View::set_visible(bool visible) {
  if (closed_) return;
  core_->set_visible(visible);
  show_container(visible);
}

void View::focus() {
  if (closed_) return;
  wants_focus_ = true;
  if (ViewSurface* const s = surface()) s->focus();
}

void View::rescue_key_pressed() {
  post([this] { core_->rescue(); });
}

// ---- what the core wants --------------------------------------------------------------------------------------------

void View::show(Surface& next, Surface* previous) {
  auto& surface = static_cast<ViewSurface&>(next);
  const auto* const old = static_cast<const ViewSurface*>(previous);
  const bool with_focus = old ? old->has_focus() : wants_focus_;
  surface.raise();
  if (with_focus) surface.focus();
}

void View::surface_added(ViewSurface& surface) {
  // Both under one lock, so that no change of a stream can get lost in between.
  std::lock_guard lock(stream_mutex_);
  surfaces_.push_back(&surface);
  if (!stream_values_.empty()) surface.streams_written(stream_values_);
}

void View::surface_removed(ViewSurface& surface) {
  std::lock_guard lock(stream_mutex_);
  std::erase(surfaces_, &surface);
}

const char* View::backend() const {
  const ViewSurface* const s = surface();
  return s ? s->backend() : config_.use_engine ? "engine" : "web";
}

void View::emit(Event event) {
  if (!config_.on_event) return;
  post([this, event = std::move(event)] { config_.on_event(event); });
}

// ---- tasks and timers -----------------------------------------------------------------------------------------------

void View::post(std::function<void()> task) {
  std::lock_guard lock(tasks_mutex_);
  tasks_.push_back(std::move(task));
  if (!std::exchange(woken_up_, true)) wake_loop();
}

void View::tasks_can_run() {
  tasks_waited_ = false;
  std::lock_guard lock(tasks_mutex_);
  if (!std::exchange(woken_up_, true)) wake_loop();
}

void View::run_tasks() {
  size_t count = 0;
  {
    std::lock_guard lock(tasks_mutex_);
    woken_up_ = false;
    count = tasks_.size();
  }
  // Only as many as there are now: a UI that floods us mustn't keep the app from its own messages. One by one from the
  // shared list, because an event handler may run a message loop of its own, and then this function runs inside it.
  while (count-- > 0 && !closed_) {
    if (app_calls_ > 0) {
      tasks_waited_ = true;
      return;
    }
    std::function<void()> task;
    {
      std::lock_guard lock(tasks_mutex_);
      if (tasks_.empty()) return;
      task = std::move(tasks_.front());
      tasks_.pop_front();
    }
    task();
  }
}

void View::set_alarm(double when) {
  if (alarm_ == when) return;
  alarm_ = when;
  set_timer();
}

void View::call_after(double ms, std::function<void()> task) {
  timers_.push_back({now() + ms, std::move(task)});
  set_timer();
}

// The system's timer runs outside the message loop, and what it posts waits in line like everything else. A timer of the
// loop itself could starve: Windows has one that only comes when there are no other messages. A busy app, or a UI that sends
// a lot, would switch off all time limits that way.
void View::set_timer() {
  double when = alarm_;
  for (const Timer& t : timers_) when = std::min(when, t.when);
  start_timer(when == kNever ? kNever : std::clamp(when - now(), 0.0, 1e9));
}

void View::on_timer() {
  const double time = now();
  std::vector<Timer> due;
  for (size_t i = 0; i < timers_.size();) {
    if (timers_[i].when > time) {
      ++i;
      continue;
    }
    due.push_back(std::move(timers_[i]));
    timers_.erase(timers_.begin() + static_cast<std::ptrdiff_t>(i));
  }
  const bool alarm = time >= alarm_;
  if (alarm) alarm_ = kNever;
  if (alarm) core_->tick();
  for (const Timer& t : due)
    if (!closed_) t.task();
  if (!closed_) set_timer();
}

// ---- data and streams -----------------------------------------------------------------------------------------------

bool View::set(std::string_view path, std::string_view json, std::string& error) {
  std::shared_lock alive(life_);
  if (closed_) {
    error = kClosed;
    return false;
  }
  bool changed = false;
  if (!config_.desk->set(path, json, changed, error)) return false;
  if (changed) data_changed();
  return true;
}

bool View::splice(std::string_view path, size_t index, size_t remove, std::string_view json_array, std::string& error) {
  std::shared_lock alive(life_);
  if (closed_) {
    error = kClosed;
    return false;
  }
  bool changed = false;
  if (!config_.desk->splice(path, index, remove, json_array, changed, error)) return false;
  if (changed) data_changed();
  return true;
}

// Everything the app sets while it handles one message goes out together: the task runs after that.
void View::data_changed() {
  if (flush_pending_.exchange(true)) return;
  post([this] {
    const double time = now();
    if (time - burst_began_ >= kFrameMs) {
      burst_began_ = time;
      burst_ = 0;
    }
    if (++burst_ <= kMaxFlushes) flush();
    else call_after(kFrameMs - (time - burst_began_), [this] { flush(); });
  });
}

void View::flush() {
  flush_pending_ = false;
  core_->flush();
}

bool View::set_stream(std::string_view name, const float* values, size_t count, std::string& error) {
  std::shared_lock alive(life_);
  if (closed_) {
    error = kClosed;
    return false;
  }
  const Desk::Stream* stream = config_.desk->find_stream(name);
  if (!stream) {
    error = "the contract has no stream called '" + std::string(name) + "'";
    return false;
  }
  if (count != stream->length) {
    error = "the stream " + stream->name + " has " + std::to_string(stream->length) + " values, not " + std::to_string(count);
    return false;
  }
  std::lock_guard lock(stream_mutex_);
  std::copy_n(values, count, stream_values_.data() + stream->offset);
  if (shared_streams_) std::copy_n(values, count, shared_streams_ + stream->offset);
  for (ViewSurface* s : surfaces_) s->streams_written(stream_values_);
  return true;
}

std::vector<float> View::stream_values() {
  std::lock_guard lock(stream_mutex_);
  return stream_values_;
}

void View::share_streams(float* memory) {
  std::lock_guard lock(stream_mutex_);
  shared_streams_ = memory;
  if (memory) std::copy(stream_values_.begin(), stream_values_.end(), memory);
}

// ---- requests -------------------------------------------------------------------------------------------------------

void View::load(std::string path) {
  if (!closed_) core_->push(path);
}

bool View::rollback() { return !closed_ && core_->rollback("the app asked for it"); }

void View::reset() {
  if (!closed_) core_->reset("the app asked for it");
}

bool View::reply(uint64_t call_id, std::string_view json, std::string& error) {
  std::shared_lock alive(life_);
  if (closed_) {
    error = kClosed;
    return false;
  }
  if (!config_.desk->reply(call_id, json, error)) return false;
  post([this] { core_->flush_answers(); });
  return true;
}

bool View::fail(uint64_t call_id, std::string_view message, std::string& error) {
  std::shared_lock alive(life_);
  if (closed_) {
    error = kClosed;
    return false;
  }
  if (!config_.desk->fail(call_id, message, error)) return false;
  post([this] { core_->flush_answers(); });
  return true;
}

}  // namespace dia
