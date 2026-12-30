// What the shared code wants to know from the system. Each one has its own answers: win/platform.cpp and mac/platform.mm.
#pragma once

#include <cstdint>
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

}  // namespace dia
