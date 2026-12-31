#include "keys_win.h"

#include "../include/dia_engine.h"

namespace dia::engine {

namespace {

// By scan code, as the UI Events standard lists them.
constexpr std::string_view kPlain[] = {
    "", "Escape", "Digit1", "Digit2", "Digit3", "Digit4", "Digit5", "Digit6", "Digit7", "Digit8", "Digit9", "Digit0", "Minus", "Equal", "Backspace", "Tab",
    "KeyQ", "KeyW", "KeyE", "KeyR", "KeyT", "KeyY", "KeyU", "KeyI", "KeyO", "KeyP", "BracketLeft", "BracketRight", "Enter", "ControlLeft", "KeyA", "KeyS",
    "KeyD", "KeyF", "KeyG", "KeyH", "KeyJ", "KeyK", "KeyL", "Semicolon", "Quote", "Backquote", "ShiftLeft", "Backslash", "KeyZ", "KeyX", "KeyC", "KeyV",
    "KeyB", "KeyN", "KeyM", "Comma", "Period", "Slash", "ShiftRight", "NumpadMultiply", "AltLeft", "Space", "CapsLock", "F1", "F2", "F3", "F4", "F5",
    "F6", "F7", "F8", "F9", "F10", "Pause", "ScrollLock", "Numpad7", "Numpad8", "Numpad9", "NumpadSubtract", "Numpad4", "Numpad5", "Numpad6", "NumpadAdd", "Numpad1",
    "Numpad2", "Numpad3", "Numpad0", "NumpadDecimal", "", "", "IntlBackslash", "F11", "F12", "NumpadEqual", "", "", "", "", "", "",
    "", "", "", "", "F13", "F14", "F15", "F16", "F17", "F18", "F19", "F20", "F21", "F22", "F23", "",
    "KanaMode", "", "", "IntlRo", "", "", "F24", "", "", "Convert", "", "NonConvert", "", "IntlYen", "NumpadComma", ""};

std::string_view extended(unsigned scan) {
  switch (scan) {
    case 0x10: return "MediaTrackPrevious";
    case 0x19: return "MediaTrackNext";
    case 0x1C: return "NumpadEnter";
    case 0x1D: return "ControlRight";
    case 0x20: return "AudioVolumeMute";
    case 0x22: return "MediaPlayPause";
    case 0x24: return "MediaStop";
    case 0x2E: return "AudioVolumeDown";
    case 0x30: return "AudioVolumeUp";
    case 0x32: return "BrowserHome";
    case 0x35: return "NumpadDivide";
    case 0x37: return "PrintScreen";
    case 0x38: return "AltRight";
    case 0x45: return "NumLock";
    case 0x46: return "Pause";
    case 0x47: return "Home";
    case 0x48: return "ArrowUp";
    case 0x49: return "PageUp";
    case 0x4B: return "ArrowLeft";
    case 0x4D: return "ArrowRight";
    case 0x4F: return "End";
    case 0x50: return "ArrowDown";
    case 0x51: return "PageDown";
    case 0x52: return "Insert";
    case 0x53: return "Delete";
    case 0x5B: return "MetaLeft";
    case 0x5C: return "MetaRight";
    case 0x5D: return "ContextMenu";
    case 0x65: return "BrowserSearch";
    case 0x66: return "BrowserFavorites";
    case 0x67: return "BrowserRefresh";
    case 0x68: return "BrowserStop";
    case 0x69: return "BrowserForward";
    case 0x6A: return "BrowserBack";
    default: return "";
  }
}

std::string_view named(WPARAM key) {
  switch (key) {
    case VK_BACK: return "Backspace";
    case VK_TAB: return "Tab";
    case VK_CLEAR: return "Clear";
    case VK_RETURN: return "Enter";
    case VK_SHIFT: return "Shift";
    case VK_CONTROL: return "Control";
    case VK_MENU: return "Alt";
    case VK_PAUSE: return "Pause";
    case VK_CAPITAL: return "CapsLock";
    case VK_ESCAPE: return "Escape";
    case VK_SPACE: return " ";
    case VK_PRIOR: return "PageUp";
    case VK_NEXT: return "PageDown";
    case VK_END: return "End";
    case VK_HOME: return "Home";
    case VK_LEFT: return "ArrowLeft";
    case VK_UP: return "ArrowUp";
    case VK_RIGHT: return "ArrowRight";
    case VK_DOWN: return "ArrowDown";
    case VK_SNAPSHOT: return "PrintScreen";
    case VK_INSERT: return "Insert";
    case VK_DELETE: return "Delete";
    case VK_LWIN: case VK_RWIN: return "Meta";
    case VK_APPS: return "ContextMenu";
    case VK_NUMLOCK: return "NumLock";
    case VK_SCROLL: return "ScrollLock";
    case VK_BROWSER_BACK: return "BrowserBack";
    case VK_BROWSER_FORWARD: return "BrowserForward";
    case VK_VOLUME_MUTE: return "AudioVolumeMute";
    case VK_VOLUME_DOWN: return "AudioVolumeDown";
    case VK_VOLUME_UP: return "AudioVolumeUp";
    case VK_MEDIA_NEXT_TRACK: return "MediaTrackNext";
    case VK_MEDIA_PREV_TRACK: return "MediaTrackPrevious";
    case VK_MEDIA_STOP: return "MediaStop";
    case VK_MEDIA_PLAY_PAUSE: return "MediaPlayPause";
    case VK_PROCESSKEY: return "Process";
    default: return "";
  }
}

bool down(int key) { return GetKeyState(key) < 0; }

// Windows reports AltGr as the left Ctrl key together with the right Alt key.
bool alt_gr() { return down(VK_RMENU) && down(VK_LCONTROL); }

}  // namespace

std::string_view key_code(LPARAM message) {
  const unsigned scan = unsigned(message >> 16) & 0xFF;
  if (message & (1 << 24)) return extended(scan);
  return scan < std::size(kPlain) ? kPlain[scan] : std::string_view();
}

std::string key_name(WPARAM key, LPARAM message) {
  if (const std::string_view name = named(key); !name.empty()) return key == VK_MENU && alt_gr() ? "AltGraph" : std::string(name);
  if (key >= VK_F1 && key <= VK_F24) return "F" + std::to_string(key - VK_F1 + 1);
  BYTE state[256];
  if (!GetKeyboardState(state)) return "Unidentified";
  // Ctrl+A is "a", not the control character it would type. Ctrl together with Alt can be AltGr.
  if (!alt_gr()) state[VK_CONTROL] = state[VK_LCONTROL] = state[VK_RCONTROL] = state[VK_MENU] = state[VK_LMENU] = state[VK_RMENU] = 0;
  wchar_t typed[8];
  // Flag 4: a dead key that was pressed before stays pending for the real WM_CHAR.
  const int n = ToUnicodeEx(UINT(key), UINT(message >> 16) & 0xFF, state, typed, 8, 4, GetKeyboardLayout(0));
  if (n < 0) return "Dead";
  if (n == 0) return "Unidentified";
  char utf8[32];
  return {utf8, size_t(WideCharToMultiByte(CP_UTF8, 0, typed, n, utf8, sizeof utf8, nullptr, nullptr))};
}

uint32_t held_modifiers() {
  uint32_t mods = 0;
  if (down(VK_SHIFT)) mods |= DIA_MOD_SHIFT;
  if (down(VK_LWIN) || down(VK_RWIN)) mods |= DIA_MOD_META;
  if (alt_gr()) return mods;
  if (down(VK_CONTROL)) mods |= DIA_MOD_CTRL;
  if (down(VK_MENU)) mods |= DIA_MOD_ALT;
  return mods;
}

uint32_t mouse_modifiers(WPARAM keys) {
  uint32_t mods = held_modifiers() & ~uint32_t(DIA_MOD_SHIFT | DIA_MOD_CTRL);
  if (keys & MK_SHIFT) mods |= DIA_MOD_SHIFT;
  if (keys & MK_CONTROL && !alt_gr()) mods |= DIA_MOD_CTRL;
  return mods;
}

}  // namespace dia::engine
