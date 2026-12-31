// What the system knows about processes: how much they use.
#pragma once

#include <sys/types.h>

#include <set>

namespace dia::mac {

struct ProcessUsage {
  double cpu_ms = 0;     // since the start
  double memory_mb = 0;  // what Activity Monitor calls "Memory"
};

ProcessUsage usage_of(const std::set<pid_t>& ids);

}  // namespace dia::mac
