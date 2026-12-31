#include "wake_up.h"

namespace dia::gtk {

namespace {

struct Source {
  GSource source;
  WakeUp function;
  void* data;
};

gboolean dispatch(GSource* source, GSourceFunc, gpointer) {
  g_source_set_ready_time(source, -1);
  const auto* const s = reinterpret_cast<const Source*>(source);
  s->function(s->data);
  return G_SOURCE_CONTINUE;
}

GSourceFuncs g_functions = {nullptr, nullptr, dispatch, nullptr, nullptr, nullptr};

}  // namespace

GSource* new_wake_up(WakeUp function, void* data) {
  GSource* const source = g_source_new(&g_functions, sizeof(Source));
  g_source_set_static_name(source, "Diastole");
  auto* const s = reinterpret_cast<Source*>(source);
  s->function = function;
  s->data = data;
  g_source_set_can_recurse(source, TRUE);  // an event handler may run a message loop of its own
  g_source_attach(source, g_main_context_get_thread_default());
  return source;
}

}  // namespace dia::gtk
