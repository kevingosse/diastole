#include "web_page.h"

#include <libsoup/soup.h>

#include <cmath>
#include <utility>
#include <vector>

#include "../web_common.h"

namespace dia::gtk {

namespace {

constexpr char kScheme[] = "dia";
constexpr char kOwnWorld[] = "diastole";  // for our scripts
constexpr char kPageKey[] = "diastole-page";

constexpr int kNormalDpi = 96 * 1024;
int text_dpi() {
  int dpi = 0;
  g_object_get(gtk_settings_get_default(), "gtk-xft-dpi", &dpi, nullptr);
  return dpi;
}

std::string text_of(GError* error) {
  const Error owned(error);
  return owned ? owned->message : "unknown error";
}

WebPage* page_of(WebKitWebView* view) { return view ? static_cast<WebPage*>(g_object_get_data(G_OBJECT(view), kPageKey)) : nullptr; }

}  // namespace

// ---- what pages share -----------------------------------------------------------------------------------------------

std::shared_ptr<Browser> Browser::get() {
  static std::weak_ptr<Browser> only;
  auto browser = only.lock();
  if (!browser) only = browser = std::shared_ptr<Browser>(new Browser);
  return browser;
}

Browser::Browser() : context_(webkit_web_context_new()), session_(webkit_network_session_new_ephemeral()) {
  // WebKit zooms every page by the resolution for text: that's how the desktop's setting for larger text arrives. If the
  // desktop doesn't say anything, GTK takes 96 dots per inch, but WebKit what the first monitor really has. Make it the same.
  if (text_dpi() <= 0) g_object_set(gtk_settings_get_default(), "gtk-xft-dpi", kNormalDpi, nullptr);

  webkit_web_context_set_cache_model(context(), WEBKIT_CACHE_MODEL_DOCUMENT_VIEWER);  // every file is in memory already
  webkit_web_context_register_uri_scheme(context(), kScheme, WebPage::on_request, nullptr, nullptr);
  WebKitSecurityManager* const security = webkit_web_context_get_security_manager(context());
  webkit_security_manager_register_uri_scheme_as_secure(security, kScheme);
  webkit_security_manager_register_uri_scheme_as_cors_enabled(security, kScheme);  // or scripts couldn't be modules

  // The page's own rules (CSP, only one navigation) already keep it off the network. This is the second fence: a kind of
  // proxy that doesn't exist, so nothing can be reached, and no name is looked up either.
  WebKitNetworkProxySettings* const nowhere = webkit_network_proxy_settings_new("nowhere://nowhere.invalid:1", nullptr);
  webkit_network_session_set_proxy_settings(session(), WEBKIT_NETWORK_PROXY_MODE_CUSTOM, nowhere);
  webkit_network_proxy_settings_free(nowhere);
  const auto cancel = +[](WebKitNetworkSession*, WebKitDownload* download, gpointer) { webkit_download_cancel(download); };
  g_signal_connect(session(), "download-started", G_CALLBACK(cancel), nullptr);
}

double Browser::zoom() const {
  const double zoom = static_cast<double>(text_dpi()) / kNormalDpi;
  return std::abs(zoom - 1) > 0.02 ? zoom : 1;  // WebKit ignores small differences, too
}

// ---- one page -------------------------------------------------------------------------------------------------------

WebPage::WebPage(std::shared_ptr<Browser> browser, std::shared_ptr<const Package> package, Options options, WebPageClient& client)
    : self_(std::make_shared<WebPage*>(this)),
      browser_(std::move(browser)),
      package_(std::move(package)),
      options_(std::move(options)),
      client_(client),
      content_(webkit_user_content_manager_new()) {
  // An origin of its own, so that no page finds what another one has stored.
  static uint32_t counter = 0;
  start_ = std::string(kScheme) + "://ui" + std::to_string(++counter) + "/web/index.html";
  configure();
  g_idle_add_full(
      G_PRIORITY_DEFAULT,
      [](gpointer weak) -> gboolean {
        if (const auto self = static_cast<std::weak_ptr<WebPage*>*>(weak)->lock(); self && !(*self)->lost_)
          webkit_web_view_load_uri((*self)->view_.get(), (*self)->start_.c_str());
        return G_SOURCE_REMOVE;
      },
      new std::weak_ptr(self_), [](gpointer weak) { delete static_cast<std::weak_ptr<WebPage*>*>(weak); });
}

WebPage::~WebPage() {
  self_.reset();
  end();
  g_object_set_data(G_OBJECT(view_.get()), kPageKey, nullptr);
}

void WebPage::end() {
  if (std::exchange(lost_, true)) return;
  g_signal_handlers_disconnect_by_data(view_.get(), this);
  g_signal_handlers_disconnect_by_data(content_.get(), this);
  g_signal_handlers_disconnect_by_data(motion_, this);
  g_signal_handlers_disconnect_by_data(drops_, this);
  webkit_web_view_terminate_web_process(view_.get());
}

void WebPage::lost(std::string why) {
  if (lost_) return;
  end();
  client_.page_lost(std::move(why));
}

// Everything that isn't needed is switched off, and everything the page might ask for is refused.
void WebPage::configure() {
  const Ref<WebKitSettings> settings(webkit_settings_new_with_settings(
      "allow-modal-dialogs", FALSE, "allow-top-navigation-to-data-urls", FALSE, "enable-back-forward-navigation-gestures", FALSE,
      "enable-developer-extras", FALSE, "enable-encrypted-media", FALSE, "enable-fullscreen", FALSE, "enable-media-stream", FALSE,
      "enable-page-cache", FALSE, "enable-site-specific-quirks", FALSE, "enable-webrtc", FALSE, "javascript-can-access-clipboard", FALSE,
      "javascript-can-open-windows-automatically", FALSE, nullptr));

  for (const auto& script : {std::string(kWebBootstrap), options_.init}) {
    if (script.empty()) continue;
    WebKitUserScript* const added = webkit_user_script_new(script.c_str(), WEBKIT_USER_CONTENT_INJECT_ALL_FRAMES,
                                                           WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START, nullptr, nullptr);
    webkit_user_content_manager_add_script(content_.get(), added);
    webkit_user_script_unref(added);
  }
  webkit_user_content_manager_register_script_message_handler(content_.get(), "dia", nullptr);

  const std::string drag =
      "const __diaMoveWindow = clicks => webkit.messageHandlers.diaMoveWindow.postMessage(clicks);\n" + std::string(kWebDragRegions);
  WebKitUserScript* const title_bars =
      webkit_user_script_new_for_world(drag.c_str(), WEBKIT_USER_CONTENT_INJECT_TOP_FRAME, WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START,
                                       kOwnWorld, nullptr, nullptr);
  webkit_user_content_manager_add_script(content_.get(), title_bars);
  webkit_user_script_unref(title_bars);
  webkit_user_content_manager_register_script_message_handler(content_.get(), "diaMoveWindow", kOwnWorld);

  // The rules that also come with every file, see web_common.cpp.
  const char* const rules = kWebHeaders[0].value;
  view_ = Ref<WebKitWebView>(WEBKIT_WEB_VIEW(g_object_ref_sink(
      g_object_new(WEBKIT_TYPE_WEB_VIEW, "web-context", browser_->context(), "network-session", browser_->session(), "user-content-manager",
                   content_.get(), "settings", settings.get(), "default-content-security-policy", rules, nullptr))));
  WebKitWebView* const view = view_.get();
  g_object_set_data(G_OBJECT(view), kPageKey, this);
  const GdkRGBA background = color(options_.background);
  webkit_web_view_set_background_color(view, &background);

  change_input();

  const auto on = [this](gpointer object, const char* signal, GCallback callback) { g_signal_connect(object, signal, callback, this); };
  on(content_.get(), "script-message-received::dia", G_CALLBACK(+[](WebKitUserContentManager*, JSCValue* value, gpointer self) {
       const Text text(jsc_value_is_string(value) ? jsc_value_to_string(value) : nullptr);
       static_cast<WebPage*>(self)->client_.page_message(text ? text.get() : "");
     }));
  on(content_.get(), "script-message-received::diaMoveWindow", G_CALLBACK(+[](WebKitUserContentManager*, JSCValue* value, gpointer self) {
       static_cast<WebPage*>(self)->title_bar_pressed(jsc_value_to_int32(value));
     }));
  const auto decide = +[](WebKitWebView*, WebKitPolicyDecision* decision, WebKitPolicyDecisionType type, gpointer self) -> gboolean {
    if (static_cast<WebPage*>(self)->decide(decision, type)) webkit_policy_decision_use(decision);
    else webkit_policy_decision_ignore(decision);
    return TRUE;
  };
  on(view, "decide-policy", G_CALLBACK(decide));
  on(view, "web-process-terminated", G_CALLBACK(+[](WebKitWebView*, WebKitWebProcessTerminationReason reason, gpointer self) {
       const bool memory = reason == WEBKIT_WEB_PROCESS_EXCEEDED_MEMORY_LIMIT;
       static_cast<WebPage*>(self)->lost(memory ? "its process ran out of memory" : "its process crashed");
     }));
  on(view, "load-failed", G_CALLBACK(+[](WebKitWebView*, WebKitLoadEvent, const char* address, GError* error, gpointer self) -> gboolean {
       auto* const page = static_cast<WebPage*>(self);
       if (address == page->start_) page->lost(std::string("the page couldn't be loaded: ") + error->message);
       return TRUE;  // no error page
     }));
  on(view, "create", G_CALLBACK(+[](WebKitWebView*, WebKitNavigationAction*, gpointer) -> GtkWidget* { return nullptr; }));

  // Whatever would open a dialog, or needs the user's permission: handled, and nothing happens.
  on(view, "script-dialog", G_CALLBACK(+[](WebKitWebView*, WebKitScriptDialog*, gpointer) -> gboolean { return TRUE; }));
  on(view, "print", G_CALLBACK(+[](WebKitWebView*, WebKitPrintOperation*, gpointer) -> gboolean { return TRUE; }));
  const auto no_menu = +[](WebKitWebView*, WebKitContextMenu*, WebKitHitTestResult*, gpointer) -> gboolean { return TRUE; };
  on(view, "context-menu", G_CALLBACK(no_menu));
  on(view, "enter-fullscreen", G_CALLBACK(+[](WebKitWebView*, gpointer) -> gboolean { return TRUE; }));
  on(view, "show-notification", G_CALLBACK(+[](WebKitWebView*, WebKitNotification*, gpointer) -> gboolean { return TRUE; }));
  on(view, "permission-request", G_CALLBACK(+[](WebKitWebView*, WebKitPermissionRequest* request, gpointer) -> gboolean {
       webkit_permission_request_deny(request);
       return TRUE;
     }));
  on(view, "query-permission-state", G_CALLBACK(+[](WebKitWebView*, WebKitPermissionStateQuery* query, gpointer) -> gboolean {
       webkit_permission_state_query_finish(query, WEBKIT_PERMISSION_STATE_DENIED);
       return TRUE;
     }));
  on(view, "authenticate", G_CALLBACK(+[](WebKitWebView*, WebKitAuthenticationRequest* request, gpointer) -> gboolean {
       webkit_authentication_request_cancel(request);
       return TRUE;
     }));
  on(view, "run-file-chooser", G_CALLBACK(+[](WebKitWebView*, WebKitFileChooserRequest* request, gpointer) -> gboolean {
       webkit_file_chooser_request_cancel(request);
       return TRUE;
     }));
  on(view, "run-color-chooser", G_CALLBACK(+[](WebKitWebView*, WebKitColorChooserRequest* request, gpointer) -> gboolean {
       webkit_color_chooser_request_cancel(request);
       return TRUE;
     }));
}

// WebKit's controllers do more than a UI should have.
void WebPage::change_input() {
  const Ref<GListModel> controllers(gtk_widget_observe_controllers(widget()));
  for (guint i = 0; i < g_list_model_get_n_items(controllers.get()); ++i) {
    const Ref<GtkEventController> c(GTK_EVENT_CONTROLLER(g_list_model_get_item(controllers.get(), i)));
    if (GTK_IS_GESTURE_ZOOM(c.get())) gtk_event_controller_set_propagation_phase(c.get(), GTK_PHASE_NONE);
    if (GTK_IS_DROP_TARGET_ASYNC(c.get())) drop_target_ = c.get();
  }

  if (drop_target_) {
    const guint accept = g_signal_lookup("accept", GTK_TYPE_DROP_TARGET_ASYNC);
    webkit_accepts_ = g_signal_handler_find(drop_target_, G_SIGNAL_MATCH_ID, accept, 0, nullptr, nullptr, nullptr);
    // The first handler decides. So this one only gets its turn while WebKit's is blocked.
    const auto refuse = +[](GtkDropTargetAsync*, GdkDrop*, gpointer) -> gboolean { return FALSE; };
    g_signal_connect(drop_target_, "accept", G_CALLBACK(refuse), nullptr);
  }
  drops_ = gtk_drop_controller_motion_new();
  g_signal_connect(drops_, "enter", G_CALLBACK(+[](GtkDropControllerMotion* drops, double, double, gpointer self) {
                     static_cast<WebPage*>(self)->drop_enters(gtk_drop_controller_motion_get_drop(drops));
                   }),
                   this);
  gtk_widget_add_controller(widget(), drops_);  // takes it. GTK asks the newest controller first, so it comes before WebKit's

  motion_ = gtk_event_controller_motion_new();
  gtk_event_controller_set_propagation_phase(motion_, GTK_PHASE_CAPTURE);
  const auto moved = +[](GtkEventControllerMotion*, double, double, gpointer self) { static_cast<WebPage*>(self)->mouse_moved(); };
  g_signal_connect(motion_, "motion", G_CALLBACK(moved), this);
  gtk_widget_add_controller(widget(), motion_);  // takes it
}

// Nothing can be dropped into the page from outside of the app. What the page drags itself may land in it.
void WebPage::drop_enters(GdkDrop* drop) {
  const bool take = drop && gdk_drop_get_drag(drop);
  if (!webkit_accepts_ || std::exchange(takes_drops_, take) == take) return;
  if (take) g_signal_handler_unblock(drop_target_, webkit_accepts_);
  else g_signal_handler_block(drop_target_, webkit_accepts_);
}

// ---- a title bar that the UI draws -----------------------------------------------------------------------------------

void WebPage::title_bar_pressed(int clicks) {
  title_bar_press_.reset();
  GtkRoot* const root = gtk_widget_get_root(widget());
  if (!root || !GTK_IS_WINDOW(root)) return;
  GtkWindow* const window = GTK_WINDOW(root);
  if (clicks % 2 == 0) {  // GTK counts on: the next double click that comes soon is number 3 and 4
    // What the user has chosen for title bars.
    char* text = nullptr;
    g_object_get(gtk_widget_get_settings(widget()), "gtk-titlebar-double-click", &text, nullptr);
    const Text owned(text);
    const std::string_view wish = text ? text : "";
    if (wish == "minimize") gtk_window_minimize(window);
    else if (wish != "none") gtk_window_is_maximized(window) ? gtk_window_unmaximize(window) : gtk_window_maximize(window);
    return;
  }
  // Not yet: once a window moves, there are no double clicks any more.
  double x = 0, y = 0;
  GdkDevice* const mouse = gdk_seat_get_pointer(gdk_display_get_default_seat(gtk_widget_get_display(widget())));
  if (gdk_surface_get_device_position(gtk_native_get_surface(GTK_NATIVE(root)), mouse, &x, &y, nullptr))
    title_bar_press_ = GdkRectangle{static_cast<int>(x), static_cast<int>(y), 0, 0};
}

void WebPage::mouse_moved() {
  if (!title_bar_press_) return;
  GtkRoot* const root = gtk_widget_get_root(widget());
  GdkDevice* const mouse = gtk_event_controller_get_current_event_device(motion_);
  GdkSurface* const surface = root ? gtk_native_get_surface(GTK_NATIVE(root)) : nullptr;
  double x = 0, y = 0;
  GdkModifierType held{};
  if (!surface || !mouse || !GDK_IS_TOPLEVEL(surface)) return title_bar_press_.reset();
  if (!gdk_surface_get_device_position(surface, mouse, &x, &y, &held) || !(held & GDK_BUTTON1_MASK)) return title_bar_press_.reset();
  const GdkRectangle from = *title_bar_press_;
  if (!gtk_drag_check_threshold(widget(), from.x, from.y, static_cast<int>(x), static_cast<int>(y))) return;
  title_bar_press_.reset();
  gdk_toplevel_begin_move(GDK_TOPLEVEL(surface), mouse, GDK_BUTTON_PRIMARY, x, y, gtk_event_controller_get_current_event_time(motion_));
}

// Only the first navigation is ours. Later ones, reloads included, come from the page.
bool WebPage::decide(WebKitPolicyDecision* decision, WebKitPolicyDecisionType type) {
  if (type == WEBKIT_POLICY_DECISION_TYPE_RESPONSE) return true;  // of what was allowed before
  if (type != WEBKIT_POLICY_DECISION_TYPE_NAVIGATION_ACTION || navigated_) return false;
  auto* const action = webkit_navigation_policy_decision_get_navigation_action(WEBKIT_NAVIGATION_POLICY_DECISION(decision));
  navigated_ = start_ == webkit_uri_request_get_uri(webkit_navigation_action_get_request(action));
  return navigated_;
}

void WebPage::on_request(WebKitURISchemeRequest* request, gpointer) {
  if (WebPage* const page = page_of(webkit_uri_scheme_request_get_web_view(request)); page && !page->lost_) return page->serve(request);
  const Error error(g_error_new_literal(WEBKIT_NETWORK_ERROR, WEBKIT_NETWORK_ERROR_CANCELLED, "The page is gone"));
  webkit_uri_scheme_request_finish_error(request, error.get());
}

void WebPage::serve(WebKitURISchemeRequest* request) {
  if (!std::exchange(loading_, true)) {
    browser_->works();
    client_.page_loading();
  }
  const std::string origin = start_.substr(0, start_.find('/', sizeof kScheme + 2)), address = webkit_uri_scheme_request_get_uri(request);
  const PackageFile* const file = address.starts_with(origin + "/") ? web_file(*package_, address.substr(origin.size())) : nullptr;
  const bool is_new = file && served_.insert(file).second;
  if (!is_new && requests_.add(0, static_cast<double>(g_get_monotonic_time()) / 1000)) {
    const Error error(g_error_new_literal(WEBKIT_NETWORK_ERROR, WEBKIT_NETWORK_ERROR_CANCELLED, "Too many requests"));
    webkit_uri_scheme_request_finish_error(request, error.get());
    // Not right here: the client may delete this object.
    g_idle_add_full(
        G_PRIORITY_DEFAULT,
        [](gpointer weak) -> gboolean {
          if (const auto self = static_cast<std::weak_ptr<WebPage*>*>(weak)->lock()) (*self)->lost("it requested files in an endless loop");
          return G_SOURCE_REMOVE;
        },
        new std::weak_ptr(self_), [](gpointer weak) { delete static_cast<std::weak_ptr<WebPage*>*>(weak); });
    return;
  }

  // The bytes stay where they are. WebKit reads them later, so the package has to stay, too.
  using Keep = std::shared_ptr<const Package>;
  const auto let_go = +[](gpointer keep) { delete static_cast<Keep*>(keep); };
  GBytes* const bytes = file ? g_bytes_new_with_free_func(file->bytes.data(), file->bytes.size(), let_go, new Keep(package_))
                             : g_bytes_new_static("", 0);
  const Ref<GInputStream> body(g_memory_input_stream_new_from_bytes(bytes));
  const Ref<WebKitURISchemeResponse> response(webkit_uri_scheme_response_new(body.get(), static_cast<gint64>(g_bytes_get_size(bytes))));
  g_bytes_unref(bytes);
  SoupMessageHeaders* const headers = soup_message_headers_new(SOUP_MESSAGE_HEADERS_RESPONSE);
  for (const WebHeader& h : kWebHeaders) soup_message_headers_append(headers, h.name, h.value);
  // As a header, too: with "nosniff", WebKit only believes that one.
  const std::string type = file ? content_type(*file) : "text/plain";
  soup_message_headers_append(headers, "Content-Type", type.c_str());
  webkit_uri_scheme_response_set_http_headers(response.get(), headers);  // takes them
  webkit_uri_scheme_response_set_status(response.get(), file ? 200 : 404, file ? "OK" : "Not in the package");
  webkit_uri_scheme_response_set_content_type(response.get(), type.c_str());
  webkit_uri_scheme_request_finish_with_response(request, response.get());
}

// ---- messages and scripts -------------------------------------------------------------------------------------------

struct WebPage::Waiting {
  std::weak_ptr<WebPage*> page;
  ScriptDone done;
  bool is_program;
};

void WebPage::answer(GObject* view, GAsyncResult* result, gpointer data) {
  const std::unique_ptr<Waiting> waiting(static_cast<Waiting*>(data));
  GError* error = nullptr;
  const auto finish = waiting->is_program ? webkit_web_view_evaluate_javascript_finish
                                          : webkit_web_view_call_async_javascript_function_finish;
  const Ref<JSCValue> value(finish(WEBKIT_WEB_VIEW(view), result, &error));
  const std::string why = error ? text_of(error) : "";
  const auto page = waiting->page.lock();
  if (!page || (*page)->lost_ || !waiting->done) return;
  Json json;
  const Text text(value ? jsc_value_to_json(value.get(), 0) : nullptr);  // null for undefined
  if (text) parse_json(text.get(), json);
  waiting->done(json, why);
}

void WebPage::call(const std::string& function, GVariant* arguments, const char* world, ScriptDone done) {
  if (arguments) g_variant_ref_sink(arguments);
  if (!lost_)
    webkit_web_view_call_async_javascript_function(view_.get(), function.data(), static_cast<gssize>(function.size()), arguments, world,
                                                   nullptr, nullptr, answer, new Waiting{self_, std::move(done), false});
  if (arguments) g_variant_unref(arguments);
}

void WebPage::post(std::string_view text) {
  GVariantDict arguments;
  g_variant_dict_init(&arguments, nullptr);
  g_variant_dict_insert_value(&arguments, "text", g_variant_new_take_string(g_strndup(text.data(), text.size())));
  call("__diaReceive(text)", g_variant_dict_end(&arguments), nullptr, nullptr);
}

void WebPage::post_streams(std::span<const float> values, const std::string* layout, std::function<void()> done) {
  static_assert(G_BYTE_ORDER == G_LITTLE_ENDIAN, "the page expects little-endian numbers");
  GVariantDict arguments;
  g_variant_dict_init(&arguments, nullptr);
  char* const numbers = g_base64_encode(reinterpret_cast<const guchar*>(values.data()), values.size_bytes());
  g_variant_dict_insert_value(&arguments, "numbers", g_variant_new_take_string(numbers));
  if (layout) g_variant_dict_insert_value(&arguments, "layout", g_variant_new_string(layout->c_str()));
  call(layout ? "__diaStreams(numbers, layout)" : "__diaStreams(numbers)", g_variant_dict_end(&arguments), nullptr,
       [done = std::move(done)](const Json&, const std::string&) { done(); });
}

void WebPage::run_script(std::string_view expression, ScriptDone done) {
  call("return " + std::string(expression) + ";", nullptr, kOwnWorld, std::move(done));
}

void WebPage::run_in_page(const std::string& body, ScriptDone done) { call(body, nullptr, nullptr, std::move(done)); }

void WebPage::run_program(const std::string& script, ScriptDone done) {
  if (lost_) return;
  webkit_web_view_evaluate_javascript(view_.get(), script.data(), static_cast<gssize>(script.size()), nullptr, nullptr, nullptr, answer,
                                      new Waiting{self_, std::move(done), true});
}

void WebPage::after_paint(std::function<void()> done) {
  run_script(kWebAfterPaint, [done = std::move(done)](const Json&, const std::string& error) {
    if (error.empty()) done();
  });
}

// What GTK draws for this widget. WebKit's own function for pictures paints the page a second time, and leaves things out that
// only exist on the way to the screen: backdrop-filter and perspective.
Ref<GdkTexture> WebPage::picture() const {
  GtkNative* const native = gtk_widget_get_native(widget());
  if (!native || !gtk_widget_get_mapped(widget())) return nullptr;
  const double scale = gdk_surface_get_scale(gtk_native_get_surface(native));
  const double width = std::round(gtk_widget_get_width(widget()) * scale), height = std::round(gtk_widget_get_height(widget()) * scale);
  const Ref<GdkPaintable> paintable(gtk_widget_paintable_new(widget()));
  GtkSnapshot* const snapshot = gtk_snapshot_new();
  gdk_paintable_snapshot(paintable.get(), snapshot, width, height);
  GskRenderNode* const node = gtk_snapshot_free_to_node(snapshot);
  if (!node) return nullptr;
  const graphene_rect_t all = GRAPHENE_RECT_INIT(0, 0, static_cast<float>(width), static_cast<float>(height));
  Ref<GdkTexture> texture(gsk_renderer_render_texture(gtk_native_get_renderer(native), node, &all));
  gsk_render_node_unref(node);
  return texture;
}

void WebPage::capture(std::filesystem::path file, std::function<void(std::string error)> done) {
  if (lost_) return;
  const auto write = [file = std::move(file), done = std::move(done)](GdkTexture* picture, const std::string& why) {
    if (!picture) return done(why.empty() ? "WebKit returned no picture" : why);
    done(gdk_texture_save_to_png(picture, file.c_str()) ? "" : "can't write " + path_to_utf8(file));
  };
  GtkRoot* const root = gtk_widget_get_root(widget());
  struct Waiting {
    std::weak_ptr<WebPage*> page;
    std::function<void(GdkTexture*, const std::string&)> done;
  };
  if (root && gtk_widget_get_mapped(widget()) && !(GTK_IS_WINDOW(root) && gtk_window_is_suspended(GTK_WINDOW(root))))
    return after_paint([this, write] {
      GdkFrameClock* const clock = gtk_widget_get_frame_clock(widget());
      if (!clock) return write(nullptr, "");
      // GTK forgets what a widget looks like as soon as something changes in it. So the only sure moment is right after a frame.
      g_signal_connect_data(clock, "after-paint", G_CALLBACK(+[](GdkFrameClock* clock, gpointer data) {
        const Waiting waiting = *static_cast<Waiting*>(data);
        g_signal_handlers_disconnect_by_data(clock, data);
        if (const auto page = waiting.page.lock(); page && !(*page)->lost_) waiting.done((*page)->picture().get(), "");
      }), new Waiting{self_, write}, +[](gpointer data, GClosure*) { delete static_cast<Waiting*>(data); }, G_CONNECT_DEFAULT);
      gtk_widget_queue_draw(widget());
    });

  // Nobody sees the page, so GTK doesn't draw it either.
  webkit_web_view_get_snapshot(
      view_.get(), WEBKIT_SNAPSHOT_REGION_VISIBLE, WEBKIT_SNAPSHOT_OPTIONS_NONE, nullptr,
      [](GObject* view, GAsyncResult* result, gpointer data) {
        const std::unique_ptr<Waiting> waiting(static_cast<Waiting*>(data));
        GError* error = nullptr;
        const Ref<GdkTexture> picture(webkit_web_view_get_snapshot_finish(WEBKIT_WEB_VIEW(view), result, &error));
        const std::string why = error ? text_of(error) : "";
        if (const auto page = waiting->page.lock(); page && !(*page)->lost_) waiting->done(picture.get(), why);
      },
      new Waiting{self_, write});
}

}  // namespace dia::gtk
