#include "processes.h"

#include <unistd.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <system_error>
#include <vector>

namespace dia::gtk {

namespace {

struct Process {
  long parent = 0;
  double cpu_ms = 0;
};

std::string read_all(const std::filesystem::path& path) {
  std::ifstream file(path);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

// See `man proc_pid_stat`: "<id> (<name>) <state> <parent> ..."
bool read_stat(long id, Process& out) {
  const std::string stat = read_all("/proc/" + std::to_string(id) + "/stat");
  const size_t name_end = stat.rfind(')');
  if (name_end == std::string::npos) return false;
  const char* at = stat.c_str() + name_end + 1;
  std::vector<double> fields;  // from the third one on
  while (*at == ' ') ++at;
  fields.push_back(0);  // the state is a letter
  while (*at && *at != ' ') ++at;
  for (char* end = nullptr; fields.size() < 13; at = end) {
    fields.push_back(std::strtod(at, &end));
    if (end == at) return false;
  }
  out.parent = static_cast<long>(fields[1]);
  out.cpu_ms = (fields[11] + fields[12]) * 1000 / static_cast<double>(sysconf(_SC_CLK_TCK));
  return true;
}

double private_mb(long id) {
  // The exact numbers are for processes one could debug. For the others: what's in RAM, without what other programs may use.
  std::ifstream rollup("/proc/" + std::to_string(id) + "/smaps_rollup");
  double kb = 0, value = 0;
  bool found = false;
  for (std::string name, line; rollup >> name; std::getline(rollup, line))
    if ((name == "Private_Clean:" || name == "Private_Dirty:") && rollup >> value) {
      kb += value;
      found = true;
    }
  if (found) return kb / 1024;
  std::ifstream statm("/proc/" + std::to_string(id) + "/statm");
  double size = 0, resident = 0, shared = 0;
  return statm >> size >> resident >> shared ? (resident - shared) * static_cast<double>(sysconf(_SC_PAGESIZE)) / 1048576 : 0;
}

}  // namespace

ProcessUsage usage_of_family() {
  std::map<long, Process> all;
  std::error_code ec;
  for (const auto& entry : std::filesystem::directory_iterator("/proc", ec)) {
    const long id = std::strtol(entry.path().filename().c_str(), nullptr, 10);
    Process p;
    if (id > 0 && read_stat(id, p)) all.emplace(id, p);
  }
  ProcessUsage sum;
  const long self = getpid();
  for (const auto& [id, process] : all) {
    long up = id;
    for (int depth = 0; up != self && depth < 100; ++depth) {
      const auto parent = all.find(up);
      if (parent == all.end()) break;
      up = parent->second.parent;
    }
    if (up != self) continue;
    sum.cpu_ms += process.cpu_ms;
    sum.memory_mb += private_mb(id);
  }
  return sum;
}

}  // namespace dia::gtk
