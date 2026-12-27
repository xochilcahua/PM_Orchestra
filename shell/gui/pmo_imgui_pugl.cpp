// SPDX-License-Identifier: GPL-3.0-or-later
#include "pmo_imgui_pugl.h"

#include <cfloat>

namespace pmo::gui {

namespace {

ImGuiKey map_key(uint32_t key) {
  if (key >= 'a' && key <= 'z') return ImGuiKey(int(ImGuiKey_A) + int(key - 'a'));
  if (key >= 'A' && key <= 'Z') return ImGuiKey(int(ImGuiKey_A) + int(key - 'A'));
  if (key >= '0' && key <= '9') return ImGuiKey(int(ImGuiKey_0) + int(key - '0'));
  switch (key) {
    case PUGL_KEY_BACKSPACE: return ImGuiKey_Backspace;
    case PUGL_KEY_TAB: return ImGuiKey_Tab;
    case PUGL_KEY_ENTER: return ImGuiKey_Enter;
    case PUGL_KEY_ESCAPE: return ImGuiKey_Escape;
    case PUGL_KEY_DELETE: return ImGuiKey_Delete;
    case PUGL_KEY_SPACE: return ImGuiKey_Space;
    case PUGL_KEY_HOME: return ImGuiKey_Home;
    case PUGL_KEY_END: return ImGuiKey_End;
    case PUGL_KEY_PAGE_UP: return ImGuiKey_PageUp;
    case PUGL_KEY_PAGE_DOWN: return ImGuiKey_PageDown;
    case PUGL_KEY_INSERT: return ImGuiKey_Insert;
    case PUGL_KEY_LEFT: return ImGuiKey_LeftArrow;
    case PUGL_KEY_RIGHT: return ImGuiKey_RightArrow;
    case PUGL_KEY_UP: return ImGuiKey_UpArrow;
    case PUGL_KEY_DOWN: return ImGuiKey_DownArrow;
    case PUGL_KEY_F1: return ImGuiKey_F1;
    case PUGL_KEY_F2: return ImGuiKey_F2;
    case PUGL_KEY_F3: return ImGuiKey_F3;
    case PUGL_KEY_F4: return ImGuiKey_F4;
    case PUGL_KEY_F5: return ImGuiKey_F5;
    case PUGL_KEY_F6: return ImGuiKey_F6;
    case PUGL_KEY_F7: return ImGuiKey_F7;
    case PUGL_KEY_F8: return ImGuiKey_F8;
    case PUGL_KEY_F9: return ImGuiKey_F9;
    case PUGL_KEY_F10: return ImGuiKey_F10;
    case PUGL_KEY_F11: return ImGuiKey_F11;
    case PUGL_KEY_F12: return ImGuiKey_F12;
    case PUGL_KEY_SHIFT_L: return ImGuiKey_LeftShift;
    case PUGL_KEY_SHIFT_R: return ImGuiKey_RightShift;
    case PUGL_KEY_CTRL_L: return ImGuiKey_LeftCtrl;
    case PUGL_KEY_CTRL_R: return ImGuiKey_RightCtrl;
    case PUGL_KEY_ALT_L: return ImGuiKey_LeftAlt;
    case PUGL_KEY_ALT_R: return ImGuiKey_RightAlt;
    case PUGL_KEY_SUPER_L: return ImGuiKey_LeftSuper;
    case PUGL_KEY_SUPER_R: return ImGuiKey_RightSuper;
    case PUGL_KEY_PAD_ENTER: return ImGuiKey_KeypadEnter;
    case ',': return ImGuiKey_Comma;
    case '.': return ImGuiKey_Period;
    case '-': return ImGuiKey_Minus;
    case '+': return ImGuiKey_Equal;
    case '[': return ImGuiKey_LeftBracket;
    case ']': return ImGuiKey_RightBracket;
    case '\\': return ImGuiKey_Backslash;
    case ';': return ImGuiKey_Semicolon;
    case '\'': return ImGuiKey_Apostrophe;
    case '`': return ImGuiKey_GraveAccent;
    case '/': return ImGuiKey_Slash;
    default: return ImGuiKey_None;
  }
}

constexpr bool kMac =
#if defined(__APPLE__)
    true;
#else
    false;
#endif

void set_mods(ImGuiIO& io, uint32_t mods) {
  io.AddKeyEvent(ImGuiMod_Ctrl, (mods & PUGL_MOD_CTRL) != 0);
  io.AddKeyEvent(ImGuiMod_Shift, (mods & PUGL_MOD_SHIFT) != 0);
  io.AddKeyEvent(ImGuiMod_Alt, (mods & PUGL_MOD_ALT) != 0);
  io.AddKeyEvent(ImGuiMod_Super, (mods & PUGL_MOD_SUPER) != 0);
}

uint32_t mod_of_key(uint32_t key) {
  switch (key) {
    case PUGL_KEY_CTRL_L:
    case PUGL_KEY_CTRL_R: return PUGL_MOD_CTRL;
    case PUGL_KEY_SHIFT_L:
    case PUGL_KEY_SHIFT_R: return PUGL_MOD_SHIFT;
    case PUGL_KEY_ALT_L:
    case PUGL_KEY_ALT_R: return PUGL_MOD_ALT;
    case PUGL_KEY_SUPER_L:
    case PUGL_KEY_SUPER_R: return PUGL_MOD_SUPER;
    default: return 0;
  }
}

int imgui_button(uint32_t button) { return button < uint32_t(ImGuiMouseButton_COUNT) ? int(button) : -1; }

bool inside(const ImGuiIO& io, float x, float y) {
  return x >= 0.0f && y >= 0.0f && x < io.DisplaySize.x && y < io.DisplaySize.y;
}

void set_position(ImGuiIO& io, double x, double y, float scale) {
  const float inv = scale > 0.0f ? 1.0f / scale : 1.0f;
  io.AddMousePosEvent(float(x) * inv, float(y) * inv);
}

void clear_position(ImGuiIO& io) { io.AddMousePosEvent(-FLT_MAX, -FLT_MAX); }

}

void ImGuiPuglInput::release_keys(ImGuiIO& io) {
  for (const auto& [code, key] : held_keys) io.AddKeyEvent(key, false);
  held_keys.clear();
}

void ImGuiPuglInput::press_chord(ImGuiIO& io, uint32_t mods, ImGuiKey key) {
  release_keys(io);
  set_mods(io, mods);
  io.AddKeyEvent(key, true);
  io.AddKeyEvent(key, false);
  set_mods(io, 0);
}

void ImGuiPuglInput::key_event(const PuglKeyEvent& event, ImGuiIO& io) {
  const bool press = event.type == PUGL_KEY_PRESS;
  if (const uint32_t mod = mod_of_key(event.key)) {
    if (kMac && press && mod == PUGL_MOD_SUPER) release_keys(io);
    if (kMac && !press && mod == PUGL_MOD_SUPER) seen_presses.clear();
    set_mods(io, press ? (event.state | mod) : (event.state & ~mod));
    io.AddKeyEvent(map_key(event.key), press);
    return;
  }
  set_mods(io, event.state);
  if (!press) {
    seen_presses.erase(event.keycode);
    const auto held = held_keys.find(event.keycode);
    if (held == held_keys.end()) return;
    io.AddKeyEvent(held->second, false);
    held_keys.erase(held);
    return;
  }
  seen_presses.insert(event.keycode);
  const ImGuiKey key = map_key(event.key);
  if (const auto held = held_keys.find(event.keycode); held != held_keys.end() && held->second != key) {
    io.AddKeyEvent(held->second, false);
    held_keys.erase(held);
  }
  if (key == ImGuiKey_None) return;
  io.AddKeyEvent(key, true);
  if (kMac && (event.state & PUGL_MOD_SUPER) != 0) io.AddKeyEvent(key, false);
  else held_keys[event.keycode] = key;
}

void ImGuiPuglInput::button_event(const PuglButtonEvent& event, ImGuiIO& io, float scale) {
  const int button = imgui_button(event.button);
  if (button < 0) return;
  const bool press = event.type == PUGL_BUTTON_PRESS;
  set_mods(io, event.state);
  set_position(io, event.x, event.y, scale);
  io.AddMouseButtonEvent(button, press);
  const uint32_t bit = 1u << uint32_t(button);
  held_buttons = press ? held_buttons | bit : held_buttons & ~bit;
  if (held_buttons == 0 && !inside(io, float(event.x) / scale, float(event.y) / scale)) clear_position(io);
}

void ImGuiPuglInput::handle(const PuglEvent& event, ImGuiIO& io, float scale, bool repeat) {
  const bool types = event.type == PUGL_KEY_PRESS || event.type == PUGL_TEXT;
  if (repeat && types && !seen_presses.contains(event.type == PUGL_TEXT ? event.text.keycode : event.key.keycode)) return;
  switch (event.type) {
    case PUGL_MOTION:
      set_mods(io, event.motion.state);
      set_position(io, event.motion.x, event.motion.y, scale);
      break;
    case PUGL_POINTER_IN:
      set_mods(io, event.crossing.state);
      set_position(io, event.crossing.x, event.crossing.y, scale);
      break;
    case PUGL_POINTER_OUT:
      if (held_buttons == 0) clear_position(io);
      break;
    case PUGL_BUTTON_PRESS:
    case PUGL_BUTTON_RELEASE:
      button_event(event.button, io, scale);
      break;
    case PUGL_SCROLL:
      set_mods(io, event.scroll.state);
      set_position(io, event.scroll.x, event.scroll.y, scale);
      io.AddMouseWheelEvent(float(-event.scroll.dx), float(event.scroll.dy));
      break;
    case PUGL_FOCUS_IN:
      io.AddFocusEvent(true);
      break;
    case PUGL_FOCUS_OUT:
      held_keys.clear();
      seen_presses.clear();
      held_buttons = 0;
      set_mods(io, 0);
      io.AddFocusEvent(false);
      break;
    case PUGL_KEY_PRESS:
    case PUGL_KEY_RELEASE:
      key_event(event.key, io);
      break;
    case PUGL_TEXT:
      if (event.text.string[0] != '\0' && (event.text.state & PUGL_MOD_SUPER) == 0)
        io.AddInputCharactersUTF8(event.text.string);
      break;
    default:
      break;
  }
}

}
