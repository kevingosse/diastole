// dia-repaint: does the engine paint enough when only a part of the picture changes?
//
//   dia-repaint <folder> <data.json> <changes> <frames> <seed> [--size 1200x800] [--scale 1.5] [--stream spectrum:48] [--save <folder>]
//
// Plays a UI off screen, an unpacked package, with its own clock and with random input: pointer, wheel, keys, and lines of the
// file <changes>, which are messages to the UI. Whenever a frame repaints only a part, the same frame is drawn again completely.
// Both pictures must be the same. The same seed does the same things again.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <mutex>
#include <random>
#include <sstream>
#include <string>
#include <vector>

#include "../../../engine/host/document.h"
#include "../../../engine/win/gpu.h"
#include "../../../engine/win/tests/png.h"

using namespace dia::engine;

namespace {

std::string read(const std::string& path) {
  std::ifstream f(path, std::ios::binary);
  std::stringstream s;
  s << f.rdbuf();
  return s.str();
}

struct Options {
  int width = 1200, height = 800, frames = 0;
  unsigned seed = 1;
  float scale = 1;
  std::string data, save;
  std::vector<std::string> changes;
  std::vector<StreamPlace> streams;
};

class Player final : public Document::Stage {
 public:
  Player(dia_gpu* gpu, const Options& options)
      : gpu_(gpu), o_(options), w_(uint32_t(std::lround(float(o_.width) * o_.scale))), h_(uint32_t(std::lround(float(o_.height) * o_.scale))), random_(o_.seed),
        part_(size_t(w_) * h_ * 4), whole_(part_.size()) {}

  void play(Document& document);
  int wrong() const { return wrong_; }
  int partial() const { return partial_; }

  void wake() override {}
  void message(std::string json) override {
    std::lock_guard lock(mutex_);
    messages_.push_back(std::move(json));
  }
  bool draw(const dia_frame& frame) override;
  void copy(std::string_view) override {}
  void paste() override {}
  void move_window(bool) override {}

 private:
  double chance() { return std::uniform_real_distribution<double>(0, 1)(random_); }
  int below(int n) { return int(chance() * n); }
  void act(Document& document, double now);
  void pointer(Document& document, uint32_t what, float dy = 0);
  void compare(const dia_frame& frame);

  dia_gpu* gpu_;
  const Options& o_;
  uint32_t w_, h_;
  std::mt19937 random_;
  std::vector<uint8_t> part_, whole_;
  std::mutex mutex_;
  std::vector<std::string> messages_;  // of the UI, from its thread
  float x_ = 0, y_ = 0, to_x_ = 0, to_y_ = 0;
  bool down_ = false;
  int frame_ = 0, partial_ = 0, wrong_ = 0;
  std::string last_;  // what was done last
};

bool Player::draw(const dia_frame& frame) {
  if (dia_gpu_render(gpu_, &frame) != DIA_GPU_DRAWN) return false;
  if (frame.damage[2] != 0) compare(frame);
  return true;
}

void Player::compare(const dia_frame& frame) {
  partial_++;
  dia_gpu_read_pixels(gpu_, part_.data());
  dia_frame again = frame;
  std::fill_n(again.damage, 4, 0.0f);
  if (dia_gpu_render(gpu_, &again) != DIA_GPU_DRAWN || !dia_gpu_read_pixels(gpu_, whole_.data()) || part_ == whole_) return;
  uint32_t left = w_, top = h_, right = 0, bottom = 0, count = 0;
  int most = 0;
  for (uint32_t y = 0; y < h_; y++) {
    for (uint32_t x = 0; x < w_; x++) {
      int apart = 0;
      for (int c = 0; c < 4; c++) apart = std::max(apart, std::abs(part_[(size_t(y) * w_ + x) * 4 + c] - whole_[(size_t(y) * w_ + x) * 4 + c]));
      if (apart <= 3) continue;  // rounding
      left = std::min(left, x), right = std::max(right, x + 1), top = std::min(top, y), bottom = std::max(bottom, y + 1);
      most = std::max(most, apart);
      count++;
    }
  }
  if (!count) return;
  if (wrong_++ < 5) {
    std::printf("  frame %d, after %s: %u pixels are up to %d of 255 wrong, in %u,%u to %u,%u. Repainted: %.0f,%.0f to %.0f,%.0f\n", frame_, last_.c_str(), count, most, left, top, right, bottom,
                frame.damage[0], frame.damage[1], frame.damage[0] + frame.damage[2], frame.damage[1] + frame.damage[3]);
    if (!o_.save.empty()) {
      const std::string name = o_.save + "/" + std::to_string(frame_);
      test::write_png(name + "-part.png", {w_, h_, part_});
      test::write_png(name + "-whole.png", {w_, h_, whole_});
    }
  }
}

void Player::pointer(Document& document, uint32_t what, float dy) {
  dia_pointer p{};
  p.what = what;
  p.x = x_ * o_.scale;
  p.y = y_ * o_.scale;
  p.dy = dy;
  p.buttons = down_ ? 1 : 0;
  document.pointer(p);
}

void Player::act(Document& document, double now) {
  (void)now;
  // It moves on towards some place, and now and then jumps.
  if (std::hypot(to_x_ - x_, to_y_ - y_) < 3 || chance() < 0.01) to_x_ = float(chance() * o_.width), to_y_ = float(chance() * o_.height);
  if (chance() < 0.6) {
    const float step = chance() < 0.03 ? 1.0f : 0.12f;
    x_ += (to_x_ - x_) * step;
    y_ += (to_y_ - y_) * step;
    pointer(document, DIA_P_MOVE);
  }
  if (chance() < (down_ ? 0.15 : 0.025)) {
    down_ = !down_;
    pointer(document, down_ ? DIA_P_DOWN : DIA_P_UP);
    last_ = std::string(down_ ? "a press at " : "a release at ") + std::to_string(int(x_)) + "," + std::to_string(int(y_));
  }
  if (chance() < 0.03) {
    const float by = float(below(5) - 2) * 40;
    pointer(document, DIA_P_WHEEL, by);
    last_ = "the wheel by " + std::to_string(int(by));
  }
  if (chance() < 0.015) {
    static constexpr const char* kKeys[] = {"Tab", "ArrowDown", "ArrowUp", "ArrowLeft", "ArrowRight", "Escape", "Enter", " "};
    const std::string key = kKeys[below(8)];
    document.key(false, key, key == " " ? "Space" : key, 0, 0);
    document.key(true, key, key == " " ? "Space" : key, 0, 0);
    last_ = "the key " + key;
  }
  if (chance() < 0.02 && !o_.changes.empty()) {
    const std::string& change = o_.changes[size_t(below(int(o_.changes.size())))];
    document.send(change);
    last_ = change.substr(0, 60);
  }
}

void Player::play(Document& document) {
  double time = 0;
  bool started = false;
  std::vector<float> numbers;
  for (const StreamPlace& s : o_.streams) numbers.resize(s.offset + s.length);
  if (!numbers.empty()) document.streams(numbers, o_.streams);
  for (; frame_ < o_.frames; frame_++) {
    time += chance() < 0.01 ? 700 : 1000.0 / 60;
    document.set_time(time);
    std::vector<std::string> said;
    {
      std::lock_guard lock(mutex_);
      said.swap(messages_);
    }
    for (const std::string& json : said) {
      if (json.starts_with(R"({"t":"hello")")) document.send(R"({"t":"start","reason":"launch","state":null,"data":)" + o_.data + "}");
      else if (json.starts_with(R"({"t":"mounted")")) started = true;
      else if (json.starts_with(R"({"t":"fatal")")) std::printf("  frame %d: %s\n", frame_, json.substr(0, 400).c_str());
    }
    if (started) act(document, time);
    for (size_t i = 0; i < numbers.size(); i++) numbers[i] = float(0.5 + 0.45 * std::sin(time / 300 + double(i) * 1.7));
    if (!numbers.empty() && frame_ / 200 % 2) document.streams(numbers, {});  // sometimes it's quiet
    // The script finishes its frame first, so that nothing depends on how fast it is.
    document.ask_for_frame();
    document.frame(time, 1000);
  }
  if (const std::string why = document.failure(); !why.empty()) std::printf("  %s\n", why.c_str()), wrong_++;
  if (!started) std::puts("  it never started"), wrong_++;
}

struct Destroy { void operator()(dia_gpu* gpu) const { dia_gpu_destroy(gpu); } };

}  // namespace

int main(int argc, char** argv) {
  if (argc < 6) return std::puts("dia-repaint <folder> <data.json> <changes> <frames> <seed> [--size w,h] [--scale s] [--stream name:length] [--save folder]"), 2;
  Options o;
  const std::string folder = argv[1];
  o.data = read(argv[2]);
  std::istringstream changes(read(argv[3]));
  for (std::string line; std::getline(changes, line);) if (!line.empty()) o.changes.push_back(line);
  o.frames = std::atoi(argv[4]);
  o.seed = unsigned(std::atoi(argv[5]));
  for (int i = 6; i + 1 < argc; i += 2) {
    const std::string name = argv[i], value = argv[i + 1];
    if (name == "--size") o.width = std::atoi(value.c_str()), o.height = std::atoi(value.c_str() + value.find('x') + 1);
    else if (name == "--scale") o.scale = float(std::atof(value.c_str()));
    else if (name == "--save") o.save = value;
    else if (name == "--stream") {
      const size_t colon = value.find(':');
      const uint32_t first = o.streams.empty() ? 0 : o.streams.back().offset + o.streams.back().length;
      o.streams.push_back({value.substr(0, colon), first, uint32_t(std::atoi(value.c_str() + colon + 1))});
    }
  }

  std::map<std::string, std::string, std::less<>> files;
  Document::Options d;
  d.css = read(folder + "/engine/ui.css");
  d.script = read(folder + "/engine/ui.js");
  d.file = [&](std::string_view path) -> std::string_view { return files.try_emplace(std::string(path), read(folder + "/" + std::string(path))).first->second; };
  d.width = float(o.width);
  d.height = float(o.height);
  d.scale = o.scale;
  d.own_clock = false;

  const std::unique_ptr<dia_gpu, Destroy> gpu(dia_gpu_create(nullptr, uint32_t(std::lround(d.width * d.scale)), uint32_t(std::lround(d.height * d.scale))));
  Player player(gpu.get(), o);
  {
    Document document(player, *dia_gpu_platform(gpu.get()), std::move(d));
    player.play(document);
  }
  std::printf("%d of %d frames repainted a part, %d of them were wrong\n", player.partial(), o.frames, player.wrong());
  return player.wrong() ? 1 : 0;
}
