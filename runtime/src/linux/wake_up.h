// A way to call a function from GLib's message loop, soon or at a certain time. Setting it off is allowed from any thread and
// never waits. Several wake-ups before the call count as one.
#pragma once

#include <glib.h>

namespace dia::gtk {

using WakeUp = void (*)(void* data);

// Belongs to the message loop of the calling thread. End it there with g_source_destroy() and g_source_unref(): after that the
// function isn't called any more.
GSource* new_wake_up(WakeUp function, void* data);

inline void wake_up(GSource* source) { g_source_set_ready_time(source, 0); }
inline void wake_up_after(GSource* source, double ms) {
  g_source_set_ready_time(source, g_get_monotonic_time() + static_cast<gint64>(ms * 1000));
}
inline void dont_wake_up(GSource* source) { g_source_set_ready_time(source, -1); }

}  // namespace dia::gtk
