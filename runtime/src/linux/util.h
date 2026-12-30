// GObject's reference counts, in the way of C++, and other small things.
#pragma once

#include <gdk/gdk.h>

#include <cstdint>
#include <memory>

namespace dia::gtk {

struct Unref {
  void operator()(gpointer object) const { g_object_unref(object); }
};
// Owns one reference. Give it what a function "transfers", or share() an object of somebody else.
template <class T>
using Ref = std::unique_ptr<T, Unref>;

template <class T>
Ref<T> share(T* object) {
  return Ref<T>(static_cast<T*>(g_object_ref(object)));
}

struct GFree {
  void operator()(gpointer memory) const { g_free(memory); }
};
using Text = std::unique_ptr<char, GFree>;

struct ErrorFree {
  void operator()(GError* error) const { g_error_free(error); }
};
using Error = std::unique_ptr<GError, ErrorFree>;

// 0xRRGGBB
inline GdkRGBA color(uint32_t rgb) {
  const auto part = [rgb](int shift) { return static_cast<float>(rgb >> shift & 255) / 255; };
  return {part(16), part(8), part(0), 1};
}

}  // namespace dia::gtk
