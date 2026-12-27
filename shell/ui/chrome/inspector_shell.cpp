// SPDX-License-Identifier: GPL-3.0-or-later
#include <chrome/inspector_shell.h>

#include <tad/focus.h>
#include <tad/shadow.h>
#include <tad/tokens.h>
#include <tad/fill.h>

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <string>

namespace pmo::ui::chrome {

namespace {

FlatShadow panel_drop(bool open) {
  const InspectorShadow& t = open ? kTokens.shadow.inspector_open_flat : kTokens.shadow.inspector_collapsed_flat;
  return {t.dx, t.dy, t.blur};
}

constexpr float kFocusRing = 3.0f;

void fill_rect(ImDrawList* dl, float x0, float y0, float x1, float y1, Color c) {
  fill::rect(dl, x0, y0, x1, y1, c);
}

}

Rect inspector_shell_rect(const Rect& workspace, bool open, InspectorBehavior, float scale) {
  const float w = float(open ? kTokens.space.inspector_width : kTokens.space.inspector_collapsed_strip) * scale;
  return {workspace.x1 - w, workspace.y0, workspace.x1, workspace.y1};
}

Rect inspector_stage_rect(const Rect& workspace, bool open, InspectorBehavior behavior, float scale) {
  if (behavior != InspectorBehavior::Reflow) return workspace;
  const float w = float(open ? kTokens.space.inspector_width : kTokens.space.inspector_collapsed_strip) * scale;
  return {workspace.x0, workspace.y0, workspace.x1 - w, workspace.y1};
}

Rect inspector_handle_rect(const Rect& workspace, bool open, InspectorBehavior, float scale) {
  const float w = float(open ? kTokens.space.inspector_width : kTokens.space.inspector_collapsed_strip) * scale;
  const float x1 = workspace.x1 - w;
  const float handle_w = 22.0f * scale;
  const float handle_h = 28.0f * scale;
  const float y0 = workspace.y0 + (workspace.h() - handle_h) * 0.5f;
  return {x1 - handle_w, y0, x1, y0 + handle_h};
}

Rect uncovered_stage_rect(const Rect& workspace, bool open, InspectorBehavior behavior, float scale) {
  const Rect handle = inspector_handle_rect(workspace, open, behavior, scale);
  const float x1 = std::max(workspace.x0, shadow_rect(handle, kTokens.shadow.element_flat, scale).x0);
  return {workspace.x0, workspace.y0, x1, workspace.y1};
}

Rect inspector_panel_window_rect(const Rect& workspace, bool open, InspectorBehavior behavior, float scale) {
  return inspector_shell_rect(workspace, open, behavior, scale);
}

Rect inspector_handle_window_rect(const Rect& workspace, bool open, InspectorBehavior behavior, float scale) {
  const Rect handle = inspector_handle_rect(workspace, open, behavior, scale);
  const float ring = kFocusRing * scale;
  return {std::max(workspace.x0, handle.x0 - ring), std::max(workspace.y0, handle.y0 - ring), handle.x1 + ring,
          std::min(workspace.y1, handle.y1 + ring)};
}

void draw_inspector_panel(const char* id, const Rect& workspace, const InspectorShellState& state, const Theme& theme,
                          const InspectorContent& content) {
  ImGuiIO& io = ImGui::GetIO();
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ColorTokens& c = theme.colors().color;
  const float s = theme.scale();
  const float border = kTokens.stroke.border * s;
  const std::string base(id == nullptr ? "inspector" : id);
  const Rect shell = inspector_shell_rect(workspace, state.open, state.behavior, s);
  const Rect handle = inspector_handle_rect(workspace, state.open, state.behavior, s);

  const Rect cast = shadow_rect(shell, panel_drop(state.open), s);
  const Rect shadow{cast.x0, cast.y0, shell.x0, workspace.y1};
  const Rect handle_cast = shadow_rect(handle, kTokens.shadow.element_flat, s);
  pmo::gui::name_rect((base + "/shadow").c_str(), shadow);
  dl->PushClipRect(ImVec2(workspace.x0, workspace.y0), ImVec2(workspace.x1, workspace.y1), false);
  fill_rect(dl, shadow.x0, shadow.y0, shadow.x1, handle.y0, c.shadow_offset);
  fill_rect(dl, handle_cast.x1, handle.y1, shadow.x1, handle_cast.y1, c.shadow_offset);
  fill_rect(dl, shadow.x0, handle_cast.y1, shadow.x1, shadow.y1, c.shadow_offset);
  dl->PopClipRect();

  pmo::gui::name_rect(base.c_str(), shell);
  fill_rect(dl, shell.x0, shell.y0, shell.x1, shell.y1, c.panel);
  fill_rect(dl, shell.x0, shell.y0, shell.x0 + border, handle.y0 + border, c.border);
  fill_rect(dl, shell.x0, handle.y1 - border, shell.x0 + border, shell.y1, c.border);
  pmo::gui::name_rect((base + "/shell").c_str(), shell);

  if (state.open) {
    const Rect body{shell.x0 + border, shell.y0, shell.x1, shell.y1};
    pmo::gui::name_rect((base + "/body").c_str(), body);
    float scroll_y0 = body.y0;
    if (content.tabs_height > 0.0f) {
      const Rect tabs{body.x0, body.y0, body.x1, body.y0 + content.tabs_height};
      pmo::gui::name_rect((base + "/tabs").c_str(), tabs);
      fill_rect(dl, tabs.x0, tabs.y0, tabs.x1, tabs.y1, c.panel);
      if (content.draw_tabs) content.draw_tabs(tabs);
      fill::bottom_line(dl, tabs, c.border_subtle, kTokens.stroke.hairline * s);
      scroll_y0 = tabs.y1;
    }
    const Rect scroll{body.x0, scroll_y0, body.x1, body.y1};
    pmo::gui::name_rect((base + "/scroll").c_str(), scroll);
    if (content.draw_content) content.draw_content(scroll);
  }
}

InspectorShellResult draw_inspector_handle(const char* id, const Rect& workspace, InspectorShellState& state,
                                           const Theme& theme, const FontSet& fonts) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ColorTokens& c = theme.colors().color;
  const float s = theme.scale();
  const float border = kTokens.stroke.border * s;
  const std::string base(id == nullptr ? "inspector" : id);
  const Rect handle = inspector_handle_rect(workspace, state.open, state.behavior, s);
  draw_shadow(dl, handle, kTokens.shadow.element_flat, theme);
  pmo::gui::name_rect((base + "/handle").c_str(), handle);

  ImGui::PushID(id == nullptr ? "inspector" : id);
  ImGui::SetCursorScreenPos(ImVec2(handle.x0, handle.y0));
  const bool pressed = ImGui::InvisibleButton("##handle", ImVec2(handle.w(), handle.h()), ImGuiButtonFlags_EnableNav);
  const bool hovered = ImGui::IsItemHovered();
  const bool focused = keyboard_focused();
  ImGui::PopID();

  fill_rect(dl, handle.x0, handle.y0, handle.x1, handle.y1, hovered ? c.surface_elevated : c.panel);
  fill_rect(dl, handle.x0, handle.y0, handle.x1, handle.y0 + border, c.border);
  fill::bottom_line(dl, handle, c.border, border);
  fill_rect(dl, handle.x0, handle.y0 + border, handle.x0 + border, handle.y1 - border, c.border);
  const float ox = handle.cx() - 4.0f * s;
  const float oy = handle.cy() - 5.0f * s;
  auto pt = [&](float x, float y) { return ImVec2(ox + x * s, oy + y * s); };
  if (state.open)
    dl->AddTriangleFilled(pt(1, 1), pt(7, 5), pt(1, 9), to_u32(c.ink));
  else
    dl->AddTriangleFilled(pt(7, 1), pt(1, 5), pt(7, 9), to_u32(c.ink));
  if (focused) draw_focus_ring(dl, handle, theme);
  const std::string tooltip_id = base + "/handle_tooltip";
  const Rect viewport{0.0f, 0.0f, ImGui::GetIO().DisplaySize.x, ImGui::GetIO().DisplaySize.y};
  draw_tooltip(tooltip_id.c_str(), state.tooltip, handle,
               state.open ? "Collapse Inspector (P)" : "Expand Inspector (P)", theme, fonts, viewport);

  InspectorShellResult result;
  result.handle_hovered = hovered;
  if (pressed) {
    state.open = !state.open;
    result.toggled = true;
  }
  return result;
}

InspectorShellResult draw_inspector_shell(const char* id, const Rect& workspace, InspectorShellState& state,
                                          const Theme& theme, const FontSet& fonts, const InspectorContent& content) {
  draw_inspector_panel(id, workspace, state, theme, content);
  return draw_inspector_handle(id, workspace, state, theme, fonts);
}

}
