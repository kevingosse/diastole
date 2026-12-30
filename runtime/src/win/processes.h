// What the system knows about processes: how much they use, and whether they still run.
#pragma once

#include "util.h"

#include <filesystem>
#include <vector>

namespace dia::win {

struct ProcessUsage {
  double cpu_ms = 0;     // since they started
  double memory_mb = 0;  // private memory in RAM, the number that Task Manager shows
};
// The sum over some processes. Those that ended meanwhile count as nothing.
ProcessUsage usage_of(const std::vector<DWORD>& ids);

// True if a process with this id runs, and already ran at the given time. Windows uses ids again.
bool was_running(DWORD id, const FILETIME& at);

}  // namespace dia::win
