// A small file that tells the agent's tools which apps run right now and where they can be reached.
#pragma once

#include <filesystem>
#include <string>

namespace dia {

class Announcement {
 public:
  // Writes <user folder>/running/<app_id>.<process>.json. Also removes files of apps that crashed.
  Announcement(const std::string& app_id, const std::string& pipe, const std::string& title);
  // Removes it.
  ~Announcement();
  Announcement(const Announcement&) = delete;
  Announcement& operator=(const Announcement&) = delete;

 private:
  std::filesystem::path file_;
};

}  // namespace dia
