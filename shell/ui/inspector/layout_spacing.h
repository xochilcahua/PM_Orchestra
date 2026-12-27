// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <patchbay/commands.h>
#include <patchbay/history.h>
#include <patchbay/patch_editor.h>
#include <patchbay/patchbay.h>
#include <tad/font.h>
#include <tad/theme.h>
#include <tad/value_widgets.h>

#include <cstdint>
#include <vector>

namespace pmo::ui {

class LayoutSpacing {
 public:
  LayoutSpacing(PatchEditor& editor, PatchHistory& history, PatchCommands& commands, PatchBay& bay)
      : editor_(editor), history_(history), commands_(commands), bay_(bay) {}

  float height(const Theme& theme) const;
  void draw(const gui::Rect& rect, int& percent, const Theme& theme, const FontSet& fonts);
  bool holds_input() const { return slider_.dragging || slider_.editing; }
  void stop();
  void after_frame(bool mouse_held);
  bool take_change();

 private:
  void begin(int percent);
  void apply(int& percent, int wanted);
  void close();
  void cancel(int& percent);
  bool layout_changed_elsewhere() const;

  PatchEditor& editor_;
  PatchHistory& history_;
  PatchCommands& commands_;
  PatchBay& bay_;
  ValueWidgetState slider_;
  std::vector<ModulePlace> places_before_;
  uint64_t layout_seen_ = 0;
  uint32_t active_id_ = 0;
  int percent_before_ = 50;
  bool open_ = false;
  bool drawn_ = false;
  bool moved_ = false;
  bool changed_ = false;
};

}
