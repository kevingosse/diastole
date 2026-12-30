// The app's data as its UIs see it. The app may change it from any thread; the runtime collects the changes once per
// frame and sends them as one message.
#pragma once

#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "contract.h"
#include "json.h"

namespace dia {

class DataStore {
 public:
  // `check`: compare everything the app sets with the contract.
  DataStore(std::shared_ptr<const Contract> contract, bool check);

  // Any thread. Return false, with a reason, if the path or the value is wrong. `changed` says whether there is
  // anything new to send: setting a value to what it already is costs a comparison and nothing else.
  bool set(std::string_view path, std::string_view json, bool& changed, std::string& error);
  bool splice(std::string_view path, size_t index, size_t remove, std::string_view json_array, bool& changed, std::string& error);

  struct Update {
    std::string changes;    // a message with everything since the last update, or empty
    std::string catch_up;   // a message that brings a UI of an older version up to date, or empty
    std::string snapshot;   // all data as a JSON object, if it was asked for
    uint64_t version = 0;   // what the snapshot and an updated UI now have
  };
  // One call for all three, because they have to describe the same moment.
  Update update(bool snapshot = false, std::optional<uint64_t> catch_up_from = {});

  // All data as a JSON object, without touching what still has to be sent.
  std::string all() const;

  // Members the app never set, like "queue, volume".
  std::string never_set() const;

 private:
  struct Change {
    std::string path;
    std::string json;
    bool is_splice = false;
    size_t index = 0, remove = 0;
  };
  struct Member {
    std::string name;
    Json value;
    bool present = false;
    uint64_t version = 0;         // of the store, when this member last changed
    bool whole = false;           // send the whole value, not the single changes
    std::vector<Change> changes;  // in order, since the last update
  };

  Member* find_member(const std::vector<PathStep>& path, std::string& error);
  static Json* walk(Member& member, const std::vector<PathStep>& path, size_t steps, std::string& error);
  void record(Member& member, const std::vector<PathStep>& path, Change change);
  std::string all_locked() const;

  const std::shared_ptr<const Contract> contract_;
  const bool check_;
  mutable std::mutex mutex_;
  std::vector<Member> members_;
  uint64_t version_ = 0;
};

}  // namespace dia
