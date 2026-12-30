#include "announcement.h"

#include "processes.h"
#include "util.h"

#include <shlobj.h>

#include "../core/json.h"
#include "../core/package.h"

namespace dia::win {

namespace {

void remove_stale(const std::filesystem::path& folder) {
  std::error_code ec;
  for (const auto& entry : std::filesystem::directory_iterator(folder, ec)) {
    // <app_id>.<pid>.json
    const std::wstring name = entry.path().stem().wstring();
    const size_t dot = name.rfind(L'.');
    if (entry.path().extension() != L".json" || dot == std::wstring::npos) continue;
    const DWORD id = wcstoul(name.c_str() + dot + 1, nullptr, 10);
    WIN32_FILE_ATTRIBUTE_DATA file;
    if (!GetFileAttributesExW(entry.path().c_str(), GetFileExInfoStandard, &file)) continue;
    if (!was_running(id, file.ftLastWriteTime)) std::filesystem::remove(entry.path(), ec);
  }
}

}  // namespace

std::filesystem::path user_folder() {
  CoString path;
  return SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, path.out())) ? std::filesystem::path(path.view()) / L"Diastole"
                                                                                         : std::filesystem::path();
}

Announcement::Announcement(const std::string& app_id, const std::string& pipe, const std::string& title) {
  const auto folder = user_folder() / L"running";
  const DWORD id = GetCurrentProcessId();
  std::error_code ec;
  std::filesystem::create_directories(folder, ec);
  remove_stale(folder);
  file_ = folder / to_wide(app_id + "." + std::to_string(id) + ".json");
  write_file(file_, to_json(Json::object().set("app", app_id).set("pid", uint32_t{id}).set("pipe", pipe).set("title", title)));
}

Announcement::~Announcement() {
  std::error_code ec;
  std::filesystem::remove(file_, ec);
}

}  // namespace dia::win
