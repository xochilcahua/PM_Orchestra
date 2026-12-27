// SPDX-License-Identifier: GPL-3.0-or-later
#include <sequencer/sequencer_editor.h>

#include <imgui.h>
#include <imgui_internal.h>
#include <patchbay/bypass.h>
#include <patchbay/history.h>
#include <patchbay/param_format.h>
#include <pmo/gui/ui.h>
#include <sequencer/sequencer.h>
#include <tad/fill.h>
#include <tad/focus.h>
#include <tad/shortcut_keys.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <limits>
#include <string>
#include <utility>

namespace pmo::ui {

namespace {

constexpr float kDefaultWidth = 840.0f;
constexpr float kDefaultHeight = 380.0f;
constexpr float kColumnGap = 3.0f;
constexpr float kColumnsHeight = 216.0f;
constexpr float kHeaderHeight = 16.0f;
constexpr float kGateHeight = 20.0f;
constexpr float kLenHeight = 22.0f;
constexpr float kPartGap = 4.0f;
constexpr float kLenDragPixels = 10.0f;
constexpr double kWheelPause = 0.6;
constexpr double kValueMin = -100.0;
constexpr double kValueMax = 100.0;
constexpr double kValueSpan = kValueMax - kValueMin;

double round_value(double v) {
  const double clamped = std::clamp(v, kValueMin, kValueMax);
  const double r = std::round(clamped * 1000.0) / 1000.0;
  return r == 0.0 ? 0.0 : r;
}

std::string format_step_value(double v) {
  char buf[48];
  std::snprintf(buf, sizeof buf, "%.4g", v == 0.0 ? 0.0 : v);
  return buf;
}

double parse_strict_number(const std::string& text) {
  if (text.empty()) return std::numeric_limits<double>::quiet_NaN();
  char* end = nullptr;
  const double v = std::strtod(text.c_str(), &end);
  if (end == text.c_str()) return std::numeric_limits<double>::quiet_NaN();
  while (*end == ' ' || *end == '\t' || *end == '\r' || *end == '\n') ++end;
  if (*end != '\0') return std::numeric_limits<double>::quiet_NaN();
  return v;
}

std::string upper_text(std::string text) {
  for (char& c : text)
    if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
  return text;
}

Color mix_color(Color a, Color b, float t) {
  auto ch = [t](uint8_t x, uint8_t y) {
    return uint8_t(std::clamp(int(std::lround(float(x) * t + float(y) * (1.0f - t))), 0, 255));
  };
  return {ch(a.r, b.r), ch(a.g, b.g), ch(a.b, b.b), 255};
}

}

void SequencerEditor::open(uint32_t module, int) {
  module_ = module;
  open_ = true;
  selected_step_ = 0;
  value_drag_ = {};
  length_drag_ = {};
  wheel_step_ = -1;
  steps_stepper_ = {};
  body_scroll_ = {};
  load_steps();
}

void SequencerEditor::close() {
  open_ = false;
  value_drag_ = {};
  length_drag_ = {};
  wheel_step_ = -1;
  message_.clear();
}

Json SequencerEditor::current_data() const {
  const Json* data = ed_.data_of(module_);
  return data != nullptr && data->is_object() ? *data : Json::object();
}

bool SequencerEditor::sync() {
  const PatchModule* module = ed_.find_module(module_);
  if (module == nullptr || module->type != "sequencer") {
    close();
    return false;
  }
  if (seen_revision_ != ed_.edit_revision()) {
    seen_revision_ = ed_.edit_revision();
    if (current_data() != source_) load_steps();
  }
  return true;
}

void SequencerEditor::load_steps() {
  value_drag_ = {};
  length_drag_ = {};
  message_.clear();
  seen_revision_ = ed_.edit_revision();
  source_ = current_data();
  const auto copy_steps = [this](const std::array<sequencer_block::SequencerStep, kStepCount>& source) {
    for (int i = 0; i < kStepCount; ++i)
      steps_[size_t(i)] = {source[size_t(i)].value, source[size_t(i)].gate, source[size_t(i)].length};
  };
  try {
    const auto parsed = sequencer_block::load_sequencer_data(source_);
    copy_steps(parsed->steps);
  } catch (const std::exception& e) {
    message_ = e.what();
    copy_steps(sequencer_block::default_sequencer_data().steps);
  }
}

Json SequencerEditor::whole_data() const {
  Json data = current_data();
  try {
    if (data.contains("steps")) {
      sequencer_block::load_sequencer_data(data);
      return data;
    }
  } catch (const std::exception&) {
  }
  Json steps = Json::array();
  for (const auto& st : sequencer_block::default_sequencer_data().steps)
    steps.push_back(Json{{"value", double(st.value)}, {"gate", st.gate}, {"length", st.length}});
  data["steps"] = std::move(steps);
  return data;
}

bool SequencerEditor::commit_data(const Json& candidate, bool new_step) {
  std::shared_ptr<const sequencer_block::SequencerData> parsed;
  try {
    parsed = sequencer_block::load_sequencer_data(candidate);
  } catch (const std::exception& e) {
    message_ = e.what();
    return false;
  }
  if (ed_.find_module(module_) == nullptr) {
    message_ = "The Sequencer Module is no longer in the Patch.";
    return false;
  }
  if (candidate != current_data()) {
    if (new_step && history_ != nullptr) history_->record("EDIT SEQUENCER");
    ed_.set_data(module_, candidate);
  }
  seen_revision_ = ed_.edit_revision();
  source_ = candidate;
  for (int i = 0; i < kStepCount; ++i)
    steps_[size_t(i)] = {parsed->steps[size_t(i)].value, parsed->steps[size_t(i)].gate,
                         parsed->steps[size_t(i)].length};
  message_.clear();
  return true;
}

bool SequencerEditor::edit_step(int index, const char* key, const Json& value, bool new_step) {
  Json data = whole_data();
  Json& slot = data["steps"][size_t(index)][key];
  if (slot == value) {
    message_.clear();
    return false;
  }
  slot = value;
  return commit_data(data, new_step);
}

void SequencerEditor::edit_step_held(ImGuiKey key, const char* field, const Json& value) {
  if (edit_step(selected_step_, field, value, held_key_.starts_undo_step(key, ed_.edit_revision())))
    held_key_.committed(key, ed_.edit_revision());
}

double SequencerEditor::param_value(std::string_view param) const {
  const PatchModule* module = ed_.find_module(module_);
  const ParamInfo* info = ed_.param_info(module_, param);
  if (module == nullptr || info == nullptr) return 0.0;
  const auto it = module->params.find(std::string(param));
  return it != module->params.end() ? it->second : double(info->def);
}

void SequencerEditor::set_param_value(const std::string& param, double wanted) {
  const ParamInfo* info = ed_.param_info(module_, param);
  if (info == nullptr) return;
  wanted = std::clamp(wanted, double(info->min), double(info->max));
  if (info->unit == Unit::Choice) wanted = std::round(wanted);
  if (wanted == param_value(param)) return;
  if (history_ != nullptr) history_->record("EDIT " + upper_text(info->label));
  ed_.set_param(module_, param, wanted);
  seen_revision_ = ed_.edit_revision();
}

void SequencerEditor::clear_steps() {
  const Json before = whole_data();
  Json data = before;
  const auto& defaults = sequencer_block::default_sequencer_data().steps;
  for (int i = 0; i < kStepCount; ++i) {
    const auto& st = defaults[size_t(i)];
    Json& step = data["steps"][size_t(i)];
    const auto reset = [&step](const char* key, const Json& value) {
      if (step[key] != value) step[key] = value;
    };
    reset("value", double(st.value));
    reset("gate", st.gate);
    reset("length", st.length);
  }
  if (data != before) commit_data(data);
}

void SequencerEditor::claim_keys() {
  const ImGuiIO& io = ImGui::GetIO();
  if (io.WantTextInput || !editor_has_keyboard(keys_blocked_)) return;
  const HeldKeys held = held_keys(io);
  if (held.control || held.command || io.KeyAlt) return;
  const ImGuiID owner = ImGui::GetID("##seq_keys");
  for (const ImGuiKey key : {ImGuiKey_LeftArrow, ImGuiKey_RightArrow, ImGuiKey_UpArrow, ImGuiKey_DownArrow,
                             ImGuiKey_LeftBracket, ImGuiKey_RightBracket})
    ImGui::SetKeyOwner(key, owner);
}

void SequencerEditor::handle_keyboard(bool button_activated) {
  const ImGuiIO& io = ImGui::GetIO();
  if (io.WantTextInput || !editor_has_keyboard(keys_blocked_)) return;
  const HeldKeys held = held_keys(io);
  if (held.control || held.command || io.KeyAlt) return;
  const ImGuiID owner = ImGui::GetID("##seq_keys");
  ImGui::SetKeyOwner(ImGuiKey_Space, owner);

  if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow, true, owner))
    selected_step_ = std::max(0, selected_step_ - 1);
  if (ImGui::IsKeyPressed(ImGuiKey_RightArrow, true, owner))
    selected_step_ = std::min(kStepCount - 1, selected_step_ + 1);

  const double delta = io.KeyShift ? 0.1 : 1.0;
  const auto stored = [this](const char* field) { return whole_data()["steps"][size_t(selected_step_)][field]; };
  for (const auto& [key, sign] : {std::pair{ImGuiKey_UpArrow, 1.0}, std::pair{ImGuiKey_DownArrow, -1.0}}) {
    if (!ImGui::IsKeyPressed(key, true, owner)) continue;
    const double now = stored("value").get<double>();
    const double wanted = std::clamp(now + sign * delta, kValueMin, kValueMax);
    edit_step_held(key, "value", wanted != now ? round_value(wanted) : now);
  }
  if (!button_activated && ImGui::IsKeyPressed(ImGuiKey_Space, false, owner))
    edit_step(selected_step_, "gate", !steps_[size_t(selected_step_)].gate);
  for (const auto& [key, change] : {std::pair{ImGuiKey_LeftBracket, -1}, std::pair{ImGuiKey_RightBracket, 1}}) {
    if (!ImGui::IsKeyPressed(key, true, owner)) continue;
    const int length = steps_[size_t(selected_step_)].length;
    const int wanted = std::clamp(length + change, 1, 16);
    edit_step_held(key, "length", wanted);
  }
}

bool SequencerEditor::draw_controls(EditorDraw& ui) {
  bool activated = false;
  const float s = ui.s();
  const int model = std::clamp(int(std::lround(param_value("model"))), 0, 3);
  const int picked = ui.choice("seq/model", {"FORWARD", "REVERSE", "PING-PONG", "RANDOM"},
                               {"seq/model/0", "seq/model/1", "seq/model/2", "seq/model/3"}, model);
  if (picked >= 0) {
    set_param_value("model", double(picked));
    activated = true;
  }

  ui.label("STEPS");
  int step_count = sequencer_block::round_step_count(float(param_value("steps")));
  if (draw_stepper("seq/steps", ui.place(88.0f * s), &step_count, 1, 16, steps_stepper_, ui.theme(), ui.fonts())) {
    set_param_value("steps", double(step_count));
    activated = true;
  }

  const auto param_field = [&](const char* label, const char* param, const char* widget, std::array<char, 48>& buf,
                               float width) {
    const ParamInfo* info = ed_.param_info(module_, param);
    if (info == nullptr) return;
    const std::string shown = format_param_engine_value(*info, param_value(param));
    const std::string id = std::string("##seq_") + param;
    if (ImGui::GetActiveID() != ImGui::GetID(id.c_str())) std::snprintf(buf.data(), buf.size(), "%s", shown.c_str());
    const float lw = ui.text_width(label);
    const Rect both = ui.place(lw + 6.0f * s + width * s);
    ui.text({both.x0, both.y0, both.x0 + lw, both.y1}, label, ui.colors().ink_muted);
    if (ui.input({both.x0 + lw + 6.0f * s, both.y0, both.x1, both.y1}, id.c_str(), widget, buf.data(), buf.size(),
                 true)) {
      const ParamTextCommit committed = commit_param_engine_text(*info, param_value(param), buf.data());
      if (committed.valid && committed.changed) set_param_value(param, committed.engine_value);
    }
  };
  param_field("GATE", "gate_length", "seq/gate_length", gate_len_buf_, 56.0f);
  param_field("OFFSET", "offset", "seq/offset", offset_buf_, 60.0f);

  if (ui.button("seq/clear", "CLEAR", ButtonVariant::Secondary)) {
    clear_steps();
    activated = true;
  }
  ui.next_row();
  return activated;
}

bool SequencerEditor::draw_column(int index, const Rect& col, bool active_step) {
  const Theme& theme = look_.tokens();
  const FontSet& fonts = look_.type();
  const ColorTokens& c = theme.colors().color;
  const float s = theme.scale();
  const float border = kTokens.stroke.border * s;
  const float part_gap = kPartGap * s;
  const float header_h = kHeaderHeight * s;
  const float gate_h = kGateHeight * s;
  const float len_h = kLenHeight * s;
  const bool selected = index == selected_step_;
  const auto& step = steps_[size_t(index)];
  ImDrawList* dl = ImGui::GetWindowDrawList();

  pmo::gui::name_rect(("seq/step/" + std::to_string(index)).c_str(), col);
  fill::rect(dl, col.x0, col.y0, col.x1, col.y1, active_step ? c.panel : c.bg);
  fill::outline(dl, col, selected ? c.accent : (active_step ? c.border_subtle : c.border_disabled), border);

  const float pad = 3.0f * s;
  const Rect header{col.x0 + pad, col.y0 + pad, col.x1 - pad, col.y0 + pad + header_h};
  const Rect len_rect{col.x0 + pad, col.y1 - pad - len_h, col.x1 - pad, col.y1 - pad};
  const Rect gate_rect{col.x0 + pad, len_rect.y0 - part_gap - gate_h, col.x1 - pad, len_rect.y0 - part_gap};
  const Rect val_rect{col.x0 + pad, header.y1 + part_gap, col.x1 - pad, gate_rect.y0 - part_gap};

  const std::string num = std::to_string(index + 1);
  const float micro = theme.font_size(FontSize::Micro);
  const ImVec2 nts = fonts.mono_bold->CalcTextSizeA(micro, FLT_MAX, 0.0f, num.c_str());
  const Color num_ink = selected ? c.accent : (active_step ? c.ink : c.ink_muted);
  dl->AddText(fonts.mono_bold, micro, ImVec2(header.cx() - nts.x * 0.5f, header.cy() - nts.y * 0.5f), to_u32(num_ink),
              num.c_str());

  ImGui::PushID(index);

  ImGui::SetCursorScreenPos({val_rect.x0, val_rect.y0});
  ImGui::InvisibleButton("##val", {val_rect.w(), val_rect.h()}, ImGuiButtonFlags_EnableNav);
  const bool val_hovered = ImGui::IsItemHovered();
  const bool val_active = ImGui::IsItemActive();
  const bool val_focused = keyboard_focused();
  if (ImGui::IsItemActivated()) {
    selected_step_ = index;
    value_drag_ = {};
    value_drag_.step = index;
    value_drag_.start_value = double(step.value);
    value_drag_.start_height = val_rect.h();
  }
  if (val_hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
    selected_step_ = index;
    value_drag_ = {};
    edit_step(index, "value", 0.0);
  } else if (val_active && value_drag_.step == index) {
    const ImGuiIO& io = ImGui::GetIO();
    if (io.MouseDelta.y != 0.0f && value_drag_.start_height >= 1.0f) {
      const float speed = io.KeyShift ? 0.1f : 1.0f;
      value_drag_.moved_y += io.MouseDelta.y * speed;
      const double wanted =
          round_value(value_drag_.start_value - double(value_drag_.moved_y / value_drag_.start_height) * kValueSpan);
      if (wanted != round_value(double(steps_[size_t(index)].value))) {
        if (edit_step(index, "value", wanted, !value_drag_.recorded)) value_drag_.recorded = true;
      }
    }
  } else if (value_drag_.step == index && !val_active) {
    value_drag_ = {};
  }
  if (val_hovered || val_active) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);

  const Color track_bg = active_step ? c.bg : mix_color(c.bg, c.panel, 0.5f);
  fill::rect(dl, val_rect.x0, val_rect.y0, val_rect.x1, val_rect.y1, track_bg);
  const float mid_y = val_rect.cy();
  fill::rect(dl, val_rect.x0, mid_y, val_rect.x1, mid_y + s, c.border_subtle);
  const float norm = float(std::clamp(double(steps_[size_t(index)].value) / kValueMax, -1.0, 1.0));
  const float bar_y = mid_y - norm * (val_rect.h() * 0.5f);
  const Color bar_color = !active_step ? c.border_disabled
                                       : (selected ? c.accent : (step.gate ? c.ink : c.ink_muted));
  const float y_lo = std::min(mid_y, bar_y);
  const float y_hi = std::max(mid_y, bar_y);
  if (y_hi - y_lo >= 1.0f) fill::rect(dl, val_rect.x0 + 2.0f * s, y_lo, val_rect.x1 - 2.0f * s, y_hi, bar_color);
  fill::rect(dl, val_rect.x0 + 1.0f * s, bar_y - s, val_rect.x1 - 1.0f * s, bar_y + s, bar_color);
  fill::outline(dl, val_rect, val_hovered || val_active ? c.border : c.border_subtle, border);
  if (val_focused) draw_focus_ring(dl, val_rect, theme);
  pmo::gui::name_rect(("seq/value/" + std::to_string(index)).c_str(), val_rect);

  ImGui::SetCursorScreenPos({gate_rect.x0, gate_rect.y0});
  const bool gate_pressed =
      ImGui::InvisibleButton("##gate", {gate_rect.w(), gate_rect.h()}, ImGuiButtonFlags_EnableNav);
  const bool gate_hovered = ImGui::IsItemHovered();
  const bool gate_focused = keyboard_focused();
  if (gate_pressed) {
    selected_step_ = index;
    edit_step(index, "gate", !step.gate);
  }
  const bool gate_on = steps_[size_t(index)].gate;
  const Color gate_bg = gate_on ? (active_step ? (selected ? c.accent : c.button_primary_bg) : c.border_subtle)
                                : (gate_hovered ? c.surface_elevated : c.panel);
  const Color gate_fg = gate_on ? (active_step ? c.button_primary_text : c.ink_muted) : c.ink_muted;
  fill::rect(dl, gate_rect.x0, gate_rect.y0, gate_rect.x1, gate_rect.y1, gate_bg);
  fill::outline(dl, gate_rect, active_step ? c.border : c.border_disabled, border);
  const char* gtext = gate_on ? "ON" : "OFF";
  const ImVec2 gts = fonts.mono_bold->CalcTextSizeA(micro, FLT_MAX, 0.0f, gtext);
  dl->AddText(fonts.mono_bold, micro, ImVec2(gate_rect.cx() - gts.x * 0.5f, gate_rect.cy() - gts.y * 0.5f),
              to_u32(gate_fg), gtext);
  if (gate_focused) draw_focus_ring(dl, gate_rect, theme);
  pmo::gui::name_rect(("seq/gate/" + std::to_string(index)).c_str(), gate_rect);

  ImGui::SetCursorScreenPos({len_rect.x0, len_rect.y0});
  ImGui::InvisibleButton("##len", {len_rect.w(), len_rect.h()}, ImGuiButtonFlags_EnableNav);
  const bool len_hovered = ImGui::IsItemHovered();
  const bool len_active = ImGui::IsItemActive();
  const bool len_focused = keyboard_focused();
  if (ImGui::IsItemActivated()) {
    selected_step_ = index;
    length_drag_ = {};
    length_drag_.step = index;
    length_drag_.start_length = steps_[size_t(index)].length;
  }
  if (len_active && length_drag_.step == index) {
    const ImGuiIO& io = ImGui::GetIO();
    if (io.MouseDelta.y != 0.0f) {
      const float speed = io.KeyShift ? 0.1f : 1.0f;
      length_drag_.moved_y += io.MouseDelta.y * speed;
      const int delta_len = int(std::lround(-length_drag_.moved_y / (kLenDragPixels * s)));
      const int wanted = std::clamp(length_drag_.start_length + delta_len, 1, 16);
      if (wanted != steps_[size_t(index)].length) {
        if (edit_step(index, "length", wanted, !length_drag_.recorded)) length_drag_.recorded = true;
      }
    }
  } else if (length_drag_.step == index && !len_active) {
    length_drag_ = {};
  }
  if (len_hovered) {
    ImGui::SetKeyOwner(ImGuiKey_MouseWheelY, ImGui::GetID("##len_wheel"));
    const float wheel = ImGui::GetIO().MouseWheel;
    if (wheel != 0.0f) {
      selected_step_ = index;
      const int dir = wheel > 0.0f ? 1 : -1;
      const int wanted = std::clamp(steps_[size_t(index)].length + dir, 1, 16);
      if (wanted != steps_[size_t(index)].length) {
        const bool same_turn = wheel_step_ == index && ed_.edit_revision() == wheel_revision_ &&
                               ImGui::GetTime() - wheel_time_ <= kWheelPause;
        if (edit_step(index, "length", wanted, !same_turn)) {
          wheel_step_ = index;
          wheel_time_ = ImGui::GetTime();
          wheel_revision_ = ed_.edit_revision();
        }
      }
    }
  }
  if (len_hovered || len_active) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
  fill::rect(dl, len_rect.x0, len_rect.y0, len_rect.x1, len_rect.y1,
             len_hovered || len_active ? c.surface_elevated : c.panel);
  fill::outline(dl, len_rect, active_step ? c.border : c.border_disabled, border);
  const std::string ltext = std::to_string(steps_[size_t(index)].length);
  const ImVec2 lts = fonts.mono_bold->CalcTextSizeA(micro, FLT_MAX, 0.0f, ltext.c_str());
  dl->AddText(fonts.mono_bold, micro, ImVec2(len_rect.cx() - lts.x * 0.5f, len_rect.cy() - lts.y * 0.5f),
              to_u32(active_step ? c.ink : c.ink_muted), ltext.c_str());
  if (len_focused) draw_focus_ring(dl, len_rect, theme);
  pmo::gui::name_rect(("seq/len/" + std::to_string(index)).c_str(), len_rect);

  ImGui::PopID();
  return gate_pressed;
}

bool SequencerEditor::draw_columns(EditorDraw& ui) {
  bool activated = false;
  const float s = ui.s();
  const int active_count = sequencer_block::round_step_count(float(param_value("steps")));
  const float gap = kColumnGap * s;
  const float total_w = ui.area().w();
  const float col_w = std::max(1.0f, (total_w - gap * float(kStepCount - 1)) /
                                         float(kStepCount));
  const float top = ui.y();
  const float avail = ui.area().y1 - top - ui.row_height() - ui.gap();
  const float col_h = std::max(kColumnsHeight * s, avail);
  for (int i = 0; i < kStepCount; ++i) {
    const float x0 = ui.area().x0 + float(i) * (col_w + gap);
    const float x1 = i == kStepCount - 1 ? ui.area().x1 : x0 + col_w;
    if (draw_column(i, {x0, top, x1, top + col_h}, i < active_count)) activated = true;
  }
  ui.set_y(top + col_h + ui.gap());
  return activated;
}

void SequencerEditor::draw_footer(EditorDraw& ui) {
  const float s = ui.s();
  const auto& step = steps_[size_t(selected_step_)];
  ui.label("STEP " + std::to_string(selected_step_ + 1));

  const std::string val_shown = format_step_value(double(step.value));
  if (ImGui::GetActiveID() != ImGui::GetID("##seq_field_val"))
    std::snprintf(field_val_buf_.data(), field_val_buf_.size(), "%s", val_shown.c_str());
  const float val_lw = ui.text_width("VALUE");
  const Rect val_both = ui.place(val_lw + 6.0f * s + 72.0f * s);
  ui.text({val_both.x0, val_both.y0, val_both.x0 + val_lw, val_both.y1}, "VALUE", ui.colors().ink_muted);
  if (ui.input({val_both.x0 + val_lw + 6.0f * s, val_both.y0, val_both.x1, val_both.y1}, "##seq_field_val",
               "seq/field/value", field_val_buf_.data(), field_val_buf_.size(), true)) {
    const double parsed = parse_strict_number(field_val_buf_.data());
    if (!std::isfinite(parsed))
      message_ = "sequencer: step value must be finite in [-100, 100]";
    else
      edit_step(selected_step_, "value", parsed);
  }

  const std::string len_shown = std::to_string(step.length);
  if (ImGui::GetActiveID() != ImGui::GetID("##seq_field_len"))
    std::snprintf(field_len_buf_.data(), field_len_buf_.size(), "%s", len_shown.c_str());
  const float len_lw = ui.text_width("LENGTH");
  const Rect len_both = ui.place(len_lw + 6.0f * s + 52.0f * s);
  ui.text({len_both.x0, len_both.y0, len_both.x0 + len_lw, len_both.y1}, "LENGTH", ui.colors().ink_muted);
  if (ui.input({len_both.x0 + len_lw + 6.0f * s, len_both.y0, len_both.x1, len_both.y1}, "##seq_field_len",
               "seq/field/length", field_len_buf_.data(), field_len_buf_.size(), true)) {
    const double parsed = parse_strict_number(field_len_buf_.data());
    if (!std::isfinite(parsed))
      message_ = "sequencer: step length must be a whole number in 1..16";
    else
      edit_step(selected_step_, "length", parsed);
  }

  ui.next_row();
}

float SequencerEditor::draw_body(const Rect& view) {
  claim_keys();
  EditorDraw ui(look_, view);
  if (!message_.empty()) ui.note("seq/message", message_, true);
  const bool controls_activated = draw_controls(ui);
  const bool columns_activated = draw_columns(ui);
  draw_footer(ui);
  handle_keyboard(controls_activated || columns_activated);
  return ui.y();
}

void SequencerEditor::draw(const char* id) {
  if (!open_ || !sync()) return;
  const EditorFrame frame = begin_editor_window(id, "seq", bypass_module_label(ed_, module_) + " / SEQUENCER",
                                                kDefaultWidth, kDefaultHeight, place_, look_);
  if (!frame.visible) {
    end_editor_window();
    return;
  }
  EditorDraw(look_, frame.body).scroll("##seq_body", frame.body, body_scroll_,
                                      [this](const Rect& view) { return draw_body(view); });
  if (frame.close) close();
  end_editor_window();
}

}
