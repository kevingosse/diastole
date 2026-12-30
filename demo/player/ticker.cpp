#include "ticker.h"

Ticker::Ticker(HWND window, UINT message) : window_(window), message_(message), thread_([this] { loop(); }) {}

Ticker::~Ticker() {
  quit_ = true;
  SetEvent(go_);
  thread_.join();
  CloseHandle(timer_);
  CloseHandle(go_);
}

void Ticker::run(bool running) {
  if (running) SetEvent(go_);
  else ResetEvent(go_);
}

void Ticker::loop() {
  LARGE_INTEGER next;
  next.QuadPart = -166'667;  // 1/60 s from now, in units of 100 ns
  for (;;) {
    WaitForSingleObject(go_, INFINITE);
    if (quit_) return;
    if (!waiting_.exchange(true)) PostMessageW(window_, message_, 0, 0);
    SetWaitableTimer(timer_, &next, 0, nullptr, nullptr, FALSE);
    WaitForSingleObject(timer_, INFINITE);
  }
}
