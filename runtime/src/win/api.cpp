// The functions of diastole.h: they check what the app passes in, and hand it to the view.

#include "../../include/diastole.h"

#include "announcement.h"
#include "view.h"

#include <filesystem>
#include <map>
#include <memory>
#include <new>
#include <shared_mutex>
#include <string>

using dia::win::View;

namespace {

constexpr char kVersion[] = "0.1.0";

thread_local std::string t_error;

int fail(std::string why) {
  t_error = std::move(why);
  return 0;
}

// A dia_view* is a number, not an address. So a view that was closed, or never was one, is an error and not a crash,
// and the number is never used again.
struct Views {
  std::shared_mutex mutex;
  std::map<uintptr_t, std::shared_ptr<View>> open;
  uintptr_t last = 0;
};

Views& views() {
  static Views* const all = new Views;  // never destroyed: threads may still call us while the process ends
  return *all;
}

std::shared_ptr<View> find(dia_view* handle) {
  Views& all = views();
  std::shared_lock lock(all.mutex);
  const auto it = all.open.find(reinterpret_cast<uintptr_t>(handle));
  if (it != all.open.end()) return it->second;
  fail(handle ? "this view is closed, or never was one" : "the view is NULL");
  return nullptr;
}

std::shared_ptr<View> find_on_own_thread(dia_view* handle) {
  auto view = find(handle);
  if (!view || view->thread() == GetCurrentThreadId()) return view;
  fail("this function has to be called from the thread that opened the view");
  return nullptr;
}

// No exception may leave the library.
template <class F>
auto guarded(F&& body) noexcept -> decltype(body()) {
  try {
    return body();
  } catch (const std::bad_alloc&) {
    fail("out of memory");
  } catch (const std::exception& e) {
    fail(std::string("internal error: ") + e.what());
  }
  return decltype(body())();
}

// It becomes part of file and pipe names.
bool is_app_id(const std::string& id) {
  constexpr char kAllowed[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-_";
  return !id.empty() && id.size() <= 100 && id.find_first_not_of(kAllowed) == std::string::npos && id.front() != '.' && id.back() != '.';
}

// An app that leaves the choice to us can be switched from outside, for tests and measurements.
bool wants_engine(uint32_t backend) {
  if (backend != DIA_BACKEND_AUTO) return backend == DIA_BACKEND_ENGINE;
  wchar_t name[16] = L"";
  GetEnvironmentVariableW(L"DIASTOLE_BACKEND", name, static_cast<DWORD>(std::size(name)));
  return std::wstring_view(name) == L"engine";
}

std::string absolute(const char* path) {
  std::error_code ec;
  const auto full = std::filesystem::absolute(dia::path_from_utf8(path), ec);
  return ec ? std::string(path) : dia::path_to_utf8(full);
}

}  // namespace

dia_view* dia_open(const dia_config* c) {
  return guarded([&]() -> dia_view* {
    const auto refuse = [](std::string why) {
      fail(std::move(why));
      return static_cast<dia_view*>(nullptr);
    };
    if (!c || c->struct_size < sizeof(dia_config)) return refuse("struct_size must be sizeof(dia_config)");
    if (!c->app_id || !is_app_id(c->app_id)) return refuse("app_id must look like \"com.example.player\": letters, digits, '.', '-' and '_'");
    if (!c->contract) return refuse("the contract is missing");
    if (!c->builtin_ui) return refuse("builtin_ui is missing: an app always needs a UI of last resort");
    if (c->backend > DIA_BACKEND_ENGINE) return refuse("unknown backend");
    std::string error;
    View::Config config;
    config.contract = dia::Contract::parse(c->contract, error);
    if (!config.contract) return refuse(error);
    const HWND parent = static_cast<HWND>(c->parent);
    if (!IsWindow(parent)) return refuse("parent isn't a window");
    if (GetWindowThreadProcessId(parent, nullptr) != GetCurrentThreadId()) return refuse("the parent window belongs to another thread");
    config.app_id = c->app_id;
    config.builtin_ui = absolute(c->builtin_ui);
    config.data_folder = c->data_dir ? dia::path_from_utf8(absolute(c->data_dir)) : dia::win::user_folder() / dia::path_from_utf8(c->app_id);
    config.parent = parent;
    config.background = c->background & 0xFFFFFF;
    config.allow_push = c->flags & DIA_ALLOW_PUSH;
    config.check_data = c->flags & DIA_CHECK_DATA;
    config.fresh = c->flags & DIA_FRESH_START;
    config.use_engine = wants_engine(c->backend);
    std::error_code ec;
    std::filesystem::create_directories(config.data_folder, ec);
    if (!std::filesystem::is_directory(config.data_folder, ec)) return refuse("the data folder can't be created: " + dia::path_to_utf8(config.data_folder));

    Views& all = views();
    uintptr_t number;
    {
      std::unique_lock lock(all.mutex);
      number = ++all.last;
    }
    auto* const handle = reinterpret_cast<dia_view*>(number);
    if (c->on_event)
      config.on_event = [fn = c->on_event, user = c->user, handle](const dia::Event& e) {
        const dia_event event{sizeof(dia_event), static_cast<uint32_t>(e.type), e.call_id, e.name.c_str(), e.json.c_str()};
        fn(user, handle, &event);
      };

    auto view = View::open(std::move(config), error);
    if (!view) return refuse(error);
    std::unique_lock lock(all.mutex);
    all.open.emplace(number, std::move(view));
    return handle;
  });
}

void dia_close(dia_view* handle) {
  guarded([&] {
    const auto view = find_on_own_thread(handle);
    if (!view) return;
    {
      std::unique_lock lock(views().mutex);
      views().open.erase(reinterpret_cast<uintptr_t>(handle));
    }
    const View::AppCall call(*view);
    view->close();
  });
}

const char* dia_last_error(void) { return t_error.c_str(); }
const char* dia_version(void) { return kVersion; }

namespace {

// For the functions that belong to the opening thread.
template <class F>
void on_view(dia_view* handle, F&& body) {
  guarded([&] {
    const auto view = find_on_own_thread(handle);
    if (!view) return;
    const View::AppCall call(*view);
    body(*view);
  });
}

}  // namespace

void dia_set_bounds(dia_view* view, int x, int y, int width, int height) {
  on_view(view, [&](View& v) { v.set_bounds({x, y, x + width, y + height}); });
}

void dia_set_visible(dia_view* view, int visible) {
  on_view(view, [&](View& v) { v.set_visible(visible != 0); });
}

void dia_focus(dia_view* view) {
  on_view(view, [&](View& v) { v.focus(); });
}

int dia_load(dia_view* view, const char* package_path) {
  int ok = 0;
  on_view(view, [&](View& v) {
    if (!package_path) return void(fail("the path is NULL"));
    v.load(absolute(package_path));
    ok = 1;
  });
  return ok;
}

int dia_rollback(dia_view* view) {
  int ok = 0;
  on_view(view, [&](View& v) { ok = v.rollback() || fail("there is no earlier UI"); });
  return ok;
}

int dia_reset(dia_view* view) {
  int ok = 0;
  on_view(view, [&](View& v) {
    v.reset();
    ok = 1;
  });
  return ok;
}

// From here on: any thread.

int dia_set(dia_view* handle, const char* path, const char* json) {
  return guarded([&] {
    if (!path || !json) return fail("the path or the value is NULL");
    const auto view = find(handle);
    return view && view->set(path, json, t_error) ? 1 : 0;
  });
}

int dia_splice(dia_view* handle, const char* path, size_t index, size_t remove, const char* json_array) {
  return guarded([&] {
    if (!path || !json_array) return fail("the path or the array is NULL");
    const auto view = find(handle);
    return view && view->splice(path, index, remove, json_array, t_error) ? 1 : 0;
  });
}

int dia_stream(dia_view* handle, const char* name, const float* values, size_t count) {
  return guarded([&] {
    if (!name || !values) return fail("the name or the values are NULL");
    const auto view = find(handle);
    return view && view->set_stream(name, values, count, t_error) ? 1 : 0;
  });
}

int dia_reply(dia_view* handle, uint64_t call_id, const char* json) {
  return guarded([&] {
    if (!json) return fail("the answer is NULL");
    const auto view = find(handle);
    return view && view->reply(call_id, json, t_error) ? 1 : 0;
  });
}

int dia_fail(dia_view* handle, uint64_t call_id, const char* message) {
  return guarded([&] {
    const auto view = find(handle);
    return view && view->fail(call_id, message ? message : "the command failed", t_error) ? 1 : 0;
  });
}
