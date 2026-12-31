#include "document.h"

#include <chrono>
#include <cstring>
#include <type_traits>
#include <utility>

// What Blood adds to every library: whether the last call on this thread failed.
extern "C" int32_t blood_last_trap_code(void);
extern "C" const char* blood_last_trap_msg(void);

namespace dia::engine {

namespace {

double milliseconds() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

const uint8_t* bytes(std::string_view s) { return reinterpret_cast<const uint8_t*>(s.data()); }
std::string_view chars(const uint8_t* data, size_t length) { return {reinterpret_cast<const char*>(data), length}; }

std::string decode_base64(std::string_view text) {
  std::string out;
  uint32_t held = 0;
  int bits = 0;
  for (const char c : text) {
    const int v = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' || c == '-' ? 62 : c == '/' || c == '_' ? 63 : -1;
    if (v < 0) continue;
    held = held << 6 | uint32_t(v);
    if ((bits += 6) >= 8) out.push_back(char(held >> (bits -= 8)));
  }
  return out;
}

int hex(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }

std::string decode_percent(std::string_view text) {
  std::string out;
  for (size_t i = 0; i < text.size(); i++) {
    const int high = i + 2 < text.size() ? hex(text[i + 1]) : -1, low = high >= 0 ? hex(text[i + 2]) : -1;
    if (text[i] == '%' && low >= 0) {
      out.push_back(char(high << 4 | low));
      i += 2;
    } else out.push_back(text[i]);
  }
  return out;
}

}  // namespace

template <class F>
auto Document::locked(F call) {
  std::lock_guard lock(mutex_);
  const auto check = [this] {
    if (failure_.empty() && blood_last_trap_code() != 0) failure_ = std::string("the engine failed: ") + blood_last_trap_msg();
  };
  if constexpr (std::is_void_v<decltype(call())>) {
    if (!failure_.empty()) return;
    call();
    check();
  } else {
    if (!failure_.empty()) return decltype(call()){};
    auto result = call();
    check();
    return result;
  }
}

template <class F>
std::string Document::text_from(F call) {
  return locked([&] {
    std::string out(256, '\0');
    size_t length = call(reinterpret_cast<uint8_t*>(out.data()), out.size());
    if (length > out.size()) {
      out.resize(length);
      length = call(reinterpret_cast<uint8_t*>(out.data()), out.size());
    }
    out.resize(length);
    return out;
  });
}

Document::Document(Stage& stage, const dia_platform& platform, Options options)
    : stage_(stage), options_(std::move(options)), media_(options_.media), platform_(platform) {
  dia_host host{};
  host.platform = platform;
  host.self = this;
  host.picture = [](void* self, const uint8_t* url, size_t length, float* width, float* height) {
    const Picture& p = static_cast<Document*>(self)->picture(chars(url, length));
    *width = p.width;
    *height = p.height;
    return p.texture;
  };
  host.draw = [](void* self, const dia_frame_head* head, const dia_inst* insts, size_t inst_count, const dia_xform* xforms, size_t xform_count,
                 const dia_clip* clips, size_t clip_count, const dia_paint* paints, size_t paint_count, const dia_stop* stops, size_t stop_count,
                 const float* points, size_t point_count, const dia_cmd* cmds, size_t cmd_count, const dia_filter* filters, size_t filter_count) {
    auto& d = *static_cast<Document*>(self);
    const auto channel = [&](int shift) { return float(d.options_.background >> shift & 255) / 255; };
    const float app[4] = {channel(16), channel(8), channel(0), 1};
    const float* const clear = head->page[3] > 0 ? head->page : app;
    dia_frame f{head->width, head->height, {clear[0], clear[1], clear[2], 1}, insts, inst_count, xforms, xform_count, clips, clip_count, paints, paint_count,
                stops, stop_count, points, point_count, cmds, cmd_count, filters, filter_count, {}};
    std::memcpy(f.damage, head->damage, sizeof f.damage);
    if (!d.stage_.draw(f)) d.outdated_ = true;
  };
  host.reports = [](void* self, const dia_report* list, size_t count, const uint8_t* text, size_t) {
    for (size_t i = 0; i < count; i++) static_cast<Document*>(self)->deliver(list[i], reinterpret_cast<const char*>(text));
  };
  const Options& o = options_;
  engine_ = dia_engine_new(&host, bytes(o.css), o.css.size(), o.width, o.height, o.scale, o.media, o.mac);
  if (!engine_) failure_ = "the engine doesn't start";
  options_.css = {};
  script_ = std::make_unique<Script>(static_cast<ScriptHost&>(*this), std::exchange(options_.script, {}), options_.own_clock);
  tell_size(o.width, o.height, o.scale);
}

Document::~Document() {
  script_->join();  // what it's still handing over may lead to events for it, so it has to be there until then
  std::lock_guard lock(mutex_);
  if (engine_) dia_engine_free(engine_);
  for (const auto& [_, p] : pictures_)
    if (p.texture) platform_.image_free(platform_.self, p.texture);
}

std::string Document::failure() {
  std::lock_guard lock(mutex_);
  return failure_;
}

// ---------------------------------------------------------------- the owner's thread

bool Document::frame(double time, double patience) {
  if (script_wants_frame_.exchange(false)) {
    const bool late = frame_running_.exchange(true);
    script_->frame(time);
    // It isn't even done with the last one: then the picture shouldn't wait for it.
    const double until = milliseconds() + (late ? 0 : patience);
    while (frame_running_ && milliseconds() < until) frame_ran_.wait(until - milliseconds());
  }
  const double begin = milliseconds();
  const double finished = frame_time_;
  const uint32_t result = locked([&] {
    uint32_t r = 0;
    for (int tries = 0; tries < 2; tries++) {
      if (std::exchange(outdated_, false)) dia_engine_redraw(engine_);
      r |= dia_engine_frame(engine_, time);
      if (!outdated_) return r;
    }
    return r | DIA_FRAME_CONTINUES;
  });
  shown_script_time_ = finished;
  engine_ms_ = milliseconds() - begin;
  reports();
  return (result & DIA_FRAME_CONTINUES) != 0 || script_wants_frame_;
}

double Document::ask_for_frame() {
  const double time = script_->now();
  script_wants_frame_ = true;
  return time;
}
double Document::next_blink() { return locked([&] { return dia_engine_next_blink(engine_); }); }
void Document::redraw() { locked([&] { dia_engine_redraw(engine_); }); }
bool Document::reports() {
  return locked([&] {
    told_ = false;
    dia_engine_reports(engine_);
    return told_;
  });
}

void Document::send(std::string json) {
  if (!json.starts_with(R"({"t":"ping")")) return script_->message(std::move(json));
  // The answer to a ping means that the UI is done with everything so far, so it comes after what the user did.
  locked([&] {
    pings_.push_back(std::move(json));
    dia_engine_after_input(engine_);
  });
}

void Document::pointer(const dia_pointer& input) { locked([&] { dia_engine_pointer(engine_, &input, script_->now()); }); }
void Document::key(bool up, std::string_view name, std::string_view code, uint32_t flags, uint32_t mods) {
  locked([&] { dia_engine_key(engine_, up, bytes(name), name.size(), bytes(code), code.size(), flags, mods); });
}
void Document::text(std::string_view typed) { locked([&] { dia_engine_text(engine_, bytes(typed), typed.size()); }); }
void Document::compose(std::string_view typed, uint32_t caret) { locked([&] { dia_engine_compose(engine_, bytes(typed), typed.size(), caret); }); }
void Document::set_active(bool on) { locked([&] { dia_engine_active(engine_, on); }); }

void Document::resize(float width, float height, float scale) {
  locked([&] { dia_engine_resize(engine_, width, height, scale); });
  tell_size(width, height, scale);
}
void Document::tell_size(float width, float height, float scale) {
  Event e{Event::WindowResized};
  e.w = width;
  e.h = height;
  e.x = scale;
  script_->event(std::move(e));
}
void Document::set_media(uint32_t media) {
  if (media_.exchange(media) == media) return;
  locked([&] { dia_engine_media(engine_, media); });
  script_->event(Event{Event::MediaChanged});
}

std::string Document::cursor() { return text_from([&](uint8_t* out, size_t room) { return dia_engine_cursor(engine_, out, room); }); }
std::string Document::tip() { return text_from([&](uint8_t* out, size_t room) { return dia_engine_tip(engine_, out, room); }); }
std::string Document::lacking() { return text_from([&](uint8_t* out, size_t room) { return dia_engine_lacking(engine_, out, room); }); }
bool Document::caret(float (&rect)[4]) { return locked([&] { return dia_engine_caret(engine_, rect, 4) != 0; }); }

// Runs while the engine is locked. script_->event only puts something into a list.
void Document::deliver(const dia_report& r, const char* text) {
  const std::string_view said(text + r.text, r.text_len), code(text + r.code, r.code_len);
  if (r.kind == DIA_R_COPY) return stage_.copy(said);
  if (r.kind == DIA_R_PASTE) return stage_.paste();
  if (r.kind == DIA_R_DRAG || r.kind == DIA_R_MAXIMIZE) return stage_.move_window(r.kind == DIA_R_MAXIMIZE);
  if (r.kind == DIA_R_REACHED) {
    script_->message(std::move(pings_.front()));
    pings_.pop_front();
    return;
  }
  static constexpr const char* kPointer[] = {"move", "down", "up", "cancel", "leave", "wheel"};
  static constexpr const char* kMotion[] = {"animationstart", "animationiteration", "animationend", "transitionstart", "transitionrun", "transitionend"};
  Event e{};
  e.target = r.target;
  e.number = r.number;
  switch (r.kind) {
    case DIA_R_POINTER:
      e.kind = Event::Pointer;
      e.what = kPointer[r.what % 6];
      e.x = r.x, e.y = r.y, e.dx = r.dx, e.dy = r.dy;
      e.button = r.button, e.buttons = int(r.buttons), e.mods = int(r.mods), e.clicks = int(r.clicks);
      e.touch = (r.flags & DIA_RF_TOUCH) != 0;
      break;
    case DIA_R_KEY:
      e.kind = Event::Key;
      e.what = r.what ? "up" : "down";
      e.text = said, e.code = code, e.mods = int(r.mods);
      e.repeat = (r.flags & DIA_RF_REPEAT) != 0;
      break;
    case DIA_R_PRESS: e.kind = Event::Press; break;
    case DIA_R_FOCUS: e.kind = Event::Focus; e.from = r.from; break;
    case DIA_R_ACTIVE: e.kind = Event::WindowActive; e.from = r.from; break;
    case DIA_R_EDITED:
      e.kind = Event::Edited;
      e.what = code.empty() ? "deleteContentBackward" : "insertText";
      e.text = said, e.code = code, e.start = r.start, e.end = r.end;
      e.checked = (r.flags & DIA_RF_CHECKED) != 0, e.final = (r.flags & DIA_RF_FINAL) != 0;
      break;
    case DIA_R_SELECTED: e.kind = Event::Selected; e.start = r.start, e.end = r.end; break;
    case DIA_R_SUBMIT: e.kind = Event::Submit; break;
    case DIA_R_SCROLLED: e.kind = Event::Scrolled; e.x = r.x, e.y = r.y; break;
    case DIA_R_MOTION: e.kind = Event::Motion; e.what = kMotion[r.what % 6]; e.text = said; e.x = r.x; break;
    case DIA_R_RESIZED: e.kind = Event::Resized; e.x = r.x, e.y = r.y, e.w = r.w, e.h = r.h, e.outer_w = r.outer_w, e.outer_h = r.outer_h; break;
    default: return;
  }
  script_->event(std::move(e));
  told_ = true;
}

// ---------------------------------------------------------------- the script's thread

void Document::commands(std::span<const uint32_t> words, std::string_view text) {
  const bool answered = locked([&] { return dia_engine_apply(engine_, words.data(), words.size(), bytes(text), text.size()) != 0; });
  if (answered && reports()) script_wants_frame_ = true;
  stage_.wake();
}

void Document::request_frame() {
  script_wants_frame_ = true;
  stage_.wake();
}
void Document::frame_done(double time) {
  frame_time_ = time;
  frame_running_ = false;
  frame_ran_.set();
}

Measured Document::measure(uint32_t node) {
  Measured m{};
  static_assert(sizeof m == 14 * sizeof(float));
  locked([&] { dia_engine_measure(engine_, node, &m.x, 14); });
  return m;
}
std::string Document::style(uint32_t node, std::string_view property) {
  return text_from([&](uint8_t* out, size_t room) { return dia_engine_style(engine_, node, bytes(property), property.size(), out, room); });
}
TextSize Document::text_size(std::string_view font, std::string_view spacing, std::string_view text) {
  TextSize t{};
  static_assert(sizeof t == 5 * sizeof(float));
  locked([&] { dia_engine_text_size(engine_, bytes(font), font.size(), bytes(spacing), spacing.size(), bytes(text), text.size(), &t.width, 5); });
  return t;
}
float Document::path_length(uint32_t node) { return locked([&] { return dia_engine_path_length(engine_, node); }); }
uint32_t Document::marks() { return locked([&] { return dia_engine_marks(engine_); }); }
std::string Document::view() { return text_from([&](uint8_t* out, size_t room) { return dia_engine_state(engine_, out, room); }); }

// Runs while the engine is locked.
const Document::Picture& Document::picture(std::string_view url) {
  if (const auto known = pictures_.find(url); known != pictures_.end()) return known->second;
  std::string decoded;
  std::string_view data;
  if (url.starts_with("data:")) {
    const size_t comma = url.find(',');
    if (comma != url.npos) {
      const std::string_view body = url.substr(comma + 1);
      decoded = url.substr(0, comma).ends_with(";base64") ? decode_base64(body) : decode_percent(body);
      data = decoded;
    }
  } else if (options_.file) {
    std::string_view path = url;
    while (path.starts_with("../") || path.starts_with("./")) path.remove_prefix(path.find('/') + 1);
    data = options_.file(path);
  }
  uint32_t width = 0, height = 0;
  const uint32_t texture = data.empty() ? 0 : platform_.image(platform_.self, bytes(data), data.size(), &width, &height);
  return pictures_.emplace(url, Picture{texture, float(width), float(height)}).first->second;
}

}  // namespace dia::engine
