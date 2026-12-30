#include "store.h"

#include <algorithm>

namespace dia {

namespace {

// Past this, one message with the whole value is cheaper than the single changes.
constexpr size_t kMaxChanges = 200;

void append_set(std::string& out, std::string_view path, std::string_view json) {
  out += R"({"t":"set","p":)";
  append_json_string(out, path);
  out += R"(,"v":)";
  out += json;
  out += '}';
}

// Wraps several messages into one. `list` holds them with commas in between.
std::string as_message(std::string list, size_t count) {
  if (count < 2) return list;
  return R"({"t":"batch","m":[)" + std::move(list) + "]}";
}

}  // namespace

DataStore::DataStore(std::shared_ptr<const Contract> contract, bool check) : contract_(std::move(contract)), check_(check) {
  for (const auto& d : contract_->data()) {
    members_.emplace_back();
    members_.back().name = d.name;
  }
}

DataStore::Member* DataStore::find_member(const std::vector<PathStep>& path, std::string& error) {
  const std::string& name = std::get<std::string>(path[0]);
  for (Member& m : members_)
    if (m.name == name) return &m;
  error = "the contract has no data called '" + name + "'";
  return nullptr;
}

// The value the first `steps` steps lead to. Null, with a reason, if there is nothing.
Json* DataStore::walk(Member& member, const std::vector<PathStep>& path, size_t steps, std::string& error) {
  if (!member.present) {
    error = "'" + member.name + "' has no value yet, so nothing inside it can be changed";
    return nullptr;
  }
  Json* value = &member.value;
  std::string at = member.name;
  for (size_t i = 1; i < steps; ++i) {
    if (const auto* index = std::get_if<size_t>(&path[i])) {
      if (!value->is_array() || *index >= value->items().size()) {
        error = at + (value->is_array() ? " has only " + std::to_string(value->items().size()) + " items" : " isn't an array");
        return nullptr;
      }
      value = &value->items()[*index];
      at += "[" + std::to_string(*index) + "]";
    } else {
      const std::string& name = std::get<std::string>(path[i]);
      Json* inner = value->find(name);
      if (!inner) {
        error = at + " has no '" + name + "'";
        return nullptr;
      }
      value = inner;
      at += "." + name;
    }
  }
  return value;
}

bool DataStore::set(std::string_view path_text, std::string_view json, bool& changed, std::string& error) {
  changed = false;
  std::vector<PathStep> path;
  Json value;
  if (!parse_path(path_text, path)) {
    error = "'" + std::string(path_text) + "' isn't a path";
    return false;
  }
  if (!parse_json(json, value, &error)) {
    error = std::string(path_text) + ": " + error;
    return false;
  }
  if (check_ && !contract_->check_at(path, value, error)) return false;

  std::lock_guard lock(mutex_);
  Member* member = find_member(path, error);
  if (!member) return false;

  if (path.size() == 1) {
    if (member->present && member->value == value) return true;
    member->value = std::move(value);
    member->present = true;
    member->whole = true;  // whatever happened to it before in this frame doesn't matter any more
    member->changes.clear();
    member->version = ++version_;
    changed = true;
    return true;
  }

  Json* parent = walk(*member, path, path.size() - 1, error);
  if (!parent) return false;
  const PathStep& last = path.back();
  if (const auto* index = std::get_if<size_t>(&last)) {
    if (!parent->is_array() || *index >= parent->items().size()) {
      error = "'" + std::string(path_text) + "' isn't an existing item";
      return false;
    }
    Json& old = parent->items()[*index];
    if (old == value) return true;
    old = value;
  } else {
    const std::string& name = std::get<std::string>(last);
    if (!parent->is_object()) {
      error = "'" + std::string(path_text) + "' isn't inside an object";
      return false;
    }
    if (const Json* old = parent->find(name); old && *old == value) return true;
    parent->set(name, value);
  }
  record(*member, path, {path_to_text(path), to_json(value)});
  changed = true;
  return true;
}

bool DataStore::splice(std::string_view path_text, size_t index, size_t remove, std::string_view json_array, bool& changed,
                       std::string& error) {
  changed = false;
  std::vector<PathStep> path;
  Json insert;
  if (!parse_path(path_text, path)) {
    error = "'" + std::string(path_text) + "' isn't a path";
    return false;
  }
  if (!parse_json(json_array, insert, &error)) {
    error = std::string(path_text) + ": " + error;
    return false;
  }
  if (!insert.is_array()) {
    error = "the new items must be an array";
    return false;
  }
  if (check_ && !contract_->check_at(path, insert, error)) return false;

  std::lock_guard lock(mutex_);
  Member* member = find_member(path, error);
  if (!member) return false;
  Json* target = walk(*member, path, path.size(), error);
  if (!target) return false;
  if (!target->is_array()) {
    error = "'" + std::string(path_text) + "' isn't an array";
    return false;
  }
  auto& items = target->items();
  if (index > items.size() || remove > items.size() - index) {
    error = "'" + std::string(path_text) + "' has only " + std::to_string(items.size()) + " items";
    return false;
  }
  if (remove == 0 && insert.items().empty()) return true;

  std::string text = to_json(insert);
  const auto at = items.begin() + static_cast<std::ptrdiff_t>(index);
  items.erase(at, at + static_cast<std::ptrdiff_t>(remove));
  items.insert(items.begin() + static_cast<std::ptrdiff_t>(index), std::make_move_iterator(insert.items().begin()),
               std::make_move_iterator(insert.items().end()));
  record(*member, path, {path_to_text(path), std::move(text), true, index, remove});
  changed = true;
  return true;
}

void DataStore::record(Member& member, const std::vector<PathStep>& path, Change change) {
  member.version = ++version_;
  if (member.whole) return;
  auto& changes = member.changes;
  if (const size_t plain = plain_steps(path); plain < path.size()) {
    // Send the closest thing around it that has a plain path.
    const std::vector<PathStep> outer(path.begin(), path.begin() + static_cast<std::ptrdiff_t>(plain));
    std::string error;
    const Json* value = plain > 1 ? walk(member, outer, plain, error) : nullptr;
    if (!value) {
      member.whole = true;
      changes.clear();
      return;
    }
    change = {path_to_text(outer), to_json(*value)};
  }
  if (!change.is_splice) {
    const auto inside = [](const std::string& path, const std::string& outer) {
      return path.size() > outer.size() && path.starts_with(outer) && (path[outer.size()] == '.' || path[outer.size()] == '[');
    };
    // This value replaces older ones for the same place, and for places inside it. The search ends where an item may
    // have moved, or where the surroundings were replaced: older paths mean something else there.
    for (size_t i = changes.size(); i-- > 0;) {
      Change& old = changes[i];
      if (old.is_splice || inside(change.path, old.path)) break;
      if (old.path == change.path) {
        old.json = std::move(change.json);
        return;
      }
      if (inside(old.path, change.path)) changes.erase(changes.begin() + static_cast<std::ptrdiff_t>(i));
    }
  }
  changes.push_back(std::move(change));
  if (changes.size() > kMaxChanges) {
    member.whole = true;
    changes.clear();
  }
}

DataStore::Update DataStore::update(bool snapshot, std::optional<uint64_t> catch_up_from) {
  std::lock_guard lock(mutex_);
  Update out;
  std::string list, late;
  size_t count = 0, late_count = 0;
  for (Member& m : members_) {
    if (m.whole) {
      if (count++) list += ',';
      append_set(list, m.name, to_json(m.value));
    }
    for (const Change& c : m.changes) {
      if (count++) list += ',';
      if (!c.is_splice) {
        append_set(list, c.path, c.json);
        continue;
      }
      list += R"({"t":"splice","p":)";
      append_json_string(list, c.path);
      list += ",\"i\":" + std::to_string(c.index) + ",\"n\":" + std::to_string(c.remove) + ",\"v\":" + c.json + "}";
    }
    m.whole = false;
    m.changes.clear();
    if (catch_up_from && m.present && m.version > *catch_up_from) {
      if (late_count++) late += ',';
      append_set(late, m.name, to_json(m.value));
    }
  }
  out.changes = as_message(std::move(list), count);
  out.catch_up = as_message(std::move(late), late_count);
  if (snapshot) out.snapshot = all_locked();
  out.version = version_;
  return out;
}

std::string DataStore::all() const {
  std::lock_guard lock(mutex_);
  return all_locked();
}

std::string DataStore::all_locked() const {
  std::string text = "{";
  for (const Member& m : members_) {
    if (!m.present) continue;
    if (text.size() > 1) text += ',';
    append_json_string(text, m.name);
    text += ':';
    append_json(text, m.value);
  }
  return text + "}";
}

std::string DataStore::never_set() const {
  std::lock_guard lock(mutex_);
  std::string list;
  for (const Member& m : members_)
    if (!m.present) list += (list.empty() ? "" : ", ") + m.name;
  return list;
}

}  // namespace dia
