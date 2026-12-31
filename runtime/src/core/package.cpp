#include "package.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <fstream>
#include <random>
#include <thread>

#include "json.h"
#include "sha256.h"

namespace dia {

namespace {

constexpr uint64_t kMaxPackage = 512ull << 20;
constexpr size_t kPreamble = 8;  // "DIA1" and the header's length

// Paths become URLs and are looked up as they are, so only allow the plain ones.
bool good_path(std::string_view path) {
  if (path.empty() || path.size() > 300 || path.front() == '/' || path.back() == '/') return false;
  for (const char c : path)
    if (static_cast<unsigned char>(c) < 0x20 || c == '\\' || c == ':' || c == '?' || c == '#' || c == '%') return false;
  size_t start = 0;
  while (start <= path.size()) {
    size_t end = path.find('/', start);
    if (end == std::string_view::npos) end = path.size();
    const std::string_view part = path.substr(start, end - start);
    if (part.empty() || part == "." || part == "..") return false;
    start = end + 1;
  }
  return true;
}

// The type ends up in a response header. Anything unusual could smuggle in another header.
bool good_type(std::string_view type) {
  return !type.empty() && type.size() <= 100 && type.find('/') != std::string_view::npos &&
         std::all_of(type.begin(), type.end(), [](char c) {
           return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                  std::strchr("/.+-_;= ", c) != nullptr;
         });
}

std::string type_from_extension(std::string_view path) {
  static constexpr struct { std::string_view ext, type; } kTypes[] = {
      {"html", "text/html"}, {"js", "text/javascript"}, {"mjs", "text/javascript"}, {"css", "text/css"},
      {"json", "application/json"}, {"svg", "image/svg+xml"}, {"png", "image/png"}, {"jpg", "image/jpeg"},
      {"jpeg", "image/jpeg"}, {"webp", "image/webp"}, {"avif", "image/avif"}, {"gif", "image/gif"},
      {"ico", "image/x-icon"}, {"woff2", "font/woff2"}, {"woff", "font/woff"}, {"ttf", "font/ttf"}, {"otf", "font/otf"},
      {"txt", "text/plain"}, {"wasm", "application/wasm"}, {"mp3", "audio/mpeg"}, {"wav", "audio/wav"}};
  const size_t dot = path.rfind('.');
  if (dot != std::string_view::npos)
    for (const auto& t : kTypes)
      if (path.substr(dot + 1) == t.ext) return std::string(t.type);
  return "application/octet-stream";
}

bool read_names(const Json* uses, const char* key, std::vector<std::string>& out) {
  const Json* list = uses ? uses->find(key) : nullptr;
  if (!list) return true;
  if (!list->is_array()) return false;
  for (const Json& item : list->items()) {
    if (!item.is_string()) return false;
    out.push_back(item.string());
  }
  return true;
}

}  // namespace

std::shared_ptr<const Package> Package::read(const std::filesystem::path& file, std::string& error) {
  std::error_code ec;
  const uint64_t size = std::filesystem::file_size(file, ec);
  if (ec) {
    error = "can't read the package " + path_to_utf8(file);
    return nullptr;
  }
  if (size > kMaxPackage) {
    error = "the package is larger than 512 MB";
    return nullptr;
  }
  std::string bytes;
  if (!read_file(file, bytes)) {
    error = "can't read the package " + path_to_utf8(file);
    return nullptr;
  }
  return parse(std::move(bytes), error);
}

std::shared_ptr<const Package> Package::parse(std::string bytes, std::string& error) {
  const auto bad = [&](std::string why) -> std::shared_ptr<const Package> {
    error = "malformed package: " + std::move(why);
    return nullptr;
  };

  if (bytes.size() < kPreamble || bytes.compare(0, 4, "DIA1") != 0) return bad("it doesn't start with DIA1");
  const auto* u = reinterpret_cast<const unsigned char*>(bytes.data()) + 4;
  const uint64_t header_size = uint64_t{u[0]} | uint64_t{u[1]} << 8 | uint64_t{u[2]} << 16 | uint64_t{u[3]} << 24;
  if (header_size > bytes.size() - kPreamble) return bad("the header is cut off");

  std::shared_ptr<Package> p(new Package);
  p->bytes_ = std::move(bytes);
  const std::string_view all = p->bytes_;

  Json header;
  std::string why;
  if (!parse_json(all.substr(kPreamble, header_size), header, &why)) return bad("the header isn't valid JSON, " + why);
  if (!header.is_object()) return bad("the header isn't an object");
  if (header.num("format") != 1) return bad("this app only knows format 1");

  p->name_ = header.text("name", "unnamed");
  p->created_ = header.text("created");
  p->contract_ = header.text("contract");
  const Json* uses = header.find("uses");
  if (!read_names(uses, "data", p->data_) || !read_names(uses, "streams", p->streams_) ||
      !read_names(uses, "commands", p->commands_))
    return bad("'uses' must hold lists of names");

  const Json* files = header.find("files");
  if (!files || !files->is_array() || files->items().empty()) return bad("it has no files");
  uint64_t offset = kPreamble + header_size;
  for (const Json& f : files->items()) {
    PackageFile file;
    file.path = f.text("path");
    const double size = f.num("size", -1);
    if (!good_path(file.path)) return bad("bad file path '" + file.path + "'");
    if (size < 0 || size != std::floor(size) || size > static_cast<double>(all.size() - offset))
      return bad("the contents of " + file.path + " are cut off");
    if (p->find(file.path)) return bad(file.path + " is there twice");
    file.type = f.text("type");
    if (file.type.empty()) file.type = type_from_extension(file.path);
    if (!good_type(file.type)) return bad("bad type for " + file.path);
    file.bytes = all.substr(static_cast<size_t>(offset), static_cast<size_t>(size));
    offset += static_cast<uint64_t>(size);
    p->files_.push_back(std::move(file));
  }
  if (offset != all.size()) return bad("there is extra data at the end");

  p->id_ = sha256_hex(all).substr(0, 12);
  return p;
}

std::shared_ptr<const Package> Package::from_table(std::string bytes, std::string_view table) {
  std::shared_ptr<Package> p(new Package);
  p->bytes_ = std::move(bytes);
  const auto number = [&] {
    size_t n = 0;
    for (int i = 0; i < 4 && !table.empty(); ++i, table.remove_prefix(1)) n |= static_cast<size_t>(static_cast<unsigned char>(table.front())) << (8 * i);
    return n;
  };
  const auto text = [&] {
    const std::string_view it = table.substr(0, number());
    const std::string out(table.substr(0, it.size()));
    table.remove_prefix(it.size());
    return out;
  };
  p->id_ = text();
  p->name_ = text();
  while (!table.empty()) {
    PackageFile file;
    file.path = text();
    file.type = text();
    const size_t at = number(), size = number();
    if (at <= p->bytes_.size()) file.bytes = std::string_view(p->bytes_).substr(at, size);
    p->files_.push_back(std::move(file));
  }
  return p;
}

const PackageFile* Package::find(std::string_view path) const {
  for (const auto& f : files_)
    if (f.path == path) return &f;
  return nullptr;
}

std::filesystem::path path_from_utf8(std::string_view utf8) try {
  return std::filesystem::path(std::u8string(utf8.begin(), utf8.end()));
} catch (const std::system_error&) {
  throw std::invalid_argument("a path isn't UTF-8. Windows gives main() its arguments in another encoding: use wmain(), or a manifest with <activeCodePage>UTF-8</activeCodePage>");
}

std::string path_to_utf8(const std::filesystem::path& path) {
  const std::u8string s = path.u8string();
  return std::string(s.begin(), s.end());
}

bool read_file(const std::filesystem::path& path, std::string& out) {
  std::ifstream in(path, std::ios::binary | std::ios::ate);
  if (!in) return false;
  const std::streamoff size = in.tellg();
  if (size < 0) return false;
  out.resize(static_cast<size_t>(size));
  in.seekg(0);
  in.read(out.data(), size);
  return in.gcount() == size;
}

bool write_file(const std::filesystem::path& path, std::string_view bytes) {
  // Another instance of the app may write the same file, so each writer needs its own temporary name.
  std::filesystem::path temp = path;
  temp += "." + std::to_string(std::random_device{}()) + ".tmp";
  std::error_code ec;
  {
    std::ofstream out(temp, std::ios::binary | std::ios::trunc);
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    if (!out.good()) {
      out.close();
      std::filesystem::remove(temp, ec);
      return false;
    }
  }
  // A virus scanner or another instance may hold the old file open for a moment.
  for (int tries = 0; tries < 10; ++tries) {
    std::filesystem::rename(temp, path, ec);
    if (!ec) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  std::filesystem::remove(temp, ec);
  return false;
}

}  // namespace dia
