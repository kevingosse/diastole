// The pushed packages on disk, and what the runtime remembers about them: which UI is current, how to go back,
// and which ones must never be loaded by themselves again.
//
// Every change is saved at once, because the app may crash at any time, maybe because of the new UI.
#pragma once

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "json.h"
#include "package.h"

namespace dia {

class Library {
 public:
  enum class Status {
    kNew,   // was on screen, but not long enough to be trusted
    kGood,  // ran well for a while
    kBad,   // failed while it was on screen
  };

  struct Entry {
    std::string id, name, created;
    Status status = Status::kNew;
    std::string reason;  // why it's bad
  };

  explicit Library(std::filesystem::path folder);

  // Which package to begin with. Empty means the built-in UI. Counts the attempt: a UI that is on screen each time
  // the app dies right after its start gets skipped.
  std::string choose_first();

  // `package` is on screen now, null for the built-in UI. Going back shortens the way back instead of extending it.
  void shown(const Package* package, bool going_back);
  // The current UI has proven itself, or not.
  void mark_good();
  void mark_bad(const std::string& id, const std::string& reason);

  const std::string& current() const { return current_; }  // empty: built-in
  bool can_go_back() const { return !back_.empty(); }
  const std::string& previous() const { return back_.back(); }  // only if can_go_back()
  void drop_previous();                                           // it turned out to be useless

  // Null if the file is gone or damaged.
  std::shared_ptr<const Package> open(const std::string& id, std::string& error) const;
  std::filesystem::path file(const std::string& id) const;

  // Every package that was ever on screen, latest first.
  const std::vector<Entry>& entries() const { return entries_; }
  const Entry* find(const std::string& id) const;

 private:
  Entry* writable(const std::string& id);
  void load();
  void save() const;
  void forget_old();

  std::filesystem::path folder_;
  std::string current_;
  int starts_ = 0;  // app starts since the current UI last proved itself
  bool counted_ = false;  // this one is included
  std::vector<std::string> back_;
  std::vector<Entry> entries_;
};

const char* status_name(Library::Status status);

}  // namespace dia
