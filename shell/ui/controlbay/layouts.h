// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <patchbay/patch_editor.h>
#include <pmo/gui/ui.h>
#include <pmo/patch.h>
#include <tad/font.h>
#include <tad/format.h>
#include <tad/theme.h>
#include <tad/value_widgets.h>

#include <cstdint>
#include <string>
#include <vector>

namespace pmo::ui {

using gui::Rect;

enum class ControlBayLayoutKind { Empty, Minimal, Macro, Grid, Dense };

enum class ControlSizeMode { Base, Compact, Minimal };

struct ControlBayItemLayout {
  int slot = 0;
  uint32_t module = 0;
  std::string param;
  std::string label;
  std::string group;
  std::string slot_text;
  std::string draw_label;
  int label_rows = 1;
  ControlWidget widget = ControlWidget::Knob;
  bool choice = false;
  bool disabled = false;
  ControlSizeMode size = ControlSizeMode::Base;
  Rect cell;
  Rect widget_rect;
  Rect slot_rect;
  Rect label_rect;
  float label_max_width = 0.0f;
  float size_logical = 0.0f;
  ValueSpec spec;
  double to_display = 1.0;
  double to_engine = 1.0;
  std::vector<std::string> choices;
};

enum class ControlBayBoxKind { Group, Envelope, Lfo, DenseCard };

struct ControlBayBoxLayout {
  ControlBayBoxKind kind = ControlBayBoxKind::Group;
  Rect rect;
  Rect header;
  Rect body;
  Rect title_rect;
  Rect slot_rect;
  Rect upper;
  Rect sliders;
  std::string group;
  std::string title;
  std::string title_draw;
  float title_max_width = 0.0f;
  std::string slot_text;
  uint32_t module = 0;
  int slot = -1;
  std::vector<int> items;
  std::vector<int> upper_items;
  std::vector<int> slider_items;
  bool has_upper = false;
  bool has_sliders = false;
};

struct ControlBayMinimalColumn {
  std::string group;
  Rect rect;
  Rect heading;
  Rect title_rect;
  Rect controls;
  std::string title_draw;
  float title_max_width = 0.0f;
  std::vector<int> items;
};

struct ControlBayGlyphLayout {
  Rect cell;
  Rect glyph;
  Rect caption;
  std::string caption_text;
  std::vector<std::string> caption_lines;
};

struct ControlBayLayout {
  ControlBayLayoutKind kind = ControlBayLayoutKind::Empty;
  Rect stage;
  Rect root;
  Rect content;
  Rect deck;
  bool deck_boxed = true;
  float deck_height = 0.0f;
  Rect grid;
  Rect empty_block;
  Rect empty_glyph;
  Rect empty_message;
  Rect empty_message_primary;
  Rect empty_message_secondary;
  std::vector<std::string> empty_primary_lines;
  std::vector<std::string> empty_secondary_lines;
  std::vector<std::string> empty_lines;
  float empty_max_text_width = 0.0f;
  ControlBayGlyphLayout glyph;
  std::vector<ControlBayItemLayout> items;
  std::vector<ControlBayBoxLayout> boxes;
  std::vector<ControlBayMinimalColumn> minimal_columns;
  Rect envelope_box;
  bool has_envelope = false;
  uint32_t envelope_module = 0;
  std::vector<Rect> lfo_boxes;
  std::vector<uint32_t> lfo_modules;
  Rect scrollbar;
  Rect scrollbar_thumb;
  float content_height = 0.0f;
  bool scrollable = false;
  float max_scroll = 0.0f;
  bool inspector_open = true;
  bool media_small = false;
  float scale = 1.0f;
  float base_knob = 62.0f;
  float minimal_knob = 66.0f;
  float base_fader = 104.0f;
  float minimal_fader = 108.0f;
};

std::string control_slot_text(int slot);
ValueSpec control_value_spec(const ParamInfo& param, double& to_display, double& to_engine);
std::string control_bay_layout_kind_name(ControlBayLayoutKind kind);
ControlBayLayout compute_control_bay_layout(const PatchEditor& editor, const Rect& stage, const Rect& viewport,
                                            bool inspector_open, const Theme& theme, const FontSet& fonts);

}
