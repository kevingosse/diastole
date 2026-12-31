#include "browser_folder.h"

#include <fstream>
#include <iterator>
#include <string_view>
#include <utility>

namespace dia::win {

namespace {

constexpr DWORD kFarewellMs = 400;  // a browser without an app usually ends within 300 ms

constexpr wchar_t kProcessFile[] = L"browser.pid";

Handle open_browser(DWORD id) {
  if (!id) return {};
  Handle process(OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, id));
  wchar_t program[1024] = L"";
  DWORD size = static_cast<DWORD>(std::size(program));
  const bool is_browser = process && QueryFullProcessImageNameW(process.get(), 0, program, &size) &&
                          std::wstring_view(program).ends_with(L"\\msedgewebview2.exe");
  return is_browser ? std::move(process) : Handle();
}

// The browser process that uses a folder, if there is one.
Handle browser_in(const std::filesystem::path& folder) {
  // Chromium itself finds it by its window, which has the folder as its title.
  DWORD id = 0;
  if (const HWND window = FindWindowExW(HWND_MESSAGE, nullptr, L"Chrome_MessageWindow", (folder / L"EBWebView").c_str()))
    GetWindowThreadProcessId(window, &id);
  if (Handle process = open_browser(id)) return process;

  // When it ends, the window goes first. The process needs up to a second more, and is in the way until then.
  std::ifstream(folder / kProcessFile) >> id;
  Handle process = open_browser(id);
  WIN32_FILE_ATTRIBUTE_DATA file;
  FILETIME began, ended, kernel, user;
  const bool is_ours = process && GetFileAttributesExW((folder / kProcessFile).c_str(), GetFileExInfoStandard, &file) &&
                       GetProcessTimes(process.get(), &began, &ended, &kernel, &user) &&
                       CompareFileTime(&began, &file.ftLastWriteTime) < 0;  // or another one has got the number since then
  return is_ours ? std::move(process) : Handle();
}

// A process gets its exit code when its last thread stops. After that Windows cleans up, and that can take seconds.
bool is_ending(const Handle& process) {
  DWORD code = STILL_ACTIVE;
  return GetExitCodeProcess(process.get(), &code) && code != STILL_ACTIVE;
}

// Everyone who uses a folder keeps an event open that is named after it. Windows closes it when a process ends, even in a
// crash. So if nobody had it before (`first`), a browser that runs there belongs to nobody.
Handle claim(const std::filesystem::path& folder, bool& first) {
  first = false;
  std::error_code ignored;
  std::filesystem::create_directories(folder, ignored);
  // A folder can have several paths, but only one number.
  const Handle directory(CreateFileW(folder.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                     OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr));
  BY_HANDLE_FILE_INFORMATION info;
  if (!directory || !GetFileInformationByHandle(directory.get(), &info)) return {};
  wchar_t name[64];
  swprintf_s(name, L"Local\\Diastole-%lx-%lx-%lx", info.dwVolumeSerialNumber, info.nFileIndexHigh, info.nFileIndexLow);
  Handle event(CreateEventW(nullptr, TRUE, FALSE, name));
  first = event && GetLastError() != ERROR_ALREADY_EXISTS;
  return event;
}

}  // namespace

BrowserFolder::BrowserFolder(std::filesystem::path path, Post post) : path_(std::move(path)), post_(std::move(post)) {}

BrowserFolder::~BrowserFolder() {
  stop_waiting();
  if (wait_) CloseThreadpoolWait(wait_);
}

void BrowserFolder::stop_waiting() {
  // Twice, because the callback may be just about to begin another wait. It does that only once.
  for (int i = 0; wait_ && i < 2; ++i) {
    SetThreadpoolWait(wait_, nullptr, nullptr);
    WaitForThreadpoolWaitCallbacks(wait_, TRUE);
  }
  ready_ = nullptr;
}

bool BrowserFolder::take_alone() {
  Handle event = claim(path_, was_free_);
  if (was_free_) claim_ = std::move(event);
  return was_free_;
}

void BrowserFolder::when_usable(std::function<void()> ready) {
  stop_waiting();
  bool first = std::exchange(was_free_, false);
  if (!claim_) claim_ = claim(path_, first);
  if (!in_the_way_) {
    Handle browser = browser_in(path_);
    if (browser && (first || is_ending(browser))) in_the_way_ = std::move(browser);
  }
  if (in_the_way_ && WaitForSingleObject(in_the_way_.get(), 0) != WAIT_TIMEOUT) in_the_way_ = {};
  if (in_the_way_ && !wait_) wait_ = CreateThreadpoolWait(waited, this, nullptr);
  if (!in_the_way_ || !wait_) return ready();

  ready_ = std::move(ready);
  LARGE_INTEGER limit;
  limit.QuadPart = -10000LL * kFarewellMs;  // negative: from now on
  FILETIME time{limit.LowPart, static_cast<DWORD>(limit.HighPart)};
  SetThreadpoolWait(wait_, in_the_way_.get(), &time);
}

void CALLBACK BrowserFolder::waited(PTP_CALLBACK_INSTANCE, void* folder, PTP_WAIT, TP_WAIT_RESULT result) {
  auto* const self = static_cast<BrowserFolder*>(folder);
  if (result == WAIT_TIMEOUT) {
    // Without a limit now: before Windows has cleaned up after it, no other browser can start.
    TerminateProcess(self->in_the_way_.get(), 1);
    return SetThreadpoolWait(self->wait_, self->in_the_way_.get(), nullptr);
  }
  self->post_(std::move(self->ready_));
}

void BrowserFolder::remember(DWORD process) const { std::ofstream(path_ / kProcessFile, std::ios::trunc) << process; }

void BrowserFolder::end_browser() {
  stop_waiting();
  Handle browser = browser_in(path_);
  if (!browser) return;
  TerminateProcess(browser.get(), 1);
  in_the_way_ = std::move(browser);
}

}  // namespace dia::win
