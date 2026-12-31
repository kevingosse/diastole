#include "window_tools.h"

#include <psapi.h>
#include <tlhelp32.h>
#include <winternl.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>

namespace {

std::wstring class_of(HWND window) {
  wchar_t name[100] = L"";
  GetClassNameW(window, name, 100);
  return name;
}

HWND find_child(HWND parent, const wchar_t* window_class) {
  struct Search {
    const wchar_t* window_class;
    HWND found;
  } search{window_class, nullptr};
  EnumChildWindows(
      parent,
      [](HWND w, LPARAM p) -> BOOL {
        auto& s = *reinterpret_cast<Search*>(p);
        if (class_of(w) == s.window_class) s.found = w;
        return !s.found;
      },
      reinterpret_cast<LPARAM>(&search));
  return search.found;
}

std::wstring command_line(DWORD id) {
  using Query = NTSTATUS(NTAPI*)(HANDLE, int, void*, ULONG, ULONG*);
  static const auto query = reinterpret_cast<Query>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationProcess")));
  std::wstring text;
  if (const HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, id)) {
    std::vector<BYTE> buffer(65536);
    ULONG size = 0;
    if (query(process, 60 /* ProcessCommandLineInformation */, buffer.data(), static_cast<ULONG>(buffer.size()), &size) >= 0) {
      const auto* s = reinterpret_cast<const UNICODE_STRING*>(buffer.data());
      text.assign(s->Buffer, s->Length / 2);
    }
    CloseHandle(process);
  }
  return text;
}

ULONGLONG start_time(DWORD id) {
  FILETIME created{}, other;
  if (const HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, id)) {
    GetProcessTimes(process, &created, &other, &other, &other);
    CloseHandle(process);
  }
  return ULONGLONG{created.dwHighDateTime} << 32 | created.dwLowDateTime;
}

}  // namespace

HWND find_app_window(DWORD process, const wchar_t* window_class) {
  for (HWND w = nullptr; (w = FindWindowExW(nullptr, w, window_class, nullptr)) != nullptr;) {
    DWORD owner = 0;
    GetWindowThreadProcessId(w, &owner);
    if (owner == process) return w;
  }
  return nullptr;
}

HWND find_page_window(HWND app_window) {
  const HWND view = find_child(app_window, L"DiastoleView");
  // The first child is the one in front.
  const HWND surface = view ? GetWindow(view, GW_CHILD) : nullptr;
  if (!surface || class_of(surface) == L"DiastoleEngineView") return surface;
  return find_child(surface, L"Chrome_WidgetWin_1");
}

void click_page(HWND app_window, double x, double y) {
  const HWND page = find_page_window(app_window);
  const double scale = GetDpiForWindow(page) / 96.0;
  const LPARAM at = MAKELPARAM(std::lround(x * scale), std::lround(y * scale));
  PostMessageW(page, WM_MOUSEMOVE, 0, at);
  PostMessageW(page, WM_LBUTTONDOWN, MK_LBUTTON, at);
  PostMessageW(page, WM_LBUTTONUP, 0, at);
}

void hover_page(HWND app_window, double x, double y) {
  const HWND page = find_page_window(app_window);
  const double scale = GetDpiForWindow(page) / 96.0;
  g_pointer_stays = true;
  PostMessageW(page, WM_MOUSEMOVE, 0, MAKELPARAM(std::lround(x * scale), std::lround(y * scale)));
}

bool on_hidden_desktop() {
  wchar_t name[100] = L"";
  GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME, name, sizeof name, nullptr);
  return std::wstring(name).starts_with(L"diastole-tests-");
}

HWND find_popup(HWND app_window) {
  struct Search {
    HWND owner;
    HWND found;
  } search{app_window, nullptr};
  EnumWindows(
      [](HWND w, LPARAM p) -> BOOL {
        auto& s = *reinterpret_cast<Search*>(p);
        if (GetWindow(w, GW_OWNER) == s.owner && IsWindowVisible(w)) s.found = w;
        return !s.found;
      },
      reinterpret_cast<LPARAM>(&search));
  return search.found;
}

void type_text(HWND app_window, const char* text) {
  const HWND page = find_page_window(app_window);
  for (; *text; ++text) PostMessageW(page, WM_CHAR, static_cast<WPARAM>(*text), 1);
}

bool press_key(HWND app_window, const char* name) {
  struct Key { const char* name; WORD code; };
  static constexpr Key keys[] = {{"Tab", VK_TAB}, {"Enter", VK_RETURN}, {"Escape", VK_ESCAPE}, {"Space", VK_SPACE}, {"Up", VK_UP}, {"Down", VK_DOWN}, {"Left", VK_LEFT},
                                 {"Right", VK_RIGHT}, {"Home", VK_HOME}, {"End", VK_END}, {"PageUp", VK_PRIOR}, {"PageDown", VK_NEXT}};
  WORD code = 0;
  for (const Key& key : keys) if (std::strcmp(key.name, name) == 0) code = key.code;
  if (std::strlen(name) == 1 && std::isalnum(static_cast<unsigned char>(*name))) code = static_cast<WORD>(std::toupper(static_cast<unsigned char>(*name)));
  if (!code) return false;
  // Those from Page Up to Down are extended keys. Without that bit they'd be on the number pad.
  const DWORD scan = MapVirtualKeyW(code, MAPVK_VK_TO_VSC) << 16 | (code >= VK_PRIOR && code <= VK_DOWN ? 1u << 24 : 0u);
  const HWND page = find_page_window(app_window);
  PostMessageW(page, WM_KEYDOWN, code, static_cast<LPARAM>(1u | scan));
  PostMessageW(page, WM_KEYUP, code, static_cast<LPARAM>(0xC0000001u | scan));
  return true;
}

void press_f12(HWND target, bool ctrl_and_shift, const std::function<bool()>& seen) {
  // The browser's window shares its keyboard state with the app's thread. If that isn't us, we have to join them.
  const DWORD me = GetCurrentThreadId(), owner = GetWindowThreadProcessId(target, nullptr);
  const bool attached = owner != me && AttachThreadInput(me, owner, TRUE);
  BYTE before[256], keys[256];
  GetKeyboardState(before);
  std::copy(std::begin(before), std::end(before), keys);
  if (ctrl_and_shift) keys[VK_CONTROL] = keys[VK_LCONTROL] = keys[VK_SHIFT] = keys[VK_LSHIFT] = 0x80;
  SetKeyboardState(keys);
  const UINT scan = MapVirtualKeyW(VK_F12, MAPVK_VK_TO_VSC);
  PostMessageW(target, WM_KEYDOWN, VK_F12, 1 | scan << 16);
  PostMessageW(target, WM_KEYUP, VK_F12, static_cast<LPARAM>(0xC0000001u | scan << 16));
  for (const ULONGLONG until = GetTickCount64() + (seen ? 30000 : 100); GetTickCount64() < until && !(seen && seen());) {
    SetKeyboardState(keys);  // again and again, because somebody may be typing on the real keyboard
    MSG m;
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
      TranslateMessage(&m);
      DispatchMessageW(&m);
    }
    Sleep(1);
  }
  SetKeyboardState(before);
  if (attached) AttachThreadInput(me, owner, FALSE);
}

std::vector<ProcessId> find_browser_processes(DWORD app, const std::string& type) {
  std::vector<std::pair<DWORD, DWORD>> all;  // process, parent
  const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  PROCESSENTRY32W e{sizeof e};
  for (BOOL more = Process32FirstW(snapshot, &e); more; more = Process32NextW(snapshot, &e))
    if (_wcsicmp(e.szExeFile, L"msedgewebview2.exe") == 0) all.emplace_back(e.th32ProcessID, e.th32ParentProcessID);
  CloseHandle(snapshot);

  std::vector<ProcessId> found;
  const std::wstring wanted = L"--type=" + std::wstring(type.begin(), type.end());
  for (const auto& [browser, parent] : all) {
    if (parent != app) continue;
    if (type.empty()) found.push_back(browser);
    else
      for (const auto& [helper, owner] : all)
        if (owner == browser && command_line(helper).find(wanted) != std::wstring::npos) found.push_back(helper);
  }
  std::sort(found.begin(), found.end(), [](ProcessId a, ProcessId b) { return start_time(a) > start_time(b); });
  return found;
}

size_t private_memory(ProcessId id) {
  const HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, id);
  PROCESS_MEMORY_COUNTERS_EX counters{.cb = sizeof counters};
  const BOOL ok = GetProcessMemoryInfo(process, reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters), sizeof counters);
  CloseHandle(process);
  return ok ? counters.PrivateUsage : 0;
}

bool end_process(ProcessId id) {
  const HANDLE process = OpenProcess(PROCESS_TERMINATE, FALSE, id);
  const bool ok = process && TerminateProcess(process, 1);
  if (process) CloseHandle(process);
  return ok;
}

bool freeze_process(ProcessId id) {
  // Not in the documentation, but debuggers have used it for ages.
  const auto suspend = reinterpret_cast<LONG(NTAPI*)(HANDLE)>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtSuspendProcess"));
  const HANDLE process = OpenProcess(PROCESS_SUSPEND_RESUME, FALSE, id);
  const bool ok = suspend && process && suspend(process) >= 0;
  if (process) CloseHandle(process);
  return ok;
}

double cpu_time(ProcessId id) {
  const HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, id);
  FILETIME began, ended, kernel{}, user{};
  GetProcessTimes(process, &began, &ended, &kernel, &user);
  if (process) CloseHandle(process);
  const auto ms = [](const FILETIME& t) { return static_cast<double>(static_cast<uint64_t>(t.dwHighDateTime) << 32 | t.dwLowDateTime) / 10000; };
  return ms(kernel) + ms(user);
}

bool is_running(ProcessId id) {
  const HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, id);
  const bool running = process && WaitForSingleObject(process, 0) == WAIT_TIMEOUT;
  if (process) CloseHandle(process);
  return running;
}

int count_threads(const wchar_t* name) {
  int count = 0;
  const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
  THREADENTRY32 e{sizeof e};
  for (BOOL more = Thread32First(snapshot, &e); more; more = Thread32Next(snapshot, &e)) {
    if (e.th32OwnerProcessID != GetCurrentProcessId()) continue;
    const HANDLE thread = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, e.th32ThreadID);
    PWSTR text = nullptr;
    if (thread && SUCCEEDED(GetThreadDescription(thread, &text)) && text) {
      count += std::wstring(text) == name;
      LocalFree(text);
    }
    if (thread) CloseHandle(thread);
  }
  CloseHandle(snapshot);
  return count;
}
