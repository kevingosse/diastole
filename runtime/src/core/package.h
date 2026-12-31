// Reads .dia files: one compiled UI with its assets and sources.
#pragma once

#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace dia {

struct PackageFile {
  std::string path;        // like "web/index.html"
  std::string type;        // a media type, safe to put into a header
  std::string_view bytes;  // inside the package
};

class Package {
 public:
  // Both return null and set `error` if anything about the file is wrong.
  static std::shared_ptr<const Package> read(const std::filesystem::path& file, std::string& error);
  static std::shared_ptr<const Package> parse(std::string bytes, std::string& error);
  // From the core, which has checked everything. `table` says where the files are, see Package.table() in runtime/core. Such
  // a package has no more than an id, a name and files.
  static std::shared_ptr<const Package> from_table(std::string bytes, std::string_view table);

  const std::string& id() const { return id_; }
  const std::string& name() const { return name_; }
  const std::string& created() const { return created_; }
  const std::string& contract() const { return contract_; }

  // What the UI needs from the app.
  const std::vector<std::string>& uses_data() const { return data_; }
  const std::vector<std::string>& uses_streams() const { return streams_; }
  const std::vector<std::string>& uses_commands() const { return commands_; }

  const PackageFile* find(std::string_view path) const;
  const std::vector<PackageFile>& files() const { return files_; }
  const std::string& bytes() const { return bytes_; }

 private:
  Package() = default;

  std::string bytes_;
  std::string id_, name_, created_, contract_;
  std::vector<std::string> data_, streams_, commands_;
  std::vector<PackageFile> files_;
};

// Whole files, with UTF-8 paths. Throws invalid_argument for anything else. The writer replaces the file in one step, so a crash can't leave half of it.
std::filesystem::path path_from_utf8(std::string_view utf8);
std::string path_to_utf8(const std::filesystem::path& path);
bool read_file(const std::filesystem::path& path, std::string& out);
bool write_file(const std::filesystem::path& path, std::string_view bytes);

}  // namespace dia
