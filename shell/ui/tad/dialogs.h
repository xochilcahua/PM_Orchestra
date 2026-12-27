// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/gui/ui.h>
#include <tad/opening_input.h>
#include <tad/font.h>
#include <tad/theme.h>

#include <string>
#include <string_view>
#include <vector>

namespace pmo::ui {

using gui::Rect;

struct DialogSpec {
  std::string title = "CONFIRM";
  std::string message;
  std::string cancel_label = "CANCEL";
  std::string confirm_label = "CONFIRM";
  std::string discard_label;
  bool danger = false;
};

struct DialogState {
  bool open = false;
  bool request_focus = false;
  OpeningInput opening;
};

enum class DialogResult { None, Cancel, Confirm, Discard };

void open_dialog(DialogState& state);
void close_dialog(DialogState& state);
DialogResult draw_dialog(const char* id, DialogState& state, const DialogSpec& spec, const Theme& theme,
                         const FontSet& fonts, const Rect& viewport);

struct FolderDialogState {
  bool open = false;
  bool request_focus = false;
  OpeningInput opening;
  bool invalid = false;
  std::string path;
};

struct FolderDialogResult {
  DialogResult result = DialogResult::None;
  std::string path;
};

void open_folder_dialog(FolderDialogState& state, std::string_view current_path);
void close_folder_dialog(FolderDialogState& state);
FolderDialogResult draw_folder_dialog(const char* id, FolderDialogState& state, const Theme& theme,
                                      const FontSet& fonts, const Rect& viewport);

struct AddModuleItem {
  std::string id;
  std::string title;
  std::string group;
  std::string icon;
};

struct AddModuleModalState {
  bool open = false;
  bool request_focus = false;
  OpeningInput opening;
  std::string search;
  int active = 0;
  float scroll = 0.0f;
  float x = 0.0f;
  float y = 0.0f;
};

void open_add_module_modal(AddModuleModalState& state, float x, float y);
void close_add_module_modal(AddModuleModalState& state);
std::string draw_add_module_modal(const char* id, AddModuleModalState& state, const std::vector<AddModuleItem>& items,
                                  const Theme& theme, const FontSet& fonts, const Rect& viewport);

}
