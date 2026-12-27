// SPDX-License-Identifier: GPL-3.0-or-later
#include <inspector/params_tab.h>

#include <inspector/inspector.h>
#include <patchbay/param_controls.h>
#include <patchbay/port_help.h>
#include <tad/fill.h>
#include <tad/focus.h>
#include <tad/icons.h>
#include <tad/tokens.h>
#include <tad/value_widgets.h>

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace pmo::ui {

namespace {

constexpr float kBlockGap = 12.0f;
constexpr float kInlinePadX = 4.0f;
constexpr float kInlinePadY = 1.0f;

float line_h(float size) { return size * 1.35f; }

bool same_trimmed(std::string_view a, std::string_view b) {
  while (!a.empty() && std::isspace(static_cast<unsigned char>(a.front()))) a.remove_prefix(1);
  while (!a.empty() && std::isspace(static_cast<unsigned char>(a.back()))) a.remove_suffix(1);
  while (!b.empty() && std::isspace(static_cast<unsigned char>(b.front()))) b.remove_prefix(1);
  while (!b.empty() && std::isspace(static_cast<unsigned char>(b.back()))) b.remove_suffix(1);
  return a == b;
}

float compact_height(const Theme& theme) {
  const float s = theme.scale();
  return line_h(theme.font_size(FontSize::Micro)) + 8.0f * s + 2.0f * kTokens.stroke.border * s;
}

float inline_height(const Theme& theme) {
  const float s = theme.scale();
  return line_h(theme.font_size(FontSize::Label)) + 2.0f * kInlinePadY * s;
}

bool numeric_choices(const ParamInfo& p) {
  if (p.options.empty()) return false;
  bool first = true;
  long start = 0;
  for (size_t i = 0; i < p.options.size(); ++i) {
    const char* text = p.options[i];
    if (text == nullptr || text[0] == '\0') return false;
    char* end = nullptr;
    const long value = std::strtol(text, &end, 10);
    if (end == text || *end != '\0') return false;
    if (first) {
      start = value;
      first = false;
    } else if (value != start + long(i)) {
      return false;
    }
  }
  return true;
}

bool choice_uses_switcher(const ParamInfo& p, const Theme& theme, const FontSet& fonts, float width) {
  if (p.options.size() > 3 || p.options.empty()) return false;
  const float s = theme.scale();
  const float micro = theme.font_size(FontSize::Micro);
  const float seg_w = width / float(p.options.size());
  const float max_text = seg_w - 16.0f * s;
  for (const char* option : p.options) {
    const std::string label = inspector_upper(option != nullptr ? option : "");
    if (inspector_text_w(fonts.mono_bold, micro, label) > max_text) return false;
  }
  return true;
}
bool choice_uses_stepper(const ParamInfo& p) { return p.options.size() > 3 && numeric_choices(p); }

float choice_control_height(const ParamInfo& p, const Theme& theme) {
  if (choice_uses_stepper(p)) return 24.0f * theme.scale();
  return compact_height(theme);
}

float control_height_for(const ParamInfo& p, const Theme& theme) {
  if (p.unit == Unit::Choice) return choice_control_height(p, theme);
  return inline_height(theme);
}

std::string pad2(int value) {
  char buf[16];
  std::snprintf(buf, sizeof buf, "%02d", value);
  return buf;
}

std::string param_key(const ParamInfo& p) {
  const char* label = p.label != nullptr ? p.label : (p.id != nullptr ? p.id : "");
  return std::string(label) + ":";
}

std::string expose_label(const std::string& name, float width, const Theme& theme, const FontSet& fonts) {
  const float size = theme.font_size(FontSize::Micro);
  const std::string whole = "EXPOSE " + name + " TO CONTROL";
  if (inspector_ellipsize(fonts.mono_bold, size, whole, width) == whole) return whole;
  return inspector_ellipsize(fonts.mono_bold, size, "EXPOSE " + name, width);
}

std::vector<std::string> choice_labels(const ParamInfo& p) {
  std::vector<std::string> out;
  out.reserve(p.options.size());
  for (const char* option : p.options) out.emplace_back(option != nullptr ? option : "");
  return out;
}

bool has_modulating_cable(const Patch& patch, uint32_t module, std::string_view param) {
  for (const PatchCable& cable : patch.cables)
    if (cable.to.module == module && cable.to.param == param) return true;
  return false;
}

struct BlockFlow {
  const Theme& theme;
  const FontSet& fonts;
  const gui::Rect& clip;
  float x = 0.0f;
  float y = 0.0f;
  float width = 0.0f;
  float start_y = 0.0f;
  bool first = true;

  float gap() const { return kBlockGap * theme.scale(); }

  void add_gap() {
    if (!first) y += gap();
    first = false;
  }

  bool visible(const gui::Rect& rect) const { return inspector_visible(rect, clip); }
};

void draw_inline_param(const std::string& id, const gui::Rect& cell, uint32_t module, const ParamInfo& param,
                       double current, PatchEditor& editor, const Theme& theme, const FontSet& fonts,
                       InlineValueState& state, bool disabled, const std::function<void()>& on_select,
                       const std::function<void(std::string_view)>& before_edit) {
  const ParamFormat format = make_param_format(param);
  const std::string param_label = std::string("EDIT ") + inspector_upper(param.label != nullptr ? param.label : param.id);
  const double display = current * format.to_display;
  const std::string formatted = format_spec_value(display, format.spec);
  const ColorTokens& c = theme.colors().color;
  const float s = theme.scale();
  const float border = kTokens.stroke.border * s;
  const float micro = theme.font_size(FontSize::Micro);
  const float label = theme.font_size(FontSize::Label);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float text_w = inspector_text_w(fonts.mono_bold, label, formatted);
  const gui::Rect button{cell.x0, cell.y0, std::min(cell.x1, cell.x0 + text_w + 2.0f * kInlinePadX * s), cell.y1};
  pmo::gui::name_rect(id.c_str(), button);

  if (state.editing) {
    const float edit_w = std::min(cell.w(), 62.0f * s);
    const gui::Rect edit{cell.x0, cell.y0, cell.x0 + edit_w, cell.y1};
    const float font_h = fonts.mono->CalcTextSizeA(micro, FLT_MAX, 0.0f, "Ag").y;
    const float pad_y = std::max(0.0f, (edit.h() - font_h) * 0.5f - border);
    const ImVec2 save = ImGui::GetCursorScreenPos();
    ImGui::PushID(id.c_str());
    ImGui::SetCursorScreenPos(ImVec2(edit.x0, edit.y0));
    ImGui::SetNextItemWidth(edit.w());
    ImGui::PushFont(fonts.mono, micro);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(3.0f * s, pad_y));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
    fill::push_input_frame("##edit", {edit.x0, edit.y0, edit.x0 + edit.w(), edit.y0 + ImGui::GetFrameHeight()}, c.surface_elevated,
                           c.surface_elevated);
    ImGui::PushStyleColor(ImGuiCol_Text, to_vec4(state.invalid ? c.status_error : c.ink));
    ImGui::PushStyleColor(ImGuiCol_TextSelectedBg, to_vec4(c.accent));
    if (state.focus_edit) {
      ImGui::SetKeyboardFocusHere();
      state.focus_edit = false;
    }
    const bool enter = ImGui::InputText("##edit", state.edit_text, sizeof(state.edit_text),
                                        ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
    fill::item_outline(state.invalid ? c.status_error : c.accent, border);
    const bool active = ImGui::IsItemActive();
    const bool deactivated = ImGui::IsItemDeactivated();
    pmo::gui::name_rect((id + "/edit").c_str(), edit);
    const bool escape = ImGui::IsKeyPressed(ImGuiKey_Escape);
    const bool was_active = state.edit_was_active;
    state.edit_was_active = active;
    ImGui::PopStyleColor(5);
    ImGui::PopStyleVar(3);
    ImGui::PopFont();
    ImGui::PopID();
    ImGui::SetCursorScreenPos(save);

    if (escape) {
      state.editing = false;
      state.invalid = false;
      state.invalid_seconds = 0.0f;
      state.focus_edit = false;
      state.edit_was_active = false;
      state.refocus = true;
      return;
    }
    if (enter || (was_active && !active && deactivated)) {
      if (same_trimmed(state.edit_text, formatted)) {
        state.editing = false;
        state.invalid = false;
        state.invalid_seconds = 0.0f;
        state.focus_edit = false;
        state.edit_was_active = false;
        state.refocus = enter;
      } else {
        double engine = 0.0;
        if (parse_param_value(param, state.edit_text, engine)) {
          if (engine != current) {
            if (before_edit) before_edit(param_label);
            editor.set_param(module, param.id, engine);
          }
          state.editing = false;
          state.invalid = false;
          state.invalid_seconds = 0.0f;
          state.focus_edit = false;
          state.edit_was_active = false;
          state.refocus = enter;
        } else {
          state.invalid = true;
          state.invalid_seconds = 0.45f;
        }
      }
    }
    if (state.editing && state.invalid && state.invalid_seconds > 0.0f) {
      state.invalid_seconds -= ImGui::GetIO().DeltaTime;
      if (state.invalid_seconds <= 0.0f) {
        state.editing = false;
        state.invalid = false;
        state.invalid_seconds = 0.0f;
        state.focus_edit = false;
        state.edit_was_active = false;
        state.refocus = true;
      }
    }
    return;
  }

  bool hovered = false;
  bool focused = false;
  if (disabled) {
    const std::string shown = inspector_ellipsize(fonts.mono_bold, label, formatted, button.w() - 2.0f * kInlinePadX * s);
    const ImVec2 ts = fonts.mono_bold->CalcTextSizeA(label, FLT_MAX, 0.0f, shown.c_str());
    dl->PushClipRect(ImVec2(button.x0, button.y0), ImVec2(button.x1, button.y1), true);
    dl->AddText(fonts.mono_bold, label, ImVec2(button.x0 + kInlinePadX * s, button.y0 + (button.h() - ts.y) * 0.5f),
                to_u32(inspector_blend(c.ink, c.panel, 0.42f)), shown.c_str());
    dl->PopClipRect();
    return;
  }

  if (state.refocus) {
    ImGui::SetKeyboardFocusHere();
    state.refocus = false;
  }
  ImGui::PushID(id.c_str());
  ImGui::PushItemFlag(ImGuiItemFlags_Inputable, true);
  ImGui::SetCursorScreenPos(ImVec2(button.x0, button.y0));
  ImGui::InvisibleButton("##inline", ImVec2(button.w(), button.h()), ImGuiButtonFlags_EnableNav);
  ImGui::PopItemFlag();
  hovered = ImGui::IsItemHovered();
  focused = ImGui::IsItemFocused();
  const bool clicked = ImGui::IsItemClicked(0);
  const bool active = ImGui::IsItemActive();
  const bool deactivated = ImGui::IsItemDeactivated();
  const ImGuiID owner_id = ImGui::GetItemID();
  ImGui::PopID();

  if (hovered) {
    inspector_fill_rect(dl, button.x0, button.y0, button.x1, button.y1, c.surface_elevated);
    inspector_outline(dl, button, c.border_subtle, border);
  }
  const std::string shown = inspector_ellipsize(fonts.mono_bold, label, formatted, button.w() - 2.0f * kInlinePadX * s);
  const ImVec2 ts = fonts.mono_bold->CalcTextSizeA(label, FLT_MAX, 0.0f, shown.c_str());
  dl->PushClipRect(ImVec2(button.x0, button.y0), ImVec2(button.x1, button.y1), true);
  if (!shown.empty())
    dl->AddText(fonts.mono_bold, label,
                ImVec2(button.x0 + kInlinePadX * s, button.y0 + (button.h() - ts.y) * 0.5f), to_u32(c.ink),
                shown.c_str());
  dl->PopClipRect();
  if (focused && focus_ring_visible()) draw_focus_ring(dl, button, theme);

  ImGuiIO& io = ImGui::GetIO();
  const ImVec2 mp = io.MousePos;
  const bool shift = io.KeyShift;
  if (clicked) {
    const bool near_click =
        state.last_click_valid && (ImGui::GetTime() - state.last_click_time) <= io.MouseDoubleClickTime &&
        (std::pow(mp.x - state.last_click_x, 2.0f) + std::pow(mp.y - state.last_click_y, 2.0f)) <=
            io.MouseDoubleClickMaxDist * io.MouseDoubleClickMaxDist;
    state.last_click_valid = false;
    if (near_click) {
      if (before_edit) before_edit("RESET " + inspector_upper(param.label != nullptr ? param.label : param.id));
      editor.set_param(module, param.id, param.def);
      state.dragging = false;
      state.drag_moved = false;
    } else {
      if (on_select) on_select();
      state.dragging = true;
      state.drag_moved = false;
      state.drag_start_x = mp.x;
      state.drag_start_y = mp.y;
      state.drag_last_y = mp.y;
      state.drag_norm = val_to_norm(display, format.spec);
    }
  }
  if (state.dragging) {
    if (active || deactivated) {
      const double dy = (double(state.drag_last_y) - double(mp.y)) / double(s);
      if (std::fabs(dy) > (state.drag_moved ? 0.0001 : 2.0)) {
        state.drag_last_y = mp.y;
        if (!state.drag_moved && before_edit) before_edit(param_label);
        state.drag_moved = true;
        state.drag_norm = std::clamp(state.drag_norm + dy / kDragPixels * (shift ? kFineDrag : 1.0), 0.0, 1.0);
        const double next_display =
            norm_to_val(state.drag_norm, format.spec);
        double next_engine = std::clamp(next_display * format.to_engine, double(param.min), double(param.max));
        next_engine = six_digits(next_engine);
        if (next_engine != current) {
          editor.set_param(module, param.id, next_engine);
        }
      }
    }
    if (deactivated) {
      if (state.drag_moved) {
        state.last_click_valid = false;
      } else {
        state.last_click_valid = true;
        state.last_click_time = ImGui::GetTime();
        state.last_click_x = mp.x;
        state.last_click_y = mp.y;
      }
      state.dragging = false;
      state.drag_moved = false;
    }
  } else if ((hovered || focused) && !io.WantTextInput) {
    for (const ImGuiKey key : {ImGuiKey_Backspace, ImGuiKey_Delete, ImGuiKey_Enter, ImGuiKey_Home, ImGuiKey_End,
                               ImGuiKey_LeftArrow, ImGuiKey_RightArrow, ImGuiKey_UpArrow, ImGuiKey_DownArrow})
      ImGui::SetKeyOwner(key, owner_id);
    if (ImGui::IsKeyPressed(ImGuiKey_Backspace) || ImGui::IsKeyPressed(ImGuiKey_Delete)) {
      ImGui::NavMoveRequestCancel();
      if (before_edit) before_edit("RESET " + inspector_upper(param.label != nullptr ? param.label : param.id));
      editor.set_param(module, param.id, param.def);
    } else if (ImGui::IsKeyPressed(ImGuiKey_Enter)) {
      ImGui::NavMoveRequestCancel();
      state.editing = true;
      state.invalid = false;
      state.invalid_seconds = 0.0f;
      state.focus_edit = true;
      state.edit_was_active = false;
      state.last_click_valid = false;
      std::snprintf(state.edit_text, sizeof(state.edit_text), "%s", formatted.c_str());
    } else {
      const bool home = ImGui::IsKeyPressed(ImGuiKey_Home);
      const bool end = ImGui::IsKeyPressed(ImGuiKey_End);
      const bool right = ImGui::IsKeyPressed(ImGuiKey_RightArrow) || ImGui::IsKeyPressed(ImGuiKey_UpArrow);
      const bool left = ImGui::IsKeyPressed(ImGuiKey_LeftArrow) || ImGui::IsKeyPressed(ImGuiKey_DownArrow);
      if (home || end || right || left) {
        ImGui::NavMoveRequestCancel();
        double next_display = display;
        if (home) {
          next_display = format.spec.min;
        } else if (end) {
          next_display = format.spec.max;
        } else {
          const double cur =
              val_to_norm(display, format.spec);
          const double step = shift ? 0.001 : 0.01;
          const double next = std::clamp(cur + (right ? step : -step), 0.0, 1.0);
          next_display = norm_to_val(next, format.spec);
        }
        double next_engine = std::clamp(next_display * format.to_engine, double(param.min), double(param.max));
        next_engine = six_digits(next_engine);
        if (next_engine != current) {
          if (before_edit) before_edit(param_label);
          editor.set_param(module, param.id, next_engine);
        }
      }
    }
  }
}

void draw_choice_control(const std::string& id, const gui::Rect& rect, const ParamInfo& param, double current,
                         uint32_t module, PatchEditor& editor, const Theme& theme, const FontSet& fonts,
                         ParamsTabState& tab_state, const std::string& state_key, bool disabled,
                         const std::function<void()>& on_select, const gui::Rect& viewport,
                         const std::function<void(std::string_view)>& before_edit) {
  const std::vector<std::string> labels = choice_labels(param);
  const int n = int(labels.size());
  if (n == 0) return;
  int index = std::clamp(int(std::lround(current)), 0, n - 1);
  const int original = index;
  bool changed = false;
  if (choice_uses_switcher(param, theme, fonts, rect.w())) {
    changed = draw_switcher(id.c_str(), rect, labels, &index, theme, fonts, true, disabled);
  } else if (choice_uses_stepper(param)) {
    StepperState& st = tab_state.steppers[state_key];
    changed = draw_stepper(id.c_str(), rect, &index, 0, n - 1, st, theme, fonts, &labels, disabled);
  } else {
    DropdownState& st = tab_state.dropdowns[state_key];
    changed = draw_dropdown(id.c_str(), rect, labels, &index, st, theme, fonts, viewport, disabled);
  }
  if (changed && index != original) {
    if (before_edit)
      before_edit("CHANGE " + inspector_upper(param.label != nullptr ? param.label : param.id));
    editor.set_param(module, param.id, double(index));
    if (on_select) on_select();
  }
}

void draw_cable_amount(const std::string& id, const gui::Rect& cell, size_t index, PatchEditor& editor,
                       const Theme& theme, const FontSet& fonts, ValueWidgetState& state,
                       const std::function<void(std::string_view)>& before_edit) {
  double amount = editor.patch().cables[index].amount;
  ValueSpec spec;
  spec.id = "cable_amount";
  spec.unit = "";
  spec.display_unit = "";
  spec.type = "float";
  spec.min = -2.0;
  spec.max = 2.0;
  spec.default_value = 1.0;
  spec.centred = true;
  ValueWidgetOptions options;
  options.label = "CABLE AMOUNT";
  options.width = cell.w() / theme.scale();
  options.ticks = 11;
  options.step = 0.05f;
  options.accent_thumb = true;
  options.name = id;
  options.on_before_change = [before_edit] {
    if (before_edit) before_edit("EDIT CABLE AMOUNT");
  };
  options.on_change = [&](double value) { editor.set_cable_amount(index, value); };
  const ImVec2 save = ImGui::GetCursorScreenPos();
  ImGui::SetCursorScreenPos(ImVec2(cell.x0, cell.y0));
  draw_tick_slider(ValueUi{theme, fonts}, id.c_str(), spec, amount, options, state);
  ImGui::SetCursorScreenPos(save);
}

}

bool cable_is_feedback(const Patch& patch, size_t index) {
  if (index >= patch.cables.size()) return false;
  std::vector<std::vector<uint32_t>> adjacency(patch.modules.size() + 1);
  auto add_edge = [&](uint32_t from, uint32_t to) {
    if (from < adjacency.size()) adjacency[from].push_back(to);
  };
  auto has_path = [&](uint32_t start, uint32_t target) {
    std::vector<uint32_t> stack{start};
    std::vector<uint32_t> visited;
    while (!stack.empty()) {
      const uint32_t cur = stack.back();
      stack.pop_back();
      if (cur == target) return true;
      if (std::find(visited.begin(), visited.end(), cur) != visited.end()) continue;
      visited.push_back(cur);
      if (cur < adjacency.size())
        for (uint32_t next : adjacency[cur]) stack.push_back(next);
    }
    return false;
  };
  for (size_t i = 0; i <= index; ++i) {
    const PatchCable& cable = patch.cables[i];
    const bool feedback = has_path(cable.to.module, cable.from.module);
    if (i == index) return feedback;
    if (!feedback) add_edge(cable.from.module, cable.to.module);
  }
  return false;
}

std::string cable_kind_label(const Patch& patch, size_t index) {
  if (index >= patch.cables.size()) return "";
  if (cable_is_feedback(patch, index)) return "FEEDBACK";
  const PatchCable& cable = patch.cables[index];
  return cable.to.param.empty() ? "AUDIO" : "MOD";
}

std::string cable_from_text(const PatchEditor& editor, const PatchCable& cable) {
  return inspector_upper(module_effective_label(editor, cable.from.module)) + "." +
         inspector_upper(cable.from.outlet);
}

std::string cable_to_text(const PatchEditor& editor, const PatchCable& cable) {
  const std::string port = cable.to.param.empty() ? cable.to.inlet : cable.to.param;
  return inspector_upper(module_effective_label(editor, cable.to.module)) + "." + inspector_upper(port);
}

const char* editor_title_for_module(const ModuleInfo& info) {
  if (info.type == nullptr) return nullptr;
  const char* title = module_editor_title(info.type);
  return title[0] != '\0' ? title : nullptr;
}

namespace {

float draw_selected(float x, float y, float width, const gui::Rect& clip, PatchEditor& editor, InspectorState& state,
                    ParamsTabState& tab_state, const InspectorHooks& hooks, const Theme& theme, const FontSet& fonts,
                    const gui::Rect& viewport) {
  const float s = theme.scale();
  const float gap = kBlockGap * theme.scale();
  const float micro = theme.font_size(FontSize::Micro);
  const float label = theme.font_size(FontSize::Label);
  const Patch& patch = editor.patch();
  BlockFlow flow{theme, fonts, clip, x, y, width, y, true};
  ImDrawList* dl = ImGui::GetWindowDrawList();
  auto add_block_gap = [&]() {
    if (!flow.first) flow.y += gap;
    flow.first = false;
  };

  const bool cable_valid = state.selected_cable >= 0 && size_t(state.selected_cable) < patch.cables.size();
  if (cable_valid) {
    const size_t index = size_t(state.selected_cable);
    const PatchCable& cable = patch.cables[index];
    add_block_gap();
    const float heading_h = inspector_heading_height(theme);
    const gui::Rect heading{x, flow.y, x + width, flow.y + heading_h};
    if (flow.visible(heading)) {
      inspector_draw_heading("inspector/heading", heading, cable_is_feedback(patch, index) ? "FEEDBACK CABLE" : "SELECTED CABLE",
                             cable_kind_label(patch, index), theme, fonts);
    }
    flow.y += heading_h;

    const float plain_h = line_h(label);
    auto draw_plain_row = [&](const std::string& base, const char* key, const std::string& value) {
      const float h = inspector_row_height(theme, plain_h);
      const gui::Rect row{x, flow.y, x + width, flow.y + h};
      if (flow.visible(row)) {
        InspectorRowSpec spec;
        spec.base = base;
        spec.key = key;
        spec.value_text = value;
        spec.control_height = plain_h;
        inspector_draw_row(row, spec, theme, fonts, dl);
      }
      flow.y += h;
    };
    add_block_gap();
    draw_plain_row("inspector/cable/from", "FROM:", cable_from_text(editor, cable));
    draw_plain_row("inspector/cable/to", "TO:", cable_to_text(editor, cable));

    add_block_gap();
    const float slider_h = (15.0f + 3.0f + 18.0f) * s;
    const gui::Rect slider{x, flow.y, x + width, flow.y + slider_h};
    if (flow.visible(slider))
      draw_cable_amount("inspector/cable_amount", slider, index, editor, theme, fonts, tab_state.cable_amount,
                        hooks.before_edit);
    flow.y += slider_h;

    add_block_gap();
    const float button_h = compact_height(theme);
    const gui::Rect button{x, flow.y, x + width, flow.y + button_h};
    if (flow.visible(button) &&
        draw_button("inspector/disconnect_cable", button, "DISCONNECT CABLE", ButtonVariant::Accent, theme, fonts,
                    IconCategory::Ui, nullptr, true)) {
      if (hooks.before_edit) hooks.before_edit("DISCONNECT CABLE");
      editor.remove_cable(index);
      state.selected_cable = -1;
      if (hooks.toast) hooks.toast("DISCONNECTED CABLE");
    }
    flow.y += button_h;
    return flow.y - flow.start_y;
  }

  uint32_t target = 0;
  if (state.open_editor_module != 0)
    target = state.open_editor_module;
  else if (state.selected_modules.size() == 1)
    target = *state.selected_modules.begin();
  const PatchModule* module = target != 0 ? editor.find_module(target) : nullptr;
  const ModuleInfo* info = target != 0 ? editor.info_of(target) : nullptr;
  if (module != nullptr && info != nullptr) {
    const std::string module_label = inspector_upper(module_effective_label(editor, target));
    const bool bypassed = module->bypass.value_or(false);
    const std::string right = bypassed ? "BYPASS" : inspector_upper(info->group != nullptr ? info->group : "");
    add_block_gap();
    const float heading_h = inspector_heading_height(theme);
    const gui::Rect heading{x, flow.y, x + width, flow.y + heading_h};
    if (flow.visible(heading)) inspector_draw_heading("inspector/heading", heading, module_label, right, theme, fonts);
    flow.y += heading_h;

    const char* editor_title = editor_title_for_module(*info);
    if (editor_title != nullptr && state.open_editor_module == 0) {
      add_block_gap();
      const float button_h = compact_height(theme);
      const gui::Rect button{x, flow.y, x + width, flow.y + button_h};
      const std::string text = std::string("OPEN ") + editor_title + " EDITOR (I)";
      if (flow.visible(button) &&
          draw_button("inspector/open_editor", button, text.c_str(), ButtonVariant::Primary, theme, fonts,
                      IconCategory::Ui, "editor", true)) {
        if (hooks.open_editor) hooks.open_editor(target);
      }
      flow.y += button_h;
    }

    std::string active_param;
    for (const ParamInfo& p : info->params)
      if (p.id != nullptr && state.selected_param == p.id) {
        active_param = p.id;
        break;
      }
    if (active_param.empty() && !info->params.empty() && info->params.front().id != nullptr)
      active_param = info->params.front().id;

    const ImVec2 mouse = ImGui::GetIO().MousePos;
    gui::Rect hovered_mark{};
    std::string modulated_by;
    add_block_gap();
    if (info->params.empty()) {
      const char* note = "This Module has no Parameters (ports only).";
      const float nh = inspector_note_height(theme, fonts, note, width);
      const gui::Rect nr{x, flow.y, x + width, flow.y + nh};
      if (flow.visible(nr)) inspector_draw_note("inspector/params_empty", nr, note, theme, fonts);
      flow.y += nh;
    } else {
      for (const ParamInfo& p : info->params) {
        if (p.id == nullptr) continue;
        const double current = [&]() {
          const auto it = module->params.find(p.id);
          return it == module->params.end() ? double(p.def) : it->second;
        }();
        const bool disabled = is_param_disabled(editor, target, p.id);
        const bool modulated = has_modulating_cable(patch, target, p.id);
        const bool selected = active_param == p.id;
        const float control_h = control_height_for(p, theme);
        const float row_h = inspector_row_height(theme, control_h);
        const gui::Rect row{x, flow.y, x + width, flow.y + row_h};
        if (flow.visible(row)) {
          const std::string base = std::string("inspector/param/") + p.id;
          const std::string state_key = std::to_string(target) + "/" + p.id;
          InspectorRowSpec spec;
          spec.base = base;
          spec.key = param_key(p);
          spec.control_height = control_h;
          spec.selectable = true;
          spec.selected = selected;
          spec.disabled = disabled;
          spec.modulated = modulated;
          spec.on_select = [&state, &p]() { state.selected_param = p.id; };
          if (p.unit == Unit::Choice) {
            spec.draw_value = [&](const gui::Rect& value_rect) {
              draw_choice_control(base + "/control", value_rect, p, current, target, editor, theme, fonts, tab_state,
                                  state_key, disabled, spec.on_select, viewport, hooks.before_edit);
            };
          } else {
            spec.draw_value = [&](const gui::Rect& value_rect) {
              InlineValueState& inline_state = tab_state.inline_values[state_key];
              draw_inline_param(base + "/control", value_rect, target, p, current, editor, theme, fonts, inline_state,
                                disabled, spec.on_select, hooks.before_edit);
            };
          }
          const gui::Rect mark = inspector_draw_row(row, spec, theme, fonts, dl);
          const gui::Rect target_rect = modulation_target(mark);
          if (modulated && ImGui::IsWindowHovered() && clip.contains(mouse.x, mouse.y) &&
              target_rect.contains(mouse.x, mouse.y)) {
            hovered_mark = target_rect;
            modulated_by = modulation_help(editor, target, p.id);
          }
        }
        flow.y += row_h;
      }
    }
    draw_tooltip("inspector/modulation_tooltip", tab_state.modulation_tooltip, hovered_mark, modulated_by, theme, fonts,
                 viewport);

    if (hooks.bypass_row) {
      const float hook_y = flow.y + gap;
      const float bypass_h = hooks.bypass_row(target, x, hook_y, width, theme, fonts);
      if (bypass_h > 0.0f) {
        flow.y = hook_y + bypass_h;
        flow.first = false;
      }
    }

    if (!active_param.empty()) {
      add_block_gap();
      const float control_h = line_h(micro);
      const float row_h = inspector_row_height(theme, control_h);
      const gui::Rect row{x, flow.y, x + width, flow.y + row_h};
      if (flow.visible(row)) {
        bool checked = editor.is_exposed(target, active_param);
        InspectorRowSpec spec;
        spec.base = "inspector/expose_row";
        spec.key = "CONTROL:";
        spec.control_height = control_h;
        spec.draw_value = [&](const gui::Rect& value_rect) {
          const ParamInfo* exposed_param = editor.param_info(target, active_param);
          const std::string name = inspector_upper(exposed_param->label != nullptr ? exposed_param->label : exposed_param->id);
          const std::string label = expose_label(name, value_rect.w() - 20.0f * theme.scale(), theme, fonts);
          if (draw_checkbox("inspector/expose", value_rect, label.c_str(), &checked, theme, fonts)) {
            if (checked) {
              if (hooks.before_edit) hooks.before_edit("EXPOSE " + inspector_upper(active_param));
              const ExposeResult result = expose_param(editor, target, active_param);
              if (result.ok) {
                if (hooks.toast) hooks.toast(name + " EXPOSED TO SLOT " + pad2(result.slot) + " / 63");
              } else {
                if (hooks.error) hooks.error(result.error);
              }
            } else {
              if (hooks.before_edit) hooks.before_edit("UNEXPOSE " + inspector_upper(active_param));
              unexpose_param(editor, target, active_param);
              if (hooks.toast) hooks.toast(name + " REMOVED FROM CONTROL BAY");
            }
          }
        };
        inspector_draw_row(row, spec, theme, fonts, dl);
      }
      flow.y += row_h;
    }
    return flow.y - flow.start_y;
  }

  if (state.selected_modules.size() > 1) {
    add_block_gap();
    const float heading_h = inspector_heading_height(theme);
    const gui::Rect heading{x, flow.y, x + width, flow.y + heading_h};
    if (flow.visible(heading))
      inspector_draw_heading("inspector/heading", heading, "SELECTION",
                             std::to_string(state.selected_modules.size()) + " MODULES", theme, fonts);
    flow.y += heading_h;
    return flow.y - flow.start_y;
  }

  add_block_gap();
  const char* note = "Select a Module or Cable to inspect Parameters, or open the PATCH tab for Patch Settings.";
  const float nh = inspector_note_height(theme, fonts, note, width);
  const gui::Rect nr{x, flow.y, x + width, flow.y + nh};
  if (flow.visible(nr)) inspector_draw_note("inspector/empty", nr, note, theme, fonts);
  flow.y += nh;
  return flow.y - flow.start_y;
}

}

float draw_params_tab(const char* id, float x, float y, float width, const gui::Rect& clip, PatchEditor& editor,
                      InspectorState& state, ParamsTabState& tab_state, const InspectorHooks& hooks, const Theme& theme,
                      const FontSet& fonts, const gui::Rect& viewport) {
  (void)id;
  const float selected_h = draw_selected(x, y, width, clip, editor, state, tab_state, hooks, theme, fonts, viewport);
  if (!hooks.layout_row) return selected_h;
  const float gap = kBlockGap * theme.scale();
  return selected_h + gap + hooks.layout_row(x, y + selected_h + gap, width, clip, theme, fonts);
}

}
