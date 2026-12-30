#include "library.h"

#include <algorithm>
#include <utility>

namespace dia {

namespace {

constexpr size_t kMaxBack = 10;
constexpr size_t kMaxEntries = 20;
constexpr int kMaxStarts = 2;

bool is_id(const std::string& id) {
  return id.size() == 12 && id.find_first_not_of("0123456789abcdef") == std::string::npos;
}

}  // namespace

const char* status_name(Library::Status status) {
  return status == Library::Status::kGood ? "good" : status == Library::Status::kBad ? "bad" : "new";
}

Library::Library(std::filesystem::path folder) : folder_(std::move(folder)) {
  std::error_code ec;
  std::filesystem::create_directories(folder_ / "packages", ec);
  load();
}

void Library::load() {
  std::string text;
  Json json;
  if (!read_file(folder_ / "library.json", text) || !parse_json(text, json) || json.num("format") != 1) return;
  // The file is ours, but a damaged one must not stop the app: anything odd in it is skipped.
  if (const Json* list = json.find("packages"); list && list->is_array())
    for (const Json& p : list->items()) {
      Entry e{p.text("id"), p.text("name"), p.text("created"), Status::kNew, p.text("reason")};
      const std::string status = p.text("status");
      if (status == "good") e.status = Status::kGood;
      if (status == "bad") e.status = Status::kBad;
      if (is_id(e.id) && !find(e.id)) entries_.push_back(std::move(e));
    }
  if (const Json* list = json.find("back"); list && list->is_array())
    for (const Json& id : list->items())
      if (id.is_string() && (id.string().empty() || find(id.string()))) back_.push_back(id.string());
  current_ = json.text("current");
  if (!current_.empty() && !find(current_)) current_.clear();
  starts_ = static_cast<int>(std::clamp(json.num("starts"), 0.0, 1000.0));
}

void Library::save() const {
  Json json = Json::object();
  Json back = Json::array(), packages = Json::array();
  for (const std::string& id : back_) back.push(id);
  for (const Entry& e : entries_) {
    Json p = Json::object();
    p.set("id", e.id).set("name", e.name).set("created", e.created).set("status", status_name(e.status));
    if (!e.reason.empty()) p.set("reason", e.reason);
    packages.push(std::move(p));
  }
  json.set("format", 1).set("current", current_).set("starts", starts_).set("back", std::move(back)).set("packages", std::move(packages));
  write_file(folder_ / "library.json", to_json(json));
}

const Library::Entry* Library::find(const std::string& id) const {
  const auto it = std::find_if(entries_.begin(), entries_.end(), [&](const Entry& e) { return e.id == id; });
  return it == entries_.end() ? nullptr : &*it;
}

Library::Entry* Library::writable(const std::string& id) {
  return const_cast<Entry*>(find(id));
}

std::string Library::choose_first() {
  const auto trusted = [&](const std::string& id) {
    if (id.empty()) return true;
    const Entry* e = find(id);
    std::error_code ec;
    return e && e->status == Status::kGood && std::filesystem::exists(file(id), ec);
  };
  if (!trusted(current_) || (!current_.empty() && starts_ >= kMaxStarts)) {
    do {
      current_.clear();
      if (!back_.empty()) {
        current_ = back_.back();
        back_.pop_back();
      }
    } while (!trusted(current_));
    starts_ = 0;
    counted_ = false;
  }
  // Asked again within the same run, because the browser had to be restarted for example, it's still the same start.
  if (!std::exchange(counted_, true)) ++starts_;
  save();
  return current_;
}

void Library::shown(const Package* package, bool going_back) {
  const std::string id = package ? package->id() : std::string();
  if (going_back) {
    // The way back may lead over UIs that turned out to be useless.
    while (!back_.empty() && back_.back() != id) back_.pop_back();
    if (!back_.empty()) back_.pop_back();
  } else if (id != current_) {
    const Entry* old = find(current_);
    if (!old || old->status != Status::kBad) back_.push_back(current_);
    // The built-in UI is always reachable, so only it may fall off the end without a loss.
    if (back_.size() > kMaxBack) back_.erase(back_.begin());
  }
  // A start isn't counted as a success before the UI has proven itself.
  if (id != current_) starts_ = 0;
  current_ = id;
  if (package) {
    Entry entry{id, package->name(), package->created(), Status::kNew, ""};
    if (const Entry* known = find(id)) {
      // Loading a bad one again takes a decision by a person or an agent. It gets a second chance to prove itself.
      if (known->status == Status::kGood) entry.status = Status::kGood;
      std::erase_if(entries_, [&](const Entry& e) { return e.id == id; });
    }
    entries_.insert(entries_.begin(), std::move(entry));
    std::error_code ec;
    if (std::filesystem::file_size(file(id), ec) != package->bytes().size() || ec) write_file(file(id), package->bytes());
    forget_old();
  }
  save();
}

void Library::mark_good() {
  Entry* e = writable(current_);
  const bool news = starts_ != 0 || (e && e->status != Status::kGood);
  starts_ = 0;
  if (e) {
    e->status = Status::kGood;
    e->reason.clear();
  }
  if (news) save();
}

void Library::mark_bad(const std::string& id, const std::string& reason) {
  Entry* e = writable(id);
  if (!e) return;
  e->status = Status::kBad;
  e->reason = reason;
  std::erase(back_, id);
  save();
}

void Library::drop_previous() {
  if (back_.empty()) return;
  back_.pop_back();
  save();
}

std::shared_ptr<const Package> Library::open(const std::string& id, std::string& error) const {
  auto package = Package::read(file(id), error);
  if (package && package->id() != id) {
    error = "the stored package " + id + " was changed on disk";
    return nullptr;
  }
  return package;
}

std::filesystem::path Library::file(const std::string& id) const { return folder_ / "packages" / (id + ".dia"); }

void Library::forget_old() {
  for (size_t i = entries_.size(); i-- > 0 && entries_.size() > kMaxEntries;) {
    const std::string id = entries_[i].id;
    if (id == current_ || std::find(back_.begin(), back_.end(), id) != back_.end()) continue;
    std::error_code ec;
    std::filesystem::remove(file(id), ec);
    entries_.erase(entries_.begin() + static_cast<std::ptrdiff_t>(i));
  }
}

}  // namespace dia
