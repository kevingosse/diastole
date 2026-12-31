#include "announcement.h"

#include <cstdlib>
#include <system_error>

#include "core/json.h"
#include "core/package.h"
#include "platform.h"

namespace dia {

namespace {

void remove_stale(const std::filesystem::path& folder) {
  std::error_code ec;
  for (const auto& entry : std::filesystem::directory_iterator(folder, ec)) {
    // <app_id>.<process>.json
    const std::string name = path_to_utf8(entry.path().stem());
    const size_t dot = name.rfind('.');
    if (entry.path().extension() != ".json" || dot == std::string::npos) continue;
    const auto process = static_cast<uint32_t>(std::strtoul(name.c_str() + dot + 1, nullptr, 10));
    const auto written = std::filesystem::last_write_time(entry.path(), ec);
    if (!ec && !was_running(process, written)) std::filesystem::remove(entry.path(), ec);
  }
}

}  // namespace

Announcement::Announcement(const std::string& app_id, const std::string& pipe, const std::string& title) {
  const auto folder = user_folder() / "running";
  std::error_code ec;
  std::filesystem::create_directories(folder, ec);
  remove_stale(folder);
  file_ = folder / path_from_utf8(app_id + "." + std::to_string(this_process()) + ".json");
  write_file(file_, to_json(Json::object().set("app", app_id).set("pid", this_process()).set("pipe", pipe).set("title", title)));
}

Announcement::~Announcement() {
  std::error_code ec;
  std::filesystem::remove(file_, ec);
}

}  // namespace dia
