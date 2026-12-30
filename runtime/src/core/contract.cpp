#include "contract.h"

#include <algorithm>
#include <cmath>

namespace dia {

namespace {

using Kind = Type::Kind;

constexpr int kMaxTypeDepth = 60;
constexpr size_t kMaxStreamFloats = 16u << 20;

const char* kind_name(const Json& v) {
  return v.is_null() ? "null" : v.is_bool() ? "a boolean" : v.is_number() ? "a number" : v.is_string() ? "a string"
         : v.is_array() ? "an array" : "an object";
}

const Type& resolve(const Type& type) {
  const Type* t = &type;
  while (t->kind == Kind::kRef) t = t->target;
  return *t;
}

// True if a type leads back to itself without an object or an array in between. No value has such a type, and checking
// one would never end.
bool is_endless(const Type& type, std::vector<const Type*>& path) {
  if (type.kind == Kind::kUnion)
    return std::any_of(type.of.begin(), type.of.end(), [&](const Type& t) { return is_endless(t, path); });
  if (type.kind != Kind::kRef) return false;
  if (std::find(path.begin(), path.end(), type.target) != path.end()) return true;
  path.push_back(type.target);
  const bool endless = is_endless(*type.target, path);
  path.pop_back();
  return endless;
}

std::string describe(const Type& type) {
  switch (type.kind) {
    case Kind::kString: return "a string";
    case Kind::kNumber: return "a number";
    case Kind::kBoolean: return "a boolean";
    case Kind::kNull: return "null";
    case Kind::kLiteral: return to_json(type.literal);
    case Kind::kArray: return "an array";
    case Kind::kObject:
    case Kind::kRecord: return "an object";
    case Kind::kRef: return describe(resolve(type));
    case Kind::kUnion: {
      std::string text;
      for (size_t i = 0; i < type.of.size(); ++i) {
        if (i) text += i + 1 == type.of.size() ? " or " : ", ";
        text += describe(type.of[i]);
      }
      return text;
    }
  }
  return {};
}

// Matching can branch at every union. The budget stops a value that was made to take forever.
struct Matcher {
  int budget = 2000000;
  std::string where;  // the place inside the value, for messages
  std::string error;

  bool fail(const Type& type, const Json& value) {
    error = where + " should be " + describe(type) + ", not " + (value.is_string() || value.is_number() ? to_short(value) : kind_name(value));
    return false;
  }

  static std::string to_short(const Json& value) {
    if (value.is_string() && value.string().size() > 40) return "a string of " + std::to_string(value.string().size()) + " bytes";
    return to_json(value);
  }

  bool match(const Type& type, const Json& value) {
    if (--budget < 0) {
      error = where + " is too complex to check";
      return false;
    }
    switch (type.kind) {
      case Kind::kString: return value.is_string() || fail(type, value);
      case Kind::kNumber: return value.is_number() || fail(type, value);
      case Kind::kBoolean: return value.is_bool() || fail(type, value);
      case Kind::kNull: return value.is_null() || fail(type, value);
      case Kind::kLiteral: return value == type.literal || fail(type, value);
      case Kind::kRef: return match(resolve(type), value);
      case Kind::kArray: {
        if (!value.is_array()) return fail(type, value);
        const size_t length = where.size();
        for (size_t i = 0; i < value.items().size(); ++i) {
          where += "[" + std::to_string(i) + "]";
          if (!match(type.of[0], value.items()[i])) return false;
          where.resize(length);
        }
        return true;
      }
      case Kind::kRecord: {
        if (!value.is_object()) return fail(type, value);
        const size_t length = where.size();
        for (const JsonMember& m : value.members()) {
          where += "." + m.key;
          if (!match(type.of[0], m.value)) return false;
          where.resize(length);
        }
        return true;
      }
      case Kind::kObject: {
        if (!value.is_object()) return fail(type, value);
        const size_t length = where.size();
        for (const Type::Field& f : type.fields) {
          const Json* v = value.find(f.name);
          if (!v) {
            if (f.optional) continue;
            error = where + " has no '" + f.name + "'";
            return false;
          }
          where += "." + f.name;
          if (!match(f.type, *v)) return false;
          where.resize(length);
        }
        return true;
      }
      case Kind::kUnion: {
        const std::string at = where;
        std::string closest;  // the message of an alternative that failed deeper inside says more
        for (const Type& t : type.of) {
          if (match(t, value)) return true;
          if (budget < 0) return false;
          if (where.size() > at.size() && closest.empty()) closest = error;
          where = at;
        }
        if (closest.empty()) return fail(type, value);
        error = closest;
        return false;
      }
    }
    return false;
  }

  // Removes everything the type doesn't name from a value that matches it.
  void strip(const Type& raw, Json& value) {
    const Type& type = resolve(raw);
    if (type.kind == Kind::kArray) {
      for (Json& item : value.items()) strip(type.of[0], item);
    } else if (type.kind == Kind::kRecord) {
      for (JsonMember& m : value.members()) strip(type.of[0], m.value);
    } else if (type.kind == Kind::kObject) {
      auto& members = value.members();
      std::erase_if(members, [&](const JsonMember& m) {
        return std::none_of(type.fields.begin(), type.fields.end(), [&](const Type::Field& f) { return f.name == m.key; });
      });
      for (JsonMember& m : members)
        for (const Type::Field& f : type.fields)
          if (f.name == m.key) strip(f.type, m.value);
    } else if (type.kind == Kind::kUnion) {
      for (const Type& t : type.of)
        if (match(t, value)) return strip(t, value);
    }
  }
};

bool accepts_null(const Type& raw) {
  const Type& type = resolve(raw);
  if (type.kind == Kind::kNull) return true;
  if (type.kind == Kind::kLiteral) return type.literal.is_null();
  return type.kind == Kind::kUnion && std::any_of(type.of.begin(), type.of.end(), accepts_null);
}

bool check_step(const Type& raw, const std::vector<PathStep>& path, size_t at, const Json& value, Matcher& m) {
  const Type& type = resolve(raw);
  if (at == path.size()) return m.match(type, value);
  if (type.kind == Kind::kUnion) {
    const std::string where = m.where;
    for (const Type& t : type.of) {
      m.where = where;
      if (check_step(t, path, at, value, m)) return true;
    }
    return false;
  }
  const PathStep& step = path[at];
  const std::string* name = std::get_if<std::string>(&step);
  const Type* inner = nullptr;
  if (type.kind == Kind::kArray && !name) inner = &type.of[0];
  if (type.kind == Kind::kRecord && name) inner = &type.of[0];
  if (type.kind == Kind::kObject && name)
    for (const Type::Field& f : type.fields)
      if (f.name == *name) inner = &f.type;
  if (!inner) {
    m.error = "the contract has nothing at " + m.where + (name ? "." : "") + path_to_text({step});
    return false;
  }
  m.where += (name ? "." : "") + path_to_text({step});
  return check_step(*inner, path, at + 1, value, m);
}

}  // namespace

bool parse_path(std::string_view text, std::vector<PathStep>& out) {
  out.clear();
  size_t i = 0;
  while (i < text.size()) {
    if (text[i] == '[') {
      const size_t start = ++i;
      if (i < text.size() && text[i] == '"') {
        // A quoted name: find its end, then let the JSON parser deal with the escapes.
        for (++i; i < text.size() && text[i] != '"'; ++i)
          if (text[i] == '\\') ++i;
        Json name;
        if (i + 1 >= text.size() || text[i + 1] != ']' || !parse_json(text.substr(start, i + 1 - start), name)) return false;
        out.emplace_back(name.string());
        i += 2;
      } else {
        size_t index = 0;
        while (i < text.size() && text[i] >= '0' && text[i] <= '9' && i - start < 12) index = index * 10 + (text[i++] - '0');
        if (i == start || i >= text.size() || text[i] != ']') return false;
        out.emplace_back(index);
        ++i;
      }
      if (i < text.size() && text[i] != '.' && text[i] != '[') return false;
      if (i < text.size() && text[i] == '.' && ++i == text.size()) return false;
    } else {
      const size_t end = std::min(text.find_first_of(".[]", i), text.size());
      if (end == i || (end < text.size() && text[end] == ']')) return false;
      out.emplace_back(std::string(text.substr(i, end - i)));
      i = end;
      if (i < text.size() && text[i] == '.' && ++i == text.size()) return false;
    }
  }
  return !out.empty() && std::holds_alternative<std::string>(out[0]);
}

static bool is_plain(const std::string& name) { return !name.empty() && name.find_first_of(".[]\"") == std::string::npos; }

size_t plain_steps(const std::vector<PathStep>& path) {
  size_t count = 0;
  for (const PathStep& step : path) {
    if (const auto* name = std::get_if<std::string>(&step); name && !is_plain(*name)) break;
    ++count;
  }
  return count;
}

std::string path_to_text(const std::vector<PathStep>& path) {
  std::string text;
  for (const PathStep& step : path) {
    if (const auto* index = std::get_if<size_t>(&step)) {
      text += "[" + std::to_string(*index) + "]";
      continue;
    }
    const std::string& name = std::get<std::string>(step);
    if (is_plain(name)) {
      if (!text.empty()) text += '.';
      text += name;
    } else {
      text += '[';
      append_json_string(text, name);
      text += ']';
    }
  }
  return text;
}

bool Contract::read_fields(const Json& json, const Json* optional, std::vector<Type::Field>& out, int depth, std::string& error) {
  for (const JsonMember& m : json.members()) {
    Type::Field field;
    field.name = m.key;
    if (optional && optional->is_array())
      for (const Json& name : optional->items()) field.optional = field.optional || name == Json(m.key);
    if (!read_type(m.value, field.type, depth + 1, error)) return false;
    out.push_back(std::move(field));
  }
  return true;
}

bool Contract::read_type(const Json& json, Type& out, int depth, std::string& error) {
  const std::string kind = json.text("k");
  if (depth > kMaxTypeDepth) {
    error = "a type is nested too deeply";
    return false;
  }
  static constexpr struct { const char* name; Kind kind; } kSimple[] = {
      {"string", Kind::kString}, {"number", Kind::kNumber}, {"boolean", Kind::kBoolean}, {"null", Kind::kNull}};
  for (const auto& s : kSimple)
    if (kind == s.name) {
      out.kind = s.kind;
      return true;
    }
  if (kind == "literal") {
    const Json* value = json.find("value");
    out.kind = Kind::kLiteral;
    if (value) out.literal = *value;
    return true;
  }
  const Json* of = json.find("of");
  if (kind == "array" || kind == "record") {
    out.kind = kind == "array" ? Kind::kArray : Kind::kRecord;
    out.of.emplace_back();
    if (of) return read_type(*of, out.of[0], depth + 1, error);
    error = "'" + kind + "' needs 'of'";
    return false;
  }
  if (kind == "union") {
    out.kind = Kind::kUnion;
    if (!of || !of->is_array() || of->items().empty()) {
      error = "'union' needs a list in 'of'";
      return false;
    }
    for (const Json& t : of->items()) {
      out.of.emplace_back();
      if (!read_type(t, out.of.back(), depth + 1, error)) return false;
    }
    return true;
  }
  if (kind == "object") {
    out.kind = Kind::kObject;
    const Json* fields = json.find("fields");
    if (fields && fields->is_object()) return read_fields(*fields, json.find("optional"), out.fields, depth, error);
    error = "'object' needs 'fields'";
    return false;
  }
  if (kind == "ref") {
    const auto it = types_.find(json.text("name"));
    if (it == types_.end()) {
      error = "unknown type '" + json.text("name") + "'";
      return false;
    }
    out.kind = Kind::kRef;
    out.target = &it->second;
    return true;
  }
  error = "unknown kind of type '" + kind + "'";
  return false;
}

std::shared_ptr<const Contract> Contract::parse(std::string_view text, std::string& error) {
  std::shared_ptr<Contract> c(new Contract);
  const auto bad = [&](const std::string& why) -> std::shared_ptr<const Contract> {
    error = "the contract is invalid: " + why;
    return nullptr;
  };
  std::string why;
  if (!parse_json(text, c->json_, &why)) return bad(why);
  if (c->json_.num("format") != 1) return bad("'format' must be 1");
  c->hash_ = c->json_.text("hash");

  static const Json kNone = Json::object();
  const auto section = [&](const char* name) -> const Json& {
    const Json* s = c->json_.find(name);
    return s && s->is_object() ? *s : kNone;
  };

  // Types may refer to each other in any order, so all names have to exist before the first one is read.
  const Json& types = section("types");
  for (const JsonMember& m : types.members()) c->types_[m.key];
  for (const JsonMember& m : types.members())
    if (!c->read_type(m.value, c->types_[m.key], 0, why)) return bad(m.key + ": " + why);
  for (const auto& [name, type] : c->types_) {
    std::vector<const Type*> path{&type};
    if (is_endless(type, path)) return bad("the type " + name + " only refers to itself");
  }

  if (!c->read_fields(section("data"), nullptr, c->data_, 0, why)) return bad("data: " + why);

  for (const JsonMember& m : section("streams").members()) {
    const double length = m.value.num("length");
    if (!(length >= 1) || length != std::floor(length) || length > static_cast<double>(kMaxStreamFloats) ||
        c->stream_floats_ + static_cast<size_t>(length) > kMaxStreamFloats)
      return bad("the stream " + m.key + " needs a sensible length");
    c->streams_.push_back({m.key, static_cast<size_t>(length), c->stream_floats_});
    c->stream_floats_ += static_cast<size_t>(length);
  }

  for (const JsonMember& m : section("commands").members()) {
    Command command;
    command.name = m.key;
    const Json* params = m.value.find("params");
    if (params && params->is_array())
      for (const Json& p : params->items()) {
        Type::Field field;
        field.name = p.text("name", "argument " + std::to_string(command.params.size() + 1));
        field.optional = p.flag("optional");
        const Json* type = p.find("type");
        if (!type || !c->read_type(*type, field.type, 0, why)) return bad("the command " + m.key + ": " + (type ? why : "a parameter has no type"));
        command.params.push_back(std::move(field));
      }
    const Json* returns = m.value.find("returns");
    if (returns && !returns->is_null()) {
      command.returns.emplace();
      if (!c->read_type(*returns, *command.returns, 0, why)) return bad("the command " + m.key + ": " + why);
    }
    c->commands_.push_back(std::move(command));
  }
  return c;
}

const Type* Contract::find_data(std::string_view name) const {
  for (const auto& d : data_)
    if (d.name == name) return &d.type;
  return nullptr;
}

const Contract::Stream* Contract::find_stream(std::string_view name) const {
  for (const auto& s : streams_)
    if (s.name == name) return &s;
  return nullptr;
}

const Contract::Command* Contract::find_command(std::string_view name) const {
  for (const auto& c : commands_)
    if (c.name == name) return &c;
  return nullptr;
}

std::string Contract::missing_for(const Package& package) const {
  std::string list;
  const auto need = [&](const std::vector<std::string>& names, const char* what, auto&& find) {
    for (const std::string& name : names)
      if (!find(name)) list += (list.empty() ? "" : ", ") + std::string(what) + " '" + name + "'";
  };
  need(package.uses_data(), "data", [&](const std::string& n) { return find_data(n) != nullptr; });
  need(package.uses_streams(), "stream", [&](const std::string& n) { return find_stream(n) != nullptr; });
  need(package.uses_commands(), "command", [&](const std::string& n) { return find_command(n) != nullptr; });
  return list.empty() ? list : "it uses what this app doesn't offer: " + list;
}

bool Contract::check(const Type& type, const Json& value, const std::string& what, std::string& error) const {
  Matcher m;
  m.where = what;
  if (m.match(type, value)) return true;
  error = m.error;
  return false;
}

bool Contract::check_at(const std::vector<PathStep>& path, const Json& value, std::string& error) const {
  Matcher m;
  m.where = std::get<std::string>(path[0]);
  const Type* type = find_data(m.where);
  if (!type) {
    error = "the contract has no data called '" + m.where + "'";
    return false;
  }
  if (check_step(*type, path, 1, value, m)) return true;
  error = m.error;
  return false;
}

bool Contract::check_call(const Command& command, Json& args, std::string& error) const {
  if (!args.is_array()) {
    error = "the arguments of " + command.name + "() must be an array";
    return false;
  }
  auto& list = args.items();
  if (list.size() > command.params.size()) {
    error = command.name + "() takes " + std::to_string(command.params.size()) + " arguments, not " + std::to_string(list.size());
    return false;
  }
  Matcher m;
  for (size_t i = 0; i < command.params.size(); ++i) {
    const Type::Field& param = command.params[i];
    // JSON has no undefined: play(undefined) arrives as play(null).
    const bool absent = i >= list.size() || (list[i].is_null() && !accepts_null(param.type));
    if (absent) {
      if (param.optional) continue;
      error = command.name + "() needs '" + param.name + "'";
      return false;
    }
    m.where = command.name + "(): " + param.name;
    if (!m.match(param.type, list[i])) {
      error = m.error;
      return false;
    }
    m.strip(param.type, list[i]);
  }
  // An absent argument at the end is left out, so that the app doesn't have to know about null.
  while (!list.empty() && list.back().is_null() && !accepts_null(command.params[list.size() - 1].type)) list.pop_back();
  return true;
}

}  // namespace dia
