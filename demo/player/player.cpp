#include "player.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numbers>

namespace {

struct Song {
  const char *title, *artist, *album;
  int year;
  const char* genre;
  int duration, hue;
};

constexpr Song kSongs[] = {
    {"Glass Harbor", "Mira Solène", "Tidal Memory", 2024, "Ambient", 254, 198},
    {"Night Bus to Lisbon", "Orange Paper", "Postcards", 2023, "Indie", 217, 24},
    {"Static Bloom", "KITE/OFF", "Voltage Garden", 2025, "Electronic", 301, 286},
    {"Paper Lanterns", "Yuna Ibarra", "Slow Rivers", 2022, "Folk", 189, 42},
    {"Undertow", "The Low Suns", "Undertow", 2025, "Rock", 276, 212},
    {"Copper & Rain", "Mira Solène", "Tidal Memory", 2024, "Ambient", 332, 18},
    {"Ferris", "Orange Paper", "Postcards", 2023, "Indie", 204, 336},
    {"Half-Life of Summer", "Delphine Arc", "Isotopes", 2026, "Pop", 198, 52},
    {"Cathedral FM", "KITE/OFF", "Voltage Garden", 2025, "Electronic", 388, 262},
    {"Saltwater Teeth", "The Low Suns", "Undertow", 2025, "Rock", 243, 188},
    {"Moth Season", "Yuna Ibarra", "Slow Rivers", 2022, "Folk", 221, 92},
    {"Neon Psalm", "Delphine Arc", "Isotopes", 2026, "Pop", 231, 312},
    {"Long Exposure", "Haruki Vale", "Darkroom", 2021, "Jazz", 412, 228},
    {"Blue Hour Taxi", "Haruki Vale", "Darkroom", 2021, "Jazz", 356, 232},
    {"Soft Machines", "KITE/OFF", "Prototype", 2024, "Electronic", 268, 170},
    {"Apricot", "Orange Paper", "Fruit EP", 2026, "Indie", 176, 28},
    {"The Quiet Coast", "Mira Solène", "Lighthouse", 2026, "Ambient", 447, 206},
    {"Wildfire Telegrams", "The Low Suns", "Signal Hill", 2023, "Rock", 259, 8},
    {"Velvet Static", "Delphine Arc", "Isotopes", 2026, "Pop", 207, 300},
    {"Winter Orchard", "Yuna Ibarra", "Orchard", 2025, "Folk", 238, 140},
    {"Contact Sheet", "Haruki Vale", "Darkroom", 2021, "Jazz", 305, 250},
    {"Dial Tone Lullaby", "KITE/OFF", "Prototype", 2024, "Electronic", 284, 270},
    {"Sundial", "Orange Paper", "Fruit EP", 2026, "Indie", 193, 46},
    {"Red Kites", "The Low Suns", "Signal Hill", 2023, "Rock", 322, 352},
};

constexpr char kPlaylists[] = R"([
  {"id":"p1","name":"Blue Hour","description":"For the drive home when nobody talks","hue":226,"trackIds":["t1","t13","t14","t17","t5","t10","t21","t6"]},
  {"id":"p2","name":"Voltage","description":"Machines with feelings","hue":284,"trackIds":["t3","t9","t15","t22","t12","t19"]},
  {"id":"p3","name":"Sunday Kitchen","description":"Coffee, open window","hue":36,"trackIds":["t2","t4","t8","t16","t23","t7","t11","t20"]},
  {"id":"p4","name":"Loud Enough","description":"Guitars, mostly","hue":6,"trackIds":["t5","t10","t18","t24"]}
])";

// Enough JSON for this app. A bigger one would use a library.
std::string text(const std::string& s) {
  std::string out = "\"";
  for (const char c : s) {
    if (c == '"' || c == '\\') out += '\\';
    out += c;
  }
  return out + '"';
}
std::string number(double v) {
  char buffer[32];
  std::snprintf(buffer, sizeof buffer, "%.3f", v);
  return buffer;
}
std::string boolean(bool v) { return v ? "true" : "false"; }

// Takes apart an array of plain values: ["t3",0.5,true] gives t3, 0.5 and true.
std::vector<std::string> values(const char* json) {
  std::vector<std::string> out;
  for (const char* p = json + 1; *p && *p != ']';) {
    std::string value;
    if (*p == '"') {
      for (++p; *p && *p != '"'; ++p) {
        if (*p == '\\' && p[1]) ++p;
        value += *p;
      }
      if (*p) ++p;
    } else {
      while (*p && *p != ',' && *p != ']') value += *p++;
    }
    out.push_back(std::move(value));
    if (*p == ',') ++p;
  }
  return out;
}

}  // namespace

Player::Player(bool playing) : playing_(playing) {
  int i = 0;
  for (const Song& s : kSongs) {
    tracks_.push_back({"t" + std::to_string(i + 1), s.title, s.artist, s.album, s.year, s.genre, s.duration, s.hue, i % 5 == 0, i * 137 % 900 + 12});
    ++i;
  }
}

void Player::connect(dia_view* view) {
  view_ = view;
  std::string tracks, queue;
  for (const Track& t : tracks_) {
    if (!tracks.empty()) tracks += ',';
    tracks += "{\"id\":" + text(t.id) + ",\"title\":" + text(t.title) + ",\"artist\":" + text(t.artist) + ",\"album\":" + text(t.album) +
              ",\"year\":" + std::to_string(t.year) + ",\"genre\":" + text(t.genre) + ",\"durationSec\":" + std::to_string(t.duration) +
              ",\"hue\":" + std::to_string(t.hue) + ",\"liked\":" + boolean(t.liked) + ",\"plays\":" + std::to_string(t.plays) + "}";
  }
  for (const std::string& id : queue_) queue += (queue.empty() ? "" : ",") + text(id);
  set("tracks", "[" + tracks + "]");
  set("playlists", kPlaylists);
  set("queue", "[" + queue + "]");
  set("currentId", text(current_));
  set("playing", boolean(playing_));
  set("positionSec", number(position_));
  set("volume", number(volume_));
  set("shuffle", boolean(shuffle_));
  set("repeat", text(repeat_));
}

void Player::set(const char* path, const std::string& json) const {
  if (!dia_set(view_, path, json.c_str())) std::fprintf(stderr, "dia_set(%s): %s\n", path, dia_last_error());
}

void Player::set_playing(bool playing) {
  playing_ = playing;
  set("playing", boolean(playing));
}

void Player::set_position(double seconds) {
  position_ = seconds;
  set("positionSec", number(seconds));
}

size_t Player::current_index() const {
  const auto it = std::find_if(tracks_.begin(), tracks_.end(), [&](const Track& t) { return t.id == current_; });
  return static_cast<size_t>(it - tracks_.begin());
}

void Player::go_to(const std::string& id) {
  current_ = id;
  set("currentId", text(id));
  set_position(0);
}

void Player::next() {
  if (!queue_.empty()) {
    const std::string id = queue_.front();
    queue_.erase(queue_.begin());
    dia_splice(view_, "queue", 0, 1, "[]");
    return go_to(id);
  }
  const size_t step = shuffle_ ? 1 + static_cast<size_t>(std::rand()) % (tracks_.size() - 1) : 1;
  go_to(tracks_[(current_index() + step) % tracks_.size()].id);
}

void Player::previous() {
  if (position_ > 3) return set_position(0);
  go_to(tracks_[(current_index() + tracks_.size() - 1) % tracks_.size()].id);
}

void Player::run(const std::string& command, const char* json) {
  const std::vector<std::string> args = values(json);
  const auto arg = [&](size_t i) { return std::atof(args[i].c_str()); };
  const auto track = [&](const std::string& id) {
    return std::find_if(tracks_.begin(), tracks_.end(), [&](const Track& t) { return t.id == id; });
  };
  // The runtime has checked types and counts. What a value means is still up to the app: an id may be wrong.
  if (command == "play") {
    if (!args.empty() && args[0] != current_ && track(args[0]) != tracks_.end()) go_to(args[0]);
    set_playing(true);
  } else if (command == "pause") {
    set_playing(false);
  } else if (command == "next") {
    next();
  } else if (command == "previous") {
    previous();
  } else if (command == "seek") {
    set_position(std::clamp(arg(0), 0.0, static_cast<double>(tracks_[current_index()].duration)));
  } else if (command == "setVolume") {
    volume_ = std::clamp(arg(0), 0.0, 1.0);
    set("volume", number(volume_));
  } else if (command == "setShuffle") {
    shuffle_ = args[0] == "true";
    set("shuffle", boolean(shuffle_));
  } else if (command == "cycleRepeat") {
    repeat_ = repeat_ == "off" ? "all" : repeat_ == "all" ? "one" : "off";
    set("repeat", text(repeat_));
  } else if (command == "toggleLike") {
    const auto t = track(args[0]);
    if (t == tracks_.end()) return;
    t->liked = !t->liked;
    set(("tracks[" + std::to_string(t - tracks_.begin()) + "].liked").c_str(), boolean(t->liked));
  } else if (command == "enqueue") {
    if (track(args[0]) == tracks_.end()) return;
    dia_splice(view_, "queue", queue_.size(), 0, ("[" + text(args[0]) + "]").c_str());
    queue_.push_back(args[0]);
  } else if (command == "removeFromQueue" || command == "moveInQueue") {
    const double from = arg(0);
    if (!(from >= 0 && from < static_cast<double>(queue_.size()))) return;
    const auto at = static_cast<std::ptrdiff_t>(from);
    const std::string id = queue_[static_cast<size_t>(at)];
    queue_.erase(queue_.begin() + at);
    dia_splice(view_, "queue", static_cast<size_t>(at), 1, "[]");
    if (command == "removeFromQueue") return;
    const auto to = static_cast<std::ptrdiff_t>(std::clamp(arg(1), 0.0, static_cast<double>(queue_.size())));
    queue_.insert(queue_.begin() + to, id);
    dia_splice(view_, "queue", static_cast<size_t>(to), 0, ("[" + text(id) + "]").c_str());
  }
}

bool Player::advance(double seconds) {
  time_ += seconds;
  if (playing_) {
    const double end = tracks_[current_index()].duration;
    if (position_ + seconds < end) set_position(position_ + seconds);
    else if (repeat_ == "one") set_position(0);
    else next();
  }

  // Not music, but it moves like it: every band swings on its own, and the low ones jump with the beat.
  constexpr double pi = std::numbers::pi;
  const double beat = std::pow(std::max(0.0, std::sin(time_ * pi * 2 * 1.03)), 6);
  float loudest = 0;
  for (size_t i = 0; i < spectrum_.size(); ++i) {
    const double n = static_cast<double>(i), k = n / 47;
    const double swing = std::abs(0.5 + 0.5 * std::sin(time_ * (2.1 + n * 0.37) + n * 1.7)) * (0.75 - 0.5 * k) * 0.8;
    const double target = playing_ ? std::min(1.0, swing + beat * (1 - k) * 0.6 + 0.06) : 0.0;
    spectrum_[i] += static_cast<float>((target - spectrum_[i]) * (target > spectrum_[i] ? 0.45 : 0.12));
    if (!playing_ && spectrum_[i] < 0.001f) spectrum_[i] = 0;
    loudest = std::max(loudest, spectrum_[i]);
  }
  dia_stream(view_, "spectrum", spectrum_.data(), spectrum_.size());
  return playing_ || loudest > 0;
}
