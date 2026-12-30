// What the view needs from a surface on Windows, whatever draws it: WebView2 (web_surface.h) or Diastole's own engine
// (engine_surface.h).
#pragma once

#include "util.h"

#include <functional>
#include <span>

#include "../core/surface.h"

namespace dia::win {

// A new surface must not be seen before raise(). To be behind the others isn't enough: the first UI has nothing in front of
// it, and pictures drawn through DirectComposition are in front of all ordinary windows.
class WinSurface : public Surface {
 public:
  // What a surface needs from the view it lives in.
  class Site {
   public:
    // Runs a task from the message loop. Any thread. Tasks may outlive the surface, so they need a weak reference to it.
    virtual void post(std::function<void()> task) = 0;
    virtual void rescue_key_pressed() = 0;
    // The last thing a surface does in its constructor, and the first in its destructor. In between it's told about the
    // app's streams, beginning with what they hold now.
    virtual void surface_added(WinSurface& surface) = 0;
    virtual void surface_removed(WinSurface& surface) = 0;

   protected:
    ~Site() = default;
  };

  // Into view, in front of all others. This comes after after_paint(), and the very next picture on the screen has to be the
  // finished one.
  virtual void raise() = 0;
  // Physical pixels.
  virtual void resize(SIZE size) = 0;
  // Its window, or one around it, is somewhere else now.
  virtual void window_moved() = 0;
  virtual void focus() = 0;
  virtual bool has_focus() const = 0;
  // Physical pixels per CSS pixel.
  virtual double scale() const = 0;

  // The app wrote into a stream. `all` holds every stream, where the contract says. This comes from any thread, up to 60
  // times a second for each stream, while the UI sleeps, too. It must not block, and not call the site.
  virtual void streams_written(std::span<const float> /*all*/) {}
};

}  // namespace dia::win
