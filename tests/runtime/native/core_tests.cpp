// Tests of the portable core. The session runs against fake UIs on a virtual clock, so minutes pass in no time.
#include <algorithm>
#include <filesystem>
#include <map>
#include <memory>
#include <random>

#include "../../../runtime/src/core/contract.h"
#include "../../../runtime/src/core/control.h"
#include "../../../runtime/src/core/json.h"
#include "../../../runtime/src/core/library.h"
#include "../../../runtime/src/core/package.h"
#include "../../../runtime/src/core/session.h"
#include "../../../runtime/src/core/sha256.h"
#include "../../../runtime/src/core/store.h"
#include "check.h"

using namespace dia;

// Each session test gets a folder in here. Two runs at the same time have different ones, and main() removes it.
static const std::filesystem::path& test_folders() {
  static const auto folder = std::filesystem::temp_directory_path() / ("dia-core-tests-" + std::to_string(std::random_device()()));
  return folder;
}

// ---- JSON ----------------------------------------------------------------------------------------------------------

static std::string round_trip(std::string_view text) {
  Json v;
  std::string error;
  return parse_json(text, v, &error) ? to_json(v) : "error: " + error;
}
static bool rejects(std::string_view text) {
  Json v;
  return !parse_json(text, v);
}

TEST(json_round_trips) {
  for (const char* text : {"null", "true", "false", "0", "-12", "87.4", "1.5e-09", "123456789012", "\"\"", "\"a\\\"b\\\\c\\n\"", "[]", "{}",
                           "[1,[2,[3]],{\"a\":{\"b\":[null]}}]", "{\"z\":1,\"a\":2}", "\"\xC3\xA9 \xE2\x82\xAC \xF0\x9F\x8E\xB5\""})
    CHECK_EQ(round_trip(text), std::string(text));
  CHECK_EQ(round_trip(" [ 1 , 2 ] "), "[1,2]");
  CHECK_EQ(round_trip("100000"), "100000");
  CHECK_EQ(round_trip("1e3"), "1000");
  CHECK_EQ(round_trip("-0"), "0");
  CHECK_EQ(round_trip("\"\\u0041\\ud83c\\udfb5\\u0000\""), "\"A\xF0\x9F\x8E\xB5\\u0000\"");
  CHECK_EQ(round_trip("\"\\ud83c!\""), "\"\xEF\xBF\xBD!\"");  // half a character
  CHECK_EQ(round_trip("1e-999"), "0");
  CHECK_EQ(round_trip("0.00000000000000000000000001"), "1e-26");
}

TEST(json_refuses_everything_else) {
  for (const char* text : {"", " ", "nul", "tru", "01", "1.", ".5", "+1", "1e", "0x10", "NaN", "Infinity", "1e999", "'a'", "\"a", "\"\\x\"", "\"\\u12\"",
                           "\"\n\"", "[1,]", "[1 2]", "[", "{\"a\"}", "{\"a\":}", "{a:1}", "{\"a\":1,}", "{\"a\":1,\"a\":2}", "1 2", "[1]]", "\"\xFF\"",
                           "\"\xC0\x80\"", "\"\xED\xA0\x80\"", "\"\xE2\x82\""})
    CHECK(rejects(text));
  CHECK(!rejects(std::string(100, '[') + std::string(100, ']')));
  CHECK(rejects(std::string(101, '[') + std::string(101, ']')));
  CHECK(rejects(std::string(5000000, '[')));
  std::string twins = "{";
  for (int i = 0; i < 50; ++i) twins += "\"k" + std::to_string(i) + "\":1,";
  CHECK(rejects(twins + "\"k7\":2}"));
  CHECK(!rejects(twins + "\"x\":2}"));
}

TEST(json_survives_random_damage) {
  const std::string good = R"({"t":"call","m":"play","a":["t3",1.5e3,null,true,{"x":[1,2,"\u00e9"]}],"id":7})";
  std::mt19937 random(1);
  int accepted = 0;
  for (int i = 0; i < 20000; ++i) {
    std::string text = good;
    for (unsigned n = random() % 4 + 1; n; --n) {
      const size_t at = random() % text.size();
      switch (random() % 3) {
        case 0: text[at] = static_cast<char>(random()); break;
        case 1: text.erase(at, random() % 5); break;
        default: text.insert(at, text.substr(random() % text.size(), random() % 9));
      }
      if (text.empty()) text = "x";
    }
    Json v;
    if (!parse_json(text, v)) continue;
    ++accepted;
    Json again;
    if (!CHECK(parse_json(to_json(v), again) && again == v)) return;
  }
  CHECK(accepted > 0);
}

// ---- contract ------------------------------------------------------------------------------------------------------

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

static std::shared_ptr<const Contract> contract() {
  static const auto c = [] {
    std::string error;
    auto parsed = Contract::parse(kContract, error);
    if (!parsed) std::printf("%s\n", error.c_str());
    return parsed;
  }();
  return c;
}

static std::string call(const char* command, const char* args) {
  Json a;
  std::string error;
  if (!parse_json(args, a, &error)) return "bad test: " + error;
  return contract()->check_call(*contract()->find_command(command), a, error) ? to_json(a) : "refused: " + error;
}

TEST(contract_checks_calls) {
  CHECK_EQ(call("play", "[]"), "[]");
  CHECK_EQ(call("play", "[\"t1\"]"), "[\"t1\"]");
  CHECK_EQ(call("play", "[null]"), "[]");
  CHECK_EQ(call("play", "[5]"), "refused: play(): id should be a string, not 5");
  CHECK_EQ(call("play", "[\"a\",\"b\"]"), "refused: play() takes 1 arguments, not 2");
  CHECK_EQ(call("seek", "[]"), "refused: seek() needs 'sec'");
  CHECK_EQ(call("seek", "[null]"), "refused: seek() needs 'sec'");
  CHECK_EQ(call("seek", "[\"1\"]"), "refused: seek(): sec should be a number, not \"1\"");
  CHECK_EQ(call("seek", "{}"), "refused: the arguments of seek() must be an array");
  CHECK_EQ(call("setRepeat", "[\"one\"]"), "refused: setRepeat(): mode should be \"off\" or \"all\", not \"one\"");
  CHECK_EQ(call("add", R"([{"id":"a","title":"b"}])"), "refused: add(): track has no 'liked'");
  CHECK_EQ(call("add", R"([{"id":"a","title":"b","liked":1}])"), "refused: add(): track.liked should be a boolean, not 1");
  CHECK_EQ(call("add", R"([{"id":"a","title":"b","liked":true,"evil":{"x":1}}])"), R"([{"id":"a","title":"b","liked":true}])");
  CHECK_EQ(call("plant", R"([{"name":"a","children":[{"name":"b","children":[],"x":1}]}])"), R"([{"name":"a","children":[{"name":"b","children":[]}]}])");
}

TEST(contract_checks_data) {
  const auto check = [](const char* path, const char* json) {
    std::vector<PathStep> steps;
    Json v;
    std::string error;
    if (!parse_path(path, steps) || !parse_json(json, v)) return std::string("bad test");
    return contract()->check_at(steps, v, error) ? std::string("ok") : error;
  };
  CHECK_EQ(check("volume", "0.5"), "ok");
  CHECK_EQ(check("volume", "\"loud\""), "volume should be a number, not \"loud\"");
  CHECK_EQ(check("currentId", "null"), "ok");
  CHECK_EQ(check("currentId", "1"), "currentId should be a string or null, not 1");
  CHECK_EQ(check("tracks[3].liked", "true"), "ok");
  CHECK_EQ(check("tracks[3].liked", "1"), "tracks[3].liked should be a boolean, not 1");
  CHECK_EQ(check("tracks[3].lyrics", "1"), "the contract has nothing at tracks[3].lyrics");
  CHECK_EQ(check("tracks", R"([{"id":"a","title":"b","liked":true},{"id":"a"}])"), "tracks[1] has no 'title'");
  CHECK_EQ(check("scores.anna", "3"), "ok");
  CHECK_EQ(check("scores[\"a.b\"]", "3"), "ok");
  CHECK_EQ(check("nope", "3"), "the contract has no data called 'nope'");
}

TEST(contract_refuses_nonsense) {
  const auto why = [](const char* json) {
    std::string error;
    return Contract::parse(json, error) ? std::string("accepted") : error;
  };
  CHECK_EQ(why("[]"), "the contract is invalid: 'format' must be 1");
  CHECK_EQ(why(R"({"format":1,"data":{"a":{"k":"ref","name":"X"}}})"), "the contract is invalid: data: unknown type 'X'");
  CHECK_EQ(why(R"({"format":1,"types":{"A":{"k":"ref","name":"B"},"B":{"k":"ref","name":"A"}}})"), "the contract is invalid: the type A only refers to itself");
  CHECK_EQ(why(R"({"format":1,"types":{"A":{"k":"union","of":[{"k":"null"},{"k":"ref","name":"A"}]}}})"), "the contract is invalid: the type A only refers to itself");
  CHECK_EQ(why(R"({"format":1,"streams":{"s":{"length":0}}})"), "the contract is invalid: the stream s needs a sensible length");
  CHECK_EQ(why(R"({"format":1})"), "accepted");
  CHECK_EQ(contract()->stream_floats(), size_t{148});
  CHECK_EQ(contract()->find_stream("wave")->offset, size_t{48});
}

TEST(paths) {
  const auto normal = [](const char* text) {
    std::vector<PathStep> steps;
    return parse_path(text, steps) ? path_to_text(steps) : std::string("refused");
  };
  for (const char* text : {"a", "a.b", "a[3]", "a[3].b.c[0][1]", "scores[\"a.b\"].x", "a.b c"}) CHECK_EQ(normal(text), text);
  CHECK_EQ(normal("a[\"b\"]"), "a.b");
  for (const char* text : {"", ".", "a.", ".a", "a..b", "[1]", "a[", "a[]", "a[x]", "a[1", "a]", "a[1]b", "a[-1]", "a[\"x]", "a[99999999999999999999]"})
    CHECK_EQ(normal(text), "refused");
}

// ---- package -------------------------------------------------------------------------------------------------------

static std::string package_bytes(const std::string& header, const std::string& body) {
  std::string out = "DIA1";
  for (int i = 0; i < 4; ++i) out += static_cast<char>(header.size() >> (8 * i));
  return out + header + body;
}
static std::string simple_package(const std::string& name, const std::string& uses = "{}") {
  return package_bytes(R"({"format":1,"name":")" + name + R"(","created":"2026-01-01T00:00:00Z","uses":)" + uses +
                           R"(,"files":[{"path":"web/index.html","size":2,"type":"text/html"},{"path":"src/App.svelte","size":3}]})", "hiabc");
}

TEST(sha256_matches_known_values) {
  CHECK_EQ(sha256_hex(""), "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
  CHECK_EQ(sha256_hex("abc"), "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  CHECK_EQ(sha256_hex(std::string(1000000, 'a')), "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}

TEST(package_reads_good_ones) {
  std::string error;
  const auto p = Package::parse(simple_package("demo", R"({"data":["tracks"],"commands":["play"]})"), error);
  if (!CHECK(p != nullptr)) return;
  CHECK_EQ(p->name(), "demo");
  CHECK_EQ(p->id().size(), size_t{12});
  CHECK_EQ(std::string(p->find("web/index.html")->bytes), "hi");
  CHECK_EQ(std::string(p->find("src/App.svelte")->bytes), "abc");
  CHECK_EQ(p->find("src/App.svelte")->type, "application/octet-stream");
  CHECK(p->find("web/nothing") == nullptr);
  CHECK_EQ(contract()->missing_for(*p), "");
  const auto greedy = Package::parse(simple_package("x", R"({"data":["tracks","moods"],"streams":["bass"],"commands":["fly"]})"), error);
  CHECK_EQ(contract()->missing_for(*greedy), "it uses what this app doesn't offer: data 'moods', stream 'bass', command 'fly'");
}

TEST(package_refuses_damaged_ones) {
  const auto why = [](std::string bytes) {
    std::string error;
    return Package::parse(std::move(bytes), error) ? std::string("accepted") : error;
  };
  const std::string good = simple_package("demo");
  CHECK_EQ(why(good), "accepted");
  CHECK_EQ(why(""), "malformed package: it doesn't start with DIA1");
  CHECK_EQ(why("PK\3\4aaaaaaaaaaa"), "malformed package: it doesn't start with DIA1");
  CHECK_EQ(why(good.substr(0, 20)), "malformed package: the header is cut off");
  CHECK_EQ(why(good.substr(0, good.size() - 1)), "malformed package: the contents of src/App.svelte are cut off");
  CHECK_EQ(why(good + "x"), "malformed package: there is extra data at the end");
  CHECK_EQ(why(package_bytes(R"({"format":2,"files":[]})", "")), "malformed package: this app only knows format 1");
  CHECK_EQ(why(package_bytes(R"({"format":1,"files":[]})", "")), "malformed package: it has no files");
  for (const char* path : {"../x", "/x", "a//b", "a/./b", "a\\\\b", "C:x", "a/", "", "a?b", "a%20b"})
    CHECK(why(package_bytes(std::string(R"({"format":1,"files":[{"path":")") + path + R"(","size":0}]})", "")).starts_with("malformed package: bad file path"));
  CHECK(why(package_bytes(R"({"format":1,"files":[{"path":"a","size":0,"type":"text/html\r\nX: y"}]})", "")).starts_with("malformed package: bad type"));
  CHECK(why(package_bytes(R"({"format":1,"files":[{"path":"a","size":0},{"path":"a","size":0}]})", "")).ends_with("a is there twice"));
  CHECK(why(package_bytes(R"({"format":1,"files":[{"path":"a","size":-1}]})", "")).ends_with("are cut off"));
  CHECK(why(package_bytes(R"({"format":1,"files":[{"path":"a","size":1e18}]})", "")).ends_with("are cut off"));
}

// ---- data store ----------------------------------------------------------------------------------------------------

struct StoreRig {
  DataStore store{contract(), false};
  std::string error;
  bool changed = false;
  bool set(const char* path, const char* json) { return store.set(path, json, changed, error); }
  bool splice(const char* path, size_t i, size_t n, const char* json) { return store.splice(path, i, n, json, changed, error); }
  std::string sent() { return store.update().changes; }
};

TEST(store_coalesces) {
  StoreRig s;
  CHECK(s.set("volume", "0.5"));
  CHECK(s.set("volume", "0.6"));
  CHECK_EQ(s.sent(), R"({"t":"set","p":"volume","v":0.6})");
  CHECK(s.set("volume", "0.60"));
  CHECK(!s.changed);
  CHECK_EQ(s.sent(), "");
  s.set("tracks", R"([{"id":"a","liked":false},{"id":"b","liked":false},{"id":"c","liked":false}])");
  s.set("tracks[1].liked", "true");
  CHECK_EQ(s.sent(), R"({"t":"set","p":"tracks","v":[{"id":"a","liked":false},{"id":"b","liked":true},{"id":"c","liked":false}]})");
  s.set("tracks[1].liked", "false");
  s.set("tracks[2].liked", "true");
  s.set("tracks[1].liked", "true");
  s.set("tracks[1].liked", "false");
  CHECK_EQ(s.sent(), R"({"t":"batch","m":[{"t":"set","p":"tracks[1].liked","v":false},{"t":"set","p":"tracks[2].liked","v":true}]})");
  // After a splice the same path is another item.
  s.set("tracks[1].liked", "true");
  s.splice("tracks", 0, 1, "[]");
  s.set("tracks[1].liked", "false");
  CHECK_EQ(s.sent(), R"({"t":"batch","m":[{"t":"set","p":"tracks[1].liked","v":true},{"t":"splice","p":"tracks","i":0,"n":1,"v":[]},{"t":"set","p":"tracks[1].liked","v":false}]})");
  // A value replaces what was set inside it before.
  s.set("tracks[0].liked", "false");
  s.set("tracks[0]", R"({"id":"z"})");
  CHECK_EQ(s.sent(), R"({"t":"set","p":"tracks[0]","v":{"id":"z"}})");
}

TEST(store_sends_only_plain_paths) {
  StoreRig s;
  s.set("scores", R"({"a.b":1,"x":{"y.z":{"n":1}}})");
  s.sent();
  CHECK(s.set("scores[\"a.b\"]", "2"));
  CHECK_EQ(s.sent(), R"({"t":"set","p":"scores","v":{"a.b":2,"x":{"y.z":{"n":1}}}})");
  CHECK(s.set("scores.x[\"y.z\"].n", "2"));
  CHECK_EQ(s.sent(), R"({"t":"set","p":"scores.x","v":{"y.z":{"n":2}}})");
}

TEST(store_explains_mistakes) {
  StoreRig s;
  const auto why = [&](bool ok) { return ok ? std::string("fine") : s.error; };
  CHECK_EQ(why(s.set("nope", "1")), "the contract has no data called 'nope'");
  CHECK_EQ(why(s.set("volume", "1,")), "volume: unexpected text after the value at byte 1");
  CHECK_EQ(why(s.set("a..b", "1")), "'a..b' isn't a path");
  CHECK_EQ(why(s.set("tracks[0]", "1")), "'tracks' has no value yet, so nothing inside it can be changed");
  s.set("tracks", "[{}]");
  CHECK_EQ(why(s.set("tracks[1]", "1")), "'tracks[1]' isn't an existing item");
  CHECK_EQ(why(s.set("tracks[1].x", "1")), "tracks has only 1 items");
  CHECK_EQ(why(s.set("tracks[0].a.b", "1")), "tracks[0] has no 'a'");
  CHECK_EQ(why(s.splice("tracks", 2, 0, "[]")), "'tracks' has only 1 items");
  CHECK_EQ(why(s.splice("tracks", 0, 2, "[]")), "'tracks' has only 1 items");
  CHECK_EQ(why(s.splice("tracks", 0, 0, "{}")), "the new items must be an array");
  CHECK_EQ(s.store.never_set(), "currentId, volume, repeat, scores");
  DataStore strict(contract(), true);
  CHECK(!strict.set("volume", "\"x\"", s.changed, s.error));
  CHECK_EQ(s.error, "volume should be a number, not \"x\"");
  CHECK(!strict.splice("tracks", 0, 0, "[5]", s.changed, s.error));
}

// What a UI does with the messages, to compare its copy with the app's.
static void apply(Json& data, const Json& m) {
  const std::string t = m.text("t");
  if (t == "batch") {
    for (const Json& one : m.find("m")->items()) apply(data, one);
    return;
  }
  std::vector<PathStep> path;
  parse_path(m.text("p"), path);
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

TEST(store_messages_rebuild_the_data) {
  // Random changes, sent in random portions. A copy that applies the messages must always equal the original, and so
  // must one that slept for a while and caught up.
  std::mt19937 random(7);
  StoreRig s;
  s.set("tracks", R"([{"id":"a","tags":[1,2]},{"id":"b","tags":[]},{"id":"c","tags":[5]}])");
  s.set("scores", R"({"x":1})");
  auto first = s.store.update(true);
  Json copy, sleeper;
  parse_json(first.snapshot, copy);
  sleeper = copy;
  uint64_t slept_since = first.version;
  for (int round = 0; round < 3000; ++round) {
    for (unsigned n = random() % 6; n; --n) {
      Json now;
      parse_json(s.store.all(), now);
      const size_t count = now.find("tracks")->items().size();
      const std::string i = std::to_string(count ? random() % count : 0), v = std::to_string(random() % 5);
      switch (random() % 9) {
        case 0: s.set(("tracks[" + i + "].id").c_str(), ("\"" + v + "\"").c_str()); break;
        case 1: s.set(("tracks[" + i + "]").c_str(), (R"({"id":")" + v + R"(","tags":[1]})").c_str()); break;
        case 2: s.splice("tracks", count ? random() % count : 0, count ? random() % 2 : 0, (R"([{"id":"n","tags":[)" + v + "]}]").c_str()); break;
        case 3: s.splice("tracks", 0, count > 4 ? 2 : 0, "[]"); break;
        case 4: s.splice(("tracks[" + i + "].tags").c_str(), 0, 0, ("[" + v + "]").c_str()); break;
        case 5: s.set(("scores.k" + v).c_str(), v.c_str()); break;
        case 6: s.set("volume", v.c_str()); break;
        case 7: s.set(("tracks[" + i + "].extra").c_str(), (R"({"a":)" + v + "}").c_str()); break;
        case 8: s.set(("tracks[" + i + "].extra.a").c_str(), v.c_str()); break;
      }
    }
    const bool wake = random() % 20 == 0;
    const auto update = s.store.update(false, wake ? std::optional(slept_since) : std::nullopt);
    Json m, all;
    if (!update.changes.empty() && CHECK(parse_json(update.changes, m))) apply(copy, m);
    parse_json(s.store.all(), all);
    const auto same = [](const Json& a, const Json& b) {  // members may be in another order
      for (const auto& member : b.members())
        if (!a.find(member.key) || !(*a.find(member.key) == member.value)) return false;
      return a.members().size() == b.members().size();
    };
    if (!CHECK(same(copy, all))) return;
    if (wake) {
      if (!update.catch_up.empty() && CHECK(parse_json(update.catch_up, m))) apply(sleeper, m);
      if (!CHECK(same(sleeper, all))) return;
      slept_since = update.version;
    }
  }
}

// ---- fake world for the session ------------------------------------------------------------------------------------

struct World;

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
  std::shared_ptr<bool> alive = std::make_shared<bool>(true);

  FakeSurface(World& w, SurfaceClient& c, std::string n);
  ~FakeSurface() override;
  void later(double ms, std::function<void()> f);
  void say(std::string text, double ms = 1);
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

struct World final : SessionHost, ControlHost {
  double time = 1000;
  double alarm = kNever;
  std::multimap<double, std::function<void()>> tasks;
  std::vector<FakeSurface*> surfaces;  // alive, in order of creation
  FakeSurface* on_screen = nullptr;
  std::vector<Event> events;
  std::filesystem::path folder;
  std::unique_ptr<DataStore> store;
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
    store = std::make_unique<DataStore>(contract(), false);
    library = std::make_unique<Library>(folder / "data");
    bool changed;
    std::string error;
    for (const auto& [name, value] : {std::pair("tracks", "[]"), {"currentId", "null"}, {"volume", "0.5"}, {"repeat", "\"off\""}, {"scores", "{}"}})
      store->set(name, value, changed, error);
  }
  // Like a crash: nothing gets the chance to say goodbye.
  ~World() { session.reset(); }

  void open(bool fresh = false) {
    session = std::make_unique<Session>(*this, *store, *library, Session::Config{contract(), path_to_utf8(folder / "builtin.dia"), fresh, true});
    session->launch();
  }
  std::string package(const std::string& name, const std::string& uses = "{}") {
    const auto file = folder / (name + ".dia");
    write_file(file, simple_package(name, uses));
    return path_to_utf8(file);
  }

  std::unique_ptr<Surface> create_surface(std::shared_ptr<const Package> p, SurfaceClient& client) override {
    return std::make_unique<FakeSurface>(*this, client, p->name());
  }
  double start_limit() override { return 5000; }
  void end_browser() override {
    browser_hangs = every_browser_hangs;
    ++browsers_ended;
    lose_all();
  }
  bool give_up_engine() override { return std::exchange(with_engine, false); }
  void lose_all() {
    for (FakeSurface* s : surfaces)
      if (s->in_browser()) s->later(0, [s] { s->client.surface_lost(Loss::kBrowser, "the browser process ended"); });
    if (on_screen && on_screen->in_browser()) on_screen = nullptr;
  }
  void show(Surface& next, Surface* previous) override {
    CHECK(!previous || previous == on_screen || !on_screen);
    if (on_screen) on_screen->showing = false;
    on_screen = &static_cast<FakeSurface&>(next);
    on_screen->showing = true;
    CHECK(on_screen->awake);
  }
  double now() override { return time; }
  void set_alarm(double when) override { alarm = when; }
  void emit(Event e) override { events.push_back(std::move(e)); }
  Window window() override { return {1200, 800, 2}; }
  Usage usage() override { return {time / 10, 50}; }
  std::vector<float> stream_values() override { return std::vector<float>(148, 0.25f); }
  void call_after(double ms, std::function<void()> task) override { tasks.emplace(time + ms, std::move(task)); }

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
        session->tick();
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
    CHECK(store->set(path, json, changed, error));
  }
};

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
  later(ms, [this, text = std::move(text)] {
    if (!stuck && !(world.browser_hangs && in_browser())) client.surface_message(text);
  });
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
  w.session->push("C:/nowhere/x.dia", [&](const Outcome& o) { outcome = o; });
  CHECK_EQ(outcome.reason, "can't read the package C:/nowhere/x.dia");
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
  w.run(700);
  CHECK(outcome.swapped && outcome.state_reset);
  CHECK(outcome.ms > 500);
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
  CHECK_EQ(w.last(EventType::kRolledBack), "it didn't answer for 3 s: its script is stuck");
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
  w.session->capture("x.png", note);
  CHECK_EQ(error, "no UI is running");
  w.run(200);
  w.session->capture("x.png", note);
  w.run(100);
  CHECK_EQ(error, "worked");
  // Hidden, it wakes up just for the picture, and shows the latest data in it.
  w.session->set_visible(false);
  w.set("volume", "0.7");
  w.session->flush();
  w.session->capture("x.png", note);
  CHECK(w.on_screen->awake);
  CHECK_EQ(w.on_screen->data.num("volume"), 0.7);
  error = "no answer";
  w.run(100);
  CHECK_EQ(error, "worked");
  CHECK(!w.on_screen->awake);
  w.session->set_visible(true);
  // Replaced meanwhile.
  w.session->push(w.package("next"));
  w.run(60);
  w.session->measure(1000, [&](std::vector<double>, std::string e) { note(e); });
  w.run(500);
  CHECK_EQ(error, "the UI was replaced meanwhile");
  // Stuck.
  w.on_screen->stuck = true;
  w.session->ask_state([&](std::string, std::string e) { note(e); });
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
  CHECK_EQ(w.library->find(w.library->current())->status == Library::Status::kGood, true);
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
  CHECK(w.library->find(w.library->current())->status == Library::Status::kGood);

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
  w.run(900);
  CHECK_EQ(outcome.reason, kWhy);
  CHECK_EQ(w.showing(), "keeps-silent");
  CHECK_EQ(w.browsers_ended, 0);
  w.run(4500);
  CHECK_EQ(w.showing(), "keeps-silent");
  CHECK_EQ(w.browsers_ended, 1);
  CHECK_EQ(w.last(EventType::kSwapped), "restart");

  // If the browser gets over it in time, nothing has to end.
  w.session->push(w.package("requests-on-mount-2"));
  w.run(2000);
  w.browser_hangs = false;
  w.answer_ms = 1;
  w.run(5000);
  CHECK_EQ(w.browsers_ended, 1);
  CHECK_EQ(w.count(EventType::kRolledBack), 0);
  CHECK(w.library->find(w.library->current())->status == Library::Status::kGood);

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
  CHECK_EQ(w.last(EventType::kRolledBack), "it didn't answer for 3 s: its script is stuck");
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
  push("engine-ui-2", 700);
  CHECK(outcome.swapped);
  CHECK_EQ(w.showing(), "engine-ui-2");

  // The watchdog works for it, too.
  w.run(4000);
  w.on_screen->stuck = true;
  w.run(13000);
  CHECK_EQ(w.last(EventType::kRolledBack), "it didn't answer for 3 s: its script is stuck");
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
  CHECK(w.library->find(w.library->entries()[0].id)->status == Library::Status::kGood);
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
  Control control(w, *w.session, *w.store, *contract(), "com.example.test");
  const auto ask = [&](const std::string& line, double ms = 200) {
    std::string answer = "no answer";
    control.handle(line, [&](std::string text) { answer = std::move(text); });
    w.run(ms);
    Json j;
    parse_json(answer, j);
    return j;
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
  CHECK_EQ(ask(R"({"op":"perf","ms":200})", 300).num("frameMsMedian"), 17.0);
  CHECK(ask(R"({"op":"capture","path":"C:/x.png"})").flag("ok"));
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

int main(int argc, char** argv) {
  const int result = run_tests(argc > 1 ? argv[1] : nullptr);
  std::error_code ec;
  std::filesystem::remove_all(test_folders(), ec);
  return result;
}
