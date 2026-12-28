// SPDX-License-Identifier: GPL-3.0-or-later
#include <tad/scroll.h>

#include <tad/fill.h>

#include <tad/tokens.h>

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <string>

namespace pmo::ui {

float wheel_pixels() {
  if (ImGui::GetKeyOwner(ImGuiKey_MouseWheelY) != ImGuiKeyOwner_NoOwner) return 0.0f;
  return ImGui::GetIO().MouseWheel * kWheelLinePixels;
}

bool draw_scrollbar(const char* id, const gui::Rect& track, float view_height, float content_height, float max_scroll,
                    float& scroll, ScrollbarDrag& drag, const Theme& theme) {
  const float s = theme.scale();
  const float thumb_h = std::min(
      track.h(), std::max(20.0f * s, view_height * view_height / std::max(1.0f, content_height)));
  const float travel = std::max(0.0f, track.h() - thumb_h);
  auto thumb_top = [&] {
    return track.y0 + travel * (max_scroll > 0.0f ? std::clamp(scroll / max_scroll, 0.0f, 1.0f) : 0.0f);
  };

  const float before = scroll;
  ImGui::PushID(id);
  ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
  ImGui::SetCursorScreenPos(ImVec2(track.x0, track.y0));
  ImGui::InvisibleButton("##scrollbar", ImVec2(std::max(1.0f, track.w()), std::max(1.0f, track.h())));
  const bool hovered = ImGui::IsItemHovered();
  drag.active = ImGui::IsItemActive();
  const float mouse_y = ImGui::GetIO().MousePos.y;
  if (ImGui::IsItemActivated()) {
    const float top = thumb_top();
    const bool on_thumb = mouse_y >= top && mouse_y < top + thumb_h;
    drag.grab = on_thumb ? mouse_y - top : thumb_h * 0.5f;
  }
  ImGui::PopItemFlag();
  ImGui::PopID();
  if (drag.active && travel > 0.0f)
    scroll = std::clamp((mouse_y - drag.grab - track.y0) / travel, 0.0f, 1.0f) * max_scroll;

  const ColorTokens& c = theme.colors().color;
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float density = ImGui::GetIO().DisplayFramebufferScale.x;
  gui::Rect bar = track;
  const gui::Rect thumb{track.x0, thumb_top(), track.x1, thumb_top() + thumb_h};
  gui::Rect grip = thumb;
  fill::snap_span(bar.x0, bar.x1, density);
  fill::snap_span(bar.y0, bar.y1, density);
  fill::snap_span(grip.x0, grip.x1, density);
  fill::snap_span(grip.y0, grip.y1, density);
  pmo::gui::name_rect(id, track);
  pmo::gui::name_rect((std::string(id) + "/thumb").c_str(), thumb);
  fill::rect(dl, bar.x0, bar.y0, bar.x1, bar.y1, c.bg);
  fill::rect(dl, grip.x0, grip.y0, grip.x1, grip.y1, hovered || drag.active ? c.ink_muted : c.border_subtle);
  fill::outline(dl, grip, c.border, kTokens.stroke.border * s);
  return scroll != before;
}

}
