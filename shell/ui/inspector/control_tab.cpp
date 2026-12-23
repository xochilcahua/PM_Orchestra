// SPDX-License-Identifier: GPL-3.0-or-later
#include <inspector/control_tab.h>

#include <inspector/inspector.h>
#include <tad/tokens.h>

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace pmo::ui {

namespace {

constexpr float kRowPadY = 5.0f;
constexpr float kKeyWidth = 88.0f;
constexpr float kColGap = 8.0f;
constexpr float kBlockGap = 12.0f;

float line_h(float size) { return size * 1.35f; }

float compact_height(const Theme& theme) {
  const float s = theme.scale();
  return line_h(theme.font_size(FontSize::Micro)) + 8.0f * s + 2.0f * kTokens.stroke.border * s;
}

float input_height(const Theme& theme) {
  const float s = theme.scale();
  return line_h(theme.font_size(FontSize::Label)) + 10.0f * s + 2.0f * kTokens.stroke.border * s;
}

std::string trimmed_upper(std::string_view text) {
  size_t a = 0;
  size_t b = text.size();
  while (a < b && (text[a] == ' ' || text[a] == '\t' || text[a] == '\n' || text[a] == '\r')) ++a;
  while (b > a && (text[b - 1] == ' ' || text[b - 1] == '\t' || text[b - 1] == '\n' || text[b - 1] == '\r')) --b;
  return inspector_upper(text.substr(a, b - a));
}

std::vector<std::string> widget_options(const ParamInfo* param) {
  if (param != nullptr && param->unit == Unit::Choice) return {"DROPDOWN", "SWITCHER"};
  return {"DOT-RING KNOB", "HAIRLINE FADER", "TICK SLIDER"};
}

int widget_index(const ParamInfo* param, ControlWidget widget) {
  if (param != nullptr && param->unit == Unit::Choice) return widget == ControlWidget::Switcher ? 1 : 0;
  switch (widget) {
    case ControlWidget::Knob: return 0;
    case ControlWidget::VerticalSlider: return 1;
    case ControlWidget::TickSlider: return 2;
    default: return 0;
  }
}

ControlWidget widget_from_index(const ParamInfo* param, int index) {
  if (param != nullptr && param->unit == Unit::Choice)
    return index == 1 ? ControlWidget::Switcher : ControlWidget::Dropdown;
  switch (index) {
    case 1: return ControlWidget::VerticalSlider;
    case 2: return ControlWidget::TickSlider;
    default: return ControlWidget::Knob;
  }
}

void draw_text_input(const char* id, const gui::Rect& rect, TextFieldState& field, const std::string& current,
                     const Theme& theme, const FontSet& fonts, const std::function<void(std::string_view)>& on_commit) {
  const ColorTokens& c = theme.colors().color;
  const float s = theme.scale();
  const float border = kTokens.stroke.border * s;
  const float label = theme.font_size(FontSize::Label);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  if (!field.active) {
    field.escape = false;
    std::snprintf(field.buffer, sizeof(field.buffer), "%s", current.c_str());
  }
  inspector_fill_rect(dl, rect.x0 + 2.0f * s, rect.y0 + 2.0f * s, rect.x1 + 2.0f * s, rect.y1 + 2.0f * s,
                      c.shadow_offset);
  const float font_h = fonts.mono->CalcTextSizeA(label, FLT_MAX, 0.0f, "Ag").y;
  const float pad_y = std::max(0.0f, (rect.h() - font_h) * 0.5f - border);
  const ImVec2 save = ImGui::GetCursorScreenPos();
  ImGui::PushID(id);
  ImGui::PushFont(fonts.mono, label);
  ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(7.0f * s, pad_y));
  ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 0.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, border);
  ImGui::PushStyleColor(ImGuiCol_FrameBg, to_vec4(c.panel));
  ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, to_vec4(c.surface_elevated));
  ImGui::PushStyleColor(ImGuiCol_FrameBgActive, to_vec4(c.surface_elevated));
  ImGui::PushStyleColor(ImGuiCol_Border, to_vec4(c.border));
  ImGui::PushStyleColor(ImGuiCol_Text, to_vec4(c.ink));
  ImGui::PushStyleColor(ImGuiCol_TextSelectedBg, to_vec4(c.accent));
  ImGui::SetCursorScreenPos(ImVec2(rect.x0, rect.y0));
  ImGui::SetNextItemWidth(rect.w());
  const bool enter = ImGui::InputText("##input", field.buffer, sizeof(field.buffer),
                                      ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
  const bool active = ImGui::IsItemActive();
  const bool focused = ImGui::IsItemFocused();
  const bool deactivated = ImGui::IsItemDeactivated();
  const bool escape = ImGui::IsKeyPressed(ImGuiKey_Escape) && (active || deactivated || focused);
  pmo::gui::name_rect(id, rect);
  if (active || focused) pmo::gui::name_rect((std::string(id) + "/input").c_str(), rect);
  ImGui::PopStyleColor(6);
  ImGui::PopStyleVar(3);
  ImGui::PopFont();
  ImGui::PopID();
  ImGui::SetCursorScreenPos(save);
  if (active || focused) inspector_outline(dl, rect, c.accent, border);
  if (escape) {
    field.active = false;
    field.escape = true;
    return;
  }
  if (enter || deactivated) {
    on_commit(std::string(field.buffer));
    field.active = false;
    return;
  }
  field.active = active;
}

}

std::string control_slot_label(int slot) {
  char buf[32];
  std::snprintf(buf, sizeof buf, "%02d / 63", slot);
  return buf;
}

std::string control_heading_text(const ExposedControl& control) {
  return "CONTROL: " + inspector_upper(control.label);
}

std::string control_source_text(const PatchEditor& editor, const ExposedControl& control) {
  return inspector_upper(module_effective_label(editor, control.module)) + "." + inspector_upper(control.param);
}

std::string control_range_text(const PatchEditor& editor, const ExposedControl& control) {
  const ParamInfo* param = editor.param_info(control.module, control.param);
  if (param == nullptr) return "0 \xE2\x80\x93 1";
  return format_param_value(*param, param->min) + " \xE2\x80\x93 " + format_param_value(*param, param->max);
}

std::string control_default_text(const PatchEditor& editor, const ExposedControl& control) {
  const ParamInfo* param = editor.param_info(control.module, control.param);
  if (param == nullptr) return "0.50";
  return format_param_value(*param, param->def);
}

float draw_control_tab(const char* id, float x, float y, float width, const gui::Rect& clip, PatchEditor& editor,
                       InspectorState& state, ControlTabState& tab_state, const InspectorHooks& hooks,
                       const Theme& theme, const FontSet& fonts, const gui::Rect& viewport) {
  (void)id;
  const float s = theme.scale();
  const float border = kTokens.stroke.border * s;
  const float gap = kBlockGap * s;
  const float micro = theme.font_size(FontSize::Micro);
  const float label = theme.font_size(FontSize::Label);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const Patch& patch = editor.patch();
  int index = -1;
  for (size_t i = 0; i < patch.exposed.size(); ++i)
    if (patch.exposed[i].slot == state.selected_control_slot) {
      index = int(i);
      break;
    }
  if (index < 0 && !patch.exposed.empty()) index = 0;
  if (index < 0) {
    const char* note = "No Exposed Controls. Expose a Parameter in the Patch Bay to edit it here.";
    const float nh = inspector_note_height(theme, fonts, note, width);
    const gui::Rect nr{x, y, x + width, y + nh};
    if (inspector_visible(nr, clip)) inspector_draw_note("inspector/control_empty", nr, note, theme, fonts);
    return nh;
  }
  const ExposedControl control = patch.exposed[size_t(index)];
  const uint32_t module = control.module;
  const std::string param = control.param;
  const int slot = control.slot;
  const std::string heading_text = control_heading_text(control);
  const std::string source_text = control_source_text(editor, control);
  const std::string range_text = control_range_text(editor, control);
  const std::string default_text = control_default_text(editor, control);
  const ExposedDefaults defaults = exposed_defaults(editor, control);
  const ParamInfo* param_info = editor.param_info(module, param);

  float cursor = y;
  bool first = true;
  auto add_gap = [&]() {
    if (!first) cursor += gap;
    first = false;
  };

  add_gap();
  const float heading_h = inspector_heading_height(theme);
  const gui::Rect heading{x, cursor, x + width, cursor + heading_h};
  if (inspector_visible(heading, clip))
    inspector_draw_heading("inspector/control/heading", heading, heading_text, control_slot_label(slot), theme, fonts);
  cursor += heading_h;

  add_gap();
  const float plain_h = line_h(label);
  auto draw_row = [&](const std::string& base, const std::string& key, float control_h,
                      const std::string& value_text, const std::function<void(const gui::Rect&)>& draw_value) {
    const float row_h = inspector_row_height(theme, control_h);
    const gui::Rect row{x, cursor, x + width, cursor + row_h};
    if (inspector_visible(row, clip)) {
      InspectorRowSpec spec;
      spec.base = base;
      spec.key = key;
      spec.value_text = value_text;
      spec.control_height = control_h;
      spec.draw_value = draw_value;
      inspector_draw_row(row, spec, theme, fonts, dl);
    }
    cursor += row_h;
  };

  draw_row("inspector/control/source", "SOURCE:", plain_h, source_text, {});
  draw_row("inspector/control/range", "RANGE:", plain_h, range_text, {});
  draw_row("inspector/control/default", "DEFAULT:", plain_h, default_text, {});

  draw_row("inspector/control/slot", "SLOT (00\xE2\x80\x93" "63):", 24.0f * s, "", [&](const gui::Rect& value_rect) {
    int slot_value = slot;
    if (draw_stepper("inspector/control/slot_stepper", value_rect, &slot_value, 0, 63, tab_state.slot_stepper, theme,
                     fonts)) {
      editor.clear_message();
      if (hooks.before_edit) hooks.before_edit("CHANGE SLOT");
      if (editor.set_slot(slot, slot_value)) {
        state.selected_control_slot = slot_value;
      } else {
        if (hooks.error) hooks.error(editor.message());
      }
    }
  });

  draw_row("inspector/control/label", "LABEL:", input_height(theme), "", [&](const gui::Rect& value_rect) {
    draw_text_input("inspector/control/label_input", value_rect, tab_state.fields["label"], control.label, theme,
                    fonts, [&](std::string_view text) {
                      if (std::string_view(text) != control.label && hooks.before_edit)
                        hooks.before_edit("RENAME CONTROL");
                      editor.set_label(slot, text);
                    });
  });

  const std::string group_display = inspector_upper(defaults.group);
  draw_row("inspector/control/group", "GROUP:", input_height(theme), "", [&](const gui::Rect& value_rect) {
    draw_text_input("inspector/control/group_input", value_rect, tab_state.fields["group"], group_display, theme,
                    fonts, [&](std::string_view text) {
                      std::string normalized = trimmed_upper(text);
                      if (normalized.empty()) normalized = "MACRO";
                      if (normalized != group_display) {
                        if (hooks.before_edit) hooks.before_edit("RENAME GROUP");
                        set_exposed_group(editor, slot, normalized);
                      }
                    });
  });

  draw_row("inspector/control/widget", "WIDGET:", compact_height(theme), "", [&](const gui::Rect& value_rect) {
    const std::vector<std::string> options = widget_options(param_info);
    int selected = widget_index(param_info, defaults.widget);
    if (draw_dropdown("inspector/control/widget_control", value_rect, options, &selected, tab_state.widget_dropdown,
                      theme, fonts, viewport)) {
      if (hooks.before_edit) hooks.before_edit("CHANGE WIDGET");
      set_exposed_widget(editor, slot, widget_from_index(param_info, selected));
    }
  });

  draw_row("inspector/control/curve", "CURVE:", compact_height(theme), "", [&](const gui::Rect& value_rect) {
    const std::vector<std::string> options = {"LINEAR", "LOG", "EXP"};
    int selected = int(defaults.curve);
    if (draw_dropdown("inspector/control/curve_control", value_rect, options, &selected, tab_state.curve_dropdown,
                      theme, fonts, viewport)) {
      if (hooks.before_edit) hooks.before_edit("CHANGE CURVE");
      set_exposed_curve(editor, slot, ControlCurve(selected));
    }
  });

  draw_row("inspector/control/visible", "VISIBLE:", line_h(micro), "", [&](const gui::Rect& value_rect) {
    bool checked = defaults.visible;
    if (draw_checkbox("inspector/control/visible_check", value_rect, "EXPOSED", &checked, theme, fonts)) {
      if (hooks.before_edit) hooks.before_edit("TOGGLE VISIBLE");
      set_exposed_visible(editor, slot, checked);
    }
  });

  add_gap();
  const float button_h = compact_height(theme);
  const gui::Rect button{x, cursor, x + width, cursor + button_h};
  if (inspector_visible(button, clip) &&
      draw_button("inspector/control/remove", button, "REMOVE FROM CONTROL BAY", ButtonVariant::Accent, theme, fonts,
                  IconCategory::Ui, nullptr, true)) {
    if (hooks.before_edit) hooks.before_edit("REMOVE CONTROL");
    unexpose_param(editor, module, param);
    if (hooks.toast) hooks.toast("REMOVED FROM CONTROL BAY");
  }
  cursor += button_h;
  return cursor - y;
}

}
