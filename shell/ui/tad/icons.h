// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <imgui.h>
#include <pmo/gui/ui.h>

#include <string_view>
#include <vector>

namespace pmo::ui {

enum class IconCategory { Modules, Filter, Lfo, Ui };

struct IconEntry {
  IconCategory category = IconCategory::Modules;
  const char* name = nullptr;
  int index = 0;
};

class IconAtlas {
 public:
  static const IconAtlas& instance();

  int count() const;
  int count(IconCategory category) const;
  const IconEntry* find(IconCategory category, std::string_view name) const;
  const IconEntry* find(std::string_view category, std::string_view name) const;
  const std::vector<IconEntry>& entries() const;

  int cell_size(int density) const;
  int atlas_width(int density) const;
  int atlas_height(int density) const;
  const std::vector<unsigned char>& alpha(int density) const;
  pmo::gui::Rect entry_rect(const IconEntry& entry, int density) const;

  bool draw(ImDrawList* draw_list, IconCategory category, std::string_view name, ImVec2 pos, float size, ImU32 color,
            float density_hint = 1.0f) const;
};

}
