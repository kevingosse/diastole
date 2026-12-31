// The music player itself: a library, a queue and a playhead. No sound, but everything a UI could ask for.
//
// It knows nothing about how it looks. It tells the view what changed, and does what the UI's commands say.
#pragma once

#include <array>
#include <string>
#include <vector>

#include "diastole.h"

class Player {
 public:
  explicit Player(bool playing);

  // Hands all data to a fresh view. Later changes go there, too.
  void connect(dia_view* view);

  // Runs a command from the UI. `args` is a JSON array that the runtime has checked already.
  void run(const std::string& command, const char* args);

  // Moves everything on by some time. Returns false once nothing moves any more.
  bool advance(double seconds);
  bool is_playing() const { return playing_; }

 private:
  struct Track {
    std::string id, title, artist, album;
    int year;
    std::string genre;
    int duration, hue;
    bool liked;
    int plays;
  };

  size_t current_index() const;
  void go_to(const std::string& id);
  void next();
  void previous();
  void set(const char* path, const std::string& json) const;
  void set_playing(bool playing);
  void set_position(double seconds);

  dia_view* view_ = nullptr;
  std::vector<Track> tracks_;
  std::vector<std::string> queue_{"t9", "t13", "t8", "t17", "t11", "t24", "t15"};
  std::string current_ = "t3";
  bool playing_;
  double position_ = 87.4;
  double volume_ = 0.72;
  bool shuffle_ = false;
  std::string repeat_ = "off";

  double time_ = 0;
  std::array<float, 48> spectrum_{};
};
