// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <imgui.h>

namespace pmo::ui {

enum class FontRole { Ui, UiBold, Mono, MonoBold };

struct FontSet {
  ImFont* ui = nullptr;
  ImFont* ui_bold = nullptr;
  ImFont* mono = nullptr;
  ImFont* mono_bold = nullptr;

  ImFont* get(FontRole role) const;
  bool complete() const;
};

const char* tad_font_filename(FontRole role);
FontSet load_tad_fonts(ImGuiIO& io, bool replace_existing = false);

}
