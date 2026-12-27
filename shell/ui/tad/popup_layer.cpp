// SPDX-License-Identifier: GPL-3.0-or-later
#include <tad/popup_layer.h>

#include <tad/popups.h>

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <string>

namespace pmo::ui {

PopupLayer::PopupLayer(const char* id, const gui::Rect& area, PopupKeys keys) {
  mark_popup_open();
  ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove |
                           ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollWithMouse |
                           ImGuiWindowFlags_NoFocusOnAppearing;
  if (keys == PopupKeys::StayWithOpener) flags |= ImGuiWindowFlags_NoNav;
  ImGui::SetNextWindowPos(ImVec2(area.x0, area.y0));
  ImGui::SetNextWindowSize(ImVec2(std::max(1.0f, area.w()), std::max(1.0f, area.h())));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(1.0f, 1.0f));
  ImGui::Begin(("##pmo_popup/" + std::string(id)).c_str(), nullptr, flags);
  ImGui::PopStyleVar(3);
  bring_window_to_front();
  if (keys == PopupKeys::Take && ImGui::IsWindowAppearing()) ImGui::SetWindowFocus();
  ImGui::SetKeyOwner(ImGuiKey_MouseWheelY, ImGui::GetID("wheel"));
  draw_list_ = ImGui::GetWindowDrawList();
  const ImVec2 all = ImGui::GetIO().DisplaySize;
  ImGui::PushClipRect(ImVec2(0.0f, 0.0f), all, false);
}

PopupLayer::~PopupLayer() {
  ImGui::PopClipRect();
  ImGui::End();
}

void bring_window_to_front() { ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow()); }

void drop_focus() {
  ImGuiContext& g = *ImGui::GetCurrentContext();
  ImGui::ClearActiveID();
  for (ImGuiWindow* window : g.Windows) window->NavLastIds[0] = 0;
  g.NavId = 0;
  g.NavInitRequest = false;
  ImGui::SetNavCursorVisible(false);
}

}
