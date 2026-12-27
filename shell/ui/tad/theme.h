// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <tad/tokens.h>

#include <imgui.h>

#include <string>
#include <string_view>

inline bool operator==(const ImVec4& a, const ImVec4& b) {
  return a.x == b.x && a.y == b.y && a.z == b.z && a.w == b.w;
}

namespace ax::NodeEditor {
struct Style;
}

namespace pmo::ui {

struct FontSet;

struct ResolvedColors {
  ColorTokens color;
};

enum class FontSize { Micro, Label, Body, Nav, Title, InfoTitle };
enum class Motion { Hover, Value, InspectorToggle };

std::string normalize_accent(std::string_view hex);
Color shift_brightness(Color c, int delta);
ResolvedColors resolve_colors(ThemeMode mode, std::string_view accent);
double relative_luminance(Color c);
double contrast_ratio(Color a, Color b);
Color readable_ink_on(Color background, ThemeMode mode);
Color strongest_ink_on(Color background);
ImU32 to_u32(Color c);
ImVec4 to_vec4(Color c);

class Theme {
 public:
  Theme();

  void set_mode(ThemeMode mode);
  ThemeMode mode() const;

  void set_accent(std::string_view hex);
  const std::string& accent_hex() const;

  int set_scale_percent(int percent);
  void set_zoomed_scale(float scale);
  int scale_percent() const;
  float scale() const;

  const ResolvedColors& colors() const;
  float font_size(FontSize size) const;
  int motion_ms(Motion motion) const;

  void apply(ImGuiStyle& style) const;
  void apply(ax::NodeEditor::Style& style) const;
  void apply_to_context(const FontSet* fonts = nullptr) const;

 private:
  ThemeMode mode_ = ThemeMode::Light;
  std::string accent_ = "#C93B2B";
  float scale_ = 1.0f;
  ResolvedColors colors_;
};

}
