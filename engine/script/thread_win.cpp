#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <memory>

#include "thread.h"

namespace dia::engine {

namespace {
std::wstring wide(std::string_view s) {
  std::wstring w(size_t(MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0)), 0);
  MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), int(w.size()));
  return w;
}
std::string narrow(std::wstring_view w) {
  std::string s(size_t(WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr)), 0);
  WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), s.data(), int(s.size()), nullptr, nullptr);
  return s;
}
std::string locale_text(LCTYPE what) {
  wchar_t buffer[16];
  const int n = GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, what, buffer, 16);
  return n > 1 ? narrow({buffer, size_t(n - 1)}) : "";
}
/// The value of a "name":"value" pair. The JSON comes from our own script, written by JSON.stringify.
std::string_view option(std::string_view json, std::string_view name) {
  const size_t at = json.find('"' + std::string(name) + "\":");
  if (at == json.npos) return {};
  std::string_view rest = json.substr(at + name.size() + 3);
  if (rest.starts_with('"')) rest.remove_prefix(1);
  return rest.substr(0, rest.find_first_of("\",}"));
}
}  // namespace

void NativeThread::start(const char* name, size_t stack, std::function<void()> body) {
  auto run = std::make_unique<std::function<void()>>(std::move(body));
  handle_ = CreateThread(nullptr, stack, [](void* p) -> DWORD {
    std::unique_ptr<std::function<void()>> f(static_cast<std::function<void()>*>(p));
    (*f)();
    return 0;
  }, run.release(), STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
  SetThreadDescription(handle_, wide(name).c_str());
}
bool NativeThread::join(unsigned ms) {
  if (handle_ && WaitForSingleObject(handle_, ms) != WAIT_OBJECT_0) return false;
  detach();
  return true;
}
void NativeThread::detach() {
  if (handle_) CloseHandle(handle_);
  handle_ = nullptr;
}

Signal::Signal()
    : event_(CreateEventW(nullptr, FALSE, FALSE, nullptr)),
      timer_(CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS)) {}
Signal::~Signal() {
  CloseHandle(event_);
  CloseHandle(timer_);
}
void Signal::set() { SetEvent(event_); }
bool Signal::wait(double ms) {
  if (ms > 1e9) return WaitForSingleObject(event_, INFINITE) == WAIT_OBJECT_0;
  if (WaitForSingleObject(event_, 0) == WAIT_OBJECT_0) return true;
  if (ms <= 0) return false;
  LARGE_INTEGER due;
  due.QuadPart = -LONGLONG(ms * 10000);  // negative: from now on, in units of 100 ns
  SetWaitableTimer(timer_, &due, 0, nullptr, nullptr, FALSE);
  const HANDLE both[] = {event_, timer_};
  return WaitForMultipleObjects(2, both, FALSE, INFINITE) == WAIT_OBJECT_0;
}

#ifdef __SANITIZE_ADDRESS__
// The checked build only knows about blocks of the ordinary heap.
PrivateHeap::PrivateHeap() : handle_(nullptr) {}
PrivateHeap::~PrivateHeap() = default;
void* PrivateHeap::allocate(size_t size, bool zeroed) { return zeroed ? std::calloc(1, size) : std::malloc(size); }
void* PrivateHeap::resize(void* block, size_t size) { return std::realloc(block, size); }
void PrivateHeap::free(void* block) { std::free(block); }
size_t PrivateHeap::size_of(const void* block) const { return _msize(const_cast<void*>(block)); }
#else
PrivateHeap::PrivateHeap() : handle_(HeapCreate(HEAP_NO_SERIALIZE, 0, 0)) {}
PrivateHeap::~PrivateHeap() { HeapDestroy(handle_); }
void* PrivateHeap::allocate(size_t size, bool zeroed) { return HeapAlloc(handle_, zeroed ? HEAP_ZERO_MEMORY : 0, size); }
void* PrivateHeap::resize(void* block, size_t size) { return block ? HeapReAlloc(handle_, 0, block, size) : allocate(size); }
void PrivateHeap::free(void* block) {
  if (block) HeapFree(handle_, 0, block);
}
size_t PrivateHeap::size_of(const void* block) const { return HeapSize(handle_, 0, block); }
#endif

Locale system_locale() { return {locale_text(LOCALE_SDECIMAL), locale_text(LOCALE_STHOUSAND)}; }

int system_compare(std::string_view a, std::string_view b) {
  const std::wstring x = wide(a), y = wide(b);
  return CompareStringEx(LOCALE_NAME_USER_DEFAULT, LINGUISTIC_IGNORECASE, x.data(), int(x.size()), y.data(), int(y.size()), nullptr, nullptr, 0) - CSTR_EQUAL;
}

std::string system_date(double ms, std::string_view options) {
  ULARGE_INTEGER ticks;
  ticks.QuadPart = ULONGLONG((ms + 11644473600000.0) * 10000);
  const FILETIME file{ticks.LowPart, ticks.HighPart};
  SYSTEMTIME utc, local;
  if (!FileTimeToSystemTime(&file, &utc) || !SystemTimeToTzSpecificLocalTime(nullptr, &utc, &local)) return "Invalid Date";
  std::wstring date, time;
  const std::string_view date_style = option(options, "dateStyle"), time_style = option(options, "timeStyle");
  const std::string_view weekday = option(options, "weekday"), month = option(options, "month"), day = option(options, "day"), year = option(options, "year"), hour = option(options, "hour"), second = option(options, "second");
  wchar_t buffer[128];
  const auto format_date = [&](DWORD flags, const wchar_t* picture) {
    if (GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, flags, &local, picture, buffer, 128, nullptr)) date = buffer;
  };
  if (!date_style.empty()) format_date(date_style == "short" ? DATE_SHORTDATE : DATE_LONGDATE, nullptr);
  else if (!weekday.empty() || !month.empty() || !day.empty() || !year.empty()) {
    if (month.empty() && day.empty() && year.empty()) format_date(0, weekday == "long" ? L"dddd" : L"ddd");
    else if (month == "numeric" || month == "2-digit" || (month.empty() && weekday.empty())) format_date(DATE_SHORTDATE, nullptr);
    else {
      std::wstring picture;
      if (!weekday.empty()) picture += weekday == "long" ? L"dddd" : L"ddd";
      if (!day.empty()) (picture += picture.empty() ? L"" : L" ") += L"d";
      if (!month.empty()) (picture += picture.empty() ? L"" : L" ") += month == "long" ? L"MMMM" : L"MMM";
      if (!year.empty()) (picture += picture.empty() ? L"" : L" ") += L"yyyy";
      format_date(0, picture.c_str());
    }
  }
  if (!time_style.empty() || !hour.empty()) {
    const bool seconds = time_style == "medium" || time_style == "long" || !second.empty();
    if (GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, seconds ? 0 : TIME_NOSECONDS, &local, nullptr, buffer, 128)) time = buffer;
  }
  if (date.empty() && time.empty()) format_date(DATE_SHORTDATE, nullptr);
  return narrow(date + (!date.empty() && !time.empty() ? L" " : L"") + time);
}

}  // namespace dia::engine
