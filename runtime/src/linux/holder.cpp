#include "holder.h"

#include <utility>

#include "util.h"

namespace dia::gtk {

namespace {

struct Holder {
  GtkWidget widget;
  HolderClient* client;
  GdkRGBA background;
};

Holder* holder_of(gpointer widget) { return static_cast<Holder*>(widget); }
GtkWidgetClass* parent_class = nullptr;

template <class F>
void each_child(GtkWidget* widget, F&& f) {
  for (GtkWidget *child = gtk_widget_get_first_child(widget), *next; child; child = next) {
    next = gtk_widget_get_next_sibling(child);
    f(child);
  }
}

// It takes the room it gets, and asks for none.
void measure(GtkWidget*, GtkOrientation, int, int* minimum, int* natural, int*, int*) { *minimum = *natural = 0; }

void size_allocate(GtkWidget* widget, int width, int height, int) {
  HolderClient* const client = holder_of(widget)->client;
  if (!client) return;
  client->holder_allocated(width, height);
  const GtkAllocation place = client->holder_place();
  each_child(widget, [&](GtkWidget* child) {
    if (!gtk_widget_should_layout(child)) return;
    int smallest = 0;  // GTK insists on being asked first
    gtk_widget_measure(child, GTK_ORIENTATION_HORIZONTAL, -1, &smallest, nullptr, nullptr, nullptr);
    gtk_widget_size_allocate(child, &place, -1);
  });
}

void snapshot(GtkWidget* widget, GtkSnapshot* snapshot) {
  const Holder* const self = holder_of(widget);
  if (!self->client) return;
  const GtkAllocation place = self->client->holder_place();
  const graphene_rect_t area = GRAPHENE_RECT_INIT(static_cast<float>(place.x), static_cast<float>(place.y), static_cast<float>(place.width),
                                                  static_cast<float>(place.height));
  gtk_snapshot_push_clip(snapshot, &area);
  const auto draw = [&](bool in_view) {
    each_child(widget, [&](GtkWidget* child) {
      if (self->client->is_in_view(child) == in_view) gtk_widget_snapshot_child(widget, child, snapshot);
    });
  };
  draw(false);
  gtk_snapshot_append_color(snapshot, &self->background, &area);
  draw(true);
  gtk_snapshot_pop(snapshot);
}

gboolean contains(GtkWidget* widget, double x, double y) {
  const HolderClient* const client = holder_of(widget)->client;
  if (!client) return FALSE;
  const GtkAllocation place = client->holder_place();
  return x >= place.x && y >= place.y && x < place.x + place.width && y < place.y + place.height;
}

void root(GtkWidget* widget) {
  parent_class->root(widget);
  if (HolderClient* const client = holder_of(widget)->client) client->holder_moved(gtk_widget_get_root(widget));
}

void unroot(GtkWidget* widget) {
  if (HolderClient* const client = holder_of(widget)->client) client->holder_moved(nullptr);
  parent_class->unroot(widget);
}

gboolean grab_focus(GtkWidget* widget) {
  if (HolderClient* const client = holder_of(widget)->client) client->holder_focused();
  return TRUE;
}

void dispose(GObject* object) {
  if (HolderClient* const client = std::exchange(holder_of(object)->client, nullptr)) client->holder_gone();
  each_child(GTK_WIDGET(object), [](GtkWidget* child) { gtk_widget_unparent(child); });
  G_OBJECT_CLASS(parent_class)->dispose(object);
}

GType holder_type() {
  static const GType type = [] {
    const GTypeInfo info = {sizeof(GtkWidgetClass), nullptr, nullptr,
                            [](gpointer type_class, gpointer) {
                              parent_class = static_cast<GtkWidgetClass*>(g_type_class_peek_parent(type_class));
                              G_OBJECT_CLASS(type_class)->dispose = dispose;
                              GtkWidgetClass* const widget = GTK_WIDGET_CLASS(type_class);
                              widget->measure = measure;
                              widget->size_allocate = size_allocate;
                              widget->snapshot = snapshot;
                              widget->contains = contains;
                              widget->root = root;
                              widget->unroot = unroot;
                              widget->grab_focus = grab_focus;
                            },
                            nullptr, nullptr, sizeof(Holder), 0, nullptr, nullptr};
    return g_type_register_static(GTK_TYPE_WIDGET, "DiastoleView", &info, G_TYPE_FLAG_FINAL);
  }();
  return type;
}

}  // namespace

GtkWidget* new_holder(HolderClient& client, uint32_t rgb) {
  auto* const widget = GTK_WIDGET(g_object_new(holder_type(), "hexpand", TRUE, "vexpand", TRUE, nullptr));
  holder_of(widget)->client = &client;
  holder_of(widget)->background = color(rgb);
  return widget;
}

void forget_client(GtkWidget* holder) { holder_of(holder)->client = nullptr; }

}  // namespace dia::gtk
