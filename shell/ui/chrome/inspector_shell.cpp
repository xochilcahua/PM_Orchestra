// SPDX-License-Identifier: GPL-3.0-or-later
#include <chrome/inspector_shell.h>

#include <tad/tokens.h>

#include <imgui.h>
#include <imgui_internal.h>

#include <string>

namespace pmo::ui::chrome {

namespace {

float shell_width(const Theme& theme, bool open) {
  const int w = open ? kTokens.space.inspector_width : kTokens.space.inspector_collapsed_strip;
  return float(w) * theme.scale();
}

void fill_rect(ImDrawList* dl, float x0, float y0, float x1, float y1, Color c) {
  if (x1 > x0 && y1 > y0) dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), to_u32(c));
}

void draw_focus_ring(ImDrawList* dl, const Rect& r, const Theme& theme) {
  const float s = theme.scale();
  const float off = 1.0f * s;
  const float t = 2.0f * s;
  const Color c = theme.colors().color.accent;
  fill_rect(dl, r.x0 - off - t, r.y0 - off - t, r.x1 + off + t, r.y0 - off, c);
  fill_rect(dl, r.x0 - off - t, r.y1 + off, r.x1 + off + t, r.y1 + off + t, c);
  fill_rect(dl, r.x0 - off - t, r.y0 - off, r.x0 - off, r.y1 + off, c);
  fill_rect(dl, r.x1 + off, r.y0 - off, r.x1 + off + t, r.y1 + off, c);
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

InspectorShellResult draw_inspector_shell(const char* id, const Rect& workspace, InspectorShellState& state,
                                          const Theme& theme, const FontSet& fonts,
                                          const InspectorContent& content) {
  (void)fonts;
  ImGuiIO& io = ImGui::GetIO();
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ColorTokens& c = theme.colors().color;
  const float s = theme.scale();
  const float border = kTokens.stroke.border * s;
  const std::string base(id == nullptr ? "inspector" : id);
  const Rect shell = inspector_shell_rect(workspace, state.open, state.behavior, s);
  const Rect handle = inspector_handle_rect(workspace, state.open, state.behavior, s);

  const float shadow_w = float(state.open ? kTokens.shadow.inspector_open_flat.width
                                          : kTokens.shadow.inspector_collapsed_flat.width) * s;
  const Rect shadow{shell.x0 - 1.0f * s - shadow_w, workspace.y0, shell.x0 - 1.0f * s, workspace.y1};
  pmo::gui::name_rect((base + "/shadow").c_str(), shadow);
  fill_rect(dl, shadow.x0, shadow.y0, shadow.x1, shadow.y1, c.shadow_offset);

  pmo::gui::name_rect(base.c_str(), shell);
  fill_rect(dl, shell.x0, shell.y0, shell.x1, shell.y1, c.panel);
  fill_rect(dl, shell.x0, shell.y0, shell.x0 + border, shell.y1, c.border);
  pmo::gui::name_rect((base + "/shell").c_str(), shell);

  if (state.open) {
    const Rect body{shell.x0 + border, shell.y0, shell.x1, shell.y1};
    pmo::gui::name_rect((base + "/body").c_str(), body);
    float scroll_y0 = body.y0;
    if (content.tabs_height > 0.0f) {
      const Rect tabs{body.x0, body.y0, body.x1, body.y0 + content.tabs_height * s};
      pmo::gui::name_rect((base + "/tabs").c_str(), tabs);
      fill_rect(dl, tabs.x0, tabs.y0, tabs.x1, tabs.y1, c.panel);
      if (content.draw_tabs) content.draw_tabs(tabs);
      const float hairline = kTokens.stroke.hairline * s;
      fill_rect(dl, tabs.x0, tabs.y1 - hairline, tabs.x1, tabs.y1, c.border_subtle);
      scroll_y0 = tabs.y1;
    }
    const Rect scroll{body.x0, scroll_y0, body.x1, body.y1};
    pmo::gui::name_rect((base + "/scroll").c_str(), scroll);
    if (content.draw_content) content.draw_content(scroll);
  }

  const Rect handle_shadow{handle.x0 - 2.0f * s, handle.y0 + 2.0f * s, handle.x1 - 2.0f * s, handle.y1 + 2.0f * s};
  fill_rect(dl, handle_shadow.x0, handle_shadow.y0, handle_shadow.x1, handle_shadow.y1, c.shadow_offset);
  pmo::gui::name_rect((base + "/handle").c_str(), handle);

  ImGui::PushID(id == nullptr ? "inspector" : id);
  ImGui::SetCursorScreenPos(ImVec2(handle.x0, handle.y0));
  const bool pressed = ImGui::InvisibleButton("##handle", ImVec2(handle.w(), handle.h()), ImGuiButtonFlags_EnableNav);
  const bool hovered = ImGui::IsItemHovered();
  const bool focused = ImGui::IsItemFocused();
  ImGui::PopID();

  fill_rect(dl, handle.x0, handle.y0, handle.x1, handle.y1, hovered ? c.surface_elevated : c.panel);
  fill_rect(dl, handle.x0, handle.y0, handle.x1, handle.y0 + border, c.border);
  fill_rect(dl, handle.x0, handle.y1 - border, handle.x1, handle.y1, c.border);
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
               state.open ? "Collapse Inspector (N)" : "Expand Inspector (N)", theme, fonts, viewport);

  InspectorShellResult result;
  result.handle_hovered = hovered;
  if (pressed) {
    state.open = !state.open;
    result.toggled = true;
  }
  return result;
}

}
