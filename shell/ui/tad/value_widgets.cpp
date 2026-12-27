// SPDX-License-Identifier: GPL-3.0-or-later
#include <tad/fill.h>
#include <tad/focus.h>
#include <tad/value_widgets.h>

#include <tad/tokens.h>

#include <pmo/gui/ui.h>

#include <imgui_internal.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>

namespace pmo::ui {

using pmo::gui::name_rect;

namespace {

struct Rectf {
  float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
  float w() const { return x1 - x0; }
  float h() const { return y1 - y0; }
  float cx() const { return (x0 + x1) * 0.5f; }
  float cy() const { return (y0 + y1) * 0.5f; }
  bool contains(ImVec2 p) const { return p.x >= x0 && p.x < x1 && p.y >= y0 && p.y < y1; }
};

struct LabelMetrics {
  float text_w = 0.0f;
  float content_w = 0.0f;
};

double js_round(double v) { return std::floor(v + 0.5); }

std::string upper(std::string s) {
  for (char& c : s)
    if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
  return s;
}

ImU32 color32(Color c, float alpha = 1.0f) {
  const int a = std::clamp(int(std::lround(double(c.a) * double(alpha))), 0, 255);
  return IM_COL32(c.r, c.g, c.b, a);
}

float line_height(float font_size) { return font_size * 1.35f; }

ImVec2 text_size(ImFont* font, float size, const char* text) {
  return font->CalcTextSizeA(size, FLT_MAX, 0.0f, text);
}

void name_rectf(const std::string& name, const Rectf& r) {
  name_rect(name.c_str(), {r.x0, r.y0, r.x1, r.y1});
}

void notify_before(const ValueWidgetOptions& options, ValueWidgetResult& res) {
  if (options.on_before_change) options.on_before_change();
  res.before_change = true;
}

void notify_change(const ValueWidgetOptions& options, double value, ValueWidgetResult& res) {
  if (options.on_change) options.on_change(value);
  res.changed = true;
}

void notify_commit(const ValueWidgetOptions& options, double value, ValueWidgetResult& res) {
  if (options.on_commit) options.on_commit(value);
  res.committed = true;
}

double clamp_clean(const ValueSpec& spec, const ValueWidgetOptions& options, double v) {
  double out = std::clamp(v, spec.min, spec.max);
  if (spec.type == "int") out = js_round(out);
  if (options.step > 0.0f) {
    out = js_round(out / double(options.step)) * double(options.step);
    out = std::clamp(out, spec.min, spec.max);
  }
  return out;
}

void reset_value(const ValueSpec& spec, const ValueWidgetOptions& options, double& value, ValueWidgetState& state,
                 ValueWidgetResult& res) {
  notify_before(options, res);
  value = clamp_clean(spec, options, spec.default_value);
  notify_change(options, value, res);
  notify_commit(options, value, res);
  res.reset = true;
  state.dragging = false;
  state.drag_moved = false;
  state.drag_before = false;
  state.pending_reset = false;
  state.last_click_valid = false;
  state.editing = false;
  state.invalid = false;
  state.invalid_seconds = 0.0f;
  state.focus_edit = false;
  state.edit_was_active = false;
}

void line_across(ImDrawList* dl, float x0, float x1, float y, float width, ImU32 color) {
  fill::rect(dl, x0, y - width * 0.5f, x1, y + width * 0.5f, color);
}

void line_down(ImDrawList* dl, float x, float y0, float y1, float width, ImU32 color) {
  fill::rect(dl, x - width * 0.5f, y0, x + width * 0.5f, y1, color);
}

bool near_last_click(const ValueWidgetState& state, ImVec2 mouse) {
  const ImGuiIO& io = ImGui::GetIO();
  const float dx = mouse.x - state.last_click_x, dy = mouse.y - state.last_click_y;
  return state.last_click_valid && ImGui::GetTime() - state.last_click_time <= io.MouseDoubleClickTime &&
         dx * dx + dy * dy <= io.MouseDoubleClickMaxDist * io.MouseDoubleClickMaxDist;
}

void begin_drag(const ValueSpec& spec, const ValueWidgetOptions& options, double value,
                ValueWidgetState& state, bool second_click) {
  const ImVec2 mouse = ImGui::GetIO().MousePos;
  state.pending_reset = second_click;
  state.dragging = true;
  state.drag_moved = false;
  state.drag_before = false;
  state.drag_sent = false;
  state.drag_start_x = state.drag_last_x = mouse.x;
  state.drag_start_y = state.drag_last_y = mouse.y;
  state.drag_last_value = value;
  state.drag_norm = val_to_norm(value, spec);
  if (options.on_select) options.on_select();
}

void move_to(const ValueSpec& spec, const ValueWidgetOptions& options, double& value,
             ValueWidgetState& state, ValueWidgetResult& res, double norm) {
  if (!state.drag_before) {
    notify_before(options, res);
    state.drag_before = true;
  }
  state.drag_norm = std::clamp(norm, 0.0, 1.0);
  const double next =
      clamp_clean(spec, options, norm_to_val(state.drag_norm, spec));
  if (next == value) return;
  value = next;
  state.drag_last_value = value;
  state.drag_sent = true;
  notify_change(options, value, res);
}

void drag_value(const ValueSpec& spec, const ValueWidgetOptions& options, double& value,
                ValueWidgetState& state, ValueWidgetResult& res, double travel, float scale) {
  const ImVec2 mouse = ImGui::GetIO().MousePos;
  if (!ImGui::IsMousePosValid(&mouse)) return;
  if (value != state.drag_last_value) {
    if (!state.drag_sent) state.drag_norm = val_to_norm(value, spec);
    state.drag_last_value = value;
  }
  state.drag_sent = false;
  if (std::fabs(travel) <= 1e-9) return;
  if (!state.drag_moved) {
    const float slop = 2.0f * scale;
    if (std::fabs(mouse.x - state.drag_start_x) <= slop && std::fabs(mouse.y - state.drag_start_y) <= slop) return;
    state.drag_moved = true;
  }
  state.drag_last_x = mouse.x;
  state.drag_last_y = mouse.y;
  move_to(spec, options, value, state, res,
          state.drag_norm + travel * (ImGui::GetIO().KeyShift ? kFineDrag : 1.0));
}

void end_drag(const ValueSpec& spec, const ValueWidgetOptions& options, double& value, ValueWidgetState& state,
              ValueWidgetResult& res) {
  if (!state.drag_moved && state.pending_reset) {
    reset_value(spec, options, value, state, res);
  } else {
    if (state.drag_before) notify_commit(options, value, res);
    state.pending_reset = false;
    state.last_click_valid = !state.drag_moved;
    state.last_click_time = ImGui::GetTime();
    state.last_click_x = state.drag_start_x;
    state.last_click_y = state.drag_start_y;
  }
  state.dragging = false;
  state.drag_moved = false;
  state.drag_before = false;
}

LabelMetrics measure_label(ImFont* font, float font_size, const std::string& label, bool modulated,
                           float badge_size, float gap) {
  const std::string text = upper(label);
  const float tw = text_size(font, font_size, text.c_str()).x;
  float cw = tw;
  if (modulated) cw += badge_size + gap;
  return {tw, cw};
}

gui::Rect paint_label(ImDrawList* dl, ImFont* font, float font_size, const std::string& label, bool modulated,
                 const std::string& base, float x0, float line_top, float line_h, Color text_color,
                 const ColorTokens& col, float badge_size, float gap, float alpha) {
  float x = x0;
  gui::Rect mark{};
  const float by = line_top + (line_h - badge_size) * 0.5f;
  if (modulated) {
    const Rectf br{x, by, x + badge_size, by + badge_size};
    const ImVec2 c{br.cx(), br.cy()};
    const float rad = badge_size * 0.70710678f;
    const ImVec2 pts[4] = {{c.x, c.y - rad}, {c.x + rad, c.y}, {c.x, c.y + rad}, {c.x - rad, c.y}};
    dl->AddConvexPolyFilled(pts, 4, color32(col.accent, alpha));
    name_rectf(base + "/badge/modulated", br);
    mark = {br.x0, br.y0, br.x1, br.y1};
    x += badge_size + gap;
  }
  const std::string text = upper(label);
  const float widest = text_size(font, font_size, text.c_str()).x;
  float top = line_top;
  for (size_t from = 0; from <= text.size();) {
    const size_t to = std::min(text.find('\n', from), text.size());
    const std::string line = text.substr(from, to - from);
    const ImVec2 ts = text_size(font, font_size, line.c_str());
    dl->AddText(font, font_size, ImVec2(x + (widest - ts.x) * 0.5f, top + (line_h - ts.y) * 0.5f),
                color32(text_color, alpha), line.c_str());
    top += line_h;
    from = to + 1;
  }
  return mark;
}

void begin_edit(ValueWidgetState& state, const ValueSpec& spec, double value) {
  state.editing = true;
  state.invalid = false;
  state.invalid_seconds = 0.0f;
  state.focus_edit = true;
  state.edit_was_active = false;
  const std::string text = format_spec_value(value, spec);
  std::snprintf(state.edit_text, sizeof(state.edit_text), "%s", text.c_str());
}

bool same_trimmed(std::string_view a, std::string_view b) {
  while (!a.empty() && std::isspace(static_cast<unsigned char>(a.front()))) a.remove_prefix(1);
  while (!a.empty() && std::isspace(static_cast<unsigned char>(a.back()))) a.remove_suffix(1);
  while (!b.empty() && std::isspace(static_cast<unsigned char>(b.front()))) b.remove_prefix(1);
  while (!b.empty() && std::isspace(static_cast<unsigned char>(b.back()))) b.remove_suffix(1);
  return a == b;
}

void inline_edit(const ValueUi& ui, const std::string& base, const ValueSpec& spec, double& value,
                 const ValueWidgetOptions& options, ValueWidgetState& state, ValueWidgetResult& res, float edit_x,
                 float edit_y, float edit_w) {
  const ColorTokens& col = ui.theme.colors().color;
  const float s = ui.theme.scale();
  const float micro = ui.theme.font_size(FontSize::Micro);
  const float edit_h = micro + 4.0f * s;
  const ImVec2 save_cursor = ImGui::GetCursorScreenPos();
  ImGui::SetCursorScreenPos(ImVec2(edit_x, edit_y));
  ImGui::SetNextItemWidth(edit_w);
  ImGui::PushFont(ui.fonts.mono, micro);
  ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(3.0f * s, 1.0f * s));
  ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 0.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
  fill::KeepColor keep(ImGui::GetWindowDrawList());
  fill::push_input_frame("##edit", {edit_x, edit_y, edit_x + edit_w, edit_y + ImGui::GetFrameHeight()}, col.surface_elevated,
                         col.surface_elevated);
  ImGui::PushStyleColor(ImGuiCol_Text, to_vec4(state.invalid ? col.status_error : col.ink));
  ImGui::PushStyleColor(ImGuiCol_TextSelectedBg, to_vec4(col.accent));
  if (state.focus_edit) ImGui::SetKeyboardFocusHere();
  const bool enter = ImGui::InputText("##edit", state.edit_text, sizeof(state.edit_text),
                                      ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
  fill::item_outline(state.invalid ? col.status_error : col.accent, kTokens.stroke.border * s);
  const bool active = ImGui::IsItemActive();
  const bool deactivated = ImGui::IsItemDeactivated();
  const ImVec2 emin = ImGui::GetItemRectMin();
  const ImVec2 emax = ImGui::GetItemRectMax();
  name_rect((base + "/edit").c_str(), {emin.x, emin.y, emax.x, emax.y});
  if (active) state.focus_edit = false;
  const bool escape = ImGui::IsKeyPressed(ImGuiKey_Escape);
  const bool was_active = state.edit_was_active;
  state.edit_was_active = active;
  ImGui::PopStyleColor(5);
  ImGui::PopStyleVar(3);
  ImGui::PopFont();
  ImGui::SetCursorScreenPos(save_cursor);
  (void)edit_h;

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
    const std::string current_text = format_spec_value(value, spec);
    if (same_trimmed(state.edit_text, current_text)) {
      state.editing = false;
      state.invalid = false;
      state.invalid_seconds = 0.0f;
      state.focus_edit = false;
      state.edit_was_active = false;
      state.refocus = enter;
      return;
    }
    const double parsed = parse_user_typed_value(state.edit_text, spec);
    const bool valid = !std::isnan(parsed) && parsed >= spec.min - 0.001 && parsed <= spec.max + 0.001;
    if (valid) {
      const double nv = clamp_clean(spec, options, parsed);
      if (nv != value) {
        notify_before(options, res);
        value = nv;
        notify_change(options, value, res);
        notify_commit(options, value, res);
      }
      state.editing = false;
      state.invalid = false;
      state.invalid_seconds = 0.0f;
      state.focus_edit = false;
      state.edit_was_active = false;
      state.refocus = enter;
      return;
    }
    state.invalid = true;
    state.invalid_seconds = 0.45f;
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
}

bool handle_keys(const ValueSpec& spec, const ValueWidgetOptions& options, double& value, ValueWidgetState& state,
                 ValueWidgetResult& res, bool can_edit, bool hovered, bool focused) {
  if (options.disabled || state.editing) return false;
  ImGuiIO& io = ImGui::GetIO();
  if (io.WantTextInput || !(hovered || focused)) return false;
  const ImGuiID owner = ImGui::GetItemID();
  for (const ImGuiKey key : {ImGuiKey_Backspace, ImGuiKey_Delete, ImGuiKey_Enter, ImGuiKey_Home, ImGuiKey_End,
                             ImGuiKey_LeftArrow, ImGuiKey_RightArrow, ImGuiKey_UpArrow, ImGuiKey_DownArrow})
    ImGui::SetKeyOwner(key, owner);
  if (ImGui::IsKeyPressed(ImGuiKey_Backspace) || ImGui::IsKeyPressed(ImGuiKey_Delete)) {
    ImGui::NavMoveRequestCancel();
    reset_value(spec, options, value, state, res);
    return true;
  }
  if (can_edit && ImGui::IsKeyPressed(ImGuiKey_Enter)) {
    ImGui::NavMoveRequestCancel();
    begin_edit(state, spec, value);
    res.editing = true;
    return true;
  }
  bool home = ImGui::IsKeyPressed(ImGuiKey_Home);
  bool end = ImGui::IsKeyPressed(ImGuiKey_End);
  bool right = ImGui::IsKeyPressed(ImGuiKey_RightArrow) || ImGui::IsKeyPressed(ImGuiKey_UpArrow);
  bool left = ImGui::IsKeyPressed(ImGuiKey_LeftArrow) || ImGui::IsKeyPressed(ImGuiKey_DownArrow);
  if (!home && !end && !right && !left) return false;
  ImGui::NavMoveRequestCancel();
  double nv = value;
  if (home) {
    nv = spec.min;
  } else if (end) {
    nv = spec.max;
  } else {
    if (spec.type == "int") {
      nv = js_round(value) + (right ? 1.0 : -1.0);
    } else {
      const double cur = val_to_norm(value, spec);
      const double step = io.KeyShift ? 0.001 : 0.01;
      const double next = std::clamp(cur + (right ? step : -step), 0.0, 1.0);
      nv = norm_to_val(next, spec);
      if (std::fabs(nv - value) < double(options.step)) nv = value + (right ? 1.0 : -1.0) * double(options.step);
    }
  }
  nv = clamp_clean(spec, options, nv);
  if (nv == value) return true;
  notify_before(options, res);
  value = nv;
  notify_change(options, value, res);
  notify_commit(options, value, res);
  return true;
}

}

void draw_value_inline_edit(const ValueUi& ui, const char* id, const std::string& base, const ValueSpec& spec,
                            double& value, const ValueWidgetOptions& options, ValueWidgetState& state, float x,
                            float y, float w) {
  ValueWidgetResult res;
  ImGui::PushID(id);
  inline_edit(ui, base, spec, value, options, state, res, x, y, w);
  ImGui::PopID();
}

ValueWidgetResult draw_knob(const ValueUi& ui, const char* id, const ValueSpec& spec, double& value,
                            const ValueWidgetOptions& options, ValueWidgetState& state) {
  ValueWidgetResult res;
  const ColorTokens& col = ui.theme.colors().color;
  const float s = ui.theme.scale();
  const float micro = ui.theme.font_size(FontSize::Micro);
  const float lh = line_height(micro);
  const float gap = 3.0f * s;
  const float badge = 5.0f * s;
  const float badge_gap = 3.0f * s;
  const float logical_size = options.size > 0.0f ? options.size : float(kTokens.component.knob_size);
  const float size = logical_size * s;
  const bool show_readout = logical_size >= 40.0f;
  const float alpha = options.disabled ? 0.36f : 1.0f;
  const std::string base = options.name.empty() ? std::string(id) : options.name;
  const std::string label = upper(options.label);
  const std::string readout = format_spec_value(value, spec);
  const LabelMetrics lm = measure_label(ui.fonts.mono_bold, micro, label, options.modulated, badge, badge_gap);
  const float ro_text_w = text_size(ui.fonts.mono, micro, readout.c_str()).x;
  const float ro_box_w = show_readout ? std::max(44.0f * s, ro_text_w) : 0.0f;
  const float edit_w = 62.0f * s;
  float wrap_w = std::max(size, lm.content_w);
  if (show_readout) wrap_w = std::max(wrap_w, state.editing ? std::max(ro_box_w, edit_w) : ro_box_w);
  const float label_h = lh * float(std::max(1, options.label_rows));
  const float wrap_h = size + gap + label_h + (show_readout ? gap + lh : 0.0f);
  const ImVec2 start = ImGui::GetCursorScreenPos();
  const Rectf box{start.x, start.y, start.x + wrap_w, start.y + wrap_h};
  const float cx = box.cx();
  const Rectf svg{cx - size * 0.5f, start.y, cx + size * 0.5f, start.y + size};
  const float label_top = svg.y1 + gap;
  const Rectf label_box{cx - lm.content_w * 0.5f, label_top, cx + lm.content_w * 0.5f, label_top + label_h};
  const float ro_top = label_top + label_h + gap;
  const Rectf ro_box{cx - ro_box_w * 0.5f, ro_top, cx + ro_box_w * 0.5f, ro_top + lh};
  const float edit_h = micro + 4.0f * s;
  const float edit_y = ro_top + (lh - edit_h) * 0.5f;
  const float edit_x = cx - edit_w * 0.5f;

  ImGui::PushID(id);
  name_rectf(base, box);
  name_rectf(base + "/svg", svg);
  if (show_readout) name_rectf(base + "/readout", ro_box);
  name_rectf(base + "/label", label_box);

  bool hovered = false, focused = false;
  if (state.editing) {
    ImGui::Dummy(ImVec2(wrap_w, wrap_h));
  } else {
    if (state.refocus) {
      ImGui::SetKeyboardFocusHere();
      state.refocus = false;
    }
    ImGui::PushItemFlag(ImGuiItemFlags_Inputable, true);
    ImGui::InvisibleButton("##widget", ImVec2(wrap_w, wrap_h),
                           options.disabled ? ImGuiButtonFlags_None : ImGuiButtonFlags_EnableNav);
    ImGui::PopItemFlag();
    hovered = ImGui::IsItemHovered();
    focused = ImGui::IsItemFocused();
    const bool clicked = ImGui::IsItemClicked(0);
    const bool active = ImGui::IsItemActive();
    const bool deactivated = ImGui::IsItemDeactivated();
    const ImVec2 mp = ImGui::GetIO().MousePos;
    if (!options.disabled) {
      if (clicked) {
        const bool second_click = near_last_click(state, mp);
        state.last_click_valid = false;
        if (svg.contains(mp)) {
          begin_drag(spec, options, value, state, second_click);
        } else if (show_readout && ro_box.contains(mp)) {
          state.pending_reset = false;
          begin_edit(state, spec, value);
        } else {
          state.pending_reset = false;
        }
      }
      if (state.dragging) {
        if (active || deactivated)
          drag_value(spec, options, value, state, res, (double(state.drag_last_y) - double(mp.y)) / (kDragPixels * double(s)), s);
        if (deactivated) end_drag(spec, options, value, state, res);
      } else {
        handle_keys(spec, options, value, state, res, show_readout, hovered, focused);
      }
    }
  }

  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float dot_r = (logical_size >= 80.0f ? 2.4f : logical_size >= 54.0f ? 2.0f : 1.4f) * s;
  const float r = size * 0.5f - dot_r - 1.0f * s;
  const int dot_count = logical_size >= 75.0f ? 19 : 17;
  const auto dot_at = [&](double v) { return int(js_round(val_to_norm(v, spec) * double(dot_count - 1))); };
  const double norm = val_to_norm(value, spec);
  const int active_idx = dot_at(value);
  const int first_idx = spec.centred ? dot_at(0.0) : 0;
  const float cx_svg = svg.cx(), cy_svg = svg.cy();
  for (int i = 0; i < dot_count; ++i) {
    const double rad = (135.0 + (double(i) / double(dot_count - 1)) * 270.0) * 3.14159265358979323846 / 180.0;
    const float dx = cx_svg + float(std::cos(rad) * double(r));
    const float dy = cy_svg + float(std::sin(rad) * double(r));
    const bool lit = i >= std::min(first_idx, active_idx) && i <= std::max(first_idx, active_idx);
    const Color dc = lit ? (options.modulated ? col.accent : col.knob_dot_active) : col.knob_dot_inactive;
    dl->AddCircleFilled(ImVec2(dx, dy), dot_r, color32(dc, alpha), 16);
  }
  dl->AddCircleFilled(ImVec2(cx_svg, cy_svg), r * 0.68f, color32(col.knob_body, alpha), 32);
  {
    const double rad = (135.0 + norm * 270.0) * 3.14159265358979323846 / 180.0;
    const float nx1 = cx_svg + float(std::cos(rad) * double(r * 0.22));
    const float ny1 = cy_svg + float(std::sin(rad) * double(r * 0.22));
    const float nx2 = cx_svg + float(std::cos(rad) * double(r * 0.61));
    const float ny2 = cy_svg + float(std::sin(rad) * double(r * 0.61));
    const float nw = (logical_size >= 75.0f ? 2.6f : logical_size >= 50.0f ? 2.2f : 1.7f) * s;
    dl->AddLine(ImVec2(nx1, ny1), ImVec2(nx2, ny2), color32(col.knob_notch, alpha), nw);
  }
  if (options.modulated) {
    dl->AddCircleFilled(ImVec2(cx_svg, svg.y1 - 2.0f * s), 2.2f * s, color32(col.accent, alpha), 16);
  }
  const Color label_color = options.selected ? col.accent : col.ink;
  res.modulation_mark = paint_label(dl, ui.fonts.mono_bold, micro, label, options.modulated, base, label_box.x0,
                                    label_top, lh, label_color, col, badge, badge_gap, alpha);
  if (show_readout) {
    const ImVec2 ts = text_size(ui.fonts.mono, micro, readout.c_str());
    const float tx = ro_box.cx() - ts.x * 0.5f;
    const float ty = ro_top + (lh - ts.y) * 0.5f;
    dl->AddText(ui.fonts.mono, micro, ImVec2(tx, ty), color32(col.ink_muted, alpha), readout.c_str());
  }
  if (focused && focus_ring_visible() && !options.disabled)
    draw_focus_ring(dl, gui::Rect{box.x0, box.y0, box.x1, box.y1}, ui.theme);
  if (state.editing) {
    inline_edit(ui, base, spec, value, options, state, res, edit_x, edit_y, edit_w);
  }
  ImGui::PopID();
  ImGui::SetCursorScreenPos(ImVec2(start.x, start.y + wrap_h));
  ImGui::Dummy(ImVec2(0.0f, 0.0f));
  res.value = value;
  res.editing = state.editing;
  res.invalid = state.invalid;
  res.focused = focused;
  res.hovered = hovered;
  res.dragging = state.dragging;
  return res;
}

ValueWidgetResult draw_vslider(const ValueUi& ui, const char* id, const ValueSpec& spec, double& value,
                               const ValueWidgetOptions& options, ValueWidgetState& state) {
  ValueWidgetResult res;
  const ColorTokens& col = ui.theme.colors().color;
  const float s = ui.theme.scale();
  const float micro = ui.theme.font_size(FontSize::Micro);
  const float lh = line_height(micro);
  const float gap = 4.0f * s;
  const float badge = 5.0f * s;
  const float badge_gap = 3.0f * s;
  const float width = 26.0f * s;
  const float height = (options.height > 0.0f ? options.height : 104.0f) * s;
  const float alpha = options.disabled ? 0.36f : 1.0f;
  const std::string base = options.name.empty() ? std::string(id) : options.name;
  const std::string label = upper(options.label);
  const LabelMetrics lm = measure_label(ui.fonts.mono_bold, micro, label, options.modulated, badge, badge_gap);
  const float wrap_w = std::max(width, lm.content_w);
  const float label_h = lh * float(std::max(1, options.label_rows));
  const float wrap_h = height + gap + label_h;
  const ImVec2 start = ImGui::GetCursorScreenPos();
  const Rectf box{start.x, start.y, start.x + wrap_w, start.y + wrap_h};
  const float cx = box.cx();
  const Rectf svg{cx - width * 0.5f, start.y, cx + width * 0.5f, start.y + height};
  const float label_top = svg.y1 + gap;
  const Rectf label_box{cx - lm.content_w * 0.5f, label_top, cx + lm.content_w * 0.5f, label_top + label_h};

  ImGui::PushID(id);
  name_rectf(base, box);
  name_rectf(base + "/svg", svg);
  name_rectf(base + "/label", label_box);

  bool hovered = false, focused = false;
  if (!state.editing) {
    if (state.refocus) {
      ImGui::SetKeyboardFocusHere();
      state.refocus = false;
    }
    ImGui::PushItemFlag(ImGuiItemFlags_Inputable, true);
    ImGui::InvisibleButton("##widget", ImVec2(wrap_w, wrap_h),
                           options.disabled ? ImGuiButtonFlags_None : ImGuiButtonFlags_EnableNav);
    ImGui::PopItemFlag();
    hovered = ImGui::IsItemHovered();
    focused = ImGui::IsItemFocused();
    const bool clicked = ImGui::IsItemClicked(0);
    const bool active = ImGui::IsItemActive();
    const bool deactivated = ImGui::IsItemDeactivated();
    const ImVec2 mp = ImGui::GetIO().MousePos;
    if (!options.disabled) {
      if (clicked) {
        const bool second_click = near_last_click(state, mp);
        state.last_click_valid = false;
        if (svg.contains(mp)) {
          begin_drag(spec, options, value, state, second_click);
        } else {
          state.pending_reset = false;
        }
      }
      if (state.dragging) {
        if (active || deactivated)
          drag_value(spec, options, value, state, res, (double(state.drag_last_y) - double(mp.y)) / (kDragPixels * double(s)), s);
        if (deactivated) end_drag(spec, options, value, state, res);
      } else {
        handle_keys(spec, options, value, state, res, false, hovered, focused);
      }
    }
  }

  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float cxs = svg.cx();
  const float pad_y = 6.0f * s;
  const float track_h = height - 2.0f * pad_y;
  for (int i = 0; i <= 10; ++i) {
    const float ty = svg.y0 + pad_y + (float(i) / 10.0f) * track_h;
    const float w = (i == 0 || i == 5 || i == 10) ? 6.0f * s : 4.0f * s;
    line_across(dl, cxs - w - 2.0f * s, cxs - 3.0f * s, ty, 1.0f * s, color32(col.slider_tick, alpha));
    line_across(dl, cxs + 3.0f * s, cxs + w + 2.0f * s, ty, 1.0f * s, color32(col.slider_tick, alpha));
  }
  line_down(dl, cxs, svg.y0 + pad_y, svg.y1 - pad_y, kTokens.stroke.cable * s, color32(col.slider_track, alpha));
  const double norm = val_to_norm(value, spec);
  const float thumb_y = svg.y0 + pad_y + float(1.0 - norm) * track_h - 3.0f * s;
  const Rectf thumb{cxs - 7.0f * s, thumb_y, cxs + 7.0f * s, thumb_y + 6.0f * s};
  fill::rect(dl, thumb.x0, thumb.y0, thumb.x1, thumb.y1, color32(col.slider_thumb, alpha));
  fill::outline(dl, {thumb.x0, thumb.y0, thumb.x1, thumb.y1}, color32(col.ink, alpha), kTokens.stroke.border * s);
  name_rectf(base + "/thumb", thumb);
  const Color label_color = options.selected ? col.accent : col.ink;
  res.modulation_mark = paint_label(dl, ui.fonts.mono_bold, micro, label, options.modulated, base, label_box.x0,
                                    label_top, lh, label_color, col, badge, badge_gap, alpha);
  if (focused && focus_ring_visible() && !options.disabled)
    draw_focus_ring(dl, gui::Rect{box.x0, box.y0, box.x1, box.y1}, ui.theme);
  ImGui::PopID();
  ImGui::SetCursorScreenPos(ImVec2(start.x, start.y + wrap_h));
  ImGui::Dummy(ImVec2(0.0f, 0.0f));
  res.value = value;
  res.editing = state.editing;
  res.invalid = state.invalid;
  res.focused = focused;
  res.hovered = hovered;
  res.dragging = state.dragging;
  return res;
}

ValueWidgetResult draw_tick_slider(const ValueUi& ui, const char* id, const ValueSpec& spec, double& value,
                                   const ValueWidgetOptions& options, ValueWidgetState& state) {
  ValueWidgetResult res;
  const ColorTokens& col = ui.theme.colors().color;
  const float s = ui.theme.scale();
  const float micro = ui.theme.font_size(FontSize::Micro);
  const float lh = line_height(micro);
  const float head_h = 15.0f * s;
  const float track_h = 18.0f * s;
  const float gap = 3.0f * s;
  const float alpha = options.disabled ? 0.36f : 1.0f;
  const std::string base = options.name.empty() ? std::string(id) : options.name;
  const std::string label = upper(options.label);
  const bool has_label = !options.label.empty();
  const float badge = 5.0f * s;
  const float badge_gap = 4.0f * s;
  const LabelMetrics lm = measure_label(ui.fonts.mono_bold, micro, label, options.modulated, badge, badge_gap);
  const std::string value_text = format_spec_value(value, spec);
  const float value_text_w = text_size(ui.fonts.mono_bold, micro, value_text.c_str()).x;
  const float edit_w = 62.0f * s;
  const float logical_w = options.width > 0.0f ? options.width : 200.0f;
  const float min_w = lm.content_w + 8.0f * s + (state.editing ? edit_w : value_text_w);
  const float wrap_w = std::max(logical_w * s, min_w);
  const float wrap_h = has_label ? head_h + gap + track_h : track_h;
  const ImVec2 start = ImGui::GetCursorScreenPos();
  const Rectf box{start.x, start.y, start.x + wrap_w, start.y + wrap_h};
  const Rectf head{start.x, start.y, start.x + wrap_w, start.y + head_h};
  const float track_y = has_label ? start.y + head_h + gap : start.y;
  const Rectf track{start.x, track_y, start.x + wrap_w, track_y + track_h};
  const float line_top = start.y + (head_h - lh) * 0.5f;
  const Rectf label_box{start.x, line_top, start.x + lm.content_w, line_top + lh};
  const float val_x = start.x + wrap_w - value_text_w;
  const Rectf value_box{val_x, start.y, start.x + wrap_w, start.y + head_h};
  const float edit_h = micro + 4.0f * s;
  const float edit_y = start.y + (head_h - edit_h) * 0.5f;
  const float edit_x = start.x + wrap_w - edit_w;

  ImGui::PushID(id);
  name_rectf(base, box);
  if (has_label) {
    name_rectf(base + "/head", head);
    name_rectf(base + "/label", label_box);
  }
  name_rectf(base + "/track", track);

  bool hovered = false, focused = false;
  if (state.editing) {
    ImGui::Dummy(ImVec2(wrap_w, wrap_h));
  } else {
    if (state.refocus) {
      ImGui::SetKeyboardFocusHere();
      state.refocus = false;
    }
    ImGui::PushItemFlag(ImGuiItemFlags_Inputable, true);
    ImGui::InvisibleButton("##widget", ImVec2(wrap_w, wrap_h),
                           options.disabled ? ImGuiButtonFlags_None : ImGuiButtonFlags_EnableNav);
    ImGui::PopItemFlag();
    hovered = ImGui::IsItemHovered();
    focused = ImGui::IsItemFocused();
    const bool clicked = ImGui::IsItemClicked(0);
    const bool active = ImGui::IsItemActive();
    const bool deactivated = ImGui::IsItemDeactivated();
    const ImVec2 mp = ImGui::GetIO().MousePos;
    if (!options.disabled) {
      if (clicked) {
        const bool second_click = near_last_click(state, mp);
        state.last_click_valid = false;
        if (track.contains(mp)) {
          begin_drag(spec, options, value, state, second_click);
        } else if (has_label && value_box.contains(mp)) {
          state.pending_reset = false;
          begin_edit(state, spec, value);
        } else {
          state.pending_reset = false;
        }
      }
      if (state.dragging) {
        const double travel = track.w() * (190.0f / 200.0f);
        if (active || deactivated)
          drag_value(spec, options, value, state, res,
                     (double(mp.x) - double(state.drag_last_x)) / travel, s);
        if (deactivated) end_drag(spec, options, value, state, res);
      } else {
        handle_keys(spec, options, value, state, res, has_label, hovered, focused);
      }
    }
  }

  ImDrawList* dl = ImGui::GetWindowDrawList();
  const int ticks = std::max(2, options.ticks);
  const float pad_x = track.w() * (5.0f / 200.0f);
  const float track_w = track.w() * (190.0f / 200.0f);
  for (int i = 0; i < ticks; ++i) {
    const float tx = track.x0 + pad_x + (float(i) / float(ticks - 1)) * track_w;
    const bool major = i == 0 || i == ticks - 1 || i == ticks / 2;
    line_down(dl, tx, track.y0 + (major ? 3.0f : 6.0f) * s, track.y0 + (major ? 15.0f : 12.0f) * s,
              kTokens.stroke.hairline * s, color32(col.slider_tick, alpha));
  }
  line_across(dl, track.x0 + pad_x, track.x0 + pad_x + track_w, track.y0 + 9.0f * s, kTokens.stroke.cable * s,
              color32(col.slider_track, alpha));
  const double norm = val_to_norm(value, spec);
  const float px = track.x0 + pad_x + float(norm) * track_w;
  float fill_x0 = track.x0 + pad_x;
  float fill_x1 = px;
  if (spec.centred) {
    const double znorm = val_to_norm(0.0, spec);
    const float zx = track.x0 + pad_x + float(znorm) * track_w;
    fill_x0 = std::min(zx, px);
    fill_x1 = std::max(zx, px);
  }
  const Color fill_color = (options.accent_thumb || options.modulated) ? col.accent : col.ink;
  fill::rect(dl, fill_x0, track.y0 + 7.0f * s, fill_x1, track.y0 + 11.0f * s, color32(fill_color, alpha));
  const float thumb_w = std::min(track.w() * (6.0f / 200.0f), 8.0f * s);
  const float thumb_x = px - thumb_w * 0.5f;
  const Rectf thumb{thumb_x, track.y0 + 2.0f * s, thumb_x + thumb_w, track.y0 + 16.0f * s};
  const Color thumb_fill = options.accent_thumb ? col.slider_thumb : col.slider_thumb_neutral;
  fill::rect(dl, thumb.x0, thumb.y0, thumb.x1, thumb.y1, color32(thumb_fill, alpha));
  fill::outline(dl, {thumb.x0, thumb.y0, thumb.x1, thumb.y1}, color32(col.ink, alpha), kTokens.stroke.border * s);
  name_rectf(base + "/thumb", thumb);
  if (has_label) {
    const Color label_color = options.selected ? col.accent : col.ink_muted;
    res.modulation_mark = paint_label(dl, ui.fonts.mono_bold, micro, label, options.modulated, base, label_box.x0,
                                      line_top, lh, label_color, col, badge, badge_gap, alpha);
    const ImVec2 vts = text_size(ui.fonts.mono_bold, micro, value_text.c_str());
    const float vy = line_top + (lh - vts.y) * 0.5f;
    dl->AddText(ui.fonts.mono_bold, micro, ImVec2(val_x, vy), color32(col.ink, alpha), value_text.c_str());
    name_rectf(base + "/value", value_box);
  }
  if (focused && focus_ring_visible() && !options.disabled)
    draw_focus_ring(dl, gui::Rect{box.x0, box.y0, box.x1, box.y1}, ui.theme);
  if (state.editing) {
    inline_edit(ui, base, spec, value, options, state, res, edit_x, edit_y, edit_w);
  }
  ImGui::PopID();
  ImGui::SetCursorScreenPos(ImVec2(start.x, start.y + wrap_h));
  ImGui::Dummy(ImVec2(0.0f, 0.0f));
  res.value = value;
  res.editing = state.editing;
  res.invalid = state.invalid;
  res.focused = focused;
  res.hovered = hovered;
  res.dragging = state.dragging;
  return res;
}

}
