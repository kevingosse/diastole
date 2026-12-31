// Runs a UI's JavaScript on a thread of its own.
//
// Everything a UI does to the document is collected as commands (include/dia_script.h) and handed over in one piece at the
// end of each task, so the engine never sees half a change and never waits for the script.
#pragma once
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace dia::engine {

/// What an element's box looks like now. The order is the one kit/engine/measure.js reads.
struct Measured {
  float x, y, w, h, client_w, client_h, offset_w, offset_h, scroll_w, scroll_h, scroll_x, scroll_y, natural_w, natural_h;
};

struct TextSize {
  float width, ascent, descent, font_ascent, font_descent;
};

/// What the script needs from the outside. Called on the script's thread.
class ScriptHost {
 public:
  virtual void commands(std::span<const uint32_t> words, std::string_view text) = 0;
  /// To the runtime: a JSON message, see docs/architecture.md.
  virtual void post(std::string_view json) = 0;
  virtual void request_frame() = 0;
  /// The frame that was given this time has run, and its commands are out.
  virtual void frame_done(double time) = 0;
  /// These wait until the engine has applied all commands so far.
  virtual Measured measure(uint32_t node) = 0;
  virtual std::string style(uint32_t node, std::string_view property) = 0;
  virtual TextSize text_size(std::string_view font, std::string_view spacing, std::string_view text) = 0;
  virtual float path_length(uint32_t node) = 0;
  /// Number of things a user could see.
  virtual uint32_t marks() = 0;
  /// JSON: {"scrolled": [[node, top, left]], "focused": node}
  virtual std::string view() = 0;
  virtual bool reduced_motion() = 0;
  virtual bool dark() = 0;

 protected:
  ~ScriptHost() = default;
};

/// One thing that happened. `number` isn't 0 when the engine waits to hear whether the default action may happen.
struct Event {
  enum Kind { Pointer, Key, Press, Focus, Edited, Selected, Submit, Scrolled, Motion, Resized, WindowResized, WindowActive, MediaChanged };
  Kind kind;
  uint32_t target = 0, number = 0;
  /// Pointer: move, down, up, cancel, leave, wheel. Key: down, up. Motion: the event's name.
  std::string what;
  float x = 0, y = 0, dx = 0, dy = 0;
  int button = 0, buttons = 0, mods = 0, clicks = 0;
  bool touch = false, repeat = false;
  /// Key: the key's name and code. Edited: the field's value and what was typed. Motion: the animation's name.
  std::string text, code;
  bool checked = false, final = false;
  /// Edited, Selected: the selection in UTF-16 units.
  int start = 0, end = 0;
  /// Focus: what had it before. WindowActive: not 0 if the window has the keyboard now, and `target` has the focus in it.
  uint32_t from = 0;
  /// Resized, WindowResized.
  float w = 0, h = 0, outer_w = 0, outer_h = 0;
};

struct StreamPlace {
  std::string name;
  uint32_t offset, length;
};

class Script {
 public:
  /// Starts the thread and runs `source`. Without a clock of its own, time only passes through set_time.
  Script(ScriptHost& host, std::string source, bool own_clock = true);
  /// Stops the thread, even in the middle of an endless loop.
  ~Script();
  Script(const Script&) = delete;

  // From any thread.
  void message(std::string json);
  void event(Event e);
  /// Runs a frame. When the script is still busy with the last one, this only updates the time.
  void frame(double time);
  /// Copies the latest numbers. The first call says where each stream is.
  void streams(std::span<const float> numbers, const std::vector<StreamPlace>& places);
  /// Milliseconds since the script started.
  double now() const;
  void set_time(double ms);
  /// Ends it at once, even in the middle of a loop. Whatever is sent to it afterwards is ignored.
  void stop();
  /// The same, and waits until its thread is gone. Until then, the host still hears from it.
  void join();
  /// Milliseconds spent running JavaScript so far.
  double busy() const;

  struct Thread;

 private:
  std::unique_ptr<Thread> thread_;
};

}  // namespace dia::engine
