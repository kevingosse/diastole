#include "script.h"

#include <quickjs.h>

#include <atomic>
#include <bit>
#include <chrono>
#include <deque>
#include <functional>
#include <limits>
#include <map>
#include <mutex>
#include <utility>

#include "../include/dia_script.h"
#include "canvas.h"
#include "thread.h"

namespace dia::engine {

namespace {
constexpr size_t kStack = 4 << 20;          // Svelte recurses through deep component trees
constexpr size_t kLayoutStack = 12 << 20;   // on top of it: a script that asks for a size starts the engine's layout
constexpr size_t kMemory = 512u << 20;
constexpr double kNever = std::numeric_limits<double>::infinity();
using Clock = std::chrono::steady_clock;
}  // namespace

struct Script::Thread {
  ScriptHost& host;
  std::string source;
  const Clock::time_point begin = Clock::now();
  const bool own_clock;
  std::atomic<double> set = 0;               // the time without a clock of its own

  // Shared with other threads.
  std::mutex mutex;
  Signal wake;
  std::deque<std::function<void(Thread&)>> tasks;
  double frame_time = -1;                    // not negative: a frame is waiting to run
  std::vector<float> new_numbers;
  std::vector<StreamPlace> new_places;
  bool numbers_changed = false;
  std::atomic<bool> stop = false;
  std::atomic<double> busy = 0;              // ms spent running JavaScript

  // Only the script's own thread.
  PrivateHeap heap;
  JSRuntime* rt = nullptr;
  JSContext* ctx = nullptr;
  Commands out;
  JSValue handlers = JS_UNDEFINED, on_message = JS_UNDEFINED, on_streams = JS_UNDEFINED;
  double timer_at = kNever;
  uint32_t captured = 0;
  std::vector<float> numbers;
  std::map<void*, std::string> rejected;     // promises nobody has caught yet, with the reason

  NativeThread thread;

  Thread(ScriptHost& h, std::string s, bool clock) : host(h), source(std::move(s)), own_clock(clock) {
    thread.start("Diastole script", kStack + kLayoutStack, [this] { run(); });
  }
  ~Thread() { join(); }

  double now() const { return own_clock ? running() : set.load(); }
  double running() const { return std::chrono::duration<double, std::milli>(Clock::now() - begin).count(); }
  static Thread& of(JSContext* ctx) { return *static_cast<Thread*>(JS_GetRuntimeOpaque(JS_GetRuntime(ctx))); }

  template <class F>
  void add(F task) {
    {
      std::lock_guard lock(mutex);
      tasks.push_back(std::move(task));
    }
    wake.set();
  }

  /// Interrupts whatever the script is doing. Nothing runs after that.
  void end() {
    stop = true;
    wake.set();
  }
  void join() {
    end();
    thread.join();
  }

  void run();
  void set_up();
  void clean_up();
  /// Runs promise callbacks, then hands over what changed.
  void finish_task();
  void flush();
  void log_exception();
  void log(const char* level, std::string_view text);
  std::string describe(JSValueConst value);
  /// Calls one of the functions that main.js gave to connect(). Takes over the arguments.
  JSValue call(const char* name, std::initializer_list<JSValue> args);
  JSValue call(JSValueConst function, std::initializer_list<JSValue> args);
  void send(const char* name, std::initializer_list<JSValue> args) { JS_FreeValue(ctx, call(name, args)); }
  void copy_streams();
  void deliver(const Event& e);
  JSValue text(std::string_view s) { return JS_NewStringLen(ctx, s.data(), s.size()); }
};

// ---------------------------------------------------------------- what scripts can call: globalThis.__dia

namespace {

uint32_t id(JSContext* ctx, JSValueConst value) {
  uint32_t n = 0;
  JS_ToUint32(ctx, &n, value);
  return n;
}
float real(JSContext* ctx, JSValueConst value) {
  double d = 0;
  JS_ToFloat64(ctx, &d, value);
  return float(d);
}
}  // namespace

#define NATIVE(name) static JSValue name(JSContext* ctx, JSValueConst, [[maybe_unused]] int argc, [[maybe_unused]] JSValueConst* argv)
struct Native {
  using T = Script::Thread;

  /// element, text, move, remove, data, focus...: a command whose arguments are numbers, then maybe texts.
  template <int Ids, int Texts>
  static JSValue command(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv, int op) {
    if (argc < Ids + Texts) return JS_ThrowTypeError(ctx, "too few arguments");
    Commands& out = T::of(ctx).out;
    out.put(uint32_t(op));
    for (int i = 0; i < Ids; i++) out.put(id(ctx, argv[i]));
    for (int i = 0; i < Texts; i++)
      if (!out.put(ctx, argv[Ids + i])) return JS_EXCEPTION;
    return JS_UNDEFINED;
  }
  NATIVE(animate) {
    Commands& out = T::of(ctx).out;
    double start = 0;
    JS_ToFloat64(ctx, &start, argv[2]);
    const uint64_t bits = std::bit_cast<uint64_t>(start);
    out.put(uint32_t(DIA_C_ANIMATE));
    out.put(id(ctx, argv[0]));
    out.put(id(ctx, argv[1]));
    out.put(uint32_t(bits));
    out.put(uint32_t(bits >> 32));
    out.put(real(ctx, argv[3]));
    const size_t count_at = out.words.size();
    out.put(0u);
    for (uint32_t i = 0;; i++) {
      JSValue item = JS_GetPropertyUint32(ctx, argv[4], i);
      if (JS_IsUndefined(item)) { out.words[count_at] = i; break; }
      const bool ok = out.put(ctx, item);
      JS_FreeValue(ctx, item);
      if (!ok) return JS_EXCEPTION;
    }
    return JS_UNDEFINED;
  }
  NATIVE(scroll) {
    Commands& out = T::of(ctx).out;
    out.put(uint32_t(DIA_C_SCROLL));
    out.put(id(ctx, argv[0]));
    out.put(real(ctx, argv[1]));
    out.put(real(ctx, argv[2]));
    out.put(id(ctx, argv[3]));
    return JS_UNDEFINED;
  }
  NATIVE(capture) {
    T& t = T::of(ctx);
    t.captured = id(ctx, argv[0]);
    t.out.put(uint32_t(DIA_C_CAPTURE));
    t.out.put(t.captured);
    return JS_UNDEFINED;
  }
  NATIVE(captured) { return JS_NewUint32(ctx, T::of(ctx).captured); }

  NATIVE(connect) { T& t = T::of(ctx); JS_FreeValue(ctx, t.handlers); t.handlers = JS_DupValue(ctx, argv[0]); return JS_UNDEFINED; }
  NATIVE(listen) {
    T& t = T::of(ctx);
    JS_FreeValue(ctx, t.on_message);
    JS_FreeValue(ctx, t.on_streams);
    t.on_message = JS_DupValue(ctx, argv[0]);
    t.on_streams = JS_DupValue(ctx, argv[1]);
    return JS_UNDEFINED;
  }
  NATIVE(post) {
    size_t length;
    const char* text = JS_ToCStringLen(ctx, &length, argv[0]);
    if (!text) return JS_EXCEPTION;
    T::of(ctx).host.post({text, length});
    JS_FreeCString(ctx, text);
    return JS_UNDEFINED;
  }
  NATIVE(now) { return JS_NewFloat64(ctx, T::of(ctx).now()); }
  NATIVE(wake) { JS_ToFloat64(ctx, &T::of(ctx).timer_at, argv[0]); return JS_UNDEFINED; }
  NATIVE(request_frame) { T::of(ctx).host.request_frame(); return JS_UNDEFINED; }

  NATIVE(measure) {
    T& t = T::of(ctx);
    t.flush();
    const Measured m = t.host.measure(id(ctx, argv[0]));
    static_assert(sizeof m == 14 * sizeof(float));
    const float* v = &m.x;
    JSValue items[14];
    for (int i = 0; i < 14; i++) items[i] = JS_NewFloat64(ctx, v[i]);
    return JS_NewArrayFrom(ctx, 14, items);
  }
  NATIVE(style) {
    T& t = T::of(ctx);
    const char* name = JS_ToCString(ctx, argv[1]);
    if (!name) return JS_EXCEPTION;
    t.flush();
    const std::string value = t.host.style(id(ctx, argv[0]), name);
    JS_FreeCString(ctx, name);
    return JS_NewStringLen(ctx, value.data(), value.size());
  }
  NATIVE(path_length) { T& t = T::of(ctx); t.flush(); return JS_NewFloat64(ctx, t.host.path_length(id(ctx, argv[0]))); }
  NATIVE(marks) { T& t = T::of(ctx); t.flush(); return JS_NewUint32(ctx, t.host.marks()); }
  NATIVE(view) {
    T& t = T::of(ctx);
    t.flush();
    const std::string json = t.host.view();
    return JS_ParseJSON(ctx, json.c_str(), json.size(), "view");
  }
  NATIVE(media) {
    T& t = T::of(ctx);
    JSValue o = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, o, "reducedMotion", JS_NewBool(ctx, t.host.reduced_motion()));
    JS_SetPropertyStr(ctx, o, "dark", JS_NewBool(ctx, t.host.dark()));
    return o;
  }
  NATIVE(locale) {
    const Locale l = system_locale();
    JSValue o = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, o, "decimal", JS_NewString(ctx, l.decimal.c_str()));
    JS_SetPropertyStr(ctx, o, "group", JS_NewString(ctx, l.group.c_str()));
    return o;
  }
  NATIVE(format_date) {
    double ms = 0;
    JS_ToFloat64(ctx, &ms, argv[0]);
    const char* options = JS_ToCString(ctx, argv[1]);
    if (!options) return JS_EXCEPTION;
    const std::string text = system_date(ms, options);
    JS_FreeCString(ctx, options);
    return JS_NewStringLen(ctx, text.data(), text.size());
  }
  NATIVE(compare) {
    size_t a_size, b_size;
    const char* a = JS_ToCStringLen(ctx, &a_size, argv[0]);
    const char* b = JS_ToCStringLen(ctx, &b_size, argv[1]);
    if (!a || !b) return JS_EXCEPTION;
    const int order = system_compare({a, a_size}, {b, b_size});
    JS_FreeCString(ctx, a);
    JS_FreeCString(ctx, b);
    return JS_NewInt32(ctx, order);
  }
  NATIVE(canvas_begin) { return begin_canvas(ctx, id(ctx, argv[0])); }
  NATIVE(canvas_end) { return JS_NewBool(ctx, end_canvas(ctx, JS_ToBool(ctx, argv[0]))); }
  NATIVE(canvas_forget) { forget_canvas(ctx, id(ctx, argv[0])); return JS_UNDEFINED; }

  static const JSCFunctionListEntry functions[];
};

const JSCFunctionListEntry Native::functions[] = {
    JS_CFUNC_MAGIC_DEF("element", 4, (command<3, 1>), DIA_C_ELEMENT),
    JS_CFUNC_MAGIC_DEF("text", 4, (command<3, 1>), DIA_C_TEXT),
    JS_CFUNC_MAGIC_DEF("move", 3, (command<3, 0>), DIA_C_MOVE),
    JS_CFUNC_MAGIC_DEF("remove", 1, (command<1, 0>), DIA_C_REMOVE),
    JS_CFUNC_MAGIC_DEF("set", 3, (command<1, 2>), DIA_C_SET),
    JS_CFUNC_MAGIC_DEF("unset", 2, (command<1, 1>), DIA_C_UNSET),
    JS_CFUNC_MAGIC_DEF("data", 2, (command<1, 1>), DIA_C_DATA),
    JS_CFUNC_MAGIC_DEF("wants", 1, (command<1, 0>), DIA_C_WANTS),
    JS_CFUNC_MAGIC_DEF("observe", 1, (command<1, 0>), DIA_C_OBSERVE),
    JS_CFUNC_MAGIC_DEF("cancel", 2, (command<2, 0>), DIA_C_CANCEL),
    JS_CFUNC_MAGIC_DEF("finishAnimations", 0, (command<0, 0>), DIA_C_FINISH_ALL),
    JS_CFUNC_MAGIC_DEF("reveal", 3, (command<3, 0>), DIA_C_REVEAL),
    JS_CFUNC_MAGIC_DEF("focus", 2, (command<2, 0>), DIA_C_FOCUS),
    JS_CFUNC_MAGIC_DEF("blur", 1, (command<1, 0>), DIA_C_BLUR),
    JS_CFUNC_MAGIC_DEF("select", 3, (command<3, 0>), DIA_C_SELECT),
    JS_CFUNC_DEF("animate", 5, animate),
    JS_CFUNC_DEF("scroll", 4, scroll),
    JS_CFUNC_DEF("capture", 1, capture),
    JS_CFUNC_DEF("captured", 0, captured),
    JS_CFUNC_DEF("listen", 2, listen),
    JS_CFUNC_DEF("connect", 1, connect),
    JS_CFUNC_DEF("post", 1, post),
    JS_CFUNC_DEF("now", 0, now),
    JS_CFUNC_DEF("wake", 1, wake),
    JS_CFUNC_DEF("requestFrame", 0, request_frame),
    JS_CFUNC_DEF("measure", 1, measure),
    JS_CFUNC_DEF("style", 2, style),
    JS_CFUNC_DEF("pathLength", 1, path_length),
    JS_CFUNC_DEF("marks", 0, marks),
    JS_CFUNC_DEF("view", 0, view),
    JS_CFUNC_DEF("media", 0, media),
    JS_CFUNC_DEF("locale", 0, locale),
    JS_CFUNC_DEF("formatDate", 2, format_date),
    JS_CFUNC_DEF("compare", 2, compare),
    JS_CFUNC_DEF("beginCanvas", 1, canvas_begin),
    JS_CFUNC_DEF("endCanvas", 1, canvas_end),
    JS_CFUNC_DEF("forgetCanvas", 1, canvas_forget),
};
#undef NATIVE

// ---------------------------------------------------------------- the thread

// QuickJS asks for the size of a block without saying whose it is.
thread_local const PrivateHeap* t_heap = nullptr;

constexpr JSMallocFunctions kPrivateHeap = {
    [](void* heap, size_t count, size_t size) { return static_cast<PrivateHeap*>(heap)->allocate(count * size, true); },  // it has checked for overflow
    [](void* heap, size_t size) { return static_cast<PrivateHeap*>(heap)->allocate(size); },
    [](void* heap, void* block) { static_cast<PrivateHeap*>(heap)->free(block); },
    [](void* heap, void* block, size_t size) { return static_cast<PrivateHeap*>(heap)->resize(block, size); },
    [](const void* block) { return block ? t_heap->size_of(block) : 0; }};

void Script::Thread::set_up() {
  t_heap = &heap;
  rt = JS_NewRuntime2(&kPrivateHeap, &heap);
  JS_SetRuntimeOpaque(rt, this);
  JS_SetMemoryLimit(rt, kMemory);
  JS_SetMaxStackSize(rt, kStack);
  JS_SetInterruptHandler(rt, [](JSContext*, void* self) -> int { return static_cast<Thread*>(self)->stop; }, this);
  JS_SetHostPromiseRejectionTracker(rt, [](JSContext* c, JSValueConst promise, JSValueConst reason, bool handled, void* self) {
    auto& t = *static_cast<Thread*>(self);
    if (handled) t.rejected.erase(JS_VALUE_GET_PTR(promise));
    else t.rejected[JS_VALUE_GET_PTR(promise)] = Thread::of(c).describe(reason);
  }, this);
  ctx = JS_NewContext(rt);
  add_canvas_classes(ctx, &out, &host);
  JSValue native = JS_NewObject(ctx);
  JS_SetPropertyFunctionList(ctx, native, Native::functions, int(std::size(Native::functions)));
  JSValue global = JS_GetGlobalObject(ctx);
  JS_SetPropertyStr(ctx, global, "__dia", native);
  JS_FreeValue(ctx, global);
}

void Script::Thread::clean_up() {
  for (JSValue v : {handlers, on_message, on_streams}) JS_FreeValue(ctx, v);
  free_canvas(ctx);
  JS_FreeContext(ctx);
  JS_FreeRuntime(rt);
}

void Script::Thread::run() {
  set_up();
  JSValue result = JS_Eval(ctx, source.c_str(), source.size(), "engine/ui.js", JS_EVAL_TYPE_GLOBAL);
  if (JS_IsException(result)) {
    log_exception();
    host.post(R"({"t":"fatal","m":"the script doesn't start"})");
  }
  JS_FreeValue(ctx, result);
  source = {};
  finish_task();

  while (!stop) {
    std::function<void(Thread&)> task;
    double frame = -1;
    bool timer = false;
    {
      std::lock_guard lock(mutex);
      if (!tasks.empty()) { task = std::move(tasks.front()); tasks.pop_front(); }
      else if (now() >= timer_at) timer = true;
      else frame = std::exchange(frame_time, -1);
    }
    if (!task && !timer && frame < 0) {
      wake.wait(own_clock ? timer_at - now() : kNever);
      continue;
    }
    const double started = running();
    if (task) task(*this);
    else if (timer) {
      timer_at = kNever;  // runTimers sets the next one
      send("timers", {JS_NewFloat64(ctx, now())});
    } else {
      copy_streams();
      send("frame", {JS_NewFloat64(ctx, frame)});
      finish_task();
      send("draw", {JS_NewFloat64(ctx, frame)});
    }
    finish_task();
    if (frame >= 0) host.frame_done(frame);
    busy = busy + running() - started;
  }
  clean_up();
}

void Script::Thread::finish_task() {
  JSContext* c;
  int more;
  while (!stop && (more = JS_ExecutePendingJob(rt, &c)) != 0)
    if (more < 0) log_exception();
  for (const auto& [_, reason] : std::exchange(rejected, {})) send("rejected", {text(reason)});
  flush();
}

void Script::Thread::flush() {
  if (stop || out.words.empty()) return;  // nobody should see half of what an interrupted handler wanted to do
  host.commands(out.words, out.text);
  out.words.clear();
  out.text.clear();
}

JSValue Script::Thread::call(JSValueConst function, std::initializer_list<JSValue> args) {
  JSValue result = JS_UNDEFINED;
  if (JS_IsFunction(ctx, function)) result = JS_Call(ctx, function, JS_UNDEFINED, int(args.size()), const_cast<JSValue*>(args.begin()));
  for (JSValue a : args) JS_FreeValue(ctx, a);
  if (JS_IsException(result)) {
    log_exception();
    result = JS_UNDEFINED;
  }
  return result;
}
JSValue Script::Thread::call(const char* name, std::initializer_list<JSValue> args) {
  JSValue function = JS_IsObject(handlers) ? JS_GetPropertyStr(ctx, handlers, name) : JS_UNDEFINED;
  JSValue result = call(function, args);
  JS_FreeValue(ctx, function);
  return result;
}

std::string Script::Thread::describe(JSValueConst value) {
  std::string text;
  if (const char* message = JS_ToCString(ctx, value)) {
    text = message;
    JS_FreeCString(ctx, message);
  }
  if (JS_IsError(value)) {
    JSValue stack = JS_GetPropertyStr(ctx, value, "stack");
    if (const char* s = JS_ToCString(ctx, stack)) {
      (text += '\n') += s;
      JS_FreeCString(ctx, s);
    }
    JS_FreeValue(ctx, stack);
  }
  return text;
}
void Script::Thread::log_exception() {
  JSValue error = JS_GetException(ctx);
  if (!stop) log("error", describe(error));
  JS_FreeValue(ctx, error);
}
void Script::Thread::log(const char* level, std::string_view message) {
  JSValue quoted = JS_JSONStringify(ctx, text(message), JS_UNDEFINED, JS_UNDEFINED);
  const char* s = JS_ToCString(ctx, quoted);
  host.post(std::string(R"({"t":"log","l":")") + level + R"(","m":)" + (s ? s : "\"\"") + "}");
  JS_FreeCString(ctx, s);
  JS_FreeValue(ctx, quoted);
}

void Script::Thread::copy_streams() {
  std::vector<StreamPlace> places;
  {
    std::lock_guard lock(mutex);
    if (!numbers_changed) return;
    numbers_changed = false;
    if (new_places.empty()) std::copy_n(new_numbers.begin(), std::min(new_numbers.size(), numbers.size()), numbers.begin());
    else { numbers = new_numbers; places = std::exchange(new_places, {}); }
  }
  if (places.empty()) return;
  // The script reads our copy directly. It never moves again: its size is fixed by the contract.
  JSValue buffer = JS_NewArrayBuffer(ctx, reinterpret_cast<uint8_t*>(numbers.data()), numbers.size() * sizeof(float), 0, nullptr, nullptr, false);
  JSValue array = JS_NewTypedArray(ctx, 1, &buffer, JS_TYPED_ARRAY_FLOAT32);
  JS_FreeValue(ctx, buffer);
  JSValue names = JS_NewObject(ctx);
  for (const auto& p : places) {
    JSValue range[2] = {JS_NewUint32(ctx, p.offset), JS_NewUint32(ctx, p.length)};
    JS_SetPropertyStr(ctx, names, p.name.c_str(), JS_NewArrayFrom(ctx, 2, range));
  }
  JS_FreeValue(ctx, call(on_streams, {array, names}));
}

void Script::Thread::deliver(const Event& e) {
  const auto object = [&](std::initializer_list<std::pair<const char*, JSValue>> fields) {
    JSValue o = JS_NewObject(ctx);
    for (const auto& [name, value] : fields) JS_SetPropertyStr(ctx, o, name, value);
    return o;
  };
  const auto num = [&](double d) { return JS_NewFloat64(ctx, d); };
  const auto whole = [&](int64_t i) { return JS_NewInt64(ctx, i); };
  const auto yes = [&](bool b) { return JS_NewBool(ctx, b); };
  JSValue allowed = JS_UNDEFINED;
  switch (e.kind) {
    case Event::Pointer:
      allowed = call("pointer", {text(e.what), whole(e.target), object({{"x", num(e.x)}, {"y", num(e.y)}, {"dx", num(e.dx)}, {"dy", num(e.dy)}, {"button", whole(e.button)}, {"buttons", whole(e.buttons)}, {"mods", whole(e.mods)}, {"clicks", whole(e.clicks)}, {"touch", yes(e.touch)}})});
      break;
    case Event::Key:
      allowed = call("key", {text(e.what), whole(e.target), object({{"key", text(e.text)}, {"code", text(e.code)}, {"mods", whole(e.mods)}, {"repeat", yes(e.repeat)}})});
      break;
    case Event::Press: send("press", {whole(e.target)}); break;
    case Event::Focus: send("focus", {whole(e.from), whole(e.target)}); break;
    case Event::Edited:
      send("edited", {whole(e.target), object({{"value", text(e.text)}, {"checked", yes(e.checked)}, {"start", whole(e.start)}, {"end", whole(e.end)}}), object({{"data", e.code.empty() ? JS_NULL : text(e.code)}, {"inputType", text(e.what)}, {"final", yes(e.final)}})});
      break;
    case Event::Selected: send("selected", {whole(e.target), whole(e.start), whole(e.end)}); break;
    case Event::Submit: send("submit", {whole(e.target)}); break;
    case Event::Scrolled: send("scrolled", {whole(e.target), num(e.y), num(e.x)}); break;
    case Event::Motion: send("motion", {text(e.what), whole(e.target), text(e.text), num(e.x)}); break;
    case Event::Resized: send("resized", {whole(e.target), num(e.w), num(e.h), num(e.outer_w), num(e.outer_h), num(e.x), num(e.y)}); break;
    case Event::WindowResized: send("windowResized", {num(e.w), num(e.h), num(e.x)}); break;
    case Event::WindowActive: send("windowActive", {yes(e.from), whole(e.target)}); break;
    case Event::MediaChanged: send("mediaChanged", {}); break;
  }
  if (e.number) {
    out.put(uint32_t(DIA_C_ANSWER));
    out.put(e.number);
    out.put(uint32_t(JS_ToBool(ctx, allowed) != 0));
  }
  JS_FreeValue(ctx, allowed);
}

// ---------------------------------------------------------------- from other threads

Script::Script(ScriptHost& host, std::string source, bool own_clock) : thread_(std::make_unique<Thread>(host, std::move(source), own_clock)) {}
Script::~Script() = default;
void Script::stop() { thread_->end(); }
void Script::join() { thread_->join(); }

void Script::message(std::string json) {
  thread_->add([json = std::move(json)](Thread& t) { JS_FreeValue(t.ctx, t.call(t.on_message, {t.text(json)})); });
}
void Script::event(Event e) {
  thread_->add([e = std::move(e)](Thread& t) { t.deliver(e); });
}
void Script::frame(double time) {
  {
    std::lock_guard lock(thread_->mutex);
    thread_->frame_time = time;
  }
  thread_->wake.set();
}
void Script::streams(std::span<const float> numbers, const std::vector<StreamPlace>& places) {
  const bool first = !places.empty();
  {
    std::lock_guard lock(thread_->mutex);
    thread_->new_numbers.assign(numbers.begin(), numbers.end());
    if (first) thread_->new_places = places;
    thread_->numbers_changed = true;
  }
  if (first) thread_->add([](Thread& t) { t.copy_streams(); });
}
double Script::now() const { return thread_->now(); }
void Script::set_time(double ms) {
  { std::lock_guard lock(thread_->mutex); thread_->set = ms; }
  thread_->wake.set();
}
double Script::busy() const { return thread_->busy; }

}  // namespace dia::engine
