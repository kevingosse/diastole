// Runs a UI's script without an engine: keeps the document it describes, and can print it.
// script_test ui.js data.json [--lines out.txt] [--frames 600] [--click "text"]
#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <map>
#include <mutex>
#include <sstream>
#include <thread>

#include "../include/dia_script.h"
#include "../script/script.h"

using namespace dia::engine;

struct Node { std::string name, text; std::map<std::string, std::string> attributes; std::vector<uint32_t> children; uint32_t parent = 0; size_t canvas_words = 0; };

struct Fake : ScriptHost {
  std::mutex mutex;
  std::condition_variable changed;
  std::map<uint32_t, Node> nodes{{1, {"root"}}};
  size_t batches = 0, words_seen = 0, canvas_ops = 0, animations = 0, listening = 0;
  bool mounted = false, frame_wanted = false, trace = false;
  std::string data, log;
  Script* script = nullptr;

  void commands(std::span<const uint32_t> w, std::string_view text) override {
    std::lock_guard lock(mutex);
    batches++;
    words_seen += w.size();
    const auto str = [&](size_t i) { return std::string(text.substr(w[i], w[i + 1])); };
    const auto unlink = [&](uint32_t id) { if (Node& n = nodes[id]; n.parent) { std::erase(nodes[n.parent].children, id); n.parent = 0; } };
    const auto insert = [&](uint32_t id, uint32_t parent, uint32_t before) {
      auto& list = nodes.at(parent).children;
      const auto at = before ? std::find(list.begin(), list.end(), before) : list.end();
      if (before && at == list.end()) { printf("BUG: node %u isn't in %u\n", before, parent); exit(1); }
      list.insert(at, id);
      nodes[id].parent = parent;
    };
    for (size_t i = 0; i < w.size();) {
      if (trace) printf("  [%u %u]\n", w[i], i + 1 < w.size() ? w[i + 1] : 0);
      switch (w[i]) {
        case DIA_C_ELEMENT: case DIA_C_TEXT:
          if (nodes.contains(w[i + 1])) { printf("BUG: node %u exists\n", w[i + 1]); exit(1); }
          nodes[w[i + 1]] = w[i] == DIA_C_ELEMENT ? Node{str(i + 4)} : Node{"", str(i + 4)};
          insert(w[i + 1], w[i + 2], w[i + 3]);
          i += 6;
          break;
        case DIA_C_MOVE: unlink(w[i + 1]); insert(w[i + 1], w[i + 2], w[i + 3]); i += 4; break;
        case DIA_C_REMOVE: {
          unlink(w[i + 1]);
          std::vector<uint32_t> todo{w[i + 1]};
          while (!todo.empty()) { const uint32_t n = todo.back(); todo.pop_back(); for (uint32_t c : nodes.at(n).children) todo.push_back(c); nodes.erase(n); }
          i += 2;
          break;
        }
        case DIA_C_SET: nodes.at(w[i + 1]).attributes[str(i + 2)] = str(i + 4); i += 6; break;
        case DIA_C_UNSET: nodes.at(w[i + 1]).attributes.erase(str(i + 2)); i += 4; break;
        case DIA_C_DATA: nodes.at(w[i + 1]).text = str(i + 2); i += 4; break;
        case DIA_C_WANTS: listening = w[i + 1]; i += 2; break;
        case DIA_C_OBSERVE: case DIA_C_BLUR: case DIA_C_CAPTURE: i += 2; break;
        case DIA_C_ANIMATE: animations++; i += 7 + 2 * w[i + 6]; break;
        case DIA_C_CANCEL: case DIA_C_FOCUS: case DIA_C_ANSWER: i += 3; break;
        case DIA_C_FINISH_ALL: i += 1; break;
        case DIA_C_SCROLL: i += 5; break;
        case DIA_C_REVEAL: case DIA_C_SELECT: i += 4; break;
        case DIA_C_CANVAS: nodes.at(w[i + 1]).canvas_words = w[i + 2]; canvas_ops += w[i + 2]; i += 5 + w[i + 2]; break;
        default: printf("BUG: unknown command %u\n", w[i]); exit(1);
      }
    }
    changed.notify_all();
  }
  void post(std::string_view json) override {
    std::lock_guard lock(mutex);
    if (json.starts_with(R"({"t":"hello")")) script->message(R"({"t":"start","reason":"launch","state":null,"data":)" + data + "}");
    else if (json.starts_with(R"({"t":"mounted")")) { mounted = true; std::cout << json << "\n"; }
    else std::cout << json.substr(0, 1500) << "\n";
    changed.notify_all();
  }
  void frame_done(double) override {}
  void request_frame() override { std::lock_guard lock(mutex); frame_wanted = true; changed.notify_all(); }
  Measured measure(uint32_t) override { return {10, 20, 300, 200, 300, 200, 300, 200, 300, 200, 0, 0, 0, 0}; }
  std::string style(uint32_t, std::string_view p) override { return p == "opacity" ? "1" : p == "transform" || p == "filter" ? "none" : "0px"; }
  TextSize text_size(std::string_view, std::string_view, std::string_view t) override { return {8.0f * t.size(), 8, 2, 10, 3}; }
  float path_length(uint32_t) override { return 100; }
  uint32_t marks() override { return uint32_t(nodes.size()); }
  std::string view() override { return R"({"scrolled":[],"focused":0})"; }
  bool reduced_motion() override { return false; }
  bool dark() override { return true; }

  std::string inner_text(uint32_t id) { const Node& n = nodes.at(id); std::string s = n.text; for (uint32_t c : n.children) s += inner_text(c); return s; }
  /// One line per node, the same as the test's web side writes.
  void lines(uint32_t id, int depth, std::string& out) {
    const Node& n = nodes.at(id);
    const auto quoted = [](const std::string& s) {
      std::string q = "\"";
      for (char c : s) { if (c == '"' || c == '\\') (q += '\\') += c; else if (c == '\n') q += "\\n"; else if (c == '\t') q += "\\t"; else q += c; }
      return q + '"';
    };
    if (n.name.empty()) { if (!n.text.empty()) (out.append(size_t(depth), ' ') += quoted(n.text)) += '\n'; return; }
    out.append(size_t(depth), ' ') += n.name + " ";
    for (const auto& [k, v] : n.attributes) out += k + "=" + quoted(v) + " ";
    out += '\n';
    for (uint32_t c : n.children) lines(c, depth + 1, out);
  }
};

static std::string read(const char* path) { std::ifstream f(path, std::ios::binary); std::stringstream s; s << f.rdbuf(); return s.str(); }

int main(int argc, char** argv) {
  if (argc < 3) {
    puts("script_test <package>/engine/ui.js <data.json> [--lines file] [--frames n] [--click \"button text\"]...");
    return 2;
  }
  Fake host;
  host.data = read(argv[2]);
  int frames = 0;
  std::string lines_path;
  std::vector<std::string> clicks;
  for (int i = 3; i + 1 < argc; i += 2) {
    if (std::string_view(argv[i]) == "--lines") lines_path = argv[i + 1];
    if (std::string_view(argv[i]) == "--frames") frames = atoi(argv[i + 1]);
    if (std::string_view(argv[i]) == "--click") clicks.push_back(argv[i + 1]);
  }
  using Clock = std::chrono::steady_clock;
  const auto ms = [](Clock::time_point from) { return std::chrono::duration<double, std::milli>(Clock::now() - from).count(); };
  const auto start = Clock::now();
  std::string source = read(argv[1]);
  std::unique_lock lock(host.mutex);
  Script script(host, source);
  host.script = &script;
  std::vector<float> numbers(48, 0.5f);
  script.streams(numbers, {{"spectrum", 0, 48}});
  if (!host.changed.wait_for(lock, std::chrono::seconds(10), [&] { return host.mounted; })) { puts("not mounted"); return 1; }
  printf("mounted after %.1f ms, %zu nodes, %zu batches, %zu words\n", ms(start), host.nodes.size(), host.batches, host.words_seen);

  const auto run_frames = [&](int count, const char* what) {
    std::vector<double> cost;
    const size_t words = host.words_seen, ops = host.canvas_ops;
    int run = 0;
    for (; run < count; run++) {
      if (!host.changed.wait_for(lock, std::chrono::milliseconds(300), [&] { return host.frame_wanted; })) break;
      host.frame_wanted = false;
      const double busy = script.busy(), time = script.now();
      lock.unlock();
      for (float& v : numbers) v = 0.5f + 0.4f * std::sin(float(time) / 200 + float(&v - numbers.data()));
      script.streams(numbers, {});
      script.frame(time);
      std::this_thread::sleep_until(Clock::now() + std::chrono::milliseconds(4));
      lock.lock();
      cost.push_back(script.busy() - busy);
    }
    std::sort(cost.begin(), cost.end());
    if (!cost.empty()) printf("%s: %d frames, script %.0f us median, %.0f us p95; %zu words per frame, %zu of them canvas\n", what, run, cost[cost.size() / 2] * 1000, cost[cost.size() * 95 / 100] * 1000, (host.words_seen - words) / size_t(run), (host.canvas_ops - ops) / size_t(run));
    else printf("%s: no frame was asked for\n", what);
  };
  if (frames) run_frames(frames, "steady");
  for (const std::string& text : clicks) {
    uint32_t target = 0;
    for (const auto& [id, n] : host.nodes) if (n.name == "button" && host.inner_text(id).find(text) != std::string::npos) { target = id; break; }
    if (!target) { printf("no button '%s'\n", text.c_str()); return 1; }
    const double busy = script.busy();
    const size_t animations = host.animations;
    lock.unlock();
    Event e{Event::Pointer, target};
    e.x = 20; e.y = 30; e.clicks = 1;
    for (const char* what : {"move", "down", "up"}) { e.what = what; script.event(e); }
    std::this_thread::sleep_for(std::chrono::milliseconds(60));
    lock.lock();
    printf("click '%s': %.2f ms of script, %zu nodes, %zu animations\n", text.c_str(), script.busy() - busy, host.nodes.size(), host.animations - animations);
    run_frames(240, "after it");
  }
  if (!lines_path.empty()) {
    std::string out;
    for (uint32_t c : host.nodes.at(1).children) host.lines(c, 1, out);
    std::ofstream(lines_path, std::ios::binary) << out;
  }
  lock.unlock();
}
