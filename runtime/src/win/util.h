// Small helpers for Win32 and COM code.
#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <objbase.h>

#include <string>
#include <string_view>

namespace dia::win {

std::wstring to_wide(std::string_view utf8);
std::string to_utf8(std::wstring_view wide);

// Like "0x80070005 (Access is denied.)"
std::string hresult_text(HRESULT hr);

// Skips everything that doesn't belong into the text.
std::string base64_decode(std::string_view text);

// The module this code is linked into: the DLL inside an app, or the program itself.
HINSTANCE this_module();

// A string that a COM method allocated for us.
class CoString {
 public:
  CoString() = default;
  ~CoString() { CoTaskMemFree(p_); }
  CoString(const CoString&) = delete;
  CoString& operator=(const CoString&) = delete;
  LPWSTR* out() { return &p_; }
  std::wstring_view view() const { return p_ ? std::wstring_view(p_) : std::wstring_view(); }

 private:
  LPWSTR p_ = nullptr;
};

class Handle {
 public:
  Handle() = default;
  explicit Handle(HANDLE h) : h_(h == INVALID_HANDLE_VALUE ? nullptr : h) {}
  ~Handle() { reset(); }
  Handle(Handle&& o) noexcept : h_(o.h_) { o.h_ = nullptr; }
  Handle& operator=(Handle&& o) noexcept {
    if (this != &o) {
      reset();
      h_ = o.h_;
      o.h_ = nullptr;
    }
    return *this;
  }
  void reset() {
    if (h_) CloseHandle(h_);
    h_ = nullptr;
  }
  HANDLE get() const { return h_; }
  explicit operator bool() const { return h_ != nullptr; }

 private:
  HANDLE h_ = nullptr;
};

}  // namespace dia::win
