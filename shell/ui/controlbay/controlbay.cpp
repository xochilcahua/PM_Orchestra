// SPDX-License-Identifier: GPL-3.0-or-later
#include <controlbay/controlbay.h>

#include <imgui.h>
#include <pmo/gui/ui.h>

#include <algorithm>
#include <cstdlib>
#include <string>
#include <vector>

namespace pmo::ui {

using pmo::gui::name_item;

void ControlBay::draw(float x, float y, float w, float h) {
  ImGui::SetNextWindowPos(ImVec2(x, y));
  ImGui::SetNextWindowSize(ImVec2(w, h));
  constexpr ImGuiWindowFlags kFlags = ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove |
                                      ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoNav |
                                      ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoFocusOnAppearing;
  if (ImGui::Begin("Control Bay", nullptr, kFlags)) {
    std::vector<int> slots;
    for (const auto& e : ed_.patch().exposed) slots.push_back(e.slot);
    std::sort(slots.begin(), slots.end());
    for (int slot : slots) {
      const ExposedControl* e = ed_.exposed_in_slot(slot);
      if (!e) continue;
      const std::string n = std::to_string(slot);
      ImGui::PushID(slot);
      char label[64];
      std::snprintf(label, sizeof label, "%s", e->label.c_str());
      ImGui::SetNextItemWidth(w - 90.0f);
      if (ImGui::InputText("##label", label, sizeof label,
                           ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll))
        ed_.set_label(slot, label);
      name_item(("controlbay/label/" + n).c_str());
      ImGui::SameLine();
      char sl[8];
      std::snprintf(sl, sizeof sl, "%d", slot);
      ImGui::SetNextItemWidth(36.0f);
      if (ImGui::InputText("##slot", sl, sizeof sl,
                           ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll |
                               ImGuiInputTextFlags_CharsDecimal))
        ed_.set_slot(slot, std::atoi(sl));
      name_item(("controlbay/slot/" + n).c_str());
      float s = ed_.slot_value(ed_.exposed_in_slot(slot) ? slot : std::atoi(sl)).value_or(0.0f);
      ImGui::SetNextItemWidth(w - 24.0f);
      const int cur = ed_.exposed_in_slot(slot) ? slot : std::atoi(sl);
      if (ImGui::SliderFloat("##s", &s, 0.0f, 1.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp)) ed_.set_slot_value(cur, s);
      name_item(("controlbay/slider/" + n).c_str());
      ImGui::Spacing();
      ImGui::PopID();
    }
  }
  ImGui::End();
}

}
