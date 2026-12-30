// The few things the script host needs from the operating system. thread_win.cpp and thread_mac.mm implement them.
#pragma once
#include <cstddef>
#include <functional>
#include <string>
#include <string_view>

namespace dia::engine {

/// A thread whose stack size we choose, which std::thread doesn't allow.
class NativeThread {
 public:
  void start(const char* name, size_t stack, std::function<void()> body);
  /// Waits for its end. False if it's still running after so many ms.
  bool join(unsigned ms = ~0u);
  /// Leaves it alone. It must own everything it uses.
  void detach();

 private:
  void* handle_ = nullptr;
};

/// One thread waits for it, others set it. It wakes up within half a millisecond of the time it was given. On Windows,
/// condition variables can be 16 ms late.
class Signal {
 public:
  Signal();
  ~Signal();
  Signal(const Signal&) = delete;
  void set();
  /// Returns whether it was set, and resets it. `ms` can be infinite.
  bool wait(double ms);

 private:
  void* event_;
  void* timer_;
};

/// Memory that only the thread using it touches, and that the system gets back as a whole. In the heap of the process, the
/// many small blocks of a script would leave holes that nobody can give back.
class PrivateHeap {
 public:
  PrivateHeap();
  ~PrivateHeap();
  PrivateHeap(const PrivateHeap&) = delete;
  void* allocate(size_t size, bool zeroed = false);
  void* resize(void* block, size_t size);
  void free(void* block);
  size_t size_of(const void* block) const;

 private:
  void* handle_;
};

struct Locale { std::string decimal, group; };
/// The separators the user chose in the system's settings.
Locale system_locale();
/// `options` is the JSON of an Intl.DateTimeFormat's options.
std::string system_date(double ms_since_1970, std::string_view options);
/// Negative, 0 or positive: the order a person expects in the user's language.
int system_compare(std::string_view a, std::string_view b);

}  // namespace dia::engine
