// What the system knows about processes, how much they use, and about the screens.
#pragma once

#include "util.h"

#include <vector>

namespace dia::win {

struct ProcessUsage {
  double cpu_ms = 0;     // since they started
  double memory_mb = 0;  // private memory in RAM, the number that Task Manager shows
};
// The sum over some processes. Those that ended meanwhile count as nothing.
ProcessUsage usage_of(const std::vector<DWORD>& ids);

// Whether the screens are off or the computer is locked. Windows takes only a few frames per second from any app then.
bool screens_asleep();

}  // namespace dia::win
