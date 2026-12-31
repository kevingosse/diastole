#include "processes.h"

#include <libproc.h>
#include <mach/mach_time.h>
#include <sys/resource.h>

namespace dia::mac {

ProcessUsage usage_of(const std::set<pid_t>& ids) {
  mach_timebase_info_data_t unit{};  // of the processor times
  mach_timebase_info(&unit);
  ProcessUsage sum;
  for (const pid_t id : ids) {
    rusage_info_v4 use{};
    if (proc_pid_rusage(id, RUSAGE_INFO_V4, reinterpret_cast<rusage_info_t*>(&use)) != 0) continue;
    sum.cpu_ms += static_cast<double>(use.ri_user_time + use.ri_system_time) * unit.numer / unit.denom / 1e6;
    sum.memory_mb += static_cast<double>(use.ri_phys_footprint) / 1048576;
  }
  return sum;
}

}  // namespace dia::mac
