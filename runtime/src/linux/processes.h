// What this process and everything it has started cost: WebKit runs every page, and its network part, in processes of their
// own, which are children of ours.
#pragma once

namespace dia::gtk {

struct ProcessUsage {
  double cpu_ms = 0;     // since each of them started
  double memory_mb = 0;  // private memory in RAM
};
ProcessUsage usage_of_family();

}  // namespace dia::gtk
