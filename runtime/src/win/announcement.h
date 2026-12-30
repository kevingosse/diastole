// A small file that tells the agent's tools which apps run right now and where their control pipes are.
#pragma once

#include <filesystem>
#include <memory>
#include <string>

namespace dia::win {

// %LOCALAPPDATA%\Diastole, empty if Windows doesn't say.
std::filesystem::path user_folder();

class Announcement {
 public:
  // Writes %LOCALAPPDATA%\Diastole\running\<app_id>.<pid>.json. Also removes files of apps that crashed.
  Announcement(const std::string& app_id, const std::string& pipe, const std::string& title);
  // Removes it.
  ~Announcement();
  Announcement(const Announcement&) = delete;
  Announcement& operator=(const Announcement&) = delete;

 private:
  std::filesystem::path file_;
};

}  // namespace dia::win
