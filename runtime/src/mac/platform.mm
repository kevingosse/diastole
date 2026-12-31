#include "../platform.h"

#import <Foundation/Foundation.h>

#include <libproc.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cstdlib>

namespace dia {

std::filesystem::path user_folder() {
  @autoreleasepool {
    NSString* const folder = NSSearchPathForDirectoriesInDomains(NSApplicationSupportDirectory, NSUserDomainMask, YES).firstObject;
    return folder ? std::filesystem::path(folder.fileSystemRepresentation) / "Diastole" : std::filesystem::path();
  }
}

uint32_t this_process() { return static_cast<uint32_t>(getpid()); }

bool was_running(uint32_t id, std::filesystem::file_time_type at) {
  proc_bsdinfo info{};
  if (proc_pidinfo(static_cast<int>(id), PROC_PIDTBSDINFO, 0, &info, sizeof info) != static_cast<int>(sizeof info))
    return errno == EPERM;  // it's there, but not ours
  return std::chrono::seconds(info.pbi_start_tvsec) <= std::chrono::file_clock::to_sys(at).time_since_epoch();
}

std::string environment(const char* name) {
  const char* const value = std::getenv(name);
  return value ? value : "";
}

}  // namespace dia
