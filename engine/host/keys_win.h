// What KeyboardEvent says about a key on Windows.
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cstdint>
#include <string>
#include <string_view>

namespace dia::engine {

// KeyboardEvent.code: the place on the keyboard, whatever is printed on it.
std::string_view key_code(LPARAM message);
// KeyboardEvent.key: what the key means with the modifiers held down now.
std::string key_name(WPARAM key, LPARAM message);
// DIA_MOD_*, held down now. AltGr counts as none, because it's how some characters are typed.
uint32_t held_modifiers();
// The same for a message of the mouse. It names Shift and Ctrl itself (`keys`: MK_*), and is right even if this window hasn't
// got the keyboard.
uint32_t mouse_modifiers(WPARAM keys);

}  // namespace dia::engine
