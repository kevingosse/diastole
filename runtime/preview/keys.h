// Turns DOM key names into what the browser needs to replay a key press.
#pragma once

#include <string>
#include <string_view>

#include "../src/core/json.h"

namespace dia::preview {

// DevTools' numbering.
enum Modifier : int { kAlt = 1, kControl = 2, kMeta = 4, kShift = 8 };

struct Key {
  int virtual_key = 0;  // Windows' number for it, 0 if there is none
  std::string code;     // the physical key on a US keyboard, like "KeyA"
  std::string text;     // what it types without modifiers held down, if anything
  int modifier = 0;     // set for the modifier keys themselves
};

// `key` is the DOM's KeyboardEvent.key: "a", "Enter", "ArrowLeft"...
Key find_key(std::string_view key);

// Accepts ["ctrl", "shift"], "ctrl+shift" or DevTools' number.
int parse_modifiers(const Json* mods);

}  // namespace dia::preview
