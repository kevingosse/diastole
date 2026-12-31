// A small JSON value, a strict parser and a compact writer.
//
// The parser reads text from UIs we don't trust, so it has hard limits: nesting depth, no duplicate keys,
// valid UTF-8 only. Whatever it accepts can be written back and means the same to every other JSON parser.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace dia {

struct JsonMember;

class Json {
 public:
  using Array = std::vector<Json>;
  using Object = std::vector<JsonMember>;  // in the order of the text

  Json();  // null
  Json(std::nullptr_t);
  Json(bool value);
  Json(double value);
  Json(int value);
  Json(int64_t value);
  Json(uint32_t value);
  Json(uint64_t value);
  Json(const char* value);
  Json(std::string_view value);
  Json(std::string value);
  Json(Array value);
  Json(Object value);

  static Json array();
  static Json object();

  bool is_null() const { return std::holds_alternative<std::monostate>(v_); }
  bool is_bool() const { return std::holds_alternative<bool>(v_); }
  bool is_number() const { return std::holds_alternative<double>(v_); }
  bool is_string() const { return std::holds_alternative<std::string>(v_); }
  bool is_array() const { return std::holds_alternative<Array>(v_); }
  bool is_object() const { return std::holds_alternative<Object>(v_); }

  // Only for a value of that kind.
  bool boolean() const { return std::get<bool>(v_); }
  double number() const { return std::get<double>(v_); }
  const std::string& string() const { return std::get<std::string>(v_); }
  const Array& items() const { return std::get<Array>(v_); }
  Array& items() { return std::get<Array>(v_); }
  const Object& members() const { return std::get<Object>(v_); }
  Object& members() { return std::get<Object>(v_); }

  // Safe on any value: a missing member, or one of another kind, gives the fallback.
  const Json* find(std::string_view key) const;
  Json* find(std::string_view key);
  std::string text(std::string_view key, std::string_view fallback = {}) const;
  double num(std::string_view key, double fallback = 0) const;
  bool flag(std::string_view key, bool fallback = false) const;

  // Adds or replaces a member. Turns a null into an object first.
  Json& set(std::string_view key, Json value);
  Json& push(Json value);

  // Members in another order count as different. That is fine for its use: skipping values that didn't change.
  bool operator==(const Json& other) const;

 private:
  std::variant<std::monostate, bool, double, std::string, Array, Object> v_;
};

struct JsonMember {
  std::string key;
  Json value;
  bool operator==(const JsonMember&) const = default;
};

// Not inside the class: there a JsonMember isn't complete yet, and Clang needs to know how to destroy a vector of them.
inline Json::Json() = default;
inline Json::Json(std::nullptr_t) {}
inline Json::Json(bool value) : v_(value) {}
inline Json::Json(double value) : v_(value) {}
inline Json::Json(int value) : v_(static_cast<double>(value)) {}
inline Json::Json(int64_t value) : v_(static_cast<double>(value)) {}
inline Json::Json(uint32_t value) : v_(static_cast<double>(value)) {}
inline Json::Json(uint64_t value) : v_(static_cast<double>(value)) {}
inline Json::Json(const char* value) : v_(std::string(value)) {}
inline Json::Json(std::string_view value) : v_(std::string(value)) {}
inline Json::Json(std::string value) : v_(std::move(value)) {}
inline Json::Json(Array value) : v_(std::move(value)) {}
inline Json::Json(Object value) : v_(std::move(value)) {}
inline Json Json::array() { return Array{}; }

// Parses exactly one value. On failure returns false and says why, and where.
bool parse_json(std::string_view text, Json& out, std::string* error = nullptr);

std::string to_json(const Json& value);
void append_json(std::string& out, const Json& value);
void append_json_string(std::string& out, std::string_view text);

}  // namespace dia
