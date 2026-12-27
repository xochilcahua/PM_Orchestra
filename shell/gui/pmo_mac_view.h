// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <functional>
#include <string>

namespace pmo::gui {

enum class MacCommand { New, Open, Save, SaveAs, Undo, Redo, Cut, Copy, Paste, Duplicate, SelectAll };

struct MacViewCallbacks {
  std::function<void()> tick;
  std::function<void()> screen_changed;
  std::function<void(float x, float y, float factor)> pinch;
  std::function<void(MacCommand)> command;
  std::function<void()> before_leaving;
  std::function<bool()> edits_text;
};

struct MacView;

MacView* mac_view_create(uintptr_t parent, uint32_t width, uint32_t height, MacViewCallbacks callbacks);
void mac_view_stop(MacView* view);
void mac_view_destroy(MacView* view);
uintptr_t mac_view_native(const MacView* view);
void mac_stop_notifications(uintptr_t view);
void mac_view_embed(MacView* view, uintptr_t child);
void mac_view_start_timer(MacView* view, double seconds);
void mac_view_set_size(MacView* view, uint32_t width, uint32_t height);
void mac_view_get_size(const MacView* view, uint32_t* width, uint32_t* height);
void mac_view_set_hidden(MacView* view, bool hidden);
void mac_view_refresh_surface(MacView* view);
void mac_view_own_window(MacView* view, uint32_t min_width, uint32_t min_height);
bool mac_view_full_screen(const MacView* view);
bool mac_view_exceeds_parent(const MacView* view);
void mac_screen_limit(uint32_t* width, uint32_t* height);
bool mac_key_repeats();
bool mac_tracks_menu_or_window();
std::string mac_clipboard_text();
void mac_set_clipboard_text(const char* text);

}
