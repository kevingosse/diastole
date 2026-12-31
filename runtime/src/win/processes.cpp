#include "processes.h"

#include <psapi.h>

namespace dia::win {

namespace {

double to_ms(const FILETIME& t) {
  return static_cast<double>(static_cast<uint64_t>(t.dwHighDateTime) << 32 | t.dwLowDateTime) / 10000.0;
}

}  // namespace

ProcessUsage usage_of(const std::vector<DWORD>& ids) {
  ProcessUsage sum;
  for (const DWORD id : ids) {
    const Handle process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ, FALSE, id));
    if (!process) continue;
    FILETIME created, ended, kernel, user;
    if (GetProcessTimes(process.get(), &created, &ended, &kernel, &user)) sum.cpu_ms += to_ms(kernel) + to_ms(user);
    PROCESS_MEMORY_COUNTERS_EX2 memory{};
    // Before Windows 10 22H2 only the smaller structure exists: then it's the private memory, in RAM or not.
    if (GetProcessMemoryInfo(process.get(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), sizeof memory))
      sum.memory_mb += static_cast<double>(memory.PrivateWorkingSetSize) / 1048576;
    else if (GetProcessMemoryInfo(process.get(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), sizeof(PROCESS_MEMORY_COUNTERS_EX)))
      sum.memory_mb += static_cast<double>(memory.PrivateUsage) / 1048576;
  }
  return sum;
}

}  // namespace dia::win
