// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <imgui_internal.h>
#include <pmo/gui/ui.h>
#include <tad/color_picker.h>
#include <tad/dialogs.h>
#include <tad/font.h>
#include <tad/glyph.h>
#include <tad/popups.h>
#include <tad/tables.h>
#include <tad/theme.h>

#include <string>
#include <vector>

namespace t2btest {

enum class GalleryPage { Popups = 0, Dialogs = 1, Tables = 2 };

struct GalleryState {
  pmo::ui::Theme theme;
  pmo::ui::FontSet fonts;
  bool fonts_loaded = false;
  GalleryPage page = GalleryPage::Popups;

  int button_clicks = 0;
  bool check_unchecked = false;
  bool check_checked = true;
  bool check_disabled = false;
  int switcher_main = 1;
  int switcher_disabled = 0;
  int stepper_number = 8;
  int stepper_choice = 1;
  int stepper_disabled = 3;
  int stepper_invalid = 8;
  int switcher_compact = 0;
  pmo::ui::StepperState stepper_number_state;
  pmo::ui::StepperState stepper_choice_state;
  pmo::ui::StepperState stepper_disabled_state;
  pmo::ui::StepperState stepper_invalid_state;
  int dropdown_closed = 1;
  int dropdown_disabled = 0;
  int dropdown_open = 3;
  int dropdown_twenty = 8;
  int dropdown_icons = 2;
  pmo::ui::DropdownState dropdown_closed_state;
  pmo::ui::DropdownState dropdown_disabled_state;
  pmo::ui::DropdownState dropdown_open_state;
  pmo::ui::DropdownState dropdown_twenty_state;
  pmo::ui::DropdownState dropdown_icons_state;

  pmo::ui::ContextMenuState context;
  pmo::ui::TooltipState tooltip;
  pmo::ui::TooltipState tooltip_edge;
  pmo::ui::ColorPickerState color;

  pmo::ui::DialogState dialog;
  pmo::ui::DialogSpec dialog_spec;
  pmo::ui::DialogState dialog_long;
  pmo::ui::DialogSpec dialog_long_spec;
  pmo::ui::FolderDialogState folder;
  pmo::ui::FolderDialogState folder_invalid;
  pmo::ui::AddModuleModalState modal;
  pmo::ui::AddModuleModalState modal_empty;
  std::vector<pmo::ui::AddModuleItem> add_items;

  pmo::ui::TableData table;
  pmo::ui::TableEditCallback table_edit;
  pmo::ui::TableState table_state;
  pmo::ui::TableData table_invalid;
  pmo::ui::TableEditCallback table_invalid_edit;
  pmo::ui::TableState table_invalid_state;
  pmo::ui::TableData table_scroll;
  pmo::ui::TableEditCallback table_scroll_edit;
  pmo::ui::TableState table_scroll_state;

  pmo::ui::GlyphParseResult parsed;
};

const std::vector<std::string>& gallery_swatches();
void init_gallery(GalleryState& state, GalleryPage page);
void draw_gallery(GalleryState& state, int width, int height);

}
