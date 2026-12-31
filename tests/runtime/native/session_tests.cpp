// Tests of the core in Blood, the way the runtime uses it. The UIs are fake and the clock is virtual, so minutes pass in no time.
#include <algorithm>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <thread>
#include <utility>
#include <variant>

#include "../../../runtime/src/core.h"
#include "../../../runtime/src/core/json.h"
#include "../../../runtime/src/core/package.h"
#include "check.h"

using namespace dia;

// Each test gets a folder in here. Two runs at the same time have different ones, and main() removes it.
static const std::filesystem::path& test_folders() {
  static const auto folder = std::filesystem::temp_directory_path() / ("dia-session-tests-" + std::to_string(std::random_device()()));
  return folder;
}

static const char* const kContract = R"({
  "format": 1, "hash": "abc",
  "types": {
    "Track": {"k":"object","fields":{"id":{"k":"string"},"title":{"k":"string"},"liked":{"k":"boolean"},"note":{"k":"string"}},"optional":["note"]},
    "Tree": {"k":"object","fields":{"name":{"k":"string"},"children":{"k":"array","of":{"k":"ref","name":"Tree"}}},"optional":[]}
  },
  "data": {
    "tracks": {"k":"array","of":{"k":"ref","name":"Track"}},
    "currentId": {"k":"union","of":[{"k":"string"},{"k":"null"}]},
    "volume": {"k":"number"},
    "repeat": {"k":"union","of":[{"k":"literal","value":"off"},{"k":"literal","value":"all"},{"k":"literal","value":"one"}]},
    "scores": {"k":"record","of":{"k":"number"}}
  },
  "streams": {"spectrum": {"length": 48}, "wave": {"length": 100}},
  "commands": {
    "play": {"params":[{"name":"id","type":{"k":"string"},"optional":true}],"returns":null},
    "seek": {"params":[{"name":"sec","type":{"k":"number"}}],"returns":null},
    "add": {"params":[{"name":"track","type":{"k":"ref","name":"Track"}}],"returns":null},
    "plant": {"params":[{"name":"tree","type":{"k":"ref","name":"Tree"}}],"returns":null},
    "setRepeat": {"params":[{"name":"mode","type":{"k":"union","of":[{"k":"literal","value":"off"},{"k":"literal","value":"all"}]}}],"returns":null},
    "search": {"params":[{"name":"text","type":{"k":"string"}}],"returns":{"k":"array","of":{"k":"ref","name":"Track"}}}
  },
  "source": ""
})";

static std::string package_bytes(const std::string& header, const std::string& body) {
  std::string out = "DIA1";
  for (int i = 0; i < 4; ++i) out += static_cast<char>(header.size() >> (8 * i));
  return out + header + body;
}
static std::string simple_package(const std::string& name, const std::string& uses = "{}") {
  return package_bytes(R"({"format":1,"name":")" + name + R"(","created":"2026-01-01T00:00:00Z","uses":)" + uses +
                           R"(,"files":[{"path":"web/index.html","size":2,"type":"text/html"},{"path":"src/App.svelte","size":3}]})", "hiabc");
}

// "tracks[3].liked" is "tracks", then 3, then "liked". Messages to a UI have no other paths.
using Step = std::variant<std::string, size_t>;
static std::vector<Step> steps(std::string_view path) {
  std::vector<Step> out;
  for (size_t i = 0; i < path.size();) {
    const size_t end = std::min(path.find_first_of(".[]", i), path.size());
    if (i > 0 && path[i - 1] == '[') out.emplace_back(static_cast<size_t>(std::stoull(std::string(path.substr(i, end - i)))));
    else if (end > i) out.emplace_back(std::string(path.substr(i, end - i)));
    i = end + 1;
  }
  return out;
}

// What a UI does with the messages, to compare its copy with the app's.
static void apply(Json& data, const Json& m) {
  const std::string t = m.text("t");
  if (t == "batch") {
    for (const Json& one : m.find("m")->items()) apply(data, one);
    return;
  }
  const std::vector<Step> path = steps(m.text("p"));
  Json* at = &data;
  const size_t last = path.size() - (t == "set" ? 1 : 0);
  for (size_t i = 0; i < last && at; ++i)
    at = std::holds_alternative<size_t>(path[i]) ? &at->items().at(std::get<size_t>(path[i])) : at->find(std::get<std::string>(path[i]));
  if (!CHECK(at != nullptr)) return;
  if (t == "set") {
    if (const auto* index = std::get_if<size_t>(&path.back())) at->items().at(*index) = *m.find("v");
    else at->set(std::get<std::string>(path.back()), *m.find("v"));
  } else {
    auto& items = at->items();
    const auto i = items.begin() + static_cast<std::ptrdiff_t>(m.num("i"));
    items.erase(i, i + static_cast<std::ptrdiff_t>(m.num("n")));
    const auto& v = m.find("v")->items();
    items.insert(items.begin() + static_cast<std::ptrdiff_t>(m.num("i")), v.begin(), v.end());
  }
}

// ---- fake world for the session ------------------------------------------------------------------------------------

struct World;
struct Session;

// What the core remembers on disk. It saves every change at once.
struct Library {
  struct Entry {
    std::string id, status, reason;
  };
  std::filesystem::path folder;

  explicit Library(std::filesystem::path f) : folder(std::move(f)) {}
  Json read() const {
    std::string text;
    Json json;
    read_file(folder / "library.json", text);
    parse_json(text, json);
    return json;
  }
  std::string current() const { return read().text("current"); }
  bool can_go_back() const { return !read().find("back")->items().empty(); }
  std::string previous() const { return read().find("back")->items().back().string(); }
  std::vector<Entry> entries() const {
    std::vector<Entry> out;
    const Json all = read();
    for (const Json& e : all.find("packages")->items()) out.push_back({e.text("id"), e.text("status"), e.text("reason")});
    return out;
  }
  std::optional<Entry> find(const std::string& id) const {
    for (const Entry& e : entries())
      if (e.id == id) return e;
    return std::nullopt;
  }
  std::filesystem::path file(const std::string& id) const { return folder / "packages" / (id + ".dia"); }
};

// A UI that behaves as its package's name says.
struct FakeSurface final : Surface {
  World& world;
  SurfaceClient& client;
  std::string name;
  bool awake = true, stuck = false, stopped = false, showing = false;
  const bool by_engine;
  std::vector<std::string> received;
  Json data;       // what it was told
  Json state;      // its view state
  bool started = false;
  double busy_until = 0;  // its script is at work until then, and says everything else after that
  std::shared_ptr<bool> alive = std::make_shared<bool>(true);

  FakeSurface(World& w, SurfaceClient& c, std::string n);
  ~FakeSurface() override;
  void later(double ms, std::function<void()> f);
  void say(std::string text, double ms = 1);
  // The user clicks something, and the UI has to work for some time before it calls the app.
  void click(const std::string& what, double work_ms);
  void stop() override { stopped = stuck = true; }
  void send(std::string_view json) override;
  void send_streams() override { received.push_back("streams"); }
  bool in_browser() const override { return !by_engine; }
  void ask_browser(std::function<void()> done) override;
  void after_paint(std::function<void()> done) override;
  void set_awake(bool a) override { awake = a; }
  void capture(const std::string&, std::function<void(std::string)> done) override {
    later(20, [this, done] {
      if (!stuck && awake) done("");
    });
  }
  void measure(double ms, std::function<void(std::vector<double>, std::string)> done) override {
    later(ms, [this, done] {
      if (!stuck && awake) done({16, 17, 16, 40}, "");
    });
  }
};

struct World final : CoreHost {
  double time = 1000;
  double alarm = kNever;
  std::multimap<double, std::function<void()>> tasks;
  std::vector<FakeSurface*> surfaces;  // alive, in order of creation
  FakeSurface* on_screen = nullptr;
  std::vector<Event> events;
  std::filesystem::path folder;
  std::shared_ptr<Desk> desk;
  std::unique_ptr<Library> library;
  std::unique_ptr<Session> session;
  int blank_moments = 0;
  bool browser_hangs = false;  // no UI gets anything through any more, and no new one starts
  bool every_browser_hangs = false;
  double answer_ms = 1;        // how long the browser takes for a simple question
  double lag = 0;              // how late the app's thread gets to its ticks
  int browsers_ended = 0;
  bool with_engine = true;     // for UIs whose names start with "engine"
  bool engine_draws = true;

  explicit World(const std::string& test, bool keep_folder = false) {
    folder = test_folders() / test;
    std::error_code ec;
    if (!keep_folder) std::filesystem::remove_all(folder, ec);
    std::filesystem::create_directories(folder);
    write_file(folder / "builtin.dia", simple_package("builtin"));
    bool changed;
    std::string error;
    desk = Desk::open(kContract, true, error);
    CHECK_EQ(error, "");
    library = std::make_unique<Library>(folder / "data");
    for (const auto& [name, value] : {std::pair("tracks", "[]"), {"currentId", "null"}, {"volume", "0.5"}, {"repeat", "\"off\""}, {"scores", "{}"}})
      desk->set(name, value, changed, error);
  }
  // Like a crash: nothing gets the chance to say goodbye.
  ~World() { session.reset(); }

  void open(bool fresh = false);
  std::string package(const std::string& name, const std::string& uses = "{}") {
    const auto file = folder / (name + ".dia");
    write_file(file, simple_package(name, uses));
    return path_to_utf8(file);
  }

  std::unique_ptr<Surface> create_surface(std::shared_ptr<const Package> p, bool engine, SurfaceClient& client) override {
    with_engine = engine;
    CHECK(p->find("web/index.html") && p->find("web/index.html")->bytes == "hi");
    return std::make_unique<FakeSurface>(*this, client, p->name());
  }
  double start_limit() override { return 5000; }
  void end_browser() override {
    browser_hangs = every_browser_hangs;
    ++browsers_ended;
    lose_all();
  }
  void lose_all() {
    for (FakeSurface* s : surfaces)
      if (s->in_browser()) s->later(0, [s] { s->client.surface_lost(Loss::kBrowser, "the browser process ended"); });
    if (on_screen && on_screen->in_browser()) on_screen = nullptr;
  }
  void show(Surface& next, Surface* previous) override {
    if (when_showing) when_showing();
    CHECK(!previous || previous == on_screen || !on_screen);
    if (on_screen) on_screen->showing = false;
    on_screen = &static_cast<FakeSurface&>(next);
    on_screen->showing = true;
    CHECK(on_screen->awake);
  }
  double now() override { return time; }
  void set_alarm(double when) override { alarm = when; }
  void emit(Event e) override {
    if (when_told) when_told(e);
    events.push_back(std::move(e));
  }
  std::function<void()> when_showing;
  std::function<void(const Event&)> when_told;
  void answer(uint64_t client, std::string line) override;
  Window window() override { return {1200, 800, 2}; }
  Usage usage() override { return {time / 10, 50, asleep}; }
  bool asleep = false;
  std::vector<float> stream_values() override { return std::vector<float>(148, 0.25f); }
  void call_after(double ms, std::function<void()> task) override { tasks.emplace(time + ms, std::move(task)); }

  void tick();
  void run(double ms) {
    const double end = time + ms;
    for (;;) {
      const double next = std::min(alarm, tasks.empty() ? kNever : tasks.begin()->first);
      if (next > end) break;
      time = std::max(time, next);
      if (!tasks.empty() && tasks.begin()->first <= time) {
        const auto task = std::move(tasks.begin()->second);
        tasks.erase(tasks.begin());
        task();
      } else {
        time += lag;
        alarm = kNever;
        tick();
      }
    }
    time = end;
  }

  std::string showing() const { return on_screen ? on_screen->name : "nothing"; }
  int count(EventType type) const { return static_cast<int>(std::count_if(events.begin(), events.end(), [&](const Event& e) { return e.type == type; })); }
  std::string last(EventType type) const {
    for (size_t i = events.size(); i-- > 0;)
      if (events[i].type == type) {
        Json j;
        parse_json(events[i].json, j);
        return type == EventType::kCall ? events[i].name + events[i].json : j.is_object() ? j.text("reason") : j.string();
      }
    return "none";
  }
  void set(const char* path, const std::string& json) {
    bool changed;
    std::string error;
    CHECK(desk->set(path, json, changed, error));
  }
};

// What the tests ask of a session. Questions get in the way they do for tools: as requests from the control pipe.
struct Outcome {
  bool swapped = false;
  std::string reason;
  double ms = 0;
  bool state_reset = false;
  Json log = Json::array();
};

struct Session {
  using Reply = std::function<void(const Json&)>;
  Core core;
  uint64_t last_client = 0;
  std::map<uint64_t, Reply> waiting;
  Desk& desk;

  Session(World& w, bool fresh)
      : core(w, w.desk, {path_to_utf8(w.folder / "data"), path_to_utf8(w.folder / "builtin.dia"), "com.example.test", fresh, true}), desk(*w.desk) {}

  void ask(const std::string& line, Reply reply) {
    const uint64_t client = ++last_client;
    waiting[client] = std::move(reply);
    core.control(client, line);
  }
  void push(const std::string& path, std::function<void(const Outcome&)> done = nullptr) {
    if (!done) return core.push(path);
    ask(to_json(Json::object().set("op", "push").set("path", path)), [done](const Json& a) {
      CHECK(a.flag("ok"));
      done({a.text("result") == "swapped", a.text("reason"), a.num("ms"), a.flag("stateReset"), *a.find("log")});
    });
  }
  bool rollback(const char* why) { return core.rollback(why); }
  void reset(const char* why) { core.reset(why); }
  void rescue() { core.rescue(); }
  void close() { core.close(); }
  void set_visible(bool visible) { core.set_visible(visible); }
  void flush() { core.flush(); }
  void flush_answers() { core.flush_answers(); }
  bool reply(uint64_t id, const Json& value, std::string& error) { return desk.reply(id, to_json(value), error); }
  bool fail(uint64_t id, const char* why, std::string& error) { return desk.fail(id, why, error); }
  void ask_state(std::function<void(std::string error)> done) {
    ask(R"({"op":"state"})", [done](const Json& a) { done(a.text("error")); });
  }
  void capture(std::function<void(std::string error)> done) {
    ask(R"({"op":"capture","path":)" + to_json(Json(path_to_utf8(test_folders() / "x.png"))) + "}", [done](const Json& a) { done(a.text("error")); });
  }
  void measure(int ms, std::function<void(std::string error)> done) {
    ask(R"({"op":"perf","ms":)" + std::to_string(ms) + "}", [done](const Json& a) { done(a.text("error")); });
  }
  Json describe() {
    Json info;
    ask(R"({"op":"info"})", [&](const Json& a) { info = a; });
    return info;
  }
};

void World::open(bool fresh) {
  session = std::make_unique<Session>(*this, fresh);
  session->core.launch();
}
void World::tick() { session->core.tick(); }
void World::answer(uint64_t client, std::string line) {
  const auto it = session->waiting.find(client);
  if (!CHECK(it != session->waiting.end())) return;
  const auto reply = std::move(it->second);
  session->waiting.erase(it);
  Json a;
  CHECK(parse_json(line, a));
  reply(a);
}

FakeSurface::FakeSurface(World& w, SurfaceClient& c, std::string n)
    : world(w), client(c), name(std::move(n)), by_engine(w.with_engine && name.starts_with("engine")) {
  world.surfaces.push_back(this);
  if (name.starts_with("wont-start")) {
    later(5, [this] { client.surface_lost(Loss::kSurface, "its process couldn't be started"); });
    return;
  }
  later(20, [this] {
    if (world.browser_hangs && in_browser()) return;
    client.surface_loading();
    if (name.starts_with("floods-on-load")) stuck = world.browser_hangs = true;
    if (name.starts_with("throws")) return say(R"({"t":"_error","m":"TypeError: x is undefined"})", 5);
    if (name.starts_with("silent")) return;
    if (name.starts_with("old-kit")) return say(R"({"t":"hello","v":9})");
    say(R"({"t":"hello","v":1})", 5);
  });
}
FakeSurface::~FakeSurface() {
  std::erase(world.surfaces, this);
  if (world.on_screen == this) {
    world.on_screen = nullptr;
    ++world.blank_moments;
  }
}
void FakeSurface::later(double ms, std::function<void()> f) {
  world.tasks.emplace(world.time + ms, [weak = std::weak_ptr(alive), f = std::move(f)] {
    if (weak.lock()) f();
  });
}
void FakeSurface::say(std::string text, double ms) {
  later(std::max(ms, busy_until - world.time), [this, text = std::move(text)] {
    if (!stuck && !(world.browser_hangs && in_browser())) client.surface_message(text);
  });
}
void FakeSurface::click(const std::string& what, double work_ms) {
  busy_until = std::max(busy_until, world.time) + work_ms;
  say(R"({"t":"call","m":"play","a":[")" + what + R"("]})");
}
void FakeSurface::ask_browser(std::function<void()> done) {
  later(world.answer_ms, [this, done = std::move(done)] {
    if (!world.browser_hangs) done();
    else ask_browser(done);  // it's still in the queue
  });
}
void FakeSurface::after_paint(std::function<void()> done) {
  if (name.starts_with("never-paints")) return;
  later(30, [this, done = std::move(done)] {
    if (!stuck && awake && !(world.browser_hangs && in_browser())) done();
  });
}
void FakeSurface::send(std::string_view json) {
  received.emplace_back(json);
  if (stuck) return;
  Json m;
  if (!CHECK(parse_json(json, m))) return;
  const std::string t = m.text("t");
  if (t == "start") {
    data = *m.find("data");
    state = *m.find("state");
    started = true;
    const bool old_state = state.is_object() && !state.members().empty();
    if (name.starts_with("needs-fresh") && old_state) return say(R"({"t":"fatal","m":"can't read the old state"})", 5);
    if (name.starts_with("hangs-on-old-state") && old_state) { stuck = true; return; }
    if (name.starts_with("loops-on-mount")) { stuck = true; return; }
    if (name.starts_with("floods-on-mount")) { stuck = world.browser_hangs = true; return; }
    if (name.starts_with("requests-on-mount")) {
      stuck = world.browser_hangs = true;
      return later(300, [this] { client.surface_lost(Loss::kSurface, "it requested files in an endless loop"); });
    }
    if (name.starts_with("mounts-blank")) return say(R"({"t":"mounted","marks":0,"ms":3})", 5);
    if (name.starts_with("eager")) say(R"({"t":"call","m":"play","a":["now"]})", 2);
    if (name.starts_with("asks")) {
      say(R"({"t":"call","m":"play","a":["first"]})", 2);
      say(R"({"t":"call","m":"search","a":["x"],"id":41})", 3);
    }
    if (name.starts_with("dies-on-mount")) return later(3, [this] { client.surface_lost(Loss::kSurface, "its process crashed"); });
    if (state.is_null()) state = Json::object().set("from", name).set("n", 0);
    if (by_engine && !world.engine_draws) return later(3, [this] { client.surface_lost(Loss::kEngine, "no graphics here"); });
    say(R"({"t":"mounted","marks":7,"ms":3})", 15);
  } else if (t == "ping") {
    say(R"({"t":"pong","n":)" + to_json(*m.find("n")) + "}", 2);
  } else if (t == "keep") {
    if (!name.starts_with("keeps-silent")) say(R"({"t":"state","v":)" + to_json(state.set("n", state.num("n") + 1)) + "}", 3);
  } else if (t == "set" || t == "splice" || t == "batch") {
    CHECK(started);
    apply(data, m);
  }
}

// ---- session -------------------------------------------------------------------------------------------------------

TEST(session_starts_with_the_builtin_ui) {
  World w("start");
  w.open();
  CHECK_EQ(w.showing(), "nothing");
  w.run(200);
  CHECK_EQ(w.showing(), "builtin");
  CHECK_EQ(w.count(EventType::kSwapped), 1);
  CHECK_EQ(w.last(EventType::kSwapped), "launch");
  CHECK_EQ(w.on_screen->received[0], "streams");
  CHECK(w.on_screen->received[1].starts_with(R"({"t":"start","data":{"tracks":[],"currentId":null,"volume":0.5,)"));
  CHECK(w.on_screen->received[1].ends_with(R"("state":null,"reason":"launch"})"));
  CHECK_EQ(w.on_screen->received[2], R"({"t":"shown"})");
  w.run(60000);
  CHECK_EQ(w.showing(), "builtin");
  // One ping per second and nothing else.
  const auto pings = std::count_if(w.on_screen->received.begin(), w.on_screen->received.end(), [](const std::string& s) { return s.find("ping") != std::string::npos; });
  CHECK(pings >= 59 && pings <= 61);
}

TEST(session_swaps_and_keeps_state) {
  World w("swap");
  w.open();
  w.run(200);
  Outcome outcome;
  w.session->push(w.package("next"), [&](const Outcome& o) { outcome = o; });
  w.run(30);
  CHECK_EQ(w.showing(), "builtin");
  CHECK_EQ(w.surfaces.size(), size_t{2});
  w.run(100);
  CHECK_EQ(w.showing(), "next");
  CHECK(outcome.swapped && !outcome.state_reset);
  CHECK(outcome.ms > 50 && outcome.ms < 100);
  CHECK_EQ(w.on_screen->state.text("from"), "builtin");
  CHECK(w.on_screen->received[1].ends_with(R"("reason":"swap"})"));
  // The old one waits for 30 seconds, asleep, then only its package is left.
  CHECK_EQ(w.surfaces.size(), size_t{2});
  w.run(200);
  CHECK(!w.surfaces[0]->awake);
  w.run(29000);
  CHECK_EQ(w.surfaces.size(), size_t{2});
  w.run(2000);
  CHECK_EQ(w.surfaces.size(), size_t{1});
  CHECK_EQ(w.blank_moments, 0);
}

// A busy disk can take longer than the old UI's calls still count. So it must be off the screen before anything is written,
// but nobody hears of the swap before the new one is safe on disk.
TEST(session_shows_before_it_writes) {
  World w("order");
  w.open();
  w.run(200);
  const std::string path = w.package("next");
  const auto stored = [&] {
    size_t n = 0;
    for (const auto& file : std::filesystem::directory_iterator(w.library->folder / "packages")) n += file.path().extension() == ".dia";
    return n;
  };
  std::vector<size_t> shown, told;
  w.when_showing = [&] { shown.push_back(stored()); };
  w.when_told = [&](const Event& e) {
    if (e.type == EventType::kSwapped) told.push_back(stored());
  };
  w.session->push(path);
  w.run(200);
  CHECK_EQ(w.showing(), "next");
  CHECK(shown == std::vector<size_t>{0});
  CHECK(told == std::vector<size_t>{1});
}

TEST(session_sends_data_to_both_during_a_swap) {
  World w("data");
  w.open();
  w.run(200);
  w.session->push(w.package("next"));
  for (int i = 0; i < 40; ++i) {
    w.set("volume", std::to_string(i / 100.0));
    w.session->flush();
    w.run(5);
    if (i > 10 && w.surfaces.size() == 2) CHECK(w.surfaces[1]->data.is_null() || w.surfaces[1]->data.num("volume") == i / 100.0);
    CHECK_EQ(w.on_screen->data.num("volume"), i / 100.0);
  }
  CHECK_EQ(w.showing(), "next");
}

TEST(session_refuses_bad_packages) {
  World w("refuse");
  w.open();
  w.run(200);
  struct Case { const char* name; const char* reason; double within; };
  for (const Case& c : {Case{"throws", "its script failed while loading: TypeError: x is undefined", 400},
                        Case{"silent", "it didn't say hello within 5 s: its script didn't load, or never got to the end", 5200},
                        Case{"loops-on-mount", "it didn't mount within 3 s: its script is stuck, or waits for something", 6400},
                        Case{"mounts-blank", "it mounted, but shows nothing", 300},
                        Case{"never-paints", "it mounted, but never drew a frame", 6400},
                        Case{"dies-on-mount", "its process crashed", 300},
                        Case{"wont-start", "its process couldn't be started", 300},
                        Case{"old-kit", "it was built for another version of the runtime", 300}}) {
    Outcome outcome;
    bool done = false;
    auto* before = w.on_screen;
    w.session->push(w.package(c.name), [&](const Outcome& o) { outcome = o; done = true; });
    w.run(c.within);
    CHECK(done);
    CHECK(!outcome.swapped);
    CHECK_EQ(outcome.reason, c.reason);
    CHECK_EQ(w.last(EventType::kRejected), c.reason);
    CHECK(w.on_screen == before);
    CHECK_EQ(w.surfaces.size(), size_t{1});
  }
  Outcome outcome;
  w.session->push(w.package("greedy", R"({"commands":["format_disk"]})"), [&](const Outcome& o) { outcome = o; });
  CHECK_EQ(outcome.reason, "it uses what this app doesn't offer: command 'format_disk'");
  const std::string nowhere = path_to_utf8(w.folder / "nowhere.dia");
  w.session->push(nowhere, [&](const Outcome& o) { outcome = o; });
  CHECK_EQ(outcome.reason, "can't read the package " + nowhere);
  CHECK_EQ(w.blank_moments, 0);
}

TEST(session_retries_without_the_old_state) {
  for (const char* name : {"needs-fresh", "hangs-on-old-state"}) {
    World w("retry");
    w.open();
    w.run(200);
    Outcome outcome;
    w.session->push(w.package(name), [&](const Outcome& o) { outcome = o; });
    w.run(3500);
    CHECK(outcome.swapped && outcome.state_reset);
    CHECK_EQ(w.showing(), name);
    CHECK_EQ(w.blank_moments, 0);
  }
}

TEST(session_goes_on_when_the_old_ui_keeps_silent) {
  World w("silent-old");
  w.open();
  w.run(200);
  w.session->push(w.package("keeps-silent"));
  w.run(200);
  Outcome outcome;
  w.session->push(w.package("next"), [&](const Outcome& o) { outcome = o; });
  w.run(2200);
  CHECK(outcome.swapped && outcome.state_reset);
  CHECK(outcome.ms > 2000);
}

TEST(session_brings_back_the_sleeping_ui) {
  World w("fallback");
  w.open();
  w.run(200);
  w.session->push(w.package("bad-later"));
  w.run(2000);
  FakeSurface* old = w.surfaces[0];
  w.set("volume", "0.9");  // the sleeping one doesn't hear about it...
  w.session->flush();
  CHECK_EQ(old->data.num("volume"), 0.5);
  w.on_screen->stuck = true;
  w.run(2900);
  CHECK_EQ(w.showing(), "bad-later");
  w.run(1300);
  CHECK_EQ(w.showing(), "builtin");
  CHECK(w.on_screen == old);
  CHECK_EQ(old->data.num("volume"), 0.9);  // ...until it wakes up
  CHECK_EQ(w.last(EventType::kRolledBack), "it didn't answer for 3 s: its script seems to be stuck");
  CHECK_EQ(to_json(*w.session->describe().find("history")).find("\"status\":\"bad\"") != std::string::npos, true);
  w.run(500);
  CHECK_EQ(w.surfaces.size(), size_t{1});
  CHECK_EQ(w.blank_moments, 0);
}

TEST(session_goes_back_at_once) {
  World w("at-once");
  w.open();
  w.run(200);
  FakeSurface* old = w.on_screen;
  w.session->push(w.package("breaks-when-shown"));
  while (w.on_screen == old) w.run(1);
  w.set("volume", "0.9");
  w.session->flush();
  w.on_screen->say(R"({"t":"fatal","m":"oops"})");
  w.run(60);
  CHECK(w.on_screen == old);  // it was only covered, so nothing had to be loaded
  CHECK(old->awake);
  CHECK_EQ(old->data.num("volume"), 0.9);
  w.run(1000);
  CHECK_EQ(w.surfaces.size(), size_t{1});
  CHECK(old->awake);
  CHECK_EQ(w.showing(), "builtin");
  CHECK_EQ(w.blank_moments, 0);
}

TEST(session_reloads_the_old_package_when_nothing_sleeps) {
  World w("reload");
  w.open();
  w.run(200);
  w.session->push(w.package("good"));
  w.run(5000);
  w.session->push(w.package("bad-later"));
  w.run(40000);
  CHECK_EQ(w.surfaces.size(), size_t{1});
  for (const char* how : {"fatal", "blank"}) {
    w.on_screen->say(std::string(R"({"t":")") + how + R"(","m":"oops"})");
    w.run(300);
    CHECK_EQ(w.showing(), "good");
    CHECK_EQ(w.on_screen->state.text("from"), "builtin");  // with the state it had when it was replaced
    CHECK_EQ(w.last(EventType::kRolledBack), how == std::string("fatal") ? "it gave up: oops" : "it went blank");
    w.session->push(w.package(std::string("other-") + how));
    w.run(40000);
  }
}

TEST(session_falls_through_to_the_builtin_ui) {
  World w("fallthrough");
  w.open();
  w.run(200);
  w.session->push(w.package("good"));
  w.run(5000);
  w.session->push(w.package("worse"));
  w.run(40000);
  // The one before is damaged on disk by now.
  const auto history = w.library->entries();
  write_file(w.library->file(w.library->previous()), "garbage");
  w.on_screen->stuck = true;
  w.run(5000);
  CHECK_EQ(w.showing(), "builtin");
  CHECK_EQ(w.library->can_go_back(), false);
}

TEST(session_undoes_on_request) {
  World w("rollback");
  w.open();
  w.run(200);
  CHECK(!w.session->rollback("test"));
  for (const char* name : {"a", "b", "c"}) {
    w.session->push(w.package(name));
    w.run(4000);
  }
  CHECK(w.session->rollback("test"));
  w.run(200);
  CHECK_EQ(w.showing(), "b");
  CHECK_EQ(w.last(EventType::kRolledBack), "test");
  CHECK(w.session->rollback("test"));
  w.run(200);
  CHECK_EQ(w.showing(), "a");
  w.session->push(w.package("d"));
  w.run(4000);
  w.session->rollback("test");
  w.run(200);
  CHECK_EQ(w.showing(), "a");
  w.session->reset("test");
  w.run(200);
  CHECK_EQ(w.showing(), "builtin");
  CHECK(!w.session->rollback("test"));
  CHECK_EQ(w.blank_moments, 0);
}

TEST(session_rescue_key) {
  World w("rescue");
  w.open();
  w.run(200);
  for (const char* name : {"a", "b", "c"}) {
    w.session->push(w.package(name));
    w.run(4000);
  }
  w.session->rescue();
  w.run(200);
  CHECK_EQ(w.showing(), "b");
  w.run(3000);
  w.session->rescue();
  w.run(500);
  CHECK_EQ(w.showing(), "a");
  w.session->rescue();  // the second press within two seconds
  w.run(300);
  CHECK_EQ(w.showing(), "builtin");
  // Both presses before anything could happen.
  for (const char* name : {"a", "b"}) {
    w.session->push(w.package(name));
    w.run(4000);
  }
  w.session->rescue();
  w.session->rescue();
  w.run(300);
  CHECK_EQ(w.showing(), "builtin");
  // It also stops what is on its way.
  w.run(3000);
  w.session->push(w.package("a"));
  w.run(4000);
  bool told = false;
  w.session->push(w.package("silent"), [&](const Outcome& o) { told = !o.swapped; });
  w.run(1000);
  w.session->rescue();
  w.run(300);
  CHECK(told);
  CHECK_EQ(w.showing(), "builtin");
}

TEST(session_is_patient_when_the_app_is_slow) {
  World w("slow-app");
  w.open();
  w.run(200);
  w.session->push(w.package("next"));
  w.run(1000);
  // The app's thread is busy for 20 s, so neither ticks nor answers get through.
  w.time += 20000;
  w.run(5000);
  CHECK_EQ(w.showing(), "next");
  // The same at any moment of a swap.
  for (int i = 0; i < 40; ++i) {
    Outcome outcome;
    w.session->push(w.package("during-" + std::to_string(i)), [&](const Outcome& o) { outcome = o; });
    w.run(i * 4);
    w.time += 7000;
    w.run(500);
    CHECK_EQ(outcome.reason, "");
    CHECK(outcome.swapped && !outcome.state_reset);
  }
  CHECK_EQ(w.browsers_ended, 0);
}

TEST(session_hidden_view) {
  World w("hidden");
  w.open();
  w.run(200);
  w.session->set_visible(false);
  CHECK(!w.on_screen->awake);
  const size_t before = w.on_screen->received.size();
  w.set("volume", "0.1");
  w.session->flush();
  w.run(60000);
  CHECK_EQ(w.on_screen->received.size(), before);  // no pings, no data
  CHECK_EQ(w.alarm == kNever, true);
  w.session->set_visible(true);
  CHECK(w.on_screen->awake);
  CHECK_EQ(w.on_screen->data.num("volume"), 0.1);
  w.session->set_visible(false);
  w.session->push(w.package("next"));
  w.run(400);
  CHECK_EQ(w.showing(), "next");
  CHECK(!w.on_screen->awake);
}

TEST(session_answers_every_question) {
  World w("questions");
  w.open();
  std::string error = "no answer";
  const auto note = [&](std::string e) { error = e.empty() ? "worked" : std::move(e); };
  w.session->capture(note);
  CHECK_EQ(error, "no UI is running");
  w.run(200);
  w.session->capture(note);
  w.run(100);
  CHECK_EQ(error, "worked");
  // Hidden, it wakes up just for the picture, and shows the latest data in it.
  w.session->set_visible(false);
  w.set("volume", "0.7");
  w.session->flush();
  w.session->capture(note);
  CHECK(w.on_screen->awake);
  CHECK_EQ(w.on_screen->data.num("volume"), 0.7);
  error = "no answer";
  w.run(100);
  CHECK_EQ(error, "worked");
  CHECK(!w.on_screen->awake);
  w.session->set_visible(true);
  // Replaced meanwhile.
  w.session->push(w.package("next"));
  w.session->measure(100, note);  // the first 60 ms are for the processor time
  w.run(560);
  CHECK_EQ(error, "the UI was replaced meanwhile");
  // Failed meanwhile.
  w.session->ask_state(note);
  w.on_screen->say(R"({"t":"fatal","m":"it broke"})");
  w.run(1);
  CHECK_EQ(error, "the UI \"next\" failed: it gave up: it broke");
  w.run(500);
  // Stuck.
  w.on_screen->stuck = true;
  w.session->ask_state(note);
  w.run(2100);
  CHECK_EQ(error, "the UI didn't answer in time: its script is stuck, or very busy");
}

TEST(session_hears_the_last_click) {
  World w("last-click");
  w.open();
  w.run(200);
  FakeSurface* old = w.on_screen;
  w.session->push(w.package("next"));
  while (w.on_screen == old) w.run(1);
  old->say(R"({"t":"call","m":"play","a":["late"]})");
  old->say(R"({"t":"fatal","m":"whatever"})");
  w.run(10);
  CHECK_EQ(w.last(EventType::kCall), R"(play["late"])");
  w.run(1000);
  CHECK_EQ(w.showing(), "next");
  old->say(R"({"t":"call","m":"play","a":["too late"]})");
  w.run(10);
  CHECK_EQ(w.last(EventType::kCall), R"(play["late"])");
}

// What the app was told to play, in order.
static std::string played(const World& w) {
  std::string all;
  for (const Event& e : w.events)
    if (e.type == EventType::kCall && e.name == "play") all += e.json;
  return all;
}

TEST(session_waits_until_late_clicks_are_done) {
  World w("late-clicks");
  w.open();
  w.run(200);
  FakeSurface* old = w.on_screen;
  std::string all;
  for (int i = 0; i < 10; ++i) {
    old->click(std::to_string(i), 350);
    all += "[\"" + std::to_string(i) + "\"]";
  }
  w.session->push(w.package("next"));
  w.run(2200);  // it can't hand over its state in time
  CHECK_EQ(w.showing(), "next");
  CHECK(played(w).size() < all.size());
  CHECK(old->awake);
  w.run(1900);
  CHECK_EQ(played(w), all);
  CHECK(!old->awake);
  // On the way back it has nothing left to do.
  CHECK(w.session->rollback("why not"));
  w.run(3000);
  CHECK(w.on_screen == old);
  CHECK_EQ(played(w), all);
  CHECK_EQ(w.blank_moments, 0);
}

TEST(session_quick_swaps_lose_no_clicks) {
  World w("quick-swaps");
  w.open();
  w.run(200);
  std::string all;
  for (int i = 0; i < 12; ++i) {
    FakeSurface* old = w.on_screen;
    w.session->push(w.package("ui" + std::to_string(i)));
    w.run(60);
    CHECK(w.on_screen == old);
    old->click(std::to_string(i), 150);
    all += "[\"" + std::to_string(i) + "\"]";
    while (w.on_screen == old) w.run(1);
    CHECK(w.surfaces.size() <= 5);
  }
  w.run(1000);
  CHECK_EQ(played(w), all);
  CHECK_EQ(w.surfaces.size(), size_t{2});  // the last one, and the one before it, asleep
  CHECK_EQ(w.surfaces[0]->name + (w.surfaces[0]->awake ? "" : " asleep"), "ui10 asleep");
  CHECK_EQ(w.blank_moments, 0);
}

TEST(session_brings_back_a_busy_ui) {
  World w("busy-and-back");
  w.open();
  w.run(200);
  FakeSurface* old = w.on_screen;
  w.session->push(w.package("next"));
  w.run(60);
  for (int i = 0; i < 4; ++i) old->click(std::to_string(i), 150);
  while (w.on_screen == old) w.run(1);
  CHECK(w.session->rollback("too soon"));
  w.run(1000);
  CHECK(w.on_screen == old);
  CHECK_EQ(played(w), R"(["0"]["1"]["2"]["3"])");
  CHECK_EQ(w.blank_moments, 0);
}

TEST(session_does_not_wait_forever_for_late_clicks) {
  World w("never-done");
  w.open();
  w.run(200);
  FakeSurface* old = w.on_screen;
  w.session->push(w.package("next"));
  while (w.on_screen == old) w.run(1);
  old->stuck = true;
  w.run(1900);
  CHECK_EQ(w.surfaces.size(), size_t{2});
  w.run(700);
  CHECK_EQ(w.surfaces.size(), size_t{1});
  CHECK(w.session->rollback("why not"));  // from its package
  w.run(500);
  CHECK_EQ(w.showing(), "builtin");
  CHECK_EQ(w.blank_moments, 0);
}

TEST(session_answers_may_overtake_late_clicks) {
  World w("overtaken-clicks");
  w.open();
  w.run(200);
  FakeSurface* old = w.on_screen;
  w.session->push(w.package("next"));
  while (w.on_screen == old) w.run(1);
  // It answers the first ping, after 100 ms, between the two.
  old->say(R"({"t":"call","m":"play","a":["0"]})", 50);
  old->say(R"({"t":"call","m":"play","a":["1"]})", 150);
  w.run(290);
  CHECK_EQ(played(w), R"(["0"]["1"])");
  CHECK(old->awake);
  w.run(200);
  CHECK(!old->awake);
}

// WebKit hands over clicks one by one. So the first ping is answered before anything was called.
TEST(session_one_quiet_answer_is_not_enough) {
  World w("one-by-one");
  w.open();
  w.run(200);
  FakeSurface* old = w.on_screen;
  w.session->push(w.package("next"));
  while (w.on_screen == old) w.run(1);
  old->say(R"({"t":"call","m":"play","a":["0"]})", 120);
  old->say(R"({"t":"call","m":"play","a":["1"]})", 280);
  w.run(400);
  CHECK_EQ(played(w), R"(["0"]["1"])");
  CHECK(old->awake);
  w.run(200);
  CHECK(!old->awake);
}

TEST(session_lets_a_ui_sleep_that_always_calls) {
  World w("always-calls");
  w.open();
  w.run(200);
  FakeSurface* old = w.on_screen;
  w.session->push(w.package("next"));
  while (w.on_screen == old) w.run(1);
  for (int ms = 0; ms < 5000; ms += 30) old->say(R"({"t":"call","m":"play","a":["tick"]})", ms);
  w.run(2000);
  CHECK(old->awake);
  w.run(400);
  CHECK(!old->awake);
  const std::string until_then = played(w);
  w.run(200);
  CHECK_EQ(played(w), until_then);
  CHECK(w.session->rollback("why not"));
  w.run(100);
  CHECK(w.on_screen == old);
}

TEST(session_gives_the_rescued_no_time) {
  World w("rescued");
  w.open();
  w.run(200);
  w.session->push(w.package("crazy"));
  w.run(500);
  FakeSurface* crazy = w.on_screen;
  for (int i = 0; i < 100; ++i) crazy->click("noise", 5);
  w.session->rescue();
  while (w.on_screen == crazy) w.run(1);
  const std::string until_then = played(w);
  w.run(1000);
  CHECK_EQ(played(w), until_then);
}

TEST(session_sleeping_ui_cannot_call) {
  World w("sleeping-calls");
  w.open();
  w.run(200);
  FakeSurface* old = w.on_screen;
  old->say(R"({"t":"call","m":"search","a":["before"],"id":1})");
  w.run(10);
  const uint64_t id = w.events.back().call_id;
  w.session->push(w.package("next"));
  w.run(500);
  CHECK(!old->awake);
  const int calls = w.count(EventType::kCall);
  old->say(R"({"t":"call","m":"search","a":["asleep"],"id":2})");
  old->say(R"({"t":"call","m":"play","a":["asleep"]})");
  w.run(10);
  CHECK_EQ(w.count(EventType::kCall), calls);
  CHECK_EQ(old->received.back(), R"({"t":"fail","id":2,"e":"the UI isn't on screen any more"})");
  // But the answer to what it asked before still arrives.
  std::string error;
  CHECK(w.session->reply(id, Json::array(), error));
  w.session->flush_answers();
  CHECK_EQ(old->received.back(), R"({"t":"ret","id":1,"v":[]})");
}

TEST(session_commands) {
  World w("commands");
  w.open();
  w.run(200);
  w.on_screen->say(R"({"t":"call","m":"play","a":["t1"]})");
  w.run(10);
  CHECK_EQ(w.last(EventType::kCall), R"(play["t1"])");
  w.on_screen->say(R"({"t":"call","m":"search","a":["abba"],"id":7})");
  w.run(10);
  CHECK_EQ(w.last(EventType::kCall), R"(search["abba"])");
  const uint64_t id = w.events.back().call_id;
  CHECK(id != 0);
  w.set("volume", "0.3");
  std::string error;
  CHECK(!w.session->reply(id, Json(5), error));
  CHECK_EQ(error, "the answer of search() should be an array, not 5");
  CHECK(w.session->reply(id, Json::array(), error));
  CHECK(!w.session->reply(id, Json::array(), error));
  CHECK_EQ(error, "no command waits for an answer under the id " + std::to_string(id));
  w.session->flush_answers();
  const auto& r = w.on_screen->received;
  CHECK_EQ(r[r.size() - 2], R"({"t":"set","p":"volume","v":0.3})");  // the answer comes after the data it belongs to
  CHECK_EQ(r.back(), R"({"t":"ret","id":7,"v":[]})");
  const int calls = w.count(EventType::kCall);
  for (const char* bad : {R"({"t":"call","m":"nope","a":[],"id":8})", R"({"t":"call","m":"seek","a":["x"],"id":8})", R"({"t":"call","m":"seek","id":8})",
                          R"({"t":"call","m":"search","a":["x"],"id":{"x":1}})", R"({"t":"call"})", R"({"t":"call","m":5})"}) {
    w.on_screen->say(bad);
    w.run(10);
  }
  CHECK_EQ(w.count(EventType::kCall), calls);
  CHECK_EQ(w.on_screen->received.back().substr(0, 20), R"({"t":"fail","id":8,")");
  // An answer for a UI that is gone is fine, but reaches nobody.
  w.on_screen->say(R"({"t":"call","m":"search","a":["late"],"id":9})");
  w.run(10);
  const uint64_t late = w.events.back().call_id;
  w.session->push(w.package("next"));
  w.run(500);
  CHECK(w.session->fail(late, "too late", error));
  w.session->flush_answers();
  CHECK(w.on_screen->received.back().find("ret") == std::string::npos);
}

TEST(session_holds_commands_of_a_starting_ui) {
  World w("held");
  w.open();
  w.run(200);
  // Fails twice after calling play(): the app must not hear of it.
  w.session->push(w.package("eager-but-fine"));
  w.run(20 + 5 + 3 + 5 + 10);
  CHECK_EQ(w.count(EventType::kCall), 0);
  w.run(200);
  CHECK_EQ(w.count(EventType::kCall), 1);
  // A question can't wait, and takes the commands before it along.
  w.session->push(w.package("asks"));
  w.run(20 + 5 + 3 + 5 + 3);
  CHECK_EQ(w.showing(), "eager-but-fine");
  CHECK_EQ(w.count(EventType::kCall), 3);
  CHECK_EQ(w.last(EventType::kCall), R"(search["x"])");
  std::string error;
  CHECK(w.session->fail(w.events.back().call_id, "no \"network\"", error));
  w.session->flush_answers();
  CHECK_EQ(w.surfaces.back()->received.back(), R"({"t":"fail","id":41,"e":"no \"network\""})");
}

TEST(session_ignores_garbage) {
  World w("garbage");
  w.open();
  w.run(200);
  for (const char* text : {"", "x", "null", "[]", "5", "{}", R"({"t":5})", R"({"t":"whatever"})", R"({"t":"pong"})", R"({"t":"pong","n":999})", R"({"t":"mounted"})",
                           R"({"t":"hello","v":1})", R"({"t":"state"})", R"({"t":"log"})", "\xFF\xFE", R"({"t":"_error","m":"fake"})"})
    w.on_screen->say(text);
  w.on_screen->say(std::string(20 << 20, 'x'));
  w.run(5000);
  CHECK_EQ(w.showing(), "builtin");
  CHECK_EQ(w.count(EventType::kCall), 0);
  // But nobody may drown the app.
  w.session->push(w.package("flood"));
  w.run(300);
  CHECK_EQ(w.showing(), "flood");
  for (int i = 0; i < 6000; ++i) w.on_screen->say("{}");
  w.run(2);
  CHECK(w.on_screen->stopped);  // before anything else: it could keep the app too busy to bring back the other one
  w.run(300);
  CHECK_EQ(w.showing(), "builtin");
  CHECK_EQ(w.last(EventType::kRolledBack), "it flooded the app with messages");
  // Not even while nobody sees it.
  w.session->push(w.package("next"));
  w.run(300);
  CHECK_EQ(w.surfaces.size(), 2u);  // the built-in one is asleep
  for (int i = 0; i < 6000; ++i) w.surfaces.front()->say("{}");
  w.run(300);
  CHECK_EQ(w.surfaces.size(), 1u);
  CHECK_EQ(w.showing(), "next");
}

TEST(session_survives_the_browser) {
  World w("browser");
  w.open();
  w.run(200);
  w.session->push(w.package("next"));
  w.run(4000);
  w.lose_all();
  w.run(400);
  CHECK_EQ(w.showing(), "next");
  CHECK_EQ(w.count(EventType::kSwapped), 3);  // it came back once, although two UIs were there to report the end
  CHECK_EQ(w.library->find(w.library->current())->status == "good", true);
  // In the middle of a swap: the running one comes back first, then the new one goes on.
  w.session->push(w.package("later"));
  w.run(30);
  w.lose_all();
  w.run(500);
  CHECK_EQ(w.showing(), "later");
  CHECK_EQ(w.browsers_ended, 0);
}

TEST(session_ends_a_hanging_browser) {
  constexpr char kWhy[] = "it blocked the browser process, maybe with requests in an endless loop";
  World w("hanging");
  w.open();
  w.run(200);
  w.session->push(w.package("good"));
  w.run(5000);

  // The UI on screen did it. No other one can wake up or start, until the browser has gone.
  w.session->push(w.package("bad-later"));
  w.run(5000);
  w.on_screen->stuck = w.browser_hangs = true;
  w.run(4500);
  CHECK_EQ(w.showing(), "good");
  CHECK_EQ(w.browsers_ended, 1);
  CHECK_EQ(w.last(EventType::kRolledBack), kWhy);

  // A new one did it. The one on screen has to start again, but isn't blamed, however often that happens.
  for (const char* name : {"floods-on-load", "floods-on-mount", "floods-on-mount-2", "floods-on-load-2", "floods-on-mount-3"}) {
    Outcome outcome;
    w.session->push(w.package(name), [&](const Outcome& o) { outcome = o; });
    w.run(4500);
    CHECK_EQ(w.showing(), "good");
    CHECK_EQ(outcome.reason, kWhy);
  }
  CHECK_EQ(w.browsers_ended, 6);
  CHECK_EQ(w.count(EventType::kRolledBack), 1);
  CHECK(w.library->find(w.library->current())->status == "good");

  // It answers, but takes ages: the pages get through, and still nothing works.
  w.run(5000);
  w.answer_ms = 2500;
  w.run(10000);
  CHECK_EQ(w.showing(), "good");
  w.answer_ms = 60000;
  w.run(8000);
  CHECK_EQ(w.showing(), "builtin");
}

// The surface notices the flood itself, long before the watchdog does. But the browser still has its hands full.
TEST(session_cleans_up_after_a_flood) {
  constexpr char kWhy[] = "it requested files in an endless loop";
  World w("leftovers");
  w.open();
  w.run(200);
  w.session->push(w.package("keeps-silent"));  // without an old state, there's no second try without it
  w.run(5000);

  // A new one did it. The one on screen has to start again, but it isn't blamed.
  Outcome outcome;
  w.session->push(w.package("requests-on-mount"), [&](const Outcome& o) { outcome = o; });
  w.run(2400);
  CHECK_EQ(outcome.reason, kWhy);
  CHECK_EQ(w.showing(), "keeps-silent");
  CHECK_EQ(w.browsers_ended, 0);
  w.run(4500);
  CHECK_EQ(w.showing(), "keeps-silent");
  CHECK_EQ(w.browsers_ended, 1);
  CHECK_EQ(w.last(EventType::kSwapped), "restart");

  // If the browser gets over it in time, nothing has to end.
  w.session->push(w.package("requests-on-mount-2"));
  w.run(3500);
  w.browser_hangs = false;
  w.answer_ms = 1;
  w.run(5000);
  CHECK_EQ(w.browsers_ended, 1);
  CHECK_EQ(w.count(EventType::kRolledBack), 0);
  CHECK(w.library->find(w.library->current())->status == "good");

  // The one on screen did it: the one before can't wake up, so the browser goes after a second.
  w.session->push(w.package("bad-later"));
  w.run(5000);
  w.on_screen->stuck = w.browser_hangs = true;
  w.on_screen->client.surface_lost(Loss::kSurface, kWhy);
  w.run(1300);
  CHECK_EQ(w.showing(), "keeps-silent");
  CHECK_EQ(w.browsers_ended, 2);
  CHECK_EQ(w.last(EventType::kRolledBack), kWhy);
  CHECK_EQ(w.count(EventType::kRolledBack), 1);
}

TEST(session_watches_even_if_the_app_is_always_late) {
  World w("late");
  w.open();
  w.run(200);
  w.session->push(w.package("next"));
  w.run(5000);
  w.lag = 900;
  w.run(60000);
  CHECK_EQ(w.showing(), "next");  // a UI that answers is safe
  w.on_screen->stuck = true;
  w.run(12000);
  CHECK_EQ(w.showing(), "builtin");
  CHECK_EQ(w.last(EventType::kRolledBack), "it didn't answer for 3 s: its script seems to be stuck");
  Outcome outcome;
  w.session->push(w.package("loops-on-mount"), [&](const Outcome& o) { outcome = o; });
  w.run(20000);
  CHECK_EQ(outcome.reason, "it didn't mount within 3 s: its script is stuck, or waits for something");
  CHECK_EQ(w.showing(), "builtin");
}

TEST(session_engine_next_to_a_browser) {
  World w("mixed");
  w.open();
  w.run(200);
  w.session->push(w.package("engine-ui"));
  w.run(5000);
  FakeSurface* const engine = w.on_screen;
  CHECK_EQ(w.showing(), "engine-ui");

  // Whatever happens to the browser, the one on screen lives somewhere else.
  w.lose_all();
  w.run(500);
  CHECK_EQ(w.surfaces.size(), size_t{1});
  Outcome outcome;
  const auto push = [&](const char* name, double ms) {
    outcome = {};
    w.session->push(w.package(name), [&](const Outcome& o) { outcome = o; });
    w.run(ms);
  };
  push("floods-on-mount", 3500);
  CHECK(outcome.reason.starts_with("it blocked the browser process"));
  CHECK(w.on_screen == engine);
  CHECK_EQ(w.count(EventType::kSwapped), 2);
  CHECK_EQ(w.browsers_ended, 1);
  // The browser hangs already when the next one comes.
  w.browser_hangs = true;
  push("web-ui", 5500);
  CHECK(outcome.swapped);
  CHECK_EQ(w.browsers_ended, 2);
  CHECK_EQ(w.showing(), "web-ui");

  // The other way round: an engine UI can start while the browser hangs.
  w.run(4000);
  CHECK(w.session->rollback("back to the engine"));
  w.run(100);
  CHECK(w.on_screen == engine);
  push("web-ui-2", 4000);
  w.browser_hangs = true;
  push("engine-ui-2", 2200);
  CHECK(outcome.swapped);
  CHECK_EQ(w.showing(), "engine-ui-2");

  // The watchdog works for it, too.
  w.run(4000);
  w.on_screen->stuck = true;
  w.run(13000);
  CHECK_EQ(w.last(EventType::kRolledBack), "it didn't answer for 3 s: its script seems to be stuck");
  CHECK_EQ(w.showing(), "web-ui-2");
  CHECK_EQ(w.browsers_ended, 3);
  CHECK_EQ(w.blank_moments, 0);
}

TEST(session_goes_on_without_the_engine) {
  World w("no-engine");
  w.engine_draws = false;
  w.open();
  w.run(200);
  w.session->push(w.package("web-ui"));
  w.run(200);
  Outcome outcome;
  w.session->push(w.package("engine-ui"), [&](const Outcome& o) { outcome = o; });
  w.run(300);
  CHECK(outcome.swapped && !outcome.state_reset);
  CHECK_EQ(w.showing(), "engine-ui");
  CHECK(w.on_screen->in_browser());
  CHECK_EQ(w.on_screen->state.text("from"), "builtin");  // the state came along all the way
  CHECK_EQ(w.count(EventType::kRejected), 0);
  // The next one doesn't even try.
  w.session->push(w.package("engine-ui-2"), [&](const Outcome& o) { outcome = o; });
  w.run(300);
  CHECK(outcome.swapped && outcome.log.items().empty());
  CHECK(w.on_screen->in_browser());
  CHECK_EQ(w.blank_moments, 0);
}

TEST(session_goes_back_out_of_a_hanging_browser) {
  World w("way-out");
  w.open();
  w.run(200);
  w.session->push(w.package("bad-later"));
  w.run(2500);
  w.on_screen->stuck = w.browser_hangs = true;
  w.run(700);
  w.session->rescue();
  w.run(1300);
  CHECK_EQ(w.showing(), "builtin");
  CHECK_EQ(w.count(EventType::kSwapped), 2);  // the bad one didn't come back in between
}

TEST(session_blames_nobody_for_a_broken_browser) {
  const auto open = [](World& w) {
    w.open();
    w.run(300);
  };
  {
    World w("broken");
    open(w);
    w.session->push(w.package("good"));
    w.run(4000);
  }
  {
    // It hangs since the last time.
    World w("broken", true);
    w.browser_hangs = true;
    open(w);
    CHECK_EQ(w.showing(), "nothing");
    w.run(5000);
    CHECK_EQ(w.showing(), "good");
    // Now it can't work at all, for a while.
    w.every_browser_hangs = w.browser_hangs = true;
    w.lose_all();
    w.run(60000);
    CHECK_EQ(w.showing(), "nothing");
    CHECK_EQ(w.count(EventType::kRejected), 1);
    Outcome outcome;
    w.session->push(w.package("hopeful"), [&](const Outcome& o) { outcome = o; });
    w.run(31000);
    CHECK(!outcome.reason.empty());  // that one gets an answer
    // When it's over, the UI comes back without being asked.
    w.every_browser_hangs = w.browser_hangs = false;
    w.run(36000);
    CHECK_EQ(w.showing(), "good");
    CHECK_EQ(w.count(EventType::kSwapped), 2);
    w.run(100000);
    CHECK_EQ(w.count(EventType::kSwapped), 2);
  }
  World w("broken", true);
  open(w);
  CHECK(w.library->find(w.library->entries()[0].id)->status == "good");
}

TEST(session_gives_up_on_a_broken_builtin_ui) {
  World w("hopeless");
  write_file(w.folder / "builtin.dia", simple_package("loops-on-mount"));
  w.open();
  w.run(60000);
  CHECK_EQ(w.showing(), "nothing");
  CHECK_EQ(w.count(EventType::kRejected), 1);
  CHECK_EQ(w.surfaces.size(), size_t{0});
  w.session->push(w.package("saviour"));
  w.run(300);
  CHECK_EQ(w.showing(), "saviour");
}

TEST(session_remembers_across_starts) {
  std::string id;
  const auto start = [&](bool fresh = false) {
    auto w = std::make_unique<World>("memory", true);
    w->open(fresh);
    w->run(400);
    return w;
  };
  {
    auto w = start();
    w->session->push(w->package("good"));
    w->run(5000);
  }
  { CHECK_EQ(start()->showing(), "good"); }
  {
    // The app dies right after a swap: the new UI may be the reason, so the one before it is safer.
    auto w = start();
    w->session->push(w->package("fresh"));
    w->run(500);
    CHECK_EQ(w->showing(), "fresh");
  }
  { CHECK_EQ(start()->showing(), "good"); }
  {
    // Closed in good order, it's trusted even after a short time.
    auto w = start();
    w->session->push(w->package("fresh"));
    w->run(500);
    w->session->close();
  }
  { CHECK_EQ(start()->showing(), "fresh"); }
  {
    auto w = start();
    w->run(5000);
    w->on_screen->stuck = true;
    w->run(5000);
    CHECK_EQ(w->showing(), "good");
    w->run(5000);
  }
  { CHECK_EQ(start()->showing(), "good"); }
  // The app dies right after its start, twice in a row, with a UI that used to be fine.
  { CHECK_EQ(start()->showing(), "good"); }
  { CHECK_EQ(start()->showing(), "builtin"); }
  {
    auto w = start();
    w->session->push(w->package("good"));
    w->run(5000);
  }
  { CHECK_EQ(start(true)->showing(), "builtin"); }
  // A damaged memory is like none.
  write_file(test_folders() / "memory" / "data" / "library.json", "{\"format\":1,\"packages\":[{\"id\":\"../../x\"}],\"back\":[5],");
  { CHECK_EQ(start()->showing(), "builtin"); }
}

TEST(session_hundred_swaps) {
  World w("hundred");
  w.open();
  w.run(200);
  const std::string packages[2] = {w.package("red"), w.package("green")};
  for (int i = 0; i < 100; ++i) {
    bool ok = false;
    w.session->push(packages[i % 2], [&](const Outcome& o) { ok = o.swapped && !o.state_reset; });
    for (int k = 0; k < 20; ++k) {
      w.set("volume", std::to_string(i + k / 100.0));
      w.session->flush();
      w.run(10);
    }
    if (!CHECK(ok)) return;
    CHECK(w.surfaces.size() <= 3);
    CHECK_EQ(w.on_screen->data.num("volume"), i + 0.19);
  }
  CHECK_EQ(w.on_screen->state.num("n"), 100.0);  // every UI added one to the state and handed it on
  CHECK_EQ(w.blank_moments, 0);
}

// ---- control pipe requests -----------------------------------------------------------------------------------------

TEST(control_requests) {
  World w("control");
  w.open();
  w.run(200);
  const auto ask = [&](const std::string& line, double ms = 200) {
    Json answer;
    w.session->ask(line, [&](const Json& a) { answer = a; });
    w.run(ms);
    return answer;
  };
  Json info = ask(R"({"id":1,"op":"info"})");
  CHECK_EQ(info.num("id"), 1.0);
  CHECK(info.flag("ok"));
  CHECK_EQ(info.text("app"), "com.example.test");
  CHECK_EQ(info.find("contract")->text("hash"), "abc");
  CHECK_EQ(info.find("current")->text("status"), "builtin");
  CHECK_EQ(to_json(*info.find("size")), "[1200,800]");
  const std::string next = to_json(Json(w.package("next")));
  Json push = ask(R"({"id":"a","op":"push","path":)" + next + "}");
  CHECK_EQ(push.text("id"), "a");
  CHECK_EQ(push.text("result"), "swapped");
  CHECK_EQ(push.flag("stateReset", true), false);
  Json bad = ask(R"({"id":2,"op":"push","path":)" + to_json(Json(w.package("throws"))) + "}", 1000);
  CHECK(bad.flag("ok"));
  CHECK_EQ(bad.text("result"), "rejected");
  CHECK_EQ(to_json(*bad.find("log")), R"([{"l":"error","m":"TypeError: x is undefined"}])");
  CHECK_EQ(ask(R"({"id":2,"op":"push","path":"next.dia"})").text("error"), "'path' must be the full path of a package");
  CHECK_EQ(to_json(*ask(R"({"op":"state"})").find("state")), R"({"from":"builtin","n":2})");
  CHECK_EQ(ask(R"({"op":"data"})").find("data")->num("volume"), 0.5);
  CHECK_EQ(ask(R"({"op":"data"})").find("streams")->find("spectrum")->items().size(), size_t{48});
  CHECK(ask(R"({"op":"pull"})").text("path").ends_with(".dia"));
  const Json perf = ask(R"({"op":"perf","ms":200})", 300);
  CHECK_EQ(perf.num("frameMsMedian"), 17.0);
  CHECK(!perf.find("screensAsleep"));
  w.asleep = true;
  CHECK(ask(R"({"op":"perf","ms":200})", 300).flag("screensAsleep"));
  CHECK(ask(R"({"op":"capture","path":)" + to_json(Json(path_to_utf8(test_folders() / "x.png"))) + "}").flag("ok"));
  Json log = ask(R"({"op":"log"})");
  CHECK(log.find("log")->items().size() >= 2);
  CHECK_EQ(ask(R"({"op":"log","since":)" + std::to_string(static_cast<int>(log.num("last"))) + "}").find("log")->items().size(), size_t{0});
  CHECK_EQ(ask(R"({"op":"rollback"})").text("reason"), "asked for through the control pipe");
  CHECK_EQ(w.showing(), "builtin");
  CHECK_EQ(ask(R"({"op":"rollback"})").text("error"), "there is no earlier UI");
  CHECK(ask(R"({"op":"reset"})").flag("ok"));
  CHECK_EQ(ask("nonsense").flag("ok", true), false);
  CHECK_EQ(ask(R"({"id":3,"op":"dance"})").text("error"), "unknown op 'dance'");
}

// ---- mistakes in the core itself -----------------------------------------------------------------------------------

// The app goes on, and so does its UI, with all of the app's data.
TEST(core_survives_its_own_mistakes) {
  World w("mistake");
  w.open();
  w.run(200);
  w.session->push(w.package("good"));
  w.run(5000);
  w.set("volume", "0.7");
  std::string error;
  for (int i = 1; i <= 3; ++i) {
    w.session->core.break_for_tests();
    w.run(400);
    CHECK_EQ(w.showing(), "good");
    CHECK_EQ(w.on_screen->data.num("volume"), 0.7);
    CHECK_EQ(w.surfaces.size(), size_t{1});
    CHECK(w.last(EventType::kSwapped) == "launch");
    w.set("volume", "0.7" + std::to_string(i));
    w.session->flush();
    CHECK_EQ(w.on_screen->data.num("volume"), std::stod("0.7" + std::to_string(i)));
    w.set("volume", "0.7");
    w.run(60000);
  }
  // One that triggers a mistake each time it starts gets skipped, like one that makes the app crash.
  int tries = 0;
  while (w.showing() == "good" && ++tries < 10) {
    w.session->core.break_for_tests();
    w.run(400);
  }
  CHECK(tries < 5);
  CHECK_EQ(w.showing(), "builtin");
  CHECK_EQ(w.on_screen->data.num("volume"), 0.7);
}

int main(int argc, char** argv) {
  const int result = run_tests(argc > 1 ? argv[1] : nullptr);
  std::error_code ec;
  std::filesystem::remove_all(test_folders(), ec);
  return result;
}
