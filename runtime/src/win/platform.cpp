#include "../platform.h"

#include "util.h"

#include <shlobj.h>

namespace dia {

std::filesystem::path user_folder() {
  win::CoString path;
  return SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, path.out())) ? std::filesystem::path(path.view()) / L"Diastole"
                                                                                         : std::filesystem::path();
}

uint32_t this_process() { return GetCurrentProcessId(); }

bool was_running(uint32_t id, std::filesystem::file_time_type at) {
  const win::Handle process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, id));
  if (!process) return GetLastError() == ERROR_ACCESS_DENIED;  // it's there, but not ours
  DWORD exit_code = 0;
  FILETIME created, ended, kernel, user;
  if (!GetExitCodeProcess(process.get(), &exit_code) || exit_code != STILL_ACTIVE) return false;
  if (!GetProcessTimes(process.get(), &created, &ended, &kernel, &user)) return true;
  // Both count units of 100 ns since 1601.
  return static_cast<int64_t>(uint64_t{created.dwHighDateTime} << 32 | created.dwLowDateTime) <= at.time_since_epoch().count();
}

std::string environment(const char* name) {
  wchar_t value[1024] = L"";
  const DWORD size = GetEnvironmentVariableW(win::to_wide(name).c_str(), value, static_cast<DWORD>(std::size(value)));
  return size < std::size(value) ? win::to_utf8(value) : std::string();
}

}  // namespace dia
