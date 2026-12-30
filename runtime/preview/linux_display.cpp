#include "linux_display.h"

#include <fcntl.h>
#include <sys/eventfd.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/timerfd.h>
#include <unistd.h>
#include <wayland-server-core.h>
#include <wayland-server-protocol.h>
#include <xkbcommon/xkbcommon.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <list>
#include <mutex>
#include <optional>
#include <utility>

#include "fractional-scale-v1-server-protocol.h"
#include "viewporter-server-protocol.h"
#include "xdg-shell-server-protocol.h"

namespace dia::display {

namespace {

using Impl = Display::Impl;

struct Rect {
  int x = 0, y = 0, width = 0, height = 0;
};

struct Surface;

struct Positioner {
  int width = 0, height = 0, dx = 0, dy = 0;
  Rect anchor_rect;
  uint32_t anchor = 0, gravity = 0;
};

// An xdg_surface with its role: a window or a popup.
struct Shell {
  Surface* surface = nullptr;
  wl_resource *resource = nullptr, *toplevel = nullptr, *popup = nullptr;
  std::optional<Rect> geometry;  // without shadows
  bool configured = false;
  bool maximized = false;
  uint32_t asked = 0, heard = 0, followed = 0;  // the last change of size or state: sent, acknowledged, drawn
  // Popups
  Shell* parent = nullptr;
  Rect place;  // relative to the parent's geometry
};

struct Surface {
  Impl* display = nullptr;
  wl_resource* resource = nullptr;
  Shell* shell = nullptr;

  wl_resource* viewport = nullptr;
  wl_resource* next_buffer = nullptr;
  wl_listener next_buffer_gone{};
  bool attached = false;
  std::vector<wl_resource*> next_frames, frames;
  int next_scale = 1, scale = 1;
  Rect next_target, target;  // only the size counts: that of the picture on screen, for scales like 1.5

  Picture picture;  // empty: not on screen

  // Physical pixels per unit.
  double density() const { return target.width ? static_cast<double>(picture.width) / target.width : scale; }
};

uint32_t now_ms() {
  timespec t{};
  clock_gettime(CLOCK_MONOTONIC, &t);
  return static_cast<uint32_t>(t.tv_sec * 1000 + t.tv_nsec / 1000000);
}

void destroy(wl_client*, wl_resource* resource) { wl_resource_destroy(resource); }

template <class T>
T* data(wl_resource* resource) {
  return static_cast<T*>(wl_resource_get_user_data(resource));
}

}  // namespace

struct Display::Impl {
  Display* owner = nullptr;
  wl_display* display = nullptr;
  wl_event_loop* loop = nullptr;
  bool had_client = false;

  std::mutex tasks_mutex;
  std::vector<std::function<void()>> tasks;
  int tasks_event = -1;
  std::list<std::function<void()>> watches;

  int width = 0, height = 0;
  double scale = 1;
  std::list<Surface*> surfaces;
  std::vector<Shell*> popups;  // the last one is on top
  Shell* window = nullptr;
  bool active = true, minimized = false;
  int moves = 0;

  int frame_timer = -1;
  bool frames_run = false;

  std::vector<wl_resource*> pointers, keyboards;
  Surface* under_mouse = nullptr;
  double mouse_x = 0, mouse_y = 0;
  int buttons_down = 0;
  Surface* with_keyboard = nullptr;

  xkb_context* xkb = nullptr;
  xkb_keymap* keymap = nullptr;
  xkb_state* keys = nullptr;
  std::vector<uint32_t> keys_down;
  uint32_t held = 0;  // besides those

  uint32_t serial() { return wl_display_next_serial(display); }

  // ---- where things are, in the units of the window's geometry ----

  Rect geometry(const Shell& s) const {
    if (s.geometry) return *s.geometry;
    const double density = s.surface->density();
    return {0, 0, static_cast<int>(std::lround(s.surface->picture.width / density)),
            static_cast<int>(std::lround(s.surface->picture.height / density))};
  }
  Rect place(const Shell& s) const {
    Rect r = s.place;
    for (const Shell* p = s.parent; p && p->popup; p = p->parent) {
      r.x += p->place.x;
      r.y += p->place.y;
    }
    return r;
  }

  // ---- windows ----

  void configure(Shell& s) {
    if (s.toplevel) {
      wl_array states;
      wl_array_init(&states);
      const auto add = [&](uint32_t state) { *static_cast<uint32_t*>(wl_array_add(&states, sizeof state)) = state; };
      if (s.maximized) add(XDG_TOPLEVEL_STATE_MAXIMIZED);
      if (active && !minimized) add(XDG_TOPLEVEL_STATE_ACTIVATED);
      if (minimized && wl_resource_get_version(s.toplevel) >= XDG_TOPLEVEL_STATE_SUSPENDED_SINCE_VERSION) add(XDG_TOPLEVEL_STATE_SUSPENDED);
      const int w = s.maximized ? 1920 : width, h = s.maximized ? 1080 : height;
      xdg_toplevel_send_configure(s.toplevel, w, h, &states);
      wl_array_release(&states);
    } else if (s.popup) {
      xdg_popup_send_configure(s.popup, s.place.x, s.place.y, s.place.width, s.place.height);
    }
    xdg_surface_send_configure(s.resource, s.asked = serial());
    s.configured = true;
  }

  void update_keyboard() {
    Surface* const wanted = window && active && !minimized && window->surface->picture.width ? window->surface : nullptr;
    if (wanted == with_keyboard) return;
    if (with_keyboard)
      for (wl_resource* k : keyboards)
        if (wl_resource_get_client(k) == wl_resource_get_client(with_keyboard->resource))
          wl_keyboard_send_leave(k, serial(), with_keyboard->resource);
    with_keyboard = wanted;
    if (!wanted) return;
    for (wl_resource* k : keyboards) enter(k);
  }
  void enter(wl_resource* keyboard) {
    if (!with_keyboard || wl_resource_get_client(keyboard) != wl_resource_get_client(with_keyboard->resource)) return;
    wl_array none;
    wl_array_init(&none);
    wl_keyboard_send_enter(keyboard, serial(), with_keyboard->resource, &none);
    wl_array_release(&none);
    send_modifiers(keyboard);
  }
  void send_modifiers(wl_resource* keyboard) {
    const uint32_t down = xkb_state_serialize_mods(keys, XKB_STATE_MODS_DEPRESSED) | held;
    wl_keyboard_send_modifiers(keyboard, serial(), down, xkb_state_serialize_mods(keys, XKB_STATE_MODS_LATCHED),
                               xkb_state_serialize_mods(keys, XKB_STATE_MODS_LOCKED),
                               xkb_state_serialize_layout(keys, XKB_STATE_LAYOUT_EFFECTIVE));
  }

  // ---- pictures ----

  void commit(Surface& s) {
    s.scale = s.next_scale;
    s.target = s.next_target;
    if (std::exchange(s.attached, false)) {
      s.picture = {};
      if (wl_resource* const buffer = std::exchange(s.next_buffer, nullptr)) {
        wl_list_remove(&s.next_buffer_gone.link);
        if (wl_shm_buffer* const shm = wl_shm_buffer_get(buffer)) copy(shm, s.picture);
        wl_buffer_send_release(buffer);  // it's copied already
      }
    }
    s.frames.insert(s.frames.end(), s.next_frames.begin(), s.next_frames.end());
    s.next_frames.clear();
    if (!s.frames.empty()) run_frames(true);
    if (s.shell && !s.shell->configured && (s.shell->toplevel || s.shell->popup)) return configure(*s.shell);
    if (!s.shell) return;
    s.shell->followed = s.shell->heard;
    update_keyboard();
    update_mouse();
    if (owner->on_picture) owner->on_picture();
  }

  static void copy(wl_shm_buffer* shm, Picture& to) {
    to.width = wl_shm_buffer_get_width(shm);
    to.height = wl_shm_buffer_get_height(shm);
    to.pixels.resize(static_cast<size_t>(to.width) * static_cast<size_t>(to.height));
    const uint32_t opaque = wl_shm_buffer_get_format(shm) == WL_SHM_FORMAT_XRGB8888 ? 0xFF000000 : 0;
    const int stride = wl_shm_buffer_get_stride(shm);
    wl_shm_buffer_begin_access(shm);
    const auto* from = static_cast<const uint8_t*>(wl_shm_buffer_get_data(shm));
    for (int y = 0; y < to.height; ++y) {
      uint32_t* const row = to.pixels.data() + static_cast<size_t>(y) * static_cast<size_t>(to.width);
      std::memcpy(row, from + static_cast<ptrdiff_t>(y) * stride, static_cast<size_t>(to.width) * 4);
      if (opaque)
        for (int x = 0; x < to.width; ++x) row[x] |= opaque;
    }
    wl_shm_buffer_end_access(shm);
  }

  void run_frames(bool run) {
    if (frames_run == run) return;
    frames_run = run;
    itimerspec time{};
    if (run) time.it_interval.tv_nsec = time.it_value.tv_nsec = 1'000'000'000 / 60;
    timerfd_settime(frame_timer, 0, &time, nullptr);
  }
  void frame() {
    uint64_t times = 0;
    [[maybe_unused]] const auto n = read(frame_timer, &times, sizeof times);
    if (minimized) return;  // they get their frames when the window is back
    bool any = false;
    for (Surface* s : surfaces) {
      const auto frames = std::exchange(s->frames, {});
      any = any || !frames.empty();
      for (wl_resource* f : frames) {
        wl_callback_send_done(f, now_ms());
        wl_resource_destroy(f);
      }
    }
    if (!any) run_frames(false);
  }

  // ---- the mouse ----

  Surface* surface_at(double x, double y, double& inside_x, double& inside_y) const {
    const auto hit = [&](const Shell& s, const Rect& r) {
      if (!s.surface->picture.width || x < r.x || y < r.y || x >= r.x + r.width || y >= r.y + r.height) return false;
      const Rect g = geometry(s);
      inside_x = x - r.x + g.x;
      inside_y = y - r.y + g.y;
      return true;
    };
    for (auto it = popups.rbegin(); it != popups.rend(); ++it)
      if (hit(**it, place(**it))) return (*it)->surface;
    if (!window) return nullptr;
    const Rect g = geometry(*window);
    return hit(*window, {0, 0, g.width, g.height}) ? window->surface : nullptr;
  }

  template <class F>
  void each_pointer(const Surface& s, F&& f) {
    for (wl_resource* p : pointers)
      if (wl_resource_get_client(p) == wl_resource_get_client(s.resource)) {
        f(p);
        if (wl_resource_get_version(p) >= WL_POINTER_FRAME_SINCE_VERSION) wl_pointer_send_frame(p);
      }
  }

  bool mouse_is_there = false;
  // Something may have appeared or gone below it.
  void update_mouse() {
    if (!mouse_is_there || buttons_down) return;
    double x = 0, y = 0;
    Surface* const now = surface_at(mouse_x, mouse_y, x, y);
    if (now == under_mouse) return;
    if (under_mouse) each_pointer(*under_mouse, [&](wl_resource* p) { wl_pointer_send_leave(p, serial(), under_mouse->resource); });
    under_mouse = now;
    if (now)
      each_pointer(*now, [&](wl_resource* p) {
        wl_pointer_send_enter(p, serial(), now->resource, wl_fixed_from_double(x), wl_fixed_from_double(y));
      });
  }

  // ---- things that end ----

  void forget(Surface& s) {
    if (under_mouse == &s) under_mouse = nullptr;
    if (with_keyboard == &s) with_keyboard = nullptr;
    if (s.next_buffer) wl_list_remove(&s.next_buffer_gone.link);
    for (wl_resource* f : s.next_frames) wl_resource_destroy(f);
    for (wl_resource* f : s.frames) wl_resource_destroy(f);
    if (s.viewport) wl_resource_set_user_data(s.viewport, nullptr);
    if (s.shell) s.shell->surface = nullptr;
    surfaces.remove(&s);
  }
  void forget(Shell& s) {
    if (window == &s) window = nullptr;
    std::erase(popups, &s);
    for (Shell* p : popups)
      if (p->parent == &s) p->parent = nullptr;
    if (s.surface) s.surface->shell = nullptr;
  }
};

namespace {

// ---- wl_surface -----------------------------------------------------------------------------------------------------

const struct wl_surface_interface kSurface = {
    .destroy = destroy,
    .attach =
        [](wl_client*, wl_resource* resource, wl_resource* buffer, int32_t, int32_t) {
          Surface& s = *data<Surface>(resource);
          if (s.next_buffer) wl_list_remove(&s.next_buffer_gone.link);
          s.next_buffer = buffer;
          s.attached = true;
          if (!buffer) return;
          s.next_buffer_gone.notify = [](wl_listener* listener, void*) {
            Surface* const owner = wl_container_of(listener, owner, next_buffer_gone);
            owner->next_buffer = nullptr;
            wl_list_remove(&listener->link);
          };
          wl_resource_add_destroy_listener(buffer, &s.next_buffer_gone);
        },
    .damage = [](wl_client*, wl_resource*, int32_t, int32_t, int32_t, int32_t) {},
    .frame =
        [](wl_client* client, wl_resource* resource, uint32_t id) {
          wl_resource* const frame = wl_resource_create(client, &wl_callback_interface, 1, id);
          wl_resource_set_implementation(frame, nullptr, nullptr, nullptr);
          data<Surface>(resource)->next_frames.push_back(frame);
        },
    .set_opaque_region = [](wl_client*, wl_resource*, wl_resource*) {},
    .set_input_region = [](wl_client*, wl_resource*, wl_resource*) {},
    .commit = [](wl_client*, wl_resource* resource) { data<Surface>(resource)->display->commit(*data<Surface>(resource)); },
    .set_buffer_transform = [](wl_client*, wl_resource*, int32_t) {},
    .set_buffer_scale = [](wl_client*, wl_resource* resource, int32_t scale) { data<Surface>(resource)->next_scale = std::max(1, scale); },
    .damage_buffer = [](wl_client*, wl_resource*, int32_t, int32_t, int32_t, int32_t) {},
    .offset = [](wl_client*, wl_resource*, int32_t, int32_t) {},
};

const struct wl_region_interface kRegion = {
    .destroy = destroy,
    .add = [](wl_client*, wl_resource*, int32_t, int32_t, int32_t, int32_t) {},
    .subtract = [](wl_client*, wl_resource*, int32_t, int32_t, int32_t, int32_t) {},
};

const struct wl_compositor_interface kCompositor = {
    .create_surface =
        [](wl_client* client, wl_resource* resource, uint32_t id) {
          auto* const s = new Surface;
          s->display = data<Impl>(resource);
          s->resource = wl_resource_create(client, &wl_surface_interface, wl_resource_get_version(resource), id);
          s->display->surfaces.push_back(s);
          wl_resource_set_implementation(s->resource, &kSurface, s, [](wl_resource* r) {
            Surface* const gone = data<Surface>(r);
            gone->display->forget(*gone);
            delete gone;
          });
          if (wl_resource_get_version(s->resource) >= WL_SURFACE_PREFERRED_BUFFER_SCALE_SINCE_VERSION)
            wl_surface_send_preferred_buffer_scale(s->resource, static_cast<int>(std::ceil(s->display->scale)));
        },
    .create_region =
        [](wl_client* client, wl_resource*, uint32_t id) {
          wl_resource_set_implementation(wl_resource_create(client, &wl_region_interface, 1, id), &kRegion, nullptr, nullptr);
        },
};

// GTK uses these only for pictures in graphics memory. They are never shown here.
const struct wl_subsurface_interface kSubsurface = {
    .destroy = destroy,
    .set_position = [](wl_client*, wl_resource*, int32_t, int32_t) {},
    .place_above = [](wl_client*, wl_resource*, wl_resource*) {},
    .place_below = [](wl_client*, wl_resource*, wl_resource*) {},
    .set_sync = [](wl_client*, wl_resource*) {},
    .set_desync = [](wl_client*, wl_resource*) {},
};
const struct wl_subcompositor_interface kSubcompositor = {
    .destroy = destroy,
    .get_subsurface =
        [](wl_client* client, wl_resource*, uint32_t id, wl_resource*, wl_resource*) {
          wl_resource_set_implementation(wl_resource_create(client, &wl_subsurface_interface, 1, id), &kSubsurface, nullptr, nullptr);
        },
};

// ---- scales like 1.5: the picture is bigger than its place on the screen ---------------------------------------------

const struct wp_viewport_interface kViewport = {
    .destroy = destroy,
    .set_source = [](wl_client*, wl_resource*, wl_fixed_t, wl_fixed_t, wl_fixed_t, wl_fixed_t) {},
    .set_destination =
        [](wl_client*, wl_resource* r, int32_t w, int32_t h) {
          if (Surface* const s = data<Surface>(r)) s->next_target = {0, 0, std::max(0, w), std::max(0, h)};
        },
};
const struct wp_viewporter_interface kViewporter = {
    .destroy = destroy,
    .get_viewport =
        [](wl_client* client, wl_resource*, uint32_t id, wl_resource* surface) {
          wl_resource* const v = wl_resource_create(client, &wp_viewport_interface, 1, id);
          Surface* const s = data<Surface>(surface);
          wl_resource_set_implementation(v, &kViewport, s, [](wl_resource* r) {
            if (Surface* const owner = data<Surface>(r)) owner->viewport = nullptr;
          });
          s->viewport = v;
        },
};
const struct wp_fractional_scale_v1_interface kFractionalScale = {.destroy = destroy};
const struct wp_fractional_scale_manager_v1_interface kFractionalScaleManager = {
    .destroy = destroy,
    .get_fractional_scale =
        [](wl_client* client, wl_resource*, uint32_t id, wl_resource* surface) {
          wl_resource* const f = wl_resource_create(client, &wp_fractional_scale_v1_interface, 1, id);
          wl_resource_set_implementation(f, &kFractionalScale, nullptr, nullptr);
          wp_fractional_scale_v1_send_preferred_scale(f, static_cast<uint32_t>(std::lround(data<Surface>(surface)->display->scale * 120)));
        },
};

// ---- windows and popups ---------------------------------------------------------------------------------------------

const struct xdg_positioner_interface kPositioner = {
    .destroy = destroy,
    .set_size = [](wl_client*, wl_resource* r, int32_t w, int32_t h) { data<Positioner>(r)->width = w, data<Positioner>(r)->height = h; },
    .set_anchor_rect =
        [](wl_client*, wl_resource* r, int32_t x, int32_t y, int32_t w, int32_t h) { data<Positioner>(r)->anchor_rect = {x, y, w, h}; },
    .set_anchor = [](wl_client*, wl_resource* r, uint32_t anchor) { data<Positioner>(r)->anchor = anchor; },
    .set_gravity = [](wl_client*, wl_resource* r, uint32_t gravity) { data<Positioner>(r)->gravity = gravity; },
    .set_constraint_adjustment = [](wl_client*, wl_resource*, uint32_t) {},
    .set_offset = [](wl_client*, wl_resource* r, int32_t x, int32_t y) { data<Positioner>(r)->dx = x, data<Positioner>(r)->dy = y; },
    .set_reactive = [](wl_client*, wl_resource*) {},
    .set_parent_size = [](wl_client*, wl_resource*, int32_t, int32_t) {},
    .set_parent_configure = [](wl_client*, wl_resource*, uint32_t) {},
};

Rect place_popup(const Positioner& p) {
  // Both enums have the same values: 1 top, 2 bottom, 3 left, 4 right, 5 top left, 6 bottom left, 7 top right, 8 bottom right
  const auto side = [](uint32_t v) {
    const int x = v == 3 || v == 5 || v == 6 ? -1 : v == 4 || v == 7 || v == 8 ? 1 : 0;
    const int y = v == 1 || v == 5 || v == 7 ? -1 : v == 2 || v == 6 || v == 8 ? 1 : 0;
    return std::pair(x, y);
  };
  const auto [ax, ay] = side(p.anchor);
  const auto [gx, gy] = side(p.gravity);
  const Rect& a = p.anchor_rect;
  const int x = a.x + (ax + 1) * a.width / 2, y = a.y + (ay + 1) * a.height / 2;
  return {x + (gx - 1) * p.width / 2 + p.dx, y + (gy - 1) * p.height / 2 + p.dy, p.width, p.height};
}

const struct xdg_popup_interface kPopup = {
    .destroy = destroy,
    .grab = [](wl_client*, wl_resource*, wl_resource*, uint32_t) {},
    .reposition =
        [](wl_client*, wl_resource* r, wl_resource* positioner, uint32_t token) {
          Shell* const s = data<Shell>(r);
          if (!s) return;
          s->place = place_popup(*data<Positioner>(positioner));
          xdg_popup_send_repositioned(r, token);
          if (s->surface) s->surface->display->configure(*s);
        },
};

void set_maximized(wl_resource* r, bool maximized) {
  Shell* const s = data<Shell>(r);
  if (!s || !s->surface) return;
  s->maximized = maximized;
  s->surface->display->configure(*s);
}

const struct xdg_toplevel_interface kToplevel = {
    .destroy = destroy,
    .set_parent = [](wl_client*, wl_resource*, wl_resource*) {},
    .set_title = [](wl_client*, wl_resource*, const char*) {},
    .set_app_id = [](wl_client*, wl_resource*, const char*) {},
    .show_window_menu = [](wl_client*, wl_resource*, wl_resource*, uint32_t, int32_t, int32_t) {},
    .move =
        [](wl_client*, wl_resource* r, wl_resource*, uint32_t) {
          if (Shell* const s = data<Shell>(r); s && s->surface) s->surface->display->moves++;
        },
    .resize = [](wl_client*, wl_resource*, wl_resource*, uint32_t, uint32_t) {},
    .set_max_size = [](wl_client*, wl_resource*, int32_t, int32_t) {},
    .set_min_size = [](wl_client*, wl_resource*, int32_t, int32_t) {},
    .set_maximized = [](wl_client*, wl_resource* r) { set_maximized(r, true); },
    .unset_maximized = [](wl_client*, wl_resource* r) { set_maximized(r, false); },
    .set_fullscreen = [](wl_client*, wl_resource* r, wl_resource*) { set_maximized(r, true); },
    .unset_fullscreen = [](wl_client*, wl_resource* r) { set_maximized(r, false); },
    .set_minimized = [](wl_client*, wl_resource*) {},
};

const struct xdg_surface_interface kXdgSurface = {
    .destroy = destroy,
    .get_toplevel =
        [](wl_client* client, wl_resource* r, uint32_t id) {
          Shell* const s = data<Shell>(r);
          s->toplevel = wl_resource_create(client, &xdg_toplevel_interface, wl_resource_get_version(r), id);
          wl_resource_set_implementation(s->toplevel, &kToplevel, s, [](wl_resource* gone) {
            if (Shell* const shell = data<Shell>(gone)) shell->toplevel = nullptr;
          });
          if (Impl* const d = s->surface->display; !d->window) d->window = s;  // the first one is the one that counts
        },
    .get_popup =
        [](wl_client* client, wl_resource* r, uint32_t id, wl_resource* parent, wl_resource* positioner) {
          Shell* const s = data<Shell>(r);
          s->popup = wl_resource_create(client, &xdg_popup_interface, wl_resource_get_version(r), id);
          s->parent = parent ? data<Shell>(parent) : nullptr;
          s->place = place_popup(*data<Positioner>(positioner));
          s->surface->display->popups.push_back(s);
          wl_resource_set_implementation(s->popup, &kPopup, s, [](wl_resource* gone) {
            Shell* const shell = data<Shell>(gone);
            if (!shell) return;
            shell->popup = nullptr;
            if (shell->surface) {
              Impl* const d = shell->surface->display;
              std::erase(d->popups, shell);
              shell->surface->picture = {};
              d->update_mouse();
            }
          });
        },
    .set_window_geometry =
        [](wl_client*, wl_resource* r, int32_t x, int32_t y, int32_t w, int32_t h) { data<Shell>(r)->geometry = Rect{x, y, w, h}; },
    .ack_configure = [](wl_client*, wl_resource* r, uint32_t serial) { data<Shell>(r)->heard = serial; },
};

const struct xdg_wm_base_interface kWmBase = {
    .destroy = destroy,
    .create_positioner =
        [](wl_client* client, wl_resource* base, uint32_t id) {
          wl_resource_set_implementation(wl_resource_create(client, &xdg_positioner_interface, wl_resource_get_version(base), id),
                                         &kPositioner, new Positioner,
                                         [](wl_resource* r) { delete data<Positioner>(r); });
        },
    .get_xdg_surface =
        [](wl_client* client, wl_resource* base, uint32_t id, wl_resource* surface) {
          auto* const s = new Shell;
          s->surface = data<Surface>(surface);
          s->surface->shell = s;
          s->resource = wl_resource_create(client, &xdg_surface_interface, wl_resource_get_version(base), id);
          wl_resource_set_implementation(s->resource, &kXdgSurface, s, [](wl_resource* r) {
            Shell* const gone = data<Shell>(r);
            if (gone->toplevel) wl_resource_set_user_data(gone->toplevel, nullptr);
            if (gone->popup) wl_resource_set_user_data(gone->popup, nullptr);
            if (gone->surface) gone->surface->display->forget(*gone);
            delete gone;
          });
        },
    .pong = [](wl_client*, wl_resource*, uint32_t) {},
};

// ---- mouse and keyboard ---------------------------------------------------------------------------------------------

const struct wl_pointer_interface kPointer = {
    .set_cursor = [](wl_client*, wl_resource*, uint32_t, wl_resource*, int32_t, int32_t) {},
    .release = destroy,
};
const struct wl_keyboard_interface kKeyboard = {.release = destroy};
const struct wl_touch_interface kTouch = {.release = destroy};

void send_keymap(Impl& d, wl_resource* keyboard) {
  char* const text = xkb_keymap_get_as_string(d.keymap, XKB_KEYMAP_FORMAT_TEXT_V1);
  const size_t size = std::strlen(text) + 1;
  const int fd = memfd_create("keymap", MFD_CLOEXEC);
  if (fd >= 0 && write(fd, text, size) == static_cast<ssize_t>(size))
    wl_keyboard_send_keymap(keyboard, WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1, fd, static_cast<uint32_t>(size));
  if (fd >= 0) close(fd);
  std::free(text);
}

const struct wl_seat_interface kSeat = {
    .get_pointer =
        [](wl_client* client, wl_resource* seat, uint32_t id) {
          Impl& d = *data<Impl>(seat);
          wl_resource* const p = wl_resource_create(client, &wl_pointer_interface, wl_resource_get_version(seat), id);
          wl_resource_set_implementation(p, &kPointer, &d, [](wl_resource* r) { std::erase(data<Impl>(r)->pointers, r); });
          d.pointers.push_back(p);
        },
    .get_keyboard =
        [](wl_client* client, wl_resource* seat, uint32_t id) {
          Impl& d = *data<Impl>(seat);
          wl_resource* const k = wl_resource_create(client, &wl_keyboard_interface, wl_resource_get_version(seat), id);
          wl_resource_set_implementation(k, &kKeyboard, &d, [](wl_resource* r) { std::erase(data<Impl>(r)->keyboards, r); });
          d.keyboards.push_back(k);
          send_keymap(d, k);
          if (wl_resource_get_version(k) >= WL_KEYBOARD_REPEAT_INFO_SINCE_VERSION) wl_keyboard_send_repeat_info(k, 0, 0);
          d.enter(k);
        },
    .get_touch =
        [](wl_client* client, wl_resource* seat, uint32_t id) {
          wl_resource_set_implementation(wl_resource_create(client, &wl_touch_interface, wl_resource_get_version(seat), id), &kTouch,
                                         nullptr, nullptr);
        },
    .release = destroy,
};

// ---- the clipboard: GTK wants the object, but pastes its own copies without it ----------------------------------------

const struct wl_data_source_interface kDataSource = {
    .offer = [](wl_client*, wl_resource*, const char*) {},
    .destroy = destroy,
    .set_actions = [](wl_client*, wl_resource*, uint32_t) {},
};
const struct wl_data_device_interface kDataDevice = {
    .start_drag = [](wl_client*, wl_resource*, wl_resource*, wl_resource*, wl_resource*, uint32_t) {},
    .set_selection = [](wl_client*, wl_resource*, wl_resource*, uint32_t) {},
    .release = destroy,
};
const struct wl_data_device_manager_interface kDataDeviceManager = {
    .create_data_source =
        [](wl_client* client, wl_resource* r, uint32_t id) {
          wl_resource_set_implementation(wl_resource_create(client, &wl_data_source_interface, wl_resource_get_version(r), id),
                                         &kDataSource, nullptr, nullptr);
        },
    .get_data_device =
        [](wl_client* client, wl_resource* r, uint32_t id, wl_resource*) {
          wl_resource_set_implementation(wl_resource_create(client, &wl_data_device_interface, wl_resource_get_version(r), id),
                                         &kDataDevice, nullptr, nullptr);
        },
};

const struct wl_output_interface kOutput = {.release = destroy};

}  // namespace

// ---- the display ----------------------------------------------------------------------------------------------------

Display::Display() : impl_(std::make_unique<Impl>()) {
  Impl& d = *impl_;
  d.owner = this;
  d.display = wl_display_create();
  d.loop = wl_display_get_event_loop(d.display);
  wl_display_init_shm(d.display);

  d.xkb = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
  xkb_rule_names us{};
  us.layout = "us";
  d.keymap = xkb_keymap_new_from_names(d.xkb, &us, XKB_KEYMAP_COMPILE_NO_FLAGS);
  d.keys = xkb_state_new(d.keymap);

  const auto offer = [&](const wl_interface* interface, int version, wl_global_bind_func_t bind) {
    wl_global_create(d.display, interface, version, &d, bind);
  };
  offer(&wl_compositor_interface, 6, [](wl_client* c, void* self, uint32_t version, uint32_t id) {
    wl_resource_set_implementation(wl_resource_create(c, &wl_compositor_interface, static_cast<int>(version), id), &kCompositor, self,
                                   nullptr);
  });
  offer(&wl_subcompositor_interface, 1, [](wl_client* c, void* self, uint32_t version, uint32_t id) {
    wl_resource_set_implementation(wl_resource_create(c, &wl_subcompositor_interface, static_cast<int>(version), id), &kSubcompositor,
                                   self, nullptr);
  });
  offer(&wl_data_device_manager_interface, 3, [](wl_client* c, void* self, uint32_t version, uint32_t id) {
    wl_resource_set_implementation(wl_resource_create(c, &wl_data_device_manager_interface, static_cast<int>(version), id),
                                   &kDataDeviceManager, self, nullptr);
  });
  offer(&xdg_wm_base_interface, 6, [](wl_client* c, void* self, uint32_t version, uint32_t id) {
    wl_resource_set_implementation(wl_resource_create(c, &xdg_wm_base_interface, static_cast<int>(version), id), &kWmBase, self, nullptr);
  });
  offer(&wp_viewporter_interface, 1, [](wl_client* c, void* self, uint32_t version, uint32_t id) {
    wl_resource_set_implementation(wl_resource_create(c, &wp_viewporter_interface, static_cast<int>(version), id), &kViewporter, self,
                                   nullptr);
  });
  offer(&wp_fractional_scale_manager_v1_interface, 1, [](wl_client* c, void* self, uint32_t version, uint32_t id) {
    wl_resource_set_implementation(wl_resource_create(c, &wp_fractional_scale_manager_v1_interface, static_cast<int>(version), id),
                                   &kFractionalScaleManager, self, nullptr);
  });
  offer(&wl_output_interface, 4, [](wl_client* c, void* self, uint32_t version, uint32_t id) {
    wl_resource* const o = wl_resource_create(c, &wl_output_interface, static_cast<int>(version), id);
    wl_resource_set_implementation(o, &kOutput, self, nullptr);
    const int scale = static_cast<int>(std::ceil(static_cast<Impl*>(self)->scale));
    wl_output_send_geometry(o, 0, 0, 520, 290, WL_OUTPUT_SUBPIXEL_NONE, "Diastole", "nobody sees it", WL_OUTPUT_TRANSFORM_NORMAL);
    wl_output_send_mode(o, WL_OUTPUT_MODE_CURRENT | WL_OUTPUT_MODE_PREFERRED, 1920 * scale, 1080 * scale, 60000);
    if (version >= WL_OUTPUT_SCALE_SINCE_VERSION) wl_output_send_scale(o, scale);
    if (version >= WL_OUTPUT_NAME_SINCE_VERSION) wl_output_send_name(o, "dia-1");
    if (version >= WL_OUTPUT_DONE_SINCE_VERSION) wl_output_send_done(o);
  });
  offer(&wl_seat_interface, 7, [](wl_client* c, void* self, uint32_t version, uint32_t id) {
    wl_resource* const s = wl_resource_create(c, &wl_seat_interface, static_cast<int>(version), id);
    wl_resource_set_implementation(s, &kSeat, self, nullptr);
    if (version >= WL_SEAT_NAME_SINCE_VERSION) wl_seat_send_name(s, "seat0");
    wl_seat_send_capabilities(s, WL_SEAT_CAPABILITY_POINTER | WL_SEAT_CAPABILITY_KEYBOARD);
  });

  d.tasks_event = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
  watch(d.tasks_event, [&d] {
    uint64_t count = 0;
    [[maybe_unused]] const auto n = read(d.tasks_event, &count, sizeof count);
    std::vector<std::function<void()>> tasks;
    {
      std::lock_guard lock(d.tasks_mutex);
      tasks.swap(d.tasks);
    }
    for (const auto& t : tasks) t();
  });
  d.frame_timer = timerfd_create(CLOCK_MONOTONIC, TFD_CLOEXEC | TFD_NONBLOCK);
  watch(d.frame_timer, [&d] { d.frame(); });
}

Display::~Display() {
  Impl& d = *impl_;
  on_picture = nullptr;
  wl_display_destroy_clients(d.display);
  wl_display_destroy(d.display);
  close(d.tasks_event);
  close(d.frame_timer);
  xkb_state_unref(d.keys);
  xkb_keymap_unref(d.keymap);
  xkb_context_unref(d.xkb);
}

int Display::connect() {
  int ends[2];
  if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, ends) != 0) return -1;
  if (!wl_client_create(impl_->display, ends[0])) return -1;
  return ends[1];
}

std::string Display::listen() {
  const char* const name = wl_display_add_socket_auto(impl_->display);
  return name ? name : "";
}

void Display::run() { wl_display_run(impl_->display); }
void Display::quit() { wl_display_terminate(impl_->display); }

void Display::post(std::function<void()> task) {
  {
    std::lock_guard lock(impl_->tasks_mutex);
    impl_->tasks.push_back(std::move(task));
  }
  const uint64_t one = 1;
  [[maybe_unused]] const auto n = write(impl_->tasks_event, &one, sizeof one);
}

void Display::watch(int fd, std::function<void()> ready) {
  impl_->watches.push_back(std::move(ready));
  wl_event_loop_add_fd(
      impl_->loop, fd, WL_EVENT_READABLE,
      [](int, uint32_t, void* data) {
        (*static_cast<std::function<void()>*>(data))();
        return 0;
      },
      &impl_->watches.back());
}

void Display::set_size(int width, int height) {
  impl_->width = width;
  impl_->height = height;
  if (impl_->window && impl_->window->configured && impl_->window->toplevel) impl_->configure(*impl_->window);
}
void Display::set_scale(double scale) { impl_->scale = scale; }

Picture Display::picture() const {
  const Impl& d = *impl_;
  if (!d.window || !d.window->surface || !d.window->surface->picture.width) return {};
  const Rect g = d.geometry(*d.window);
  const double scale = d.window->surface->density();
  const auto physical = [scale](int units) { return static_cast<int>(std::lround(units * scale)); };
  Picture out{physical(g.width), physical(g.height), {}};
  out.pixels.assign(static_cast<size_t>(out.width) * static_cast<size_t>(out.height), 0xFF000000);
  const auto draw = [&](const Shell& s, int left, int top) {  // where its geometry begins
    const Picture& from = s.surface->picture;
    const Rect inner = d.geometry(s);
    const int x0 = physical(left - inner.x), y0 = physical(top - inner.y);
    for (int y = std::max(0, -y0); y < from.height && y + y0 < out.height; ++y)
      for (int x = std::max(0, -x0); x < from.width && x + x0 < out.width; ++x) {
        const uint32_t above = from.pixels[static_cast<size_t>(y) * static_cast<size_t>(from.width) + static_cast<size_t>(x)];
        uint32_t& below = out.pixels[static_cast<size_t>(y + y0) * static_cast<size_t>(out.width) + static_cast<size_t>(x + x0)];
        const uint32_t rest = 255 - (above >> 24);
        if (rest == 0) {
          below = above;
          continue;
        }
        uint32_t mixed = 0xFF000000;  // the colours are multiplied with alpha already
        for (int shift = 0; shift < 24; shift += 8)
          mixed |= std::min(255u, (above >> shift & 255) + (below >> shift & 255) * rest / 255) << shift;
        below = mixed;
      }
  };
  draw(*d.window, 0, 0);
  for (const Shell* p : d.popups) {
    const Rect r = d.place(*p);
    if (p->surface && p->surface->picture.width) draw(*p, r.x, r.y);
  }
  return out;
}

void Display::move_mouse(double x, double y) {
  Impl& d = *impl_;
  d.mouse_is_there = true;
  d.mouse_x = x;
  d.mouse_y = y;
  Surface* const before = d.under_mouse;
  d.update_mouse();
  double inside_x = 0, inside_y = 0;
  Surface* target = d.surface_at(x, y, inside_x, inside_y);
  if (d.buttons_down && d.under_mouse && target != d.under_mouse) {  // it holds on to where the button went down
    target = d.under_mouse;
    const Rect g = target->shell ? d.geometry(*target->shell) : Rect{};
    const Rect r = target->shell && target->shell->popup ? d.place(*target->shell) : Rect{};
    inside_x = x - r.x + g.x;
    inside_y = y - r.y + g.y;
  }
  if (!target || target != d.under_mouse || before != d.under_mouse) return;  // entering has told the place already
  d.each_pointer(*target, [&](wl_resource* p) {
    wl_pointer_send_motion(p, now_ms(), wl_fixed_from_double(inside_x), wl_fixed_from_double(inside_y));
  });
}

void Display::press_button(uint32_t button, bool down) {
  Impl& d = *impl_;
  if (down && !d.popups.empty() && d.under_mouse && !(d.under_mouse->shell && d.under_mouse->shell->popup)) {
    for (auto it = d.popups.rbegin(); it != d.popups.rend(); ++it)
      xdg_popup_send_popup_done((*it)->popup);  // a click elsewhere closes them
  }
  d.buttons_down += down ? 1 : -1;
  if (d.under_mouse) d.each_pointer(*d.under_mouse, [&](wl_resource* p) { wl_pointer_send_button(p, d.serial(), now_ms(), button, down); });
  if (!down) d.update_mouse();
}

void Display::turn_wheel(double dx, double dy) {
  Impl& d = *impl_;
  if (!d.under_mouse) return;
  d.each_pointer(*d.under_mouse, [&](wl_resource* p) {
    wl_pointer_send_axis_source(p, WL_POINTER_AXIS_SOURCE_CONTINUOUS);  // exact distances, instead of notches
    if (dy != 0) wl_pointer_send_axis(p, now_ms(), WL_POINTER_AXIS_VERTICAL_SCROLL, wl_fixed_from_double(dy));
    if (dx != 0) wl_pointer_send_axis(p, now_ms(), WL_POINTER_AXIS_HORIZONTAL_SCROLL, wl_fixed_from_double(dx));
  });
}

void Display::press_key(uint32_t key, bool down) {
  Impl& d = *impl_;
  const auto held = std::find(d.keys_down.begin(), d.keys_down.end(), key);
  if ((held != d.keys_down.end()) == down) return;
  if (down) d.keys_down.push_back(key);
  else d.keys_down.erase(held);
  const bool modifiers = xkb_state_update_key(d.keys, key + 8, down ? XKB_KEY_DOWN : XKB_KEY_UP) & XKB_STATE_MODS_EFFECTIVE;
  if (!d.with_keyboard) return;
  for (wl_resource* k : d.keyboards) {
    if (wl_resource_get_client(k) != wl_resource_get_client(d.with_keyboard->resource)) continue;
    wl_keyboard_send_key(k, d.serial(), now_ms(), key, down);
    if (modifiers) d.send_modifiers(k);
  }
}

void Display::hold(uint32_t modifiers) {
  Impl& d = *impl_;
  uint32_t held = 0;
  const auto add = [&](Modifier m, const char* name) {
    if (modifiers & m) held |= 1u << xkb_keymap_mod_get_index(d.keymap, name);
  };
  add(kShift, XKB_MOD_NAME_SHIFT);
  add(kControl, XKB_MOD_NAME_CTRL);
  add(kAlt, XKB_MOD_NAME_ALT);
  add(kMeta, XKB_MOD_NAME_LOGO);
  if (std::exchange(d.held, held) == held || !d.with_keyboard) return;
  for (wl_resource* k : d.keyboards)
    if (wl_resource_get_client(k) == wl_resource_get_client(d.with_keyboard->resource)) d.send_modifiers(k);
}

void Display::set_active(bool active) {
  impl_->active = active;
  if (impl_->window && impl_->window->toplevel) impl_->configure(*impl_->window);
  impl_->update_keyboard();
}

void Display::set_minimized(bool minimized) {
  impl_->minimized = minimized;
  if (impl_->window && impl_->window->toplevel) impl_->configure(*impl_->window);
  impl_->update_keyboard();
}

bool Display::has_window() const { return impl_->window && impl_->window->surface && impl_->window->surface->picture.width; }
bool Display::is_maximized() const { return impl_->window && impl_->window->maximized; }
bool Display::has_followed() const { return impl_->window && impl_->window->followed == impl_->window->asked; }
int Display::moves() const { return impl_->moves; }
bool Display::is_minimized() const { return impl_->minimized; }

void Display::close_window() {
  if (impl_->window && impl_->window->toplevel) xdg_toplevel_send_close(impl_->window->toplevel);
}

}  // namespace dia::display
