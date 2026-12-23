// SPDX-License-Identifier: GPL-3.0-or-later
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


LabelMetrics measure_label(ImFont* font, float font_size, const std::string& label, bool modulated, bool exposed,
                           float badge_size, float gap) {
  const std::string text = upper(label);
  const float tw = text_size(font, font_size, text.c_str()).x;
  float cw = tw;
  if (modulated) cw += badge_size + gap;
  if (exposed) cw += badge_size + gap;
  return {tw, cw};
}

void paint_label(ImDrawList* dl, ImFont* font, float font_size, const std::string& label, bool modulated,
                 bool exposed, const std::string& base, float x0, float line_top, float line_h, Color text_color,
                 const ColorTokens& col, float badge_size, float gap, float s, float alpha) {
  float x = x0;
  const float by = line_top + (line_h - badge_size) * 0.5f;
  if (modulated) {
    const Rectf br{x, by, x + badge_size, by + badge_size};
    const ImVec2 c{br.cx(), br.cy()};
    const float rad = badge_size * 0.70710678f;
    const ImVec2 pts[4] = {{c.x, c.y - rad}, {c.x + rad, c.y}, {c.x, c.y + rad}, {c.x - rad, c.y}};
    dl->AddConvexPolyFilled(pts, 4, color32(col.accent, alpha));
    name_rectf(base + "/badge/modulated", br);
    x += badge_size + gap;
  }
  if (exposed) {
    const Rectf br{x, by, x + badge_size, by + badge_size};
    dl->AddRectFilled(ImVec2(br.x0, br.y0), ImVec2(br.x1, br.y1), color32(col.panel, alpha));
    dl->AddRect(ImVec2(br.x0 + 0.5f * s, br.y0 + 0.5f * s), ImVec2(br.x1 - 0.5f * s, br.y1 - 0.5f * s),
                color32(col.ink, alpha), 0.0f, 0, 1.0f * s);
    name_rectf(base + "/badge/exposed", br);
    x += badge_size + gap;
  }
  const std::string text = upper(label);
  const ImVec2 ts = text_size(font, font_size, text.c_str());
  const float ty = line_top + (line_h - ts.y) * 0.5f;
  dl->AddText(font, font_size, ImVec2(x, ty), color32(text_color, alpha), text.c_str());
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
  ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, kTokens.stroke.border * s);
  ImGui::PushStyleColor(ImGuiCol_FrameBg, to_vec4(col.surface_elevated));
  ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, to_vec4(col.surface_elevated));
  ImGui::PushStyleColor(ImGuiCol_FrameBgActive, to_vec4(col.surface_elevated));
  ImGui::PushStyleColor(ImGuiCol_Border, to_vec4(state.invalid ? col.status_error : col.accent));
  ImGui::PushStyleColor(ImGuiCol_Text, to_vec4(state.invalid ? col.status_error : col.ink));
  ImGui::PushStyleColor(ImGuiCol_TextSelectedBg, to_vec4(col.accent));
  if (state.focus_edit) ImGui::SetKeyboardFocusHere();
  const bool enter = ImGui::InputText("##edit", state.edit_text, sizeof(state.edit_text),
                                      ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
  const bool active = ImGui::IsItemActive();
  const bool deactivated = ImGui::IsItemDeactivated();
  const ImVec2 emin = ImGui::GetItemRectMin();
  const ImVec2 emax = ImGui::GetItemRectMax();
  name_rect((base + "/edit").c_str(), {emin.x, emin.y, emax.x, emax.y});
  if (active) state.focus_edit = false;
  const bool escape = ImGui::IsKeyPressed(ImGuiKey_Escape);
  const bool was_active = state.edit_was_active;
  state.edit_was_active = active;
  ImGui::PopStyleColor(6);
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

void draw_focus_ring(ImDrawList* dl, const Rectf& base, float s, Color accent, float alpha) {
  const float off = 1.0f * s;
  dl->AddRect(ImVec2(base.x0 - off, base.y0 - off), ImVec2(base.x1 + off, base.y1 + off), color32(accent, alpha),
              0.0f, 0, 2.0f * s);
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
      const double cur = val_to_norm(value, spec.min, spec.max, spec.taper, spec.centred);
      const double step = io.KeyShift ? 0.001 : 0.01;
      const double next = std::clamp(cur + (right ? step : -step), 0.0, 1.0);
      nv = norm_to_val(next, spec.min, spec.max, spec.taper, spec.centred);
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
  const LabelMetrics lm = measure_label(ui.fonts.mono_bold, micro, label, options.modulated, options.exposed, badge,
                                        badge_gap);
  const float ro_text_w = text_size(ui.fonts.mono, micro, readout.c_str()).x;
  const float ro_box_w = show_readout ? std::max(44.0f * s, ro_text_w) : 0.0f;
  const float edit_w = 62.0f * s;
  float wrap_w = std::max(size, lm.content_w);
  if (show_readout) wrap_w = std::max(wrap_w, state.editing ? std::max(ro_box_w, edit_w) : ro_box_w);
  const float wrap_h = size + gap + lh + (show_readout ? gap + lh : 0.0f);
  const ImVec2 start = ImGui::GetCursorScreenPos();
  const Rectf box{start.x, start.y, start.x + wrap_w, start.y + wrap_h};
  const float cx = box.cx();
  const Rectf svg{cx - size * 0.5f, start.y, cx + size * 0.5f, start.y + size};
  const float label_top = svg.y1 + gap;
  const Rectf label_box{cx - lm.content_w * 0.5f, label_top, cx + lm.content_w * 0.5f, label_top + lh};
  const float ro_top = label_top + lh + gap;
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
    const bool shift = ImGui::GetIO().KeyShift;
    if (!options.disabled) {
      if (clicked) {
        const bool near_click =
            state.last_click_valid && (ImGui::GetTime() - state.last_click_time) <= ImGui::GetIO().MouseDoubleClickTime &&
            (std::pow(mp.x - state.last_click_x, 2.0f) + std::pow(mp.y - state.last_click_y, 2.0f)) <=
                ImGui::GetIO().MouseDoubleClickMaxDist * ImGui::GetIO().MouseDoubleClickMaxDist;
        const bool is_dbl = near_click;
        state.last_click_valid = false;
        if (svg.contains(mp)) {
          state.pending_reset = is_dbl;
          state.dragging = true;
          state.drag_moved = false;
          state.drag_before = false;
          state.drag_start_x = mp.x;
          state.drag_start_y = mp.y;
          state.drag_last_y = mp.y;
          state.drag_last_value = value;
          state.drag_start_norm = val_to_norm(value, spec.min, spec.max, spec.taper, spec.centred);
          if (options.on_select) options.on_select();
        } else if (show_readout && ro_box.contains(mp)) {
          state.pending_reset = false;
          begin_edit(state, spec, value);
        } else {
          state.pending_reset = false;
        }
      }
      if (state.dragging) {
        if (active || deactivated) {
          if (mp.y == state.drag_last_y && value != state.drag_last_value) {
            state.drag_start_y = mp.y;
            state.drag_start_norm = val_to_norm(value, spec.min, spec.max, spec.taper, spec.centred);
          }
          state.drag_last_y = mp.y;
          state.drag_last_value = value;
          const double dy = (double(state.drag_start_y) - double(mp.y)) / double(s);
          if (std::fabs(dy) > 0.0001) {
            if (!state.drag_before) {
              notify_before(options, res);
              state.drag_before = true;
            }
            state.drag_moved = true;
            const double norm =
                std::clamp(state.drag_start_norm + dy / (shift ? 700.0 : 140.0), 0.0, 1.0);
            const double nv = clamp_clean(spec, options, norm_to_val(norm, spec.min, spec.max, spec.taper, spec.centred));
            if (nv != value) {
              value = nv;
              state.drag_last_value = value;
              notify_change(options, value, res);
            }
          }
        }
        if (deactivated) {
          if (state.drag_moved) {
            notify_commit(options, value, res);
            state.last_click_valid = false;
            state.pending_reset = false;
          } else if (state.pending_reset) {
            reset_value(spec, options, value, state, res);
          } else {
            state.last_click_valid = true;
            state.last_click_time = ImGui::GetTime();
            state.last_click_x = mp.x;
            state.last_click_y = mp.y;
          }
          state.dragging = false;
          state.drag_moved = false;
          state.drag_before = false;
        }
      } else {
        handle_keys(spec, options, value, state, res, show_readout, hovered, focused);
      }
    }
  }

  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float dot_r = (logical_size >= 80.0f ? 2.4f : logical_size >= 54.0f ? 2.0f : 1.4f) * s;
  const float r = size * 0.5f - dot_r - 1.0f * s;
  const int dot_count = logical_size >= 75.0f ? 19 : 17;
  const int center_idx = dot_count / 2;
  const double norm = val_to_norm(value, spec.min, spec.max, spec.taper, spec.centred);
  const int active_idx = int(js_round(norm * double(dot_count - 1)));
  const float cx_svg = svg.cx(), cy_svg = svg.cy();
  for (int i = 0; i < dot_count; ++i) {
    const double rad = (135.0 + (double(i) / double(dot_count - 1)) * 270.0) * 3.14159265358979323846 / 180.0;
    const float dx = cx_svg + float(std::cos(rad) * double(r));
    const float dy = cy_svg + float(std::sin(rad) * double(r));
    const bool lit = spec.centred ? (i >= std::min(center_idx, active_idx) && i <= std::max(center_idx, active_idx))
                                  : (i <= active_idx);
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
  paint_label(dl, ui.fonts.mono_bold, micro, label, options.modulated, options.exposed, base, label_box.x0, label_top,
              lh, label_color, col, badge, badge_gap, s, alpha);
  if (show_readout) {
    const ImVec2 ts = text_size(ui.fonts.mono, micro, readout.c_str());
    const float tx = ro_box.cx() - ts.x * 0.5f;
    const float ty = ro_top + (lh - ts.y) * 0.5f;
    dl->AddText(ui.fonts.mono, micro, ImVec2(tx, ty), color32(col.ink_muted, alpha), readout.c_str());
  }
  if (focused && !options.disabled) draw_focus_ring(dl, box, s, col.accent, 1.0f);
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
  const LabelMetrics lm = measure_label(ui.fonts.mono_bold, micro, label, options.modulated, options.exposed, badge,
                                        badge_gap);
  const float wrap_w = std::max(width, lm.content_w);
  const float wrap_h = height + gap + lh;
  const ImVec2 start = ImGui::GetCursorScreenPos();
  const Rectf box{start.x, start.y, start.x + wrap_w, start.y + wrap_h};
  const float cx = box.cx();
  const Rectf svg{cx - width * 0.5f, start.y, cx + width * 0.5f, start.y + height};
  const float label_top = svg.y1 + gap;
  const Rectf label_box{cx - lm.content_w * 0.5f, label_top, cx + lm.content_w * 0.5f, label_top + lh};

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
    const bool shift = ImGui::GetIO().KeyShift;
    const float pad_y = 6.0f * s;
    const float track_h = height - 2.0f * pad_y;
    auto pointer_norm = [&]() {
      return std::clamp(1.0 - (double(mp.y) - double(svg.y0 + pad_y)) / double(track_h), 0.0, 1.0);
    };
    if (!options.disabled) {
      if (clicked) {
        const bool near_click =
            state.last_click_valid && (ImGui::GetTime() - state.last_click_time) <= ImGui::GetIO().MouseDoubleClickTime &&
            (std::pow(mp.x - state.last_click_x, 2.0f) + std::pow(mp.y - state.last_click_y, 2.0f)) <=
                ImGui::GetIO().MouseDoubleClickMaxDist * ImGui::GetIO().MouseDoubleClickMaxDist;
        const bool is_dbl = near_click;
        state.last_click_valid = false;
        if (svg.contains(mp)) {
          state.pending_reset = is_dbl;
          state.dragging = true;
          state.drag_moved = false;
          state.drag_before = false;
          state.drag_start_x = mp.x;
          state.drag_start_y = mp.y;
          state.drag_start_norm = val_to_norm(value, spec.min, spec.max, spec.taper, false);
          state.drag_last_norm = pointer_norm();
          if (options.on_select) options.on_select();
          notify_before(options, res);
          state.drag_before = true;
          if (!shift) {
            const double nv = clamp_clean(spec, options,
                                          norm_to_val(state.drag_last_norm, spec.min, spec.max, spec.taper, false));
            if (nv != value) {
              value = nv;
              notify_change(options, value, res);
            }
          }
        } else {
          state.pending_reset = false;
        }
      }
      if (state.dragging) {
        if (active || deactivated) {
          const double pn = pointer_norm();
          const double delta = pn - state.drag_last_norm;
          if (std::fabs(delta) > 1e-9) {
            state.drag_last_norm = pn;
            const double cur = val_to_norm(value, spec.min, spec.max, spec.taper, false);
            const double next = std::clamp(cur + delta * (shift ? 0.2 : 1.0), 0.0, 1.0);
            const double nv = clamp_clean(spec, options,
                                          norm_to_val(next, spec.min, spec.max, spec.taper, false));
            if (nv != value) {
              value = nv;
              notify_change(options, value, res);
            }
            if (std::fabs(mp.x - state.drag_start_x) > 2.0f * s ||
                std::fabs(mp.y - state.drag_start_y) > 2.0f * s)
              state.drag_moved = true;
          }
        }
        if (deactivated) {
          if (state.drag_moved) {
            notify_commit(options, value, res);
            state.last_click_valid = false;
            state.pending_reset = false;
          } else if (state.pending_reset) {
            reset_value(spec, options, value, state, res);
          } else {
            state.last_click_valid = true;
            state.last_click_time = ImGui::GetTime();
            state.last_click_x = mp.x;
            state.last_click_y = mp.y;
          }
          state.dragging = false;
          state.drag_moved = false;
          state.drag_before = false;
        }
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
    dl->AddLine(ImVec2(cxs - w - 2.0f * s, ty), ImVec2(cxs - 3.0f * s, ty), color32(col.slider_tick, alpha), 1.0f * s);
    dl->AddLine(ImVec2(cxs + 3.0f * s, ty), ImVec2(cxs + w + 2.0f * s, ty), color32(col.slider_tick, alpha), 1.0f * s);
  }
  dl->AddLine(ImVec2(cxs, svg.y0 + pad_y), ImVec2(cxs, svg.y1 - pad_y), color32(col.slider_track, alpha),
              kTokens.stroke.cable * s);
  const double norm = val_to_norm(value, spec.min, spec.max, spec.taper, false);
  const float thumb_y = svg.y0 + pad_y + float(1.0 - norm) * track_h - 3.0f * s;
  const Rectf thumb{cxs - 7.0f * s, thumb_y, cxs + 7.0f * s, thumb_y + 6.0f * s};
  dl->AddRectFilled(ImVec2(thumb.x0, thumb.y0), ImVec2(thumb.x1, thumb.y1), color32(col.slider_thumb, alpha));
  dl->AddRect(ImVec2(thumb.x0 + 0.5f * s, thumb.y0 + 0.5f * s), ImVec2(thumb.x1 - 0.5f * s, thumb.y1 - 0.5f * s),
              color32(col.ink, alpha), 0.0f, 0, kTokens.stroke.border * s);
  name_rectf(base + "/thumb", thumb);
  const Color label_color = options.selected ? col.accent : col.ink;
  paint_label(dl, ui.fonts.mono_bold, micro, label, options.modulated, options.exposed, base, label_box.x0, label_top,
              lh, label_color, col, badge, badge_gap, s, alpha);
  if (focused && !options.disabled) draw_focus_ring(dl, box, s, col.accent, 1.0f);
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
  const LabelMetrics lm = measure_label(ui.fonts.mono_bold, micro, label, options.modulated, options.exposed, badge,
                                        badge_gap);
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
    const bool shift = ImGui::GetIO().KeyShift;
    auto pointer_norm = [&]() {
      return std::clamp((double(mp.x) - double(track.x0)) / double(track.w()), 0.0, 1.0);
    };
    if (!options.disabled) {
      if (clicked) {
        const bool near_click =
            state.last_click_valid && (ImGui::GetTime() - state.last_click_time) <= ImGui::GetIO().MouseDoubleClickTime &&
            (std::pow(mp.x - state.last_click_x, 2.0f) + std::pow(mp.y - state.last_click_y, 2.0f)) <=
                ImGui::GetIO().MouseDoubleClickMaxDist * ImGui::GetIO().MouseDoubleClickMaxDist;
        const bool is_dbl = near_click;
        state.last_click_valid = false;
        if (track.contains(mp)) {
          state.pending_reset = is_dbl;
          state.dragging = true;
          state.drag_moved = false;
          state.drag_before = false;
          state.drag_start_x = mp.x;
          state.drag_start_y = mp.y;
          state.drag_start_norm = val_to_norm(value, spec.min, spec.max, spec.taper, spec.centred);
          state.drag_last_norm = pointer_norm();
          if (options.on_select) options.on_select();
          notify_before(options, res);
          state.drag_before = true;
          if (!shift) {
            const double nv = clamp_clean(spec, options, norm_to_val(state.drag_last_norm, spec.min, spec.max,
                                                                     spec.taper, spec.centred));
            if (nv != value) {
              value = nv;
              notify_change(options, value, res);
            }
          }
        } else if (has_label && value_box.contains(mp)) {
          state.pending_reset = false;
          begin_edit(state, spec, value);
        } else {
          state.pending_reset = false;
        }
      }
      if (state.dragging) {
        if (active || deactivated) {
          const double pn = pointer_norm();
          const double delta = pn - state.drag_last_norm;
          if (std::fabs(delta) > 1e-9) {
            state.drag_last_norm = pn;
            const double cur = val_to_norm(value, spec.min, spec.max, spec.taper, spec.centred);
            const double next = std::clamp(cur + delta * (shift ? 0.2 : 1.0), 0.0, 1.0);
            const double nv = clamp_clean(spec, options, norm_to_val(next, spec.min, spec.max, spec.taper,
                                                                     spec.centred));
            if (nv != value) {
              value = nv;
              notify_change(options, value, res);
            }
            if (std::fabs(mp.x - state.drag_start_x) > 2.0f * s ||
                std::fabs(mp.y - state.drag_start_y) > 2.0f * s)
              state.drag_moved = true;
          }
        }
        if (deactivated) {
          if (state.drag_moved) {
            notify_commit(options, value, res);
            state.last_click_valid = false;
            state.pending_reset = false;
          } else if (state.pending_reset) {
            reset_value(spec, options, value, state, res);
          } else {
            state.last_click_valid = true;
            state.last_click_time = ImGui::GetTime();
            state.last_click_x = mp.x;
            state.last_click_y = mp.y;
          }
          state.dragging = false;
          state.drag_moved = false;
          state.drag_before = false;
        }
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
    dl->AddLine(ImVec2(tx, track.y0 + (major ? 3.0f : 6.0f) * s), ImVec2(tx, track.y0 + (major ? 15.0f : 12.0f) * s),
                color32(col.slider_tick, alpha), kTokens.stroke.hairline * s);
  }
  dl->AddLine(ImVec2(track.x0 + pad_x, track.y0 + 9.0f * s), ImVec2(track.x0 + pad_x + track_w, track.y0 + 9.0f * s),
              color32(col.slider_track, alpha), kTokens.stroke.cable * s);
  const double norm = val_to_norm(value, spec.min, spec.max, spec.taper, spec.centred);
  const float px = track.x0 + pad_x + float(norm) * track_w;
  float fill_x0 = track.x0 + pad_x;
  float fill_x1 = px;
  if (spec.centred) {
    const double znorm = val_to_norm(0.0, spec.min, spec.max, spec.taper, spec.centred);
    const float zx = track.x0 + pad_x + float(znorm) * track_w;
    fill_x0 = std::min(zx, px);
    fill_x1 = std::max(zx, px);
  }
  const Color fill_color = (options.accent_thumb || options.modulated) ? col.accent : col.ink;
  dl->AddRectFilled(ImVec2(fill_x0, track.y0 + 7.0f * s), ImVec2(std::max(fill_x0, fill_x1), track.y0 + 11.0f * s),
                    color32(fill_color, alpha));
  const float thumb_w = track.w() * (6.0f / 200.0f);
  const float thumb_x = px - thumb_w * 0.5f;
  const Rectf thumb{thumb_x, track.y0 + 2.0f * s, thumb_x + thumb_w, track.y0 + 16.0f * s};
  const Color thumb_fill = options.accent_thumb ? col.slider_thumb : col.slider_thumb_neutral;
  dl->AddRectFilled(ImVec2(thumb.x0, thumb.y0), ImVec2(thumb.x1, thumb.y1), color32(thumb_fill, alpha));
  dl->AddRect(ImVec2(thumb.x0 + 0.5f * s, thumb.y0 + 0.5f * s), ImVec2(thumb.x1 - 0.5f * s, thumb.y1 - 0.5f * s),
              color32(col.ink, alpha), 0.0f, 0, kTokens.stroke.border * s);
  name_rectf(base + "/thumb", thumb);
  if (has_label) {
    const Color label_color = options.selected ? col.accent : col.ink_muted;
    paint_label(dl, ui.fonts.mono_bold, micro, label, options.modulated, options.exposed, base, label_box.x0, line_top,
                lh, label_color, col, badge, badge_gap, s, alpha);
    const ImVec2 vts = text_size(ui.fonts.mono_bold, micro, value_text.c_str());
    const float vy = line_top + (lh - vts.y) * 0.5f;
    dl->AddText(ui.fonts.mono_bold, micro, ImVec2(val_x, vy), color32(col.ink, alpha), value_text.c_str());
    name_rectf(base + "/value", value_box);
  }
  if (focused && !options.disabled) draw_focus_ring(dl, box, s, col.accent, 1.0f);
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
