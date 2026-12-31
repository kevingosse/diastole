// What the shared code wants to know from the system. Each one has its own answers: win/platform.cpp and mac/platform.mm.
#pragma once

#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <string>

namespace dia {

// Where Diastole keeps things of the current user: %LOCALAPPDATA%\Diastole, or ~/Library/Application Support/Diastole. Empty
// if the system doesn't say.
std::filesystem::path user_folder();

uint32_t this_process();

// True if a process with this number runs, and already ran at the given time. Systems use the numbers again.
bool was_running(uint32_t process, std::filesystem::file_time_type at);

// A variable of the environment, empty if there is none.
std::string environment(const char* name);

// Device pixels per CSS pixel that somebody wants to try, DIASTOLE_SCALE. 0 is the monitor's, as always.
inline double wanted_scale() {
  const double scale = std::atof(environment("DIASTOLE_SCALE").c_str());
  return scale >= 0.25 && scale <= 8 ? scale : 0;
}

}  // namespace dia
