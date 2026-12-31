// The smallest test framework that says what went wrong and where.
#pragma once

#include <cstdio>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

struct TestCase {
  const char* name;
  void (*run)();
  const char* kind;  // empty: it belongs to every kind of run
};

inline std::vector<TestCase>& test_cases() {
  static std::vector<TestCase> cases;
  return cases;
}
inline const char*& current_test() {
  static const char* name = "";
  return name;
}
inline int& failures() {
  static int count = 0;
  return count;
}

struct TestRegistrar {
  TestRegistrar(const char* name, void (*run)(), const char* kind) { test_cases().push_back({name, run, kind}); }
};

#define TEST_OF(kind, name)                                  \
  static void name();                                        \
  static const TestRegistrar name##_test(#name, name, kind); \
  static void name()
#define TEST(name) TEST_OF("", name)

#define CHECK(condition) check_that((condition), #condition, __FILE__, __LINE__)
#define CHECK_EQ(actual, expected) check_equal((actual), (expected), #actual, __FILE__, __LINE__)

inline const char* without_folder(const char* file) {
  const char* const end = std::strrchr(file, '\\') ? std::strrchr(file, '\\') : std::strrchr(file, '/');
  return end ? end + 1 : file;
}

inline bool check_that(bool ok, const char* text, const char* file, int line) {
  if (ok) return true;
  ++failures();
  std::printf("  FAILED %s:%d: %s\n", without_folder(file), line, text);
  return false;
}

inline std::string show(const std::string& v) { return "\"" + v + "\""; }
inline std::string show(const char* v) { return show(std::string(v)); }
inline std::string show(bool v) { return v ? "true" : "false"; }
template <class T>
std::string show(const T& v) {
  return std::to_string(v);
}

template <class A, class B>
bool check_equal(const A& actual, const B& expected, const char* text, const char* file, int line) {
  if (actual == expected) return true;
  ++failures();
  std::printf("  FAILED %s:%d: %s\n    is        %s\n    should be %s\n", without_folder(file), line, text, show(actual).c_str(), show(expected).c_str());
  return false;
}

inline bool belongs_to(const TestCase& t, const char* kind) { return !*t.kind || std::strcmp(t.kind, kind) == 0; }

// Runs the tests whose names contain the filter.
inline int run_tests(const char* filter, const char* kind = "") {
  int ran = 0, bad = 0;
  for (const TestCase& t : test_cases()) {
    if (!belongs_to(t, kind) || (filter && !std::strstr(t.name, filter))) continue;
    const int before = failures();
    current_test() = t.name;
    t.run();
    ++ran;
    const bool ok = failures() == before;
    bad += !ok;
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", t.name);
    std::fflush(stdout);
  }
  std::printf("%d tests, %d failed\n", ran, bad);
  return bad ? 1 : 0;
}
