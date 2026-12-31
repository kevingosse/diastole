// The view's own GTK widget: all surfaces are its children, one upon the other. Those that aren't ready are drawn first, then
// the background colour, then the others. So a new page is drawn like any other, which is what makes WebKit paint it, and
// still nobody sees it. And because GTK puts every picture of a window together from its widgets, there is none with neither
// the old nor the new page.
#pragma once

#include <gtk/gtk.h>

#include <cstdint>

namespace dia::gtk {

struct HolderClient {
  virtual void holder_allocated(int width, int height) = 0;
  // The page's place inside the widget. The rest of it stays free, also for the mouse.
  virtual GtkAllocation holder_place() const = 0;
  virtual bool is_in_view(GtkWidget* child) const = 0;
  // Another window is around it now, or none.
  virtual void holder_moved(GtkRoot* root) = 0;
  virtual void holder_focused() = 0;
  // GTK destroys it, because its window goes away. All children have to be gone when this returns.
  virtual void holder_gone() = 0;

 protected:
  ~HolderClient() = default;
};

GtkWidget* new_holder(HolderClient& client, uint32_t background);
// From then on it tells nobody anything.
void forget_client(GtkWidget* holder);

}  // namespace dia::gtk
