// One running UI: its script, the engine that lays it out and draws it, and what they tell each other.
//
// Two threads work on the engine, one at a time. The script's own thread applies what the script wrote and answers its
// questions about sizes. The owner's thread delivers input and asks for frames. Neither waits for the other for longer
// than such a step takes, so an endless loop in the script never stops the window.
#pragma once
#include <atomic>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "../include/dia_engine.h"
#include "../script/script.h"
#include "../script/thread.h"

namespace dia::engine {

class Document final : ScriptHost {
 public:
  // What surrounds a document.
  class Stage {
   public:
    // From the script's thread: something changed or the script wants a frame. The owner should call frame() soon.
    virtual void wake() = 0;
    // From the script's thread: a JSON message for the runtime.
    virtual void message(std::string json) = 0;
    // From the owner's thread, inside frame(). Returns false if the picture has to be made again.
    virtual bool draw(const dia_frame& frame) = 0;
    // From the owner's thread, inside reports().
    virtual void copy(std::string_view text) = 0;
    virtual void paste() = 0;
    // The mouse went down on a part that stands for a title bar.
    virtual void move_window(bool maximize) = 0;

   protected:
    ~Stage() = default;
  };

  struct Options {
    std::string css, script;
    float width = 0, height = 0, scale = 1;  // CSS px
    uint32_t media = 0;                      // DIA_MEDIA_*
    uint32_t background = 0xFFFFFF;          // 0xRRGGBB, behind everything the UI draws
    bool mac = false;
    bool own_clock = true;                   // false: set_time() moves the time, for previews
    // A file of the package, by its path. Empty if there is none.
    std::function<std::string_view(std::string_view path)> file;
  };

  // `platform` draws text and images. It's only used while the engine is locked.
  Document(Stage& stage, const dia_platform& platform, Options options);
  ~Document();
  Document(const Document&) = delete;

  // ---- from the owner's thread

  // Runs a frame of the script if it asked for one, then brings the picture up to date. Returns whether the next frame
  // is needed as well. `patience`: how long to wait for the script, in ms.
  bool frame(double time, double patience = 4);
  // Asks for a frame of the script. Once shown_script_time() has reached the result, everything the script had been sent
  // until now is part of the picture.
  double ask_for_frame();
  double shown_script_time() const { return shown_script_time_; }
  // When a frame is due although nothing moves. 0: never.
  double next_blink();
  // Passes on what happened since the last time. Returns whether the script was told anything.
  bool reports();
  void redraw();

  void pointer(const dia_pointer& input);
  void key(bool up, std::string_view name, std::string_view code, uint32_t flags, uint32_t mods);
  void text(std::string_view typed);
  void compose(std::string_view typed, uint32_t caret);
  void set_active(bool on);
  void resize(float width, float height, float scale);
  void set_media(uint32_t media);
  std::string cursor();
  std::string tip();  // the number of an element, a space, and what its `title` says
  std::string lacking();  // see dia_engine_lacking
  // In device pixels. False without a focused text field.
  bool caret(float (&rect)[4]);

  // Runs something while nobody else uses the engine or its platform.
  template <class F> void with_platform(F call) {
    std::lock_guard lock(mutex_);
    call();
  }
  // What the last frame() took, without waiting for the script.
  double engine_ms() const { return engine_ms_; }

  // ---- from any thread

  void send(std::string json);
  // Ends the script at once, but not the picture.
  void stop() { script_->stop(); }
  void streams(std::span<const float> numbers, const std::vector<StreamPlace>& places) { script_->streams(numbers, places); }
  double now() const { return script_->now(); }
  void set_time(double time) { script_->set_time(time); }
  // Milliseconds the script has worked so far.
  double script_busy() const { return script_->busy(); }
  // Not empty: the engine has failed, and nothing it says can be trusted.
  std::string failure();

 private:
  struct Picture { uint32_t texture; float width, height; };

  void commands(std::span<const uint32_t> words, std::string_view text) override;
  void post(std::string_view json) override { stage_.message(std::string(json)); }
  void request_frame() override;
  void frame_done(double time) override;
  Measured measure(uint32_t node) override;
  std::string style(uint32_t node, std::string_view property) override;
  TextSize text_size(std::string_view font, std::string_view spacing, std::string_view text) override;
  float path_length(uint32_t node) override;
  uint32_t marks() override;
  std::string view() override;
  bool reduced_motion() override { return (media_ & DIA_MEDIA_REDUCED_MOTION) != 0; }
  bool dark() override { return (media_ & DIA_MEDIA_DARK) != 0; }

  // Calls the engine while nobody else does, and notices when it fails.
  template <class F> auto locked(F call);
  template <class F> std::string text_from(F call);
  const Picture& picture(std::string_view url);
  void tell_size(float width, float height, float scale);
  void deliver(const dia_report& report, const char* text);

  Stage& stage_;
  Options options_;
  std::atomic<uint32_t> media_;

  std::mutex mutex_;  // guards the engine, the platform and everything down to the empty line
  uint64_t engine_ = 0;
  dia_platform platform_;
  std::map<std::string, Picture, std::less<>> pictures_;
  std::string failure_;
  std::deque<std::string> pings_;  // on their way behind what the user did
  bool outdated_ = false;  // draw() asked for the picture again
  bool told_ = false;      // the script, by deliver()

  std::atomic<bool> script_wants_frame_ = false, frame_running_ = false;
  std::atomic<double> frame_time_ = -1;       // of the last one the script has finished
  Signal frame_ran_;
  double shown_script_time_ = -1, engine_ms_ = 0;

  std::unique_ptr<Script> script_;  // last: its thread uses everything above
};

}  // namespace dia::engine
