// The folder where a browser keeps its data. Only one browser can use it at a time, so one that is about to end is in the
// way of the next.
#pragma once

#include "util.h"

#include <filesystem>
#include <functional>

namespace dia::win {

class BrowserFolder {
 public:
  // Runs a task in the thread that owns this object. It's called from another one.
  using Post = std::function<void(std::function<void()> task)>;

  BrowserFolder(std::filesystem::path path, Post post);
  ~BrowserFolder();
  BrowserFolder(const BrowserFolder&) = delete;
  BrowserFolder& operator=(const BrowserFolder&) = delete;

  const std::filesystem::path& path() const { return path_; }

  // Takes the folder if nobody else uses it. Without this, or if it returns false, its browser is shared.
  bool take_alone();

  // Calls back once a browser can start here, at once if possible. The one before may still be about to end, because
  // end_browser() was called, or because the app was closed or crashed a moment ago. A page that is created in it now can
  // take 20 s to come, or never does. So this waits until it's gone, and ends it if it takes too long. A browser that
  // another instance of the app uses can stay.
  // `ready` may come after this object's end. Another call takes the place of one that is still waiting.
  void when_usable(std::function<void()> ready);

  // The browser runs here now, as this process.
  void remember(DWORD process) const;

  // Ends the browser that runs here, whoever uses it. It may need a while to be gone, but this doesn't wait for that.
  void end_browser();

 private:
  static void CALLBACK waited(PTP_CALLBACK_INSTANCE, void* self, PTP_WAIT, TP_WAIT_RESULT);
  void stop_waiting();

  const std::filesystem::path path_;
  const Post post_;
  Handle claim_;
  bool was_free_ = false;  // when it was taken alone
  Handle in_the_way_;  // a browser that has to go before another one can start
  std::function<void()> ready_;
  PTP_WAIT wait_ = nullptr;
};

}  // namespace dia::win
