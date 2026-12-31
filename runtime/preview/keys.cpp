#include "keys.h"

#include <algorithm>

namespace dia::preview {

namespace {

struct Named {
  std::string_view key;
  int virtual_key;
  std::string_view code;
  std::string_view text;
  int modifier;
};

constexpr Named kNamed[] = {
    {"Enter", 13, "Enter", "\r", 0},
    {"Tab", 9, "Tab", "", 0},
    {"Backspace", 8, "Backspace", "", 0},
    {"Delete", 46, "Delete", "", 0},
    {"Escape", 27, "Escape", "", 0},
    {"ArrowLeft", 37, "ArrowLeft", "", 0},
    {"ArrowUp", 38, "ArrowUp", "", 0},
    {"ArrowRight", 39, "ArrowRight", "", 0},
    {"ArrowDown", 40, "ArrowDown", "", 0},
    {"Home", 36, "Home", "", 0},
    {"End", 35, "End", "", 0},
    {"PageUp", 33, "PageUp", "", 0},
    {"PageDown", 34, "PageDown", "", 0},
    {"Insert", 45, "Insert", "", 0},
    {"Shift", 16, "ShiftLeft", "", kShift},
    {"Control", 17, "ControlLeft", "", kControl},
    {"Alt", 18, "AltLeft", "", kAlt},
    {"Meta", 91, "MetaLeft", "", kMeta},
    {"CapsLock", 20, "CapsLock", "", 0},
    {"ContextMenu", 93, "ContextMenu", "", 0},
    {" ", 32, "Space", " ", 0},
};

struct Printable {
  char plain, shifted;
  int virtual_key;
  std::string_view code;
};

constexpr Printable kPrintable[] = {
    {'1', '!', '1', "Digit1"},       {'2', '@', '2', "Digit2"},        {'3', '#', '3', "Digit3"},
    {'4', '$', '4', "Digit4"},       {'5', '%', '5', "Digit5"},        {'6', '^', '6', "Digit6"},
    {'7', '&', '7', "Digit7"},       {'8', '*', '8', "Digit8"},        {'9', '(', '9', "Digit9"},
    {'0', ')', '0', "Digit0"},       {';', ':', 0xBA, "Semicolon"},    {'=', '+', 0xBB, "Equal"},
    {',', '<', 0xBC, "Comma"},       {'-', '_', 0xBD, "Minus"},        {'.', '>', 0xBE, "Period"},
    {'/', '?', 0xBF, "Slash"},       {'`', '~', 0xC0, "Backquote"},    {'[', '{', 0xDB, "BracketLeft"},
    {'\\', '|', 0xDC, "Backslash"},  {']', '}', 0xDD, "BracketRight"}, {'\'', '"', 0xDE, "Quote"},
};

int modifier_from_name(std::string name) {
  std::transform(name.begin(), name.end(), name.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
  if (name == "ctrl" || name == "control") return kControl;
  if (name == "shift") return kShift;
  if (name == "alt") return kAlt;
  if (name == "meta" || name == "cmd" || name == "win") return kMeta;
  return 0;
}

}  // namespace

Key find_key(std::string_view key) {
  for (const auto& k : kNamed)
    if (k.key == key) return {k.virtual_key, std::string(k.code), std::string(k.text), k.modifier};
  if (key.size() >= 2 && key[0] == 'F' && key.size() <= 3 &&
      std::all_of(key.begin() + 1, key.end(), [](char c) { return c >= '0' && c <= '9'; })) {
    const int n = std::stoi(std::string(key.substr(1)));
    if (n >= 1 && n <= 24) return {111 + n, std::string(key), "", 0};
  }
  if (key.size() == 1) {
    const char c = key[0];
    const char upper = c >= 'a' && c <= 'z' ? static_cast<char>(c - 32) : c;
    if (upper >= 'A' && upper <= 'Z') return {upper, std::string("Key") + upper, std::string(key), 0};
    for (const auto& p : kPrintable)
      if (p.plain == c || p.shifted == c) return {p.virtual_key, std::string(p.code), std::string(key), 0};
  }
  // A character that isn't on a US keyboard still types itself. A name we don't know does nothing.
  const bool one_character = !key.empty() && (static_cast<unsigned char>(key[0]) >= 0x80);
  return {0, "", one_character ? std::string(key) : "", 0};
}

int parse_modifiers(const Json* mods) {
  if (!mods) return 0;
  if (mods->is_number()) return static_cast<int>(mods->number()) & 15;
  int bits = 0;
  if (mods->is_array()) {
    for (const Json& m : mods->items())
      if (m.is_string()) bits |= modifier_from_name(m.string());
  } else if (mods->is_string()) {
    std::string name;
    for (const char c : mods->string() + "+") {
      if (c == '+' || c == ' ' || c == ',') {
        bits |= modifier_from_name(name);
        name.clear();
      } else {
        name += c;
      }
    }
  }
  return bits;
}

}  // namespace dia::preview
