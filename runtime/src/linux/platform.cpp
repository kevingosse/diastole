#include "../platform.h"

#include <signal.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <system_error>

namespace dia {

std::filesystem::path user_folder() {
  // The specification says that relative paths have to be ignored.
  const std::filesystem::path data = environment("XDG_DATA_HOME"), home = environment("HOME");
  if (data.is_absolute()) return data / "Diastole";
  return home.is_absolute() ? home / ".local/share/Diastole" : std::filesystem::path();
}

uint32_t this_process() { return static_cast<uint32_t>(getpid()); }

bool was_running(uint32_t id, std::filesystem::file_time_type at) {
  if (kill(static_cast<pid_t>(id), 0) != 0 && errno != EPERM) return false;
  // /proc shows no time of birth, only ticks since the PC was started. They are the 22nd field, and the second one, the
  // program's name in brackets, may contain anything.
  std::ifstream file("/proc/" + std::to_string(id) + "/stat"), uptime("/proc/uptime");
  const std::string stat((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
  const size_t name_end = stat.rfind(')');
  double up = 0;
  if (name_end == std::string::npos || !(uptime >> up)) return true;
  size_t from = name_end + 1;
  for (int field = 3; field < 22 && from != std::string::npos; ++field) from = stat.find(' ', from + 1);
  if (from == std::string::npos) return true;
  const double born = static_cast<double>(std::strtoull(stat.c_str() + from, nullptr, 10)) / static_cast<double>(sysconf(_SC_CLK_TCK));
  const std::chrono::duration<double> age(up - born), since(std::filesystem::file_time_type::clock::now() - at);
  return age.count() + 0.1 >= since.count();  // the ticks are 10 ms long
}

std::string environment(const char* name) {
  const char* const value = std::getenv(name);
  return value ? value : "";
}

}  // namespace dia
