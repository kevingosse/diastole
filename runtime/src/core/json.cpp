#include "json.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#ifdef __APPLE__
#include <xlocale.h>
#endif

namespace dia {

namespace {

// Deep enough for any real UI state, shallow enough for the smallest thread stack.
constexpr int kMaxDepth = 100;

class Parser {
 public:
  explicit Parser(std::string_view text) : p_(text.data()), begin_(p_), end_(p_ + text.size()) {}

  bool run(Json& out, std::string* error) {
    skip_space();
    bool ok = value(out, 0);
    if (ok) {
      skip_space();
      if (p_ != end_) ok = fail("unexpected text after the value");
    }
    if (!ok && error) *error = std::string(what_) + " at byte " + std::to_string(p_ - begin_);
    return ok;
  }

 private:
  bool fail(const char* what) {
    what_ = what;
    return false;
  }

  void skip_space() {
    while (p_ != end_ && (*p_ == ' ' || *p_ == '\t' || *p_ == '\n' || *p_ == '\r')) ++p_;
  }

  bool word(std::string_view w) {
    if (static_cast<size_t>(end_ - p_) < w.size() || std::string_view(p_, w.size()) != w) return fail("unknown word");
    p_ += w.size();
    return true;
  }

  bool value(Json& out, int depth) {
    if (p_ == end_) return fail("the text ends too early");
    switch (*p_) {
      case '{': return object(out, depth);
      case '[': return array(out, depth);
      case '"': {
        std::string s;
        if (!string(s)) return false;
        out = Json(std::move(s));
        return true;
      }
      case 't': out = Json(true); return word("true");
      case 'f': out = Json(false); return word("false");
      case 'n': out = Json(); return word("null");
      default: return number(out);
    }
  }

  bool array(Json& out, int depth) {
    if (depth >= kMaxDepth) return fail("nested too deeply");
    ++p_;
    Json::Array items;
    skip_space();
    if (p_ != end_ && *p_ == ']') {
      ++p_;
    } else {
      for (;;) {
        items.emplace_back();
        skip_space();
        if (!value(items.back(), depth + 1)) return false;
        skip_space();
        if (p_ == end_) return fail("the text ends inside an array");
        if (*p_ == ',') { ++p_; continue; }
        if (*p_ == ']') { ++p_; break; }
        return fail("expected ',' or ']'");
      }
    }
    out = Json(std::move(items));
    return true;
  }

  bool object(Json& out, int depth) {
    if (depth >= kMaxDepth) return fail("nested too deeply");
    ++p_;
    Json::Object members;
    skip_space();
    if (p_ != end_ && *p_ == '}') {
      ++p_;
    } else {
      for (;;) {
        skip_space();
        if (p_ == end_ || *p_ != '"') return fail("expected a member name");
        members.emplace_back();
        if (!string(members.back().key)) return false;
        skip_space();
        if (p_ == end_ || *p_ != ':') return fail("expected ':'");
        ++p_;
        skip_space();
        if (!value(members.back().value, depth + 1)) return false;
        skip_space();
        if (p_ == end_) return fail("the text ends inside an object");
        if (*p_ == ',') { ++p_; continue; }
        if (*p_ == '}') { ++p_; break; }
        return fail("expected ',' or '}'");
      }
    }
    // Two parsers could pick different ones, so what we check might not be what the app reads.
    if (has_duplicates(members)) return fail("the same member twice");
    out = Json(std::move(members));
    return true;
  }

  static bool has_duplicates(const Json::Object& members) {
    if (members.size() <= 12) {
      for (size_t i = 1; i < members.size(); ++i)
        for (size_t k = 0; k < i; ++k)
          if (members[i].key == members[k].key) return true;
      return false;
    }
    std::vector<std::string_view> keys;
    keys.reserve(members.size());
    for (const auto& m : members) keys.push_back(m.key);
    std::sort(keys.begin(), keys.end());
    return std::adjacent_find(keys.begin(), keys.end()) != keys.end();
  }

  static bool digit(char c) { return c >= '0' && c <= '9'; }

  bool number(Json& out) {
    // from_chars accepts more than JSON does (like "1." or "inf"), so check the shape first.
    const char* start = p_;
    const char* q = p_;
    if (q != end_ && *q == '-') ++q;
    if (q == end_ || !digit(*q)) return fail("expected a value");
    if (*q == '0') ++q; else while (q != end_ && digit(*q)) ++q;
    if (q != end_ && *q == '.') {
      ++q;
      if (q == end_ || !digit(*q)) return fail("bad number");
      while (q != end_ && digit(*q)) ++q;
    }
    if (q != end_ && (*q == 'e' || *q == 'E')) {
      ++q;
      if (q != end_ && (*q == '+' || *q == '-')) ++q;
      if (q == end_ || !digit(*q)) return fail("bad number");
      while (q != end_ && digit(*q)) ++q;
    }
    double d = 0;
#ifdef __APPLE__
    // Only the libc++ of macOS 26 has from_chars for them.
    d = strtod_l(std::string(start, q).c_str(), nullptr, LC_C_LOCALE);
    if (std::isinf(d)) return fail("number out of range");
#else
    auto [ptr, ec] = std::from_chars(start, q, d);
    if (ec == std::errc::result_out_of_range) {
      // Too close to 0 is 0 for everybody. Too large would be infinity, which JSON can't express.
      if (magnitude(start, q) > 0) return fail("number out of range");
      d = 0;
    } else if (ec != std::errc() || ptr != q) {
      return fail("bad number");
    }
#endif
    p_ = q;
    out = Json(d);
    return true;
  }

  // The power of ten of a number's first digit that isn't 0, roughly. The text has the right shape already.
  static long long magnitude(const char* p, const char* end) {
    long long power = 0, exponent = 0;
    bool started = false, fraction = false;
    for (; p != end && *p != 'e' && *p != 'E'; ++p) {
      if (*p == '.') fraction = true;
      if (!digit(*p)) continue;
      if (*p != '0') started = true;
      if (started && !fraction) ++power;
      if (!started && fraction) --power;
    }
    if (p != end) {
      const bool negative = *++p == '-';
      for (; p != end; ++p)
        if (digit(*p) && exponent < 100000000) exponent = exponent * 10 + (*p - '0');
      if (negative) exponent = -exponent;
    }
    return power + exponent;
  }

  bool hex4(uint32_t& out) {
    if (end_ - p_ < 4) return fail("bad \\u escape");
    out = 0;
    for (int i = 0; i < 4; ++i) {
      char c = *p_++;
      uint32_t v;
      if (c >= '0' && c <= '9') v = c - '0';
      else if (c >= 'a' && c <= 'f') v = c - 'a' + 10;
      else if (c >= 'A' && c <= 'F') v = c - 'A' + 10;
      else return fail("bad \\u escape");
      out = out * 16 + v;
    }
    return true;
  }

  static void put_utf8(std::string& s, uint32_t c) {
    if (c < 0x80) {
      s += static_cast<char>(c);
    } else if (c < 0x800) {
      s += static_cast<char>(0xC0 | c >> 6);
      s += static_cast<char>(0x80 | (c & 63));
    } else if (c < 0x10000) {
      s += static_cast<char>(0xE0 | c >> 12);
      s += static_cast<char>(0x80 | (c >> 6 & 63));
      s += static_cast<char>(0x80 | (c & 63));
    } else {
      s += static_cast<char>(0xF0 | c >> 18);
      s += static_cast<char>(0x80 | (c >> 12 & 63));
      s += static_cast<char>(0x80 | (c >> 6 & 63));
      s += static_cast<char>(0x80 | (c & 63));
    }
  }

  // Checks one multi-byte character and moves past it.
  bool utf8_char() {
    const auto at = [&](int i) { return static_cast<unsigned char>(p_[i]); };
    const unsigned char c = at(0);
    int n = c >= 0xC2 && c <= 0xDF ? 2 : (c & 0xF0) == 0xE0 ? 3 : c >= 0xF0 && c <= 0xF4 ? 4 : 0;
    if (!n || end_ - p_ < n) return fail("not valid UTF-8");
    for (int i = 1; i < n; ++i)
      if ((at(i) & 0xC0) != 0x80) return fail("not valid UTF-8");
    const bool overlong = (c == 0xE0 && at(1) < 0xA0) || (c == 0xF0 && at(1) < 0x90);
    const bool surrogate = c == 0xED && at(1) > 0x9F;
    const bool too_large = c == 0xF4 && at(1) > 0x8F;
    if (overlong || surrogate || too_large) return fail("not valid UTF-8");
    p_ += n;
    return true;
  }

  bool string(std::string& out) {
    ++p_;  // the opening quote
    const char* run = p_;
    for (;;) {
      if (p_ == end_) return fail("the text ends inside a string");
      const unsigned char c = static_cast<unsigned char>(*p_);
      if (c == '"') {
        out.append(run, p_);
        ++p_;
        return true;
      }
      if (c < 0x20) return fail("control character in a string");
      if (c >= 0x80) {
        if (!utf8_char()) return false;
        continue;
      }
      if (c != '\\') {
        ++p_;
        continue;
      }
      out.append(run, p_);
      ++p_;
      if (p_ == end_) return fail("the text ends inside a string");
      switch (*p_++) {
        case '"': out += '"'; break;
        case '\\': out += '\\'; break;
        case '/': out += '/'; break;
        case 'b': out += '\b'; break;
        case 'f': out += '\f'; break;
        case 'n': out += '\n'; break;
        case 'r': out += '\r'; break;
        case 't': out += '\t'; break;
        case 'u': {
          uint32_t hi;
          if (!hex4(hi)) return false;
          if (hi >= 0xD800 && hi < 0xDC00 && end_ - p_ >= 6 && p_[0] == '\\' && p_[1] == 'u') {
            const char* back = p_;
            p_ += 2;
            uint32_t lo;
            if (!hex4(lo)) return false;
            if (lo >= 0xDC00 && lo < 0xE000) {
              put_utf8(out, 0x10000 + ((hi - 0xD800) << 10) + (lo - 0xDC00));
              break;
            }
            p_ = back;
          }
          // JavaScript strings may hold half a character. UTF-8 can't, so it becomes the replacement character.
          put_utf8(out, hi >= 0xD800 && hi < 0xE000 ? 0xFFFD : hi);
          break;
        }
        default: --p_; return fail("bad escape");
      }
      run = p_;
    }
  }

  const char* p_;
  const char* begin_;
  const char* end_;
  const char* what_ = "";
};

}  // namespace

Json Json::object() { return Json(Object{}); }

const Json* Json::find(std::string_view key) const {
  if (!is_object()) return nullptr;
  for (const auto& m : members())
    if (m.key == key) return &m.value;
  return nullptr;
}

Json* Json::find(std::string_view key) { return const_cast<Json*>(static_cast<const Json*>(this)->find(key)); }

std::string Json::text(std::string_view key, std::string_view fallback) const {
  const Json* v = find(key);
  return v && v->is_string() ? v->string() : std::string(fallback);
}

double Json::num(std::string_view key, double fallback) const {
  const Json* v = find(key);
  return v && v->is_number() ? v->number() : fallback;
}

bool Json::flag(std::string_view key, bool fallback) const {
  const Json* v = find(key);
  return v && v->is_bool() ? v->boolean() : fallback;
}

Json& Json::set(std::string_view key, Json value) {
  if (is_null()) *this = object();
  if (Json* old = find(key)) {
    *old = std::move(value);
  } else {
    members().push_back({std::string(key), std::move(value)});
  }
  return *this;
}

Json& Json::push(Json value) {
  if (is_null()) *this = array();
  items().push_back(std::move(value));
  return *this;
}

bool Json::operator==(const Json& other) const { return v_ == other.v_; }

bool parse_json(std::string_view text, Json& out, std::string* error) { return Parser(text).run(out, error); }

void append_json_string(std::string& out, std::string_view text) {
  out += '"';
  size_t run = 0;
  for (size_t i = 0; i < text.size(); ++i) {
    const unsigned char c = static_cast<unsigned char>(text[i]);
    if (c >= 0x20 && c != '"' && c != '\\') continue;
    out.append(text, run, i - run);
    run = i + 1;
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default: {
        char buf[8];
        std::snprintf(buf, sizeof buf, "\\u%04x", c);
        out += buf;
      }
    }
  }
  out.append(text, run, text.size() - run);
  out += '"';
}

void append_json(std::string& out, const Json& value) {
  if (value.is_null()) {
    out += "null";
  } else if (value.is_bool()) {
    out += value.boolean() ? "true" : "false";
  } else if (value.is_number()) {
    const double d = value.number();
    char buf[40];
    if (!std::isfinite(d)) {
      out += "null";  // what JSON.stringify does
    } else if (d == std::floor(d) && std::fabs(d) < 1e15) {
      // Whole numbers without an exponent, so that simple readers in the app cope with them.
      auto r = std::to_chars(buf, buf + sizeof buf, static_cast<int64_t>(d));
      out.append(buf, r.ptr);
    } else {
      auto r = std::to_chars(buf, buf + sizeof buf, d);
      out.append(buf, r.ptr);
    }
  } else if (value.is_string()) {
    append_json_string(out, value.string());
  } else if (value.is_array()) {
    out += '[';
    bool first = true;
    for (const auto& item : value.items()) {
      if (!first) out += ',';
      first = false;
      append_json(out, item);
    }
    out += ']';
  } else {
    out += '{';
    bool first = true;
    for (const auto& m : value.members()) {
      if (!first) out += ',';
      first = false;
      append_json_string(out, m.key);
      out += ':';
      append_json(out, m.value);
    }
    out += '}';
  }
}

std::string to_json(const Json& value) {
  std::string out;
  append_json(out, value);
  return out;
}

}  // namespace dia
