// Runs a program on a desktop of its own, which is never shown, and lists the windows that open there on stderr:
//
//   dia-hidden <program> [arguments]
//
// For tests of things that would disturb the person at the PC if they worked, like dialogs.
#include <windows.h>

#include <cstdio>
#include <set>
#include <string>

int wmain(int argc, wchar_t** argv) {
  std::wstring desktop_name = L"diastole-tests-" + std::to_wstring(GetCurrentProcessId());
  const HDESK desktop = CreateDesktopW(desktop_name.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
  std::wstring command, place = L"winsta0\\" + desktop_name;
  for (int i = 1; i < argc; ++i) command += (i > 1 ? L" \"" : L"\"") + std::wstring(argv[i]) + L"\"";

  STARTUPINFOW start{.cb = sizeof start, .lpDesktop = place.data(), .dwFlags = STARTF_USESTDHANDLES};
  start.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
  start.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
  start.hStdError = GetStdHandle(STD_ERROR_HANDLE);
  PROCESS_INFORMATION process{};
  // The program must not outlive this one, whatever happens to it.
  const HANDLE job = CreateJobObjectW(nullptr, nullptr);
  JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
  limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
  SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof limits);
  if (!desktop || !CreateProcessW(nullptr, command.data(), nullptr, nullptr, TRUE, CREATE_SUSPENDED, nullptr, nullptr, &start, &process)) {
    std::fprintf(stderr, "can't start the program: error %lu\n", GetLastError());
    return 1;
  }
  AssignProcessToJobObject(job, process.hProcess);
  ResumeThread(process.hThread);

  static std::set<HWND> known;
  do {
    EnumDesktopWindows(
        desktop,
        [](HWND window, LPARAM) -> BOOL {
          if (!IsWindowVisible(window) || !known.insert(window).second) return TRUE;
          wchar_t window_class[100] = L"", title[100] = L"";
          GetClassNameW(window, window_class, 100);
          InternalGetWindowText(window, title, 100);
          std::fprintf(stderr, "window: %ls \"%ls\"\n", window_class, title);
          std::fflush(stderr);
          return TRUE;
        },
        0);
  } while (WaitForSingleObject(process.hProcess, 30) == WAIT_TIMEOUT);
  DWORD code = 1;
  GetExitCodeProcess(process.hProcess, &code);
  return static_cast<int>(code);
}
