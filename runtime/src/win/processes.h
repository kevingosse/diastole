// What the system knows about processes: how much they use.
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

}  // namespace dia::win
