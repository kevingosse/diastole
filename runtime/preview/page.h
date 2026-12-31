// What the preview driver needs from a system: a page that runs a package off screen, and a message loop.
#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "../src/core/json.h"
#include "../src/core/package.h"
#include "keys.h"

namespace dia::preview {

struct Mouse {
  enum class Type { kMove, kDown, kUp, kWheel };
  Type type = Type::kMove;
  double x = 0, y = 0;    // CSS pixels
  int button = 1;         // the one that changes: 1 left, 2 right, 4 middle
  int buttons = 0;        // all that are held down afterwards
  int clicks = 1;         // 2 for the second press of a double click
  double dx = 0, dy = 0;  // how far the wheel scrolls, in CSS pixels
  int modifiers = 0;
};

struct KeyStroke {
  bool down = true;
  std::string name;  // KeyboardEvent.key
  Key key;
  int modifiers = 0;
};

// The UI believes that its window is in front and has the focus.
class Page {
 public:
  struct Options {
    std::shared_ptr<const Package> package;
    double width = 0, height = 0;  // CSS pixels
    double scale = 1;              // physical pixels per CSS pixel
    uint32_t background = 0xFFFFFF;
    std::string init;              // a script to run before the UI's own
  };

  // Always from the message loop, and never inside a call to the page.
  class Client {
   public:
    virtual void page_loading() = 0;
    virtual void page_message(std::string text) = 0;
    virtual void page_lost(std::string why) = 0;

   protected:
    ~Client() = default;
  };

  // With an empty error if all went well.
  using Done = std::function<void(std::string error)>;

  virtual ~Page() = default;
  // Ends its script. Safe inside a call to the client, even if it only happens soon after that.
  virtual void stop() = 0;

  virtual void post(const std::string& message) = 0;
  // `layout` is a JSON object: where each stream is in `values`, as [offset, length].
  virtual void post_streams(const std::vector<float>& values, const Json& layout) = 0;
  // Waits for promises. The value has to survive JSON.
  virtual void eval(const std::string& script, std::function<void(Json value, std::string error)> done) = 0;
  virtual void mouse(const Mouse& mouse, Done done) = 0;
  virtual void key(const KeyStroke& stroke, Done done) = 0;
  virtual void type(const std::string& text, Done done) = 0;
  // Writes a PNG. The clip is x, y, width, height in CSS pixels.
  virtual void capture(const std::filesystem::path& file, const std::optional<std::array<double, 4>>& clip, Done done) = 0;
};

class Host {
 public:
  // The page before it is gone already.
  virtual std::unique_ptr<Page> open_page(const Page::Options& options, Page::Client& client) = 0;
  // How long the last one may take until it loads, in ms.
  virtual double patience() = 0;
  // The browser doesn't answer any more. The next page gets another one.
  virtual void end_browser() = 0;

  // Runs a task from the message loop. Any thread.
  virtual void post(std::function<void()> task) = 0;
  // Calls Driver::time_is_up() after that long, however busy the message loop is. 0: not at all. Only the last call counts.
  virtual void start_timer(double ms) = 0;
  // In ms, since any point in time.
  virtual double now() = 0;
  // Ends the message loop.
  virtual void quit() = 0;

 protected:
  ~Host() = default;
};

}  // namespace dia::preview
