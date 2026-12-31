// Calls a window about 60 times a second while something moves, and costs nothing while nothing does.
//
// WM_TIMER is too coarse for that (it comes every 16 or every 31 ms), and a loop of our own would stop while the user
// drags the window.
#pragma once

#include <windows.h>

#include <atomic>
#include <thread>

class Ticker {
 public:
  Ticker(HWND window, UINT message);
  ~Ticker();
  Ticker(const Ticker&) = delete;
  Ticker& operator=(const Ticker&) = delete;

  void run(bool running);
  // The window has to say when it's done with a tick. A busy window gets no more of them meanwhile.
  void done() { waiting_ = false; }

 private:
  void loop();

  const HWND window_;
  const UINT message_;
  const HANDLE go_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  const HANDLE timer_ = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
  std::atomic<bool> quit_{false}, waiting_{false};
  std::thread thread_;
};
