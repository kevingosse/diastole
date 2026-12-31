// Tests of what the core has left in C++, for the system parts and the preview program: JSON, packages and their hash. The
// rest is in Blood and has its tests there (runtime/core) and in session_tests.cpp.
#include <algorithm>
#include <filesystem>
#include <map>
#include <memory>
#include <random>
#include <utility>

#include "../../../runtime/src/core/json.h"
#include "../../../runtime/src/core/package.h"
#include "../../../runtime/src/core/sha256.h"
#include "check.h"

using namespace dia;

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
  CHECK(p->uses_data() == std::vector<std::string>{"tracks"} && p->uses_commands() == std::vector<std::string>{"play"});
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
