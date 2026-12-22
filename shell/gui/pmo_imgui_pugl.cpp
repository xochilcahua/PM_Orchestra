// SPDX-License-Identifier: GPL-3.0-or-later
#include "pmo_imgui_pugl.h"

#include <cstring>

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

}

void pugl_event_to_imgui(PuglView* view, const PuglEvent* event, ImGuiIO& io, float scale) {
  (void)view;
  if (event == nullptr) return;
  const float inv = scale > 0.0f ? 1.0f / scale : 1.0f;
  switch (event->type) {
    case PUGL_MOTION:
      io.AddMousePosEvent(float(event->motion.x * inv), float(event->motion.y * inv));
      break;
    case PUGL_POINTER_IN:
      io.AddMousePosEvent(float(event->crossing.x * inv), float(event->crossing.y * inv));
      break;
    case PUGL_POINTER_OUT:
      break;
    case PUGL_BUTTON_PRESS:
    case PUGL_BUTTON_RELEASE:
      io.AddMousePosEvent(float(event->button.x * inv), float(event->button.y * inv));
      io.AddMouseButtonEvent(int(event->button.button), event->type == PUGL_BUTTON_PRESS);
      break;
    case PUGL_SCROLL:
      io.AddMousePosEvent(float(event->scroll.x * inv), float(event->scroll.y * inv));
      io.AddMouseWheelEvent(float(event->scroll.dx), float(event->scroll.dy));
      break;
    case PUGL_FOCUS_IN:
      io.AddFocusEvent(true);
      break;
    case PUGL_FOCUS_OUT:
      io.AddFocusEvent(false);
      break;
    case PUGL_KEY_PRESS:
    case PUGL_KEY_RELEASE: {
      const ImGuiKey key = map_key(event->key.key);
      if (key != ImGuiKey_None) io.AddKeyEvent(key, event->type == PUGL_KEY_PRESS);
      break;
    }
    case PUGL_TEXT: {
      if (event->text.string[0] != '\0') io.AddInputCharactersUTF8(event->text.string);
      break;
    }
    default:
      break;
  }
}

}
