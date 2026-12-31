// The text of `title`, in a small window under the pointer.
#pragma once

#include <windows.h>

#include <string>

namespace dia {

// All of it in the thread of the window it belongs to.
class Tooltip {
 public:
  Tooltip() = default;
  ~Tooltip() { close(); }
  Tooltip(const Tooltip&) = delete;
  Tooltip& operator=(const Tooltip&) = delete;

  // The pointer is over another element now, or that one says something else. Empty: nothing. `element` is any name for it.
  void over(HWND owner, std::string element, std::wstring text);
  // Where the pointer is, in the owner. The text appears when it has rested for a moment.
  void moved(POINT at);
  // The user does something: it goes, and stays away until there's another text.
  void dismiss();
  // Before the owner is gone.
  void close();

 private:
  static LRESULT CALLBACK procedure(HWND, UINT, WPARAM, LPARAM);
  void wait(UINT ms);
  void show();
  void hide();
  void paint(HDC to);

  HWND owner_ = nullptr, window_ = nullptr;
  std::string element_;
  std::wstring text_;
  POINT at_{-1, -1}, shown_at_{};
  bool shown_ = false, dark_ = false, has_frame_ = false;
  ULONGLONG hidden_at_ = 0;
  UINT dpi_ = 96;
  HFONT font_ = nullptr;
};

}  // namespace dia
