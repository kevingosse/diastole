#include "processes.h"

#include <powrprof.h>
#include <psapi.h>
#include <wtsapi32.h>

#include <atomic>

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

bool screens_asleep() {
  WTSINFOEXW* about = nullptr;
  DWORD size = 0;
  if (WTSQuerySessionInformationW(WTS_CURRENT_SERVER_HANDLE, WTS_CURRENT_SESSION, WTSSessionInfoEx, reinterpret_cast<wchar_t**>(&about), &size)) {
    const bool locked = about->Level == 1 && about->Data.WTSInfoExLevel1.SessionFlags == WTS_SESSIONSTATE_LOCK;
    WTSFreeMemory(about);
    if (locked) return true;
  }
  // Windows says it once for everybody who begins to listen. These are static, because it may still say it when nobody waits.
  static std::atomic<DWORD> state;
  static const HANDLE said = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  state = PowerMonitorOn;
  ResetEvent(said);
  DEVICE_NOTIFY_SUBSCRIBE_PARAMETERS call{[](void*, ULONG, void* setting) -> ULONG {
    if (setting) state = *reinterpret_cast<const DWORD*>(static_cast<const POWERBROADCAST_SETTING*>(setting)->Data);
    SetEvent(said);
    return ERROR_SUCCESS;
  }, nullptr};
  HPOWERNOTIFY listening = nullptr;
  if (PowerSettingRegisterNotification(&GUID_SESSION_DISPLAY_STATUS, DEVICE_NOTIFY_CALLBACK, &call, &listening) != ERROR_SUCCESS) return false;
  WaitForSingleObject(said, 200);
  PowerSettingUnregisterNotification(listening);
  return state == PowerMonitorOff;
}

}  // namespace dia::win
