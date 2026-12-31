// A UI in a window of its own. The window belongs to the thread that creates the View, usually the app's, and that
// thread needs a message loop. Everything else happens on other threads: the UI keeps moving while the app is busy, and
// the app isn't held up by the UI.
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "../script/script.h"

namespace dia::engine {

// What a UI looked like at some moment.
struct Picture {
  uint32_t width = 0, height = 0;
  // Premultiplied RGBA, empty if it couldn't be read. This can wait for the graphics card, so it's for a thread that has time.
  std::function<std::vector<uint8_t>()> read;
};

class View {
 public:
  // Everything here is called from other threads than the window's.
  class Client {
   public:
    // A JSON message from the UI.
    virtual void view_message(std::string json) = 0;
    // The engine has stopped for good. `no_graphics`: it can't draw anything on this PC, whatever the UI.
    virtual void view_failed(std::string why, bool no_graphics) = 0;
    // Ctrl+Shift+F12: the user wants the last UI back. This one comes from the window's thread.
    virtual void view_rescue_key() = 0;

   protected:
    ~Client() = default;
  };

  struct Options {
    std::string css, script;
    std::function<std::string_view(std::string_view path)> file;  // a file of the package, empty if there is none
    void* parent = nullptr;                                       // a window (HWND)
    int width = 0, height = 0;                                    // device pixels
    uint32_t background = 0xFFFFFF;                               // 0xRRGGBB, behind everything the UI draws
    double scale = 0;                                             // device pixels per CSS px. 0: whatever the monitor says
    bool out_of_sight = false;                                    // until raise(). Everything runs, but nobody sees it
  };

  View(Client& client, Options options);
  // Ends the UI, even if its script is stuck in a loop. From here on nothing calls back, but its thread may need some more
  // milliseconds. Until then it holds options.file. Only the last View of a program waits for the threads of all.
  ~View();
  View(const View&) = delete;

  // ---- from the window's thread

  void* window() const;
  // Doesn't return before the UI has been drawn in the new size, unless that takes too long.
  void resize(int width, int height);
  // To the parent's top left corner, in front of everything else there.
  void raise();
  void focus();
  bool has_focus() const;
  double scale() const;

  // ---- from any thread. Functions given to these are called from the engine's thread

  void send(std::string json);
  // The first call says where each stream is in `numbers`. After that they are picked up when the UI makes its next frame.
  void streams(std::span<const float> numbers, const std::vector<StreamPlace>& places = {});
  // Ends the script at once. The last picture stays.
  void stop();
  // Asleep, nothing is drawn, and memory for drawing is given back.
  void set_awake(bool awake);
  // Once everything the UI has done so far is on the screen. Never if the script is stuck.
  void after_paint(std::function<void()> done);
  void capture(std::function<void(Picture)> done);
  // Watches the frames for a while: the times between them, in ms. Without frames, nothing.
  void measure(double ms, std::function<void(std::vector<double> frames)> done);

  struct Stats {
    uint64_t frames = 0;          // drawn so far
    double engine_ms = 0;         // for the last frame: laying out and preparing it, without the script
    double render_ms = 0;         // handing it to the graphics card
    double script_ms = 0;         // all work of the script so far
  };
  Stats stats() const;

 private:
  struct Core;
  std::shared_ptr<Core> core_;
  bool started_ = false;
};

}  // namespace dia::engine
