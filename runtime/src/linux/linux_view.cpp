#include "linux_view.h"

#include <algorithm>
#include <utility>

#include "processes.h"
#include "wake_up.h"

namespace dia {

bool View::check_parent(void* parent, std::string& error) {
  if (!gtk_is_initialized()) error = "GTK isn't ready: call gtk_init() or start your GtkApplication first";
  else if (!parent) error = "parent is missing: it has to be a GtkWidget of GTK 4";
  else if (!GTK_IS_WIDGET(parent)) error = "parent isn't a GtkWidget";
  else return true;
  return false;
}

std::shared_ptr<View> View::open(Config config, std::string& error) {
  const auto view = std::make_shared<gtk::LinuxView>(std::move(config));
  return view->open(error) ? view : nullptr;
}

namespace gtk {

namespace {

// GTK has no common way to give a container a child. This covers those that make sense, and every widget with exactly one
// child: windows, frames, Adwaita's bins...
bool put_into(GtkWidget* parent, GtkWidget* child, std::function<void()>& undo, std::string& error) {
  if (GTK_IS_BOX(parent)) {
    gtk_box_append(GTK_BOX(parent), child);
    undo = [=] { gtk_box_remove(GTK_BOX(parent), child); };
    return true;
  }
  if (GTK_IS_OVERLAY(parent)) {
    gtk_overlay_add_overlay(GTK_OVERLAY(parent), child);
    undo = [=] { gtk_overlay_remove_overlay(GTK_OVERLAY(parent), child); };
    return true;
  }
  if (GTK_IS_FIXED(parent)) {
    gtk_fixed_put(GTK_FIXED(parent), child, 0, 0);
    undo = [=] { gtk_fixed_remove(GTK_FIXED(parent), child); };
    return true;
  }
  const GParamSpec* const property = g_object_class_find_property(G_OBJECT_GET_CLASS(parent), "child");
  if (!property || !(property->flags & G_PARAM_WRITABLE) || !g_type_is_a(property->value_type, GTK_TYPE_WIDGET)) {
    error = std::string("a view can't be put into a ") + G_OBJECT_TYPE_NAME(parent) +
            ". It works with windows, boxes, overlays and everything with a \"child\"";
    return false;
  }
  GtkWidget* taken = nullptr;
  g_object_get(parent, "child", &taken, nullptr);
  if (taken) {
    g_object_unref(taken);
    error = std::string("the ") + G_OBJECT_TYPE_NAME(parent) + " has a child already";
    return false;
  }
  g_object_set(parent, "child", child, nullptr);
  undo = [=] { g_object_set(parent, "child", nullptr, nullptr); };
  return true;
}

}  // namespace

// ---- opening and closing --------------------------------------------------------------------------------------------

LinuxView::LinuxView(Config config) : View(std::move(config)) {}

LinuxView::~LinuxView() { close(); }

bool LinuxView::open(std::string& error) {
  holder_ = new_holder(*this, config_.background);
  if (!put_into(parent(), holder_, take_out_, error)) {
    forget_client(holder_);
    g_object_ref_sink(holder_);
    g_object_unref(std::exchange(holder_, nullptr));
    return false;
  }
  tasks_ = new_wake_up(
      [](void* self) {
        const auto alive = static_cast<LinuxView*>(self)->shared_from_this();  // an event handler may close it
        static_cast<LinuxView*>(self)->run_tasks();
      },
      this);
  timer_ = new_wake_up([](void* self) { static_cast<LinuxView*>(self)->time_is_up(); }, this);
  begin();
  return true;
}

void LinuxView::holder_gone() {
  const auto alive = shared_from_this();
  watch_keys(nullptr);
  close();
  holder_ = nullptr;
}

void LinuxView::end_platform() {
  watch_keys(nullptr);
  for (GSource** const source : {&tasks_, &timer_}) {
    if (!*source) continue;
    g_source_destroy(*source);
    g_source_unref(std::exchange(*source, nullptr));
  }
  browser_.reset();
  if (!holder_ || !gtk_widget_get_parent(holder_)) return;
  forget_client(holder_);
  // If GTK is taking the parent apart right now, it does this itself.
  if (!gtk_widget_in_destruction(holder_) && !gtk_widget_in_destruction(gtk_widget_get_parent(holder_))) take_out_();
  holder_ = nullptr;
}

// ---- the widget -----------------------------------------------------------------------------------------------------

void LinuxView::holder_allocated(int width, int height) {
  if (!fills_parent_) return;
  in_layout_ = true;
  View::set_bounds({0, 0, width, height});
  in_layout_ = false;
}

void LinuxView::place_container(const Bounds& bounds) {
  place_ = {bounds.x, bounds.y, std::max(0, bounds.width), std::max(0, bounds.height)};
  if (in_layout_) return;
  fills_parent_ = false;
  if (holder_) gtk_widget_queue_allocate(holder_);
}

bool LinuxView::is_in_view(GtkWidget* child) const {
  return std::any_of(surfaces().begin(), surfaces().end(), [child](const ViewSurface* s) {
    const auto* const surface = static_cast<const WebSurface*>(s);
    return surface->widget() == child && surface->in_view();
  });
}

void LinuxView::show_container(bool visible) {
  if (holder_) gtk_widget_set_visible(holder_, visible);
}

std::string LinuxView::window_title() {
  GtkRoot* const root = holder_ ? gtk_widget_get_root(holder_) : nullptr;
  const char* const title = root && GTK_IS_WINDOW(root) ? gtk_window_get_title(GTK_WINDOW(root)) : nullptr;
  return title ? title : "";
}

// The window gets every key before its widgets do. So this works wherever the focus is, and even if the page is stuck.
void LinuxView::watch_keys(GtkRoot* root) {
  if (GtkEventController* const old = std::exchange(keys_, nullptr)) {
    g_signal_handlers_disconnect_by_data(old, this);
    if (GtkWidget* const window = gtk_event_controller_get_widget(old)) gtk_widget_remove_controller(window, old);
    g_object_unref(old);
  }
  if (!root) return;
  keys_ = GTK_EVENT_CONTROLLER(g_object_ref_sink(gtk_event_controller_key_new()));
  gtk_event_controller_set_propagation_phase(keys_, GTK_PHASE_CAPTURE);
  g_signal_connect(keys_, "key-pressed",
                   G_CALLBACK(+[](GtkEventControllerKey*, guint key, guint, GdkModifierType modifiers, gpointer self) -> gboolean {
                     return static_cast<LinuxView*>(self)->on_key(key, modifiers, true);
                   }),
                   this);
  g_signal_connect(keys_, "key-released",
                   G_CALLBACK(+[](GtkEventControllerKey*, guint key, guint, GdkModifierType modifiers, gpointer self) {
                     static_cast<LinuxView*>(self)->on_key(key, modifiers, false);
                   }),
                   this);
  gtk_widget_add_controller(GTK_WIDGET(root), GTK_EVENT_CONTROLLER(g_object_ref(keys_)));
}

gboolean LinuxView::on_key(guint key, GdkModifierType modifiers, bool down) {
  if (key != GDK_KEY_F12) return FALSE;
  const bool was_down = std::exchange(rescue_key_is_down_, down);
  const int all = GDK_CONTROL_MASK | GDK_SHIFT_MASK | GDK_ALT_MASK | GDK_SUPER_MASK;
  if (!down || (modifiers & all) != (GDK_CONTROL_MASK | GDK_SHIFT_MASK)) return FALSE;
  if (!was_down) rescue_key_pressed();  // or it repeats
  return TRUE;
}

// ---- the message loop -----------------------------------------------------------------------------------------------

void LinuxView::wake_loop() {
  if (tasks_) wake_up(tasks_);
}

void LinuxView::start_timer(double ms) {
  if (ms == kNever) dont_wake_up(timer_);
  else wake_up_after(timer_, ms);
}

// ---- surfaces -------------------------------------------------------------------------------------------------------

std::unique_ptr<Surface> LinuxView::create_surface(std::shared_ptr<const Package> package, bool, SurfaceClient& client) {
  if (!browser_) prepare_browser();
  start_limit_ = browser_->patience();
  return std::make_unique<WebSurface>(static_cast<ViewSurface::Site&>(*this), holder_, page_size(), config_.background, stream_layout(),
                                      browser_, std::move(package), client);
}

// ---- for the tools --------------------------------------------------------------------------------------------------

LinuxView::Window LinuxView::window() {
  const Size size = page_size();
  const ViewSurface* const s = surface();
  const double zoom = browser_ ? browser_->zoom() : 1;
  return {size.width / zoom, size.height / zoom, s ? s->scale() : 1, backend()};
}

LinuxView::Usage LinuxView::usage() {
  const ProcessUsage sum = usage_of_family();
  return {sum.cpu_ms, sum.memory_mb};
}

}  // namespace gtk

}  // namespace dia
