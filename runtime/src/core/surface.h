// What the runtime needs from whatever draws a UI: a system web view today, Diastole's own engine later.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "package.h"

namespace dia {

// What is gone when a surface is lost.
enum class Loss {
  kSurface,  // only this one: its process ended, or couldn't be started
  kBrowser,  // the browser, and every surface in it
  kEngine,   // our own engine: it can't draw anything on this PC
};

// Hears from one surface. Every call comes from the message loop, never from inside a method of a surface or of the
// SessionHost, so it's fine to destroy the surface in response.
class SurfaceClient {
 public:
  // Everything is set up and the UI's script starts loading.
  virtual void surface_loading() = 0;
  // A message from the UI: untrusted text, maybe not even JSON.
  virtual void surface_message(std::string text) = 0;
  // Nothing more will come from this surface.
  virtual void surface_lost(Loss loss, std::string why) = 0;

 protected:
  ~SurfaceClient() = default;
};

// One running UI in a process or script engine of its own. It starts awake, but nobody sees it until the host shows it.
class Surface {
 public:
  // Ends the UI at once, even if its script is stuck.
  virtual ~Surface() = default;

  // Ends the UI's script at once, too, but keeps its place on screen until something else is there. Its last picture
  // may stay or not. After this it's silent, and nothing can be asked of it.
  virtual void stop() = 0;

  // Sends a message to the UI.
  virtual void send(std::string_view json) = 0;

  // Gives the UI the shared memory with the streams, if the app has any.
  virtual void send_streams() = 0;

  // Surfaces may share a process: a browser. If it ends, all of them are gone. Others have nothing to do with it.
  virtual bool in_browser() const { return false; }
  // Calls back once the browser has answered. It does that even if this UI is stuck.
  virtual void ask_browser(std::function<void()> done) { done(); }

  // Calls back once everything the UI has done so far is ready to be on screen: not only drawn, but composed by the system
  // at least once. Never calls if the UI is stuck.
  virtual void after_paint(std::function<void()> done) = 0;

  // Asleep, a UI doesn't paint and costs next to nothing.
  virtual void set_awake(bool awake) = 0;

  // Writes what the UI looks like to a PNG file. An empty error means it worked.
  virtual void capture(const std::string& path, std::function<void(std::string error)> done) = 0;

  // Watches the UI's frames for a while. The result holds the time between frames, in ms.
  virtual void measure(double ms, std::function<void(std::vector<double> frames, std::string error)> done) = 0;
};

}  // namespace dia
