// SPDX-License-Identifier: GPL-3.0-or-later
#include <tad/theme.h>

#include <tad/font.h>

#include <imgui_node_editor.h>

#include <algorithm>
#include <cctype>
#include <cmath>

namespace pmo::ui {

namespace {

int hex_value(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

bool parse_hex6(std::string_view s, Color& out) {
  if (s.size() != 6) return false;
  for (char c : s)
    if (hex_value(c) < 0) return false;
  out.r = uint8_t(hex_value(s[0]) * 16 + hex_value(s[1]));
  out.g = uint8_t(hex_value(s[2]) * 16 + hex_value(s[3]));
  out.b = uint8_t(hex_value(s[4]) * 16 + hex_value(s[5]));
  out.a = 255;
  return true;
}

double linear_channel(uint8_t v) {
  const double c = double(v) / 255.0;
  return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
}

void set_color(ImGuiStyle& style, ImGuiCol col, Color c) { style.Colors[col] = to_vec4(c); }

}

ImU32 to_u32(Color c) { return IM_COL32(c.r, c.g, c.b, c.a); }

ImVec4 to_vec4(Color c) {
  return ImVec4(float(c.r) / 255.0f, float(c.g) / 255.0f, float(c.b) / 255.0f, float(c.a) / 255.0f);
}

std::string normalize_accent(std::string_view hex) {
  while (!hex.empty() && std::isspace(static_cast<unsigned char>(hex.front()))) hex.remove_prefix(1);
  while (!hex.empty() && std::isspace(static_cast<unsigned char>(hex.back()))) hex.remove_suffix(1);
  if (!hex.empty() && hex.front() == '#') hex.remove_prefix(1);
  Color c;
  if (!parse_hex6(hex, c)) return "#C93B2B";
  static const char kHex[] = "0123456789ABCDEF";
  std::string out = "#";
  out.push_back(kHex[c.r >> 4]);
  out.push_back(kHex[c.r & 15]);
  out.push_back(kHex[c.g >> 4]);
  out.push_back(kHex[c.g & 15]);
  out.push_back(kHex[c.b >> 4]);
  out.push_back(kHex[c.b & 15]);
  return out;
}

Color shift_brightness(Color c, int delta) {
  auto shift = [delta](uint8_t v) { return uint8_t(std::clamp(int(v) + delta, 0, 255)); };
  return {shift(c.r), shift(c.g), shift(c.b), c.a};
}

ResolvedColors resolve_colors(ThemeMode mode, std::string_view accent) {
  ResolvedColors out;
  const ColorTokens& base = kTokens.themes[mode == ThemeMode::Light ? 0 : 1].color;
  out.color = base;
  const Color a = parse_color(normalize_accent(accent));
  out.color.accent = a;
  out.color.accent_hover = shift_brightness(a, mode == ThemeMode::Light ? -22 : 22);
  out.color.destructive = a;
  out.color.link = a;
  out.color.slider_thumb = a;
  out.color.cable_selected = a;
  out.color.cable_invalid = base.status_error;
  return out;
}

double relative_luminance(Color c) {
  return 0.2126 * linear_channel(c.r) + 0.7152 * linear_channel(c.g) + 0.0722 * linear_channel(c.b);
}

double contrast_ratio(Color a, Color b) {
  const double la = relative_luminance(a);
  const double lb = relative_luminance(b);
  const double hi = std::max(la, lb);
  const double lo = std::min(la, lb);
  return (hi + 0.05) / (lo + 0.05);
}

Color readable_ink_on(Color background, ThemeMode mode) {
  const ColorTokens& base = kTokens.themes[mode == ThemeMode::Light ? 0 : 1].color;
  return contrast_ratio(base.ink, background) >= contrast_ratio(base.ink_inverted, background) ? base.ink
                                                                                            : base.ink_inverted;
}

Color strongest_ink_on(Color background) { return readable_ink_on(background, ThemeMode::Light); }

Theme::Theme() { colors_ = resolve_colors(mode_, accent_); }

void Theme::set_mode(ThemeMode mode) {
  mode_ = mode;
  colors_ = resolve_colors(mode_, accent_);
}

ThemeMode Theme::mode() const { return mode_; }

void Theme::set_accent(std::string_view hex) {
  accent_ = normalize_accent(hex);
  colors_ = resolve_colors(mode_, accent_);
}

const std::string& Theme::accent_hex() const { return accent_; }

int Theme::set_scale_percent(int percent) {
  const int clamped = std::clamp(percent, 75, 200);
  scale_ = float(clamped) / 100.0f;
  return clamped;
}

void Theme::set_zoomed_scale(float scale) { scale_ = std::clamp(scale, 0.1f, 8.0f); }

int Theme::scale_percent() const { return int(std::lround(scale_ * 100.0f)); }

float Theme::scale() const { return scale_; }

const ResolvedColors& Theme::colors() const { return colors_; }

float Theme::font_size(FontSize size) const {
  int v = kTokens.font.size.label;
  switch (size) {
    case FontSize::Micro: v = kTokens.font.size.micro; break;
    case FontSize::Label: v = kTokens.font.size.label; break;
    case FontSize::Body: v = kTokens.font.size.body; break;
    case FontSize::Nav: v = kTokens.font.size.nav; break;
    case FontSize::Title: v = kTokens.font.size.title; break;
    case FontSize::InfoTitle: v = kTokens.font.size.info_title; break;
  }
  return float(v) * scale();
}

int Theme::motion_ms(Motion motion) const {
  switch (motion) {
    case Motion::Hover: return kTokens.motion.hover_ms;
    case Motion::Value: return kTokens.motion.value_ms;
    case Motion::InspectorToggle: return kTokens.motion.inspector_toggle_ms;
  }
  return 0;
}

void Theme::apply(ImGuiStyle& style) const {
  const Tokens& t = kTokens;
  const float s = scale();
  const ColorTokens& c = colors_.color;
  style.FontSizeBase = float(t.font.size.label) * s;
  style.FontScaleMain = 1.0f;
  style.Alpha = 1.0f;
  style.DisabledAlpha = 1.0f;
  style.WindowPadding = ImVec2(float(t.space.m) * s, float(t.space.s) * s);
  style.WindowRounding = float(t.radius.box) * s;
  style.WindowBorderSize = t.stroke.border * s;
  style.WindowBorderHoverPadding = t.stroke.border * s;
  style.ChildRounding = float(t.radius.box) * s;
  style.ChildBorderSize = t.stroke.border * s;
  style.PopupRounding = float(t.radius.box) * s;
  style.PopupBorderSize = t.stroke.border * s;
  style.FramePadding = ImVec2(float(t.space.s) * s, float(t.space.xs) * s);
  style.FrameRounding = float(t.radius.control) * s;
  style.FrameBorderSize = t.stroke.border * s;
  style.ItemSpacing = ImVec2(float(t.space.s) * s, float(t.space.s) * s);
  style.ItemInnerSpacing = ImVec2(float(t.space.xs) * s, float(t.space.xs) * s);
  style.CellPadding = ImVec2(float(t.space.s) * s, float(t.space.xs) * s);
  style.IndentSpacing = float(t.space.l) * s;
  style.ColumnsMinSpacing = float(t.space.s) * s;
  style.ScrollbarSize = std::round(float(t.space.s) * s);
  style.ScrollbarRounding = float(t.radius.control) * s;
  style.ScrollbarPadding = t.stroke.border * s;
  style.GrabRounding = float(t.radius.control) * s;
  style.GrabMinSize = float(t.space.l) * s;
  style.ImageRounding = float(t.radius.box) * s;
  style.ImageBorderSize = t.stroke.border * s;
  style.TabRounding = float(t.radius.box) * s;
  style.TabBorderSize = t.stroke.border * s;
  style.TabBarBorderSize = t.stroke.border * s;
  style.MenuItemRounding = float(t.radius.box) * s;
  style.SelectableRounding = float(t.radius.box) * s;
  style.TreeLinesSize = t.stroke.hairline * s;
  style.TreeLinesRounding = float(t.radius.box) * s;
  style.SeparatorSize = t.stroke.hairline * s;
  style.SeparatorTextBorderSize = t.stroke.hairline * s;
  style.HoverStationaryDelay = float(t.motion.hover_ms) / 1000.0f;
  style.HoverDelayShort = float(t.motion.hover_ms) / 1000.0f;
  style.HoverDelayNormal = float(t.motion.value_ms) / 1000.0f;
  style.AntiAliasedLines = true;
  style.AntiAliasedLinesUseTex = false;
  style.AntiAliasedFill = true;

  set_color(style, ImGuiCol_Text, c.ink);
  set_color(style, ImGuiCol_TextDisabled, c.ink_muted);
  set_color(style, ImGuiCol_WindowBg, c.panel);
  set_color(style, ImGuiCol_ChildBg, c.bg);
  set_color(style, ImGuiCol_PopupBg, c.surface_elevated);
  set_color(style, ImGuiCol_Border, c.border);
  set_color(style, ImGuiCol_BorderShadow, c.shadow_offset);
  set_color(style, ImGuiCol_FrameBg, c.panel);
  set_color(style, ImGuiCol_FrameBgHovered, c.surface_elevated);
  set_color(style, ImGuiCol_FrameBgActive, c.surface_elevated);
  set_color(style, ImGuiCol_TitleBg, c.module_header_bg);
  set_color(style, ImGuiCol_TitleBgActive, c.module_header_bg);
  set_color(style, ImGuiCol_TitleBgCollapsed, c.module_header_bg);
  set_color(style, ImGuiCol_MenuBarBg, c.panel);
  set_color(style, ImGuiCol_ScrollbarBg, c.bg);
  set_color(style, ImGuiCol_ScrollbarGrab, c.border_subtle);
  set_color(style, ImGuiCol_ScrollbarGrabHovered, c.border);
  set_color(style, ImGuiCol_ScrollbarGrabActive, c.accent);
  set_color(style, ImGuiCol_CheckMark, c.accent);
  set_color(style, ImGuiCol_CheckboxSelectedBg, c.accent);
  set_color(style, ImGuiCol_SliderGrab, c.slider_thumb);
  set_color(style, ImGuiCol_SliderGrabActive, c.accent_hover);
  set_color(style, ImGuiCol_Button, c.button_secondary_bg);
  set_color(style, ImGuiCol_ButtonHovered, c.surface_elevated);
  set_color(style, ImGuiCol_ButtonActive, c.button_primary_bg);
  set_color(style, ImGuiCol_Header, c.module_header_bg);
  set_color(style, ImGuiCol_HeaderHovered, c.accent);
  set_color(style, ImGuiCol_HeaderActive, c.accent_hover);
  set_color(style, ImGuiCol_Separator, c.border_subtle);
  set_color(style, ImGuiCol_SeparatorHovered, c.accent);
  set_color(style, ImGuiCol_SeparatorActive, c.accent_hover);
  set_color(style, ImGuiCol_ResizeGrip, c.border_subtle);
  set_color(style, ImGuiCol_ResizeGripHovered, c.accent);
  set_color(style, ImGuiCol_ResizeGripActive, c.accent_hover);
  set_color(style, ImGuiCol_InputTextCursor, c.ink);
  set_color(style, ImGuiCol_Tab, c.panel);
  set_color(style, ImGuiCol_TabHovered, c.surface_elevated);
  set_color(style, ImGuiCol_TabSelected, c.module_header_bg);
  set_color(style, ImGuiCol_TabSelectedOverline, c.accent);
  set_color(style, ImGuiCol_TabDimmed, c.panel);
  set_color(style, ImGuiCol_TabDimmedSelected, c.surface_elevated);
  set_color(style, ImGuiCol_TabDimmedSelectedOverline, c.border_subtle);
  set_color(style, ImGuiCol_PlotLines, c.ink);
  set_color(style, ImGuiCol_PlotLinesHovered, c.accent);
  set_color(style, ImGuiCol_PlotHistogram, c.accent);
  set_color(style, ImGuiCol_PlotHistogramHovered, c.accent_hover);
  set_color(style, ImGuiCol_TableHeaderBg, c.module_header_bg);
  set_color(style, ImGuiCol_TableBorderStrong, c.border);
  set_color(style, ImGuiCol_TableBorderLight, c.border_subtle);
  set_color(style, ImGuiCol_TableRowBg, c.bg);
  set_color(style, ImGuiCol_TableRowBgAlt, c.panel);
  set_color(style, ImGuiCol_TextLink, c.link);
  set_color(style, ImGuiCol_TextSelectedBg, c.accent);
  set_color(style, ImGuiCol_TreeLines, c.border_subtle);
  set_color(style, ImGuiCol_DragDropTarget, c.accent);
  set_color(style, ImGuiCol_DragDropTargetBg, c.accent);
  set_color(style, ImGuiCol_UnsavedMarker, c.accent);
  set_color(style, ImGuiCol_NavCursor, c.accent);
  set_color(style, ImGuiCol_NavWindowingHighlight, c.accent_hover);
  set_color(style, ImGuiCol_NavWindowingDimBg, c.shadow_offset);
  set_color(style, ImGuiCol_ModalWindowDimBg, c.shadow_offset);
}

void Theme::apply(ax::NodeEditor::Style& style) const {
  const Tokens& t = kTokens;
  const float s = scale();
  const ColorTokens& c = colors_.color;
  style.NodePadding = ImVec4(float(t.space.module_padding) * s, float(t.space.module_padding) * s,
                            float(t.space.module_padding) * s, float(t.space.module_padding) * s);
  style.NodeRounding = float(t.radius.box) * s;
  style.NodeBorderWidth = t.stroke.border * s;
  style.HoveredNodeBorderWidth = t.stroke.selection_bracket * s;
  style.SelectedNodeBorderWidth = t.stroke.cable_selected * s;
  style.PinRounding = float(t.radius.port_audio) * s;
  style.PinBorderWidth = t.stroke.border * s;
  style.ScrollDuration = float(t.motion.inspector_toggle_ms) / 1000.0f;
  style.GroupRounding = float(t.radius.box) * s;
  style.GroupBorderWidth = t.stroke.hairline * s;
  style.Colors[ax::NodeEditor::StyleColor_Bg] = to_vec4(c.bg_canvas);
  style.Colors[ax::NodeEditor::StyleColor_Grid] = to_vec4(c.grid_line);
  style.Colors[ax::NodeEditor::StyleColor_NodeBg] = to_vec4(c.panel);
  style.Colors[ax::NodeEditor::StyleColor_NodeBorder] = to_vec4(c.border);
  style.Colors[ax::NodeEditor::StyleColor_HovNodeBorder] = to_vec4(c.accent);
  style.Colors[ax::NodeEditor::StyleColor_SelNodeBorder] = to_vec4(c.accent_hover);
  style.Colors[ax::NodeEditor::StyleColor_NodeSelRect] = to_vec4(c.accent);
  style.Colors[ax::NodeEditor::StyleColor_NodeSelRectBorder] = to_vec4(c.accent);
  style.Colors[ax::NodeEditor::StyleColor_HovLinkBorder] = to_vec4(c.accent);
  style.Colors[ax::NodeEditor::StyleColor_SelLinkBorder] = to_vec4(c.cable_selected);
  style.Colors[ax::NodeEditor::StyleColor_HighlightLinkBorder] = to_vec4(c.cable_selected);
  style.Colors[ax::NodeEditor::StyleColor_LinkSelRect] = to_vec4(c.accent);
  style.Colors[ax::NodeEditor::StyleColor_LinkSelRectBorder] = to_vec4(c.accent);
  style.Colors[ax::NodeEditor::StyleColor_PinRect] = to_vec4(c.ink);
  style.Colors[ax::NodeEditor::StyleColor_PinRectBorder] = to_vec4(c.border);
  style.Colors[ax::NodeEditor::StyleColor_Flow] = to_vec4(c.accent);
  style.Colors[ax::NodeEditor::StyleColor_FlowMarker] = to_vec4(c.accent);
  style.Colors[ax::NodeEditor::StyleColor_GroupBg] = to_vec4(c.surface_elevated);
  style.Colors[ax::NodeEditor::StyleColor_GroupBorder] = to_vec4(c.border_subtle);
}

void Theme::apply_to_context(const FontSet* fonts) const {
  ImGuiIO& io = ImGui::GetIO();
  apply(ImGui::GetStyle());
  if (fonts != nullptr && fonts->complete()) {
    io.FontDefault = fonts->mono;
    const float density = io.DisplayFramebufferScale.x > 0.0f ? io.DisplayFramebufferScale.x : 1.0f;
    for (ImFont* font : {fonts->ui, fonts->ui_bold, fonts->mono, fonts->mono_bold})
      font->CurrentRasterizerDensity = density;
  }
}

}
