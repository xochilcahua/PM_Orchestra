// SPDX-License-Identifier: GPL-3.0-or-later
#include <tad/text_field.h>

#include <tad/fill.h>
#include <tad/shadow.h>
#include <tad/tokens.h>

#include <imgui_internal.h>

#include <algorithm>
#include <cfloat>

namespace pmo::ui {

namespace {

class FieldStyle {
 public:
  FieldStyle(const char* id, const gui::Rect& rect, bool one_line, const Theme& theme, const FontSet& fonts) {
    const ColorTokens& c = theme.colors().color;
    const float s = theme.scale();
    const float size = theme.font_size(FontSize::Label);
    const float text_h = fonts.mono->CalcTextSizeA(size, FLT_MAX, 0.0f, "Ag").y;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    draw_shadow(dl, rect, kTokens.shadow.element_flat, theme);
    fill::push_input_frame(id, rect, c.panel, c.surface_elevated);
    fill::outline(dl, rect, c.border, kTokens.stroke.border * s);
    ImGui::PushFont(fonts.mono, size);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,
                        ImVec2(7.0f * s, one_line ? std::max(1.0f, (rect.h() - text_h) * 0.5f) : 6.0f * s));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_Text, to_vec4(c.ink));
    ImGui::PushStyleColor(ImGuiCol_TextSelectedBg, to_vec4(c.accent));
    ImGui::PushStyleColor(ImGuiCol_TextDisabled, to_vec4(c.ink_muted));
    ImGui::SetCursorScreenPos(ImVec2(rect.x0, rect.y0));
    ImGui::SetNextItemWidth(rect.w());
  }
  ~FieldStyle() {
    ImGui::PopStyleColor(6);
    ImGui::PopStyleVar(2);
    ImGui::PopFont();
  }
  FieldStyle(const FieldStyle&) = delete;
  FieldStyle& operator=(const FieldStyle&) = delete;
};

int resize(ImGuiInputTextCallbackData* data) {
  if (data->EventFlag != ImGuiInputTextFlags_CallbackResize) return 0;
  auto* text = static_cast<std::string*>(data->UserData);
  text->resize(size_t(data->BufTextLen));
  data->Buf = text->data();
  return 0;
}

}

bool draw_text_field(const char* name, const gui::Rect& rect, char* text, size_t size, const char* hint,
                     const Theme& theme, const FontSet& fonts) {
  const std::string id = std::string("##") + name;
  const FieldStyle style(id.c_str(), rect, true, theme, fonts);
  const bool changed = ImGui::InputTextWithHint(id.c_str(), hint, text, size, ImGuiInputTextFlags_AutoSelectAll);
  pmo::gui::name_rect(name, rect);
  return changed;
}

bool draw_text_field(const char* name, const gui::Rect& rect, std::string& text, const char* hint, const Theme& theme,
                     const FontSet& fonts) {
  const std::string id = std::string("##") + name;
  const FieldStyle style(id.c_str(), rect, true, theme, fonts);
  const bool changed =
      ImGui::InputTextWithHint(id.c_str(), hint, text.data(), text.capacity() + 1,
                               ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_CallbackResize, resize, &text);
  pmo::gui::name_rect(name, rect);
  return changed;
}

bool draw_text_area(const char* name, const gui::Rect& rect, std::string& text, const Theme& theme,
                    const FontSet& fonts) {
  const std::string id = std::string("##") + name;
  const FieldStyle style(id.c_str(), rect, false, theme, fonts);
  const bool changed = ImGui::InputTextMultiline(id.c_str(), text.data(), text.capacity() + 1,
                                                 ImVec2(rect.w(), rect.h()),
                                                 ImGuiInputTextFlags_WordWrap | ImGuiInputTextFlags_CallbackResize,
                                                 resize, &text);
  pmo::gui::name_rect(name, rect);
  return changed;
}

bool text_field_entered() {
  return ImGui::IsItemDeactivatedAfterEdit() &&
         (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false));
}

}
