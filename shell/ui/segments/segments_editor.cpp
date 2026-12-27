// SPDX-License-Identifier: GPL-3.0-or-later
#include <segments/segments_editor.h>

#include <imgui.h>
#include <imgui_internal.h>
#include <patchbay/bypass.h>
#include <patchbay/history.h>
#include <patchbay/param_format.h>
#include <pmo/dsp/envelope_curve.h>
#include <pmo/gui/ui.h>
#include <segments/segments.h>
#include <tad/fill.h>
#include <tad/focus.h>
#include <tad/value_widgets.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <exception>
#include <optional>
#include <string>
#include <vector>

namespace pmo::ui {

namespace {

constexpr int kDecimals = 5;
constexpr float kDefaultWidth = 800.0f;
constexpr float kDefaultHeight = 440.0f;
constexpr float kPlotPadLeft = 36.0f;
constexpr float kPlotPadRight = 14.0f;
constexpr float kPlotPadTop = 18.0f;
constexpr float kPlotPadBottom = 24.0f;
constexpr float kHandleRadius = 5.0f;
constexpr float kHandleHit = 12.0f;
constexpr float kShapeRadius = 4.5f;
constexpr float kSmallestPlot = 160.0f;
constexpr int kSegmentSteps = 32;
constexpr double kMinDisplayTime = 0.05;

Json default_segments_json() {
  const segments_block::SegmentsData& d = segments_block::default_data();
  Json pts = Json::array();
  for (int i = 0; i < d.count; ++i) {
    const auto& pt = d.points[size_t(i)];
    pts.push_back(Json{{"time", pt.time}, {"level", double(pt.level)}, {"shape", double(pt.shape)}});
  }
  return Json{{"sustain", d.sustain}, {"loop_start", d.loop_start}, {"loop_end", d.loop_end}, {"points", pts}};
}

std::string upper_copy(std::string text) {
  for (char& c : text)
    if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
  return text;
}

Rect plot_inner(const Rect& frame, float s) {
  return {frame.x0 + kPlotPadLeft * s, frame.y0 + kPlotPadTop * s, frame.x1 - kPlotPadRight * s,
          frame.y1 - kPlotPadBottom * s};
}

void draw_dashed_vline(ImDrawList* dl, float x, float y0, float y1, Color col, float width, float dash) {
  for (float y = y0; y < y1; y += 2.0f * dash) {
    dl->AddLine({x, y}, {x, std::min(y + dash, y1)}, to_u32(col), width);
  }
}

Color translucent(Color c, float alpha) {
  c.a = uint8_t(std::lround(float(c.a) * alpha));
  return c;
}

}

void SegmentsEditor::open(uint32_t module) {
  module_ = module;
  open_ = true;
  selected_ = 0;
  selected_shape_ = -1;
  focus_selected_ = true;
  drag_.reset();
  body_scroll_ = {};
  sustain_state_ = {};
  loop_start_state_ = {};
  loop_end_state_ = {};
  rate_state_ = {};
  vel_state_ = {};
  field_time_ = {};
  field_level_ = {};
  field_shape_ = {};
  message_.clear();
  reload_from_patch();
}

void SegmentsEditor::close() {
  open_ = false;
  drag_.reset();
  message_.clear();
}

Json SegmentsEditor::current_data() const {
  const Json* data = ed_.data_of(module_);
  return data != nullptr && data->is_object() ? *data : Json::object();
}

bool SegmentsEditor::sync() {
  const PatchModule* module = ed_.find_module(module_);
  if (module == nullptr || module->type != "segments") {
    close();
    return false;
  }
  if (seen_revision_ != ed_.edit_revision()) {
    seen_revision_ = ed_.edit_revision();
    const Json now = current_data();
    if (now != source_) reload_from_patch();
  }
  return true;
}

void SegmentsEditor::reload_from_patch() {
  drag_.reset();
  seen_revision_ = ed_.edit_revision();
  source_ = current_data();
  const Json candidate = source_.empty() ? default_segments_json() : source_;
  try {
    const auto parsed = segments_block::load_segments_data(candidate, Setup{48000.0f, 64});
    model_.points.clear();
    for (int i = 0; i < parsed->count; ++i) {
      if (candidate.contains("points") && size_t(i) < candidate.at("points").size()) {
        const Json& p = candidate.at("points").at(size_t(i));
        model_.points.push_back(
            {p.at("time").get<double>(), p.at("level").get<double>(), p.at("shape").get<double>(), p});
      } else {
        const auto& pt = parsed->points[size_t(i)];
        model_.points.push_back({pt.time, double(pt.level), double(pt.shape)});
      }
    }
    model_.sustain = parsed->sustain;
    model_.loop_start = parsed->loop_start;
    model_.loop_end = parsed->loop_end;
    message_.clear();
  } catch (const std::exception& e) {
    message_ = e.what();
    const segments_block::SegmentsData& d = segments_block::default_data();
    model_.points.clear();
    for (int i = 0; i < d.count; ++i)
      model_.points.push_back({d.points[size_t(i)].time, double(d.points[size_t(i)].level),
                               double(d.points[size_t(i)].shape)});
    model_.sustain = d.sustain;
    model_.loop_start = d.loop_start;
    model_.loop_end = d.loop_end;
  }
  selected_ = std::clamp(selected_, 0, std::max(0, int(model_.points.size()) - 1));
  if (selected_shape_ >= int(model_.points.size())) selected_shape_ = -1;
}

Json SegmentsEditor::build_json(const Model& m) const {
  Json doc = source_.is_object() ? source_ : Json::object();
  doc["sustain"] = m.sustain;
  doc["loop_start"] = m.loop_start;
  doc["loop_end"] = m.loop_end;
  Json arr = Json::array();
  for (const Point& pt : m.points) {
    Json item = pt.keys.is_object() ? pt.keys : Json::object();
    item["time"] = pt.time;
    item["level"] = pt.level;
    item["shape"] = pt.shape;
    arr.push_back(std::move(item));
  }
  doc["points"] = std::move(arr);
  return doc;
}

bool SegmentsEditor::commit(const Model& next, bool new_step) {
  const Json doc = build_json(next);
  try {
    segments_block::load_segments_data(doc, Setup{48000.0f, 64});
  } catch (const std::exception& e) {
    message_ = e.what();
    return false;
  }
  if (ed_.find_module(module_) == nullptr) {
    close();
    return false;
  }
  const Json current = current_data();
  if (doc != current) {
    if (new_step && history_ != nullptr) history_->record("EDIT SEGMENTS");
    ed_.set_data(module_, doc);
  }
  seen_revision_ = ed_.edit_revision();
  source_ = doc;
  model_ = next;
  selected_ = std::clamp(selected_, 0, int(model_.points.size()) - 1);
  if (selected_shape_ >= int(model_.points.size())) selected_shape_ = -1;
  message_.clear();
  return true;
}

double SegmentsEditor::param_value(const char* param) const {
  const PatchModule* module = ed_.find_module(module_);
  const ParamInfo* info = ed_.param_info(module_, param);
  if (module == nullptr || info == nullptr) return 0.0;
  const auto it = module->params.find(param);
  return it != module->params.end() ? it->second : double(info->def);
}

bool SegmentsEditor::set_param_value(const char* param, double value, bool new_step) {
  const ParamInfo* info = ed_.param_info(module_, param);
  if (info == nullptr) return false;
  double clamped = std::clamp(value, double(info->min), double(info->max));
  if (info->unit == Unit::Choice) clamped = std::round(clamped);
  if (clamped == param_value(param)) return false;
  if (new_step && history_ != nullptr) history_->record("EDIT " + upper_copy(info->label));
  ed_.set_param(module_, param, clamped);
  seen_revision_ = ed_.edit_revision();
  return true;
}

std::vector<double> SegmentsEditor::cumulative_times() const {
  std::vector<double> cum;
  cum.reserve(model_.points.size());
  double t = 0.0;
  for (size_t i = 0; i < model_.points.size(); ++i) {
    if (i > 0) t += model_.points[i].time;
    cum.push_back(t);
  }
  return cum;
}

point_drag::Domain SegmentsEditor::plot_domain() const {
  if (drag_.active && drag_.kind == 0) return drag_.domain;
  const std::vector<double> cum = cumulative_times();
  const double total = cum.empty() ? kMinDisplayTime : std::max(cum.back(), kMinDisplayTime);
  return {0.0, total, 0.0, 1.0};
}

bool SegmentsEditor::insert_at_time(double target_time) {
  if (int(model_.points.size()) >= segments_block::kMaxPoints) {
    message_ = "segments: points must have 2 to 8 entries";
    return false;
  }
  const std::vector<double> cum = cumulative_times();
  const double clamped_t = std::clamp(target_time, 0.0, cum.back());
  int seg = int(model_.points.size()) - 1;
  for (int i = 1; i < int(model_.points.size()); ++i) {
    if (clamped_t <= cum[size_t(i)]) {
      seg = i;
      break;
    }
  }
  const double seg_start = cum[size_t(seg - 1)];
  const double seg_dur = model_.points[size_t(seg)].time;
  const double u = seg_dur > 0.0 ? std::clamp((clamped_t - seg_start) / seg_dur, 0.0, 1.0) : 0.5;
  const double first_t = point_drag::clamp_rounded(seg_dur * u, 0.0, segments_block::kMaxSegmentSeconds, kDecimals);
  const double rest_t =
      point_drag::clamp_rounded(seg_dur - first_t, 0.0, segments_block::kMaxSegmentSeconds, kDecimals);
  const float shaped = pmo::dsp::curve_shape<float>(float(u), float(model_.points[size_t(seg)].shape));
  const double prev_l = model_.points[size_t(seg - 1)].level;
  const double next_l = model_.points[size_t(seg)].level;
  const double level = point_drag::clamp_rounded(prev_l + (next_l - prev_l) * double(shaped), 0.0, 1.0, kDecimals);
  Model next = model_;
  next.points[size_t(seg)].time = rest_t;
  next.points.insert(next.points.begin() + ptrdiff_t(seg), {first_t, level, 0.0});
  if (next.sustain >= seg) ++next.sustain;
  if (next.loop_start >= seg) ++next.loop_start;
  if (next.loop_end >= seg) ++next.loop_end;
  if (!commit(next)) return false;
  selected_ = seg;
  selected_shape_ = -1;
  focus_selected_ = true;
  return true;
}

bool SegmentsEditor::insert_midpoint() {
  const std::vector<double> cum = cumulative_times();
  const int seg = std::clamp(selected_ == 0 ? 1 : selected_, 1, int(model_.points.size()) - 1);
  return insert_at_time(0.5 * (cum[size_t(seg - 1)] + cum[size_t(seg)]));
}

bool SegmentsEditor::delete_point(int index) {
  if (int(model_.points.size()) <= segments_block::kMinPoints) {
    message_ = "segments: points must have 2 to 8 entries";
    return false;
  }
  if (index < 0 || index >= int(model_.points.size())) return false;
  Model next = model_;
  if (index == 0) {
    next.points.erase(next.points.begin());
    next.points[0].time = 0.0;
    next.points[0].shape = 0.0;
  } else {
    if (index + 1 < int(next.points.size())) {
      const double combined = next.points[size_t(index)].time + next.points[size_t(index + 1)].time;
      next.points[size_t(index + 1)].time =
          point_drag::clamp_rounded(combined, 0.0, segments_block::kMaxSegmentSeconds, kDecimals);
    }
    next.points.erase(next.points.begin() + ptrdiff_t(index));
  }
  const int n = int(next.points.size());
  if (next.sustain >= index && next.sustain > 0) --next.sustain;
  next.sustain = std::clamp(next.sustain, 0, n - 1);
  if (next.loop_start > index) --next.loop_start;
  next.loop_start = std::clamp(next.loop_start, 0, n - 2);
  if (next.loop_end >= index && next.loop_end > 0) --next.loop_end;
  next.loop_end = std::clamp(next.loop_end, 1, n - 1);
  if (next.loop_start >= next.loop_end) {
    if (next.loop_end < n - 1)
      next.loop_end = next.loop_start + 1;
    else
      next.loop_start = next.loop_end - 1;
  }
  if (!commit(next)) return false;
  selected_ = std::clamp(index, 0, int(model_.points.size()) - 1);
  selected_shape_ = -1;
  focus_selected_ = true;
  return true;
}

bool SegmentsEditor::set_sustain(int index) {
  const int n = int(model_.points.size());
  const int target = std::clamp(index, 0, n - 1);
  if (target == model_.sustain) return false;
  Model next = model_;
  next.sustain = target;
  return commit(next);
}

bool SegmentsEditor::set_loop_start(int index) {
  const int n = int(model_.points.size());
  const int target = std::clamp(index, 0, n - 2);
  Model next = model_;
  next.loop_start = target;
  if (next.loop_end <= next.loop_start) next.loop_end = next.loop_start + 1;
  if (next.loop_start == model_.loop_start && next.loop_end == model_.loop_end) return false;
  return commit(next);
}

bool SegmentsEditor::set_loop_end(int index) {
  const int n = int(model_.points.size());
  const int target = std::clamp(index, 1, n - 1);
  Model next = model_;
  next.loop_end = target;
  if (next.loop_start >= next.loop_end) next.loop_start = next.loop_end - 1;
  if (next.loop_start == model_.loop_start && next.loop_end == model_.loop_end) return false;
  return commit(next);
}

bool SegmentsEditor::nudge_point(int index, double dt, double dl, bool new_step) {
  if (index < 0 || index >= int(model_.points.size())) return false;
  Model next = model_;
  Point& pt = next.points[size_t(index)];
  if (index > 0) pt.time = point_drag::clamp_rounded(pt.time + dt, 0.0, segments_block::kMaxSegmentSeconds, kDecimals);
  pt.level = point_drag::clamp_rounded(pt.level + dl, 0.0, 1.0, kDecimals);
  const Point& old = model_.points[size_t(index)];
  if (pt.time == old.time && pt.level == old.level) return false;
  return commit(next, new_step);
}

bool SegmentsEditor::nudge_shape(int index, double ds, bool new_step) {
  if (index < 1 || index >= int(model_.points.size())) return false;
  Model next = model_;
  Point& pt = next.points[size_t(index)];
  pt.shape = point_drag::clamp_rounded(pt.shape + ds, -1.0, 1.0, kDecimals);
  if (pt.shape == model_.points[size_t(index)].shape) return false;
  return commit(next, new_step);
}

void SegmentsEditor::nudge_point_held(ImGuiKey key, int index, double dt, double dl) {
  if (nudge_point(index, dt, dl, held_key_.starts_undo_step(key, ed_.edit_revision())))
    held_key_.committed(key, ed_.edit_revision());
}

void SegmentsEditor::nudge_shape_held(ImGuiKey key, int index, double ds) {
  if (nudge_shape(index, ds, held_key_.starts_undo_step(key, ed_.edit_revision())))
    held_key_.committed(key, ed_.edit_revision());
}

bool SegmentsEditor::edit_field(const char* key, const std::string& text) {
  double v = 0.0;
  if (!point_drag::parse_finite(text, v)) {
    message_ = std::string("segments: point ") + key + " must be finite";
    return false;
  }
  const int idx = selected_;
  if (idx < 0 || idx >= int(model_.points.size())) return false;
  Model next = model_;
  Point& pt = next.points[size_t(idx)];
  const double rounded = point_drag::round_decimals(v, kDecimals);
  const std::string field(key);
  if (field == "time") pt.time = rounded;
  else if (field == "level") pt.level = rounded;
  else if (field == "shape") pt.shape = rounded;
  const Point& old = model_.points[size_t(idx)];
  if (pt.time == old.time && pt.level == old.level && pt.shape == old.shape) {
    message_.clear();
    return false;
  }
  return commit(next);
}

void SegmentsEditor::handle_point_keys(int index, ImGuiID owner) {
  const ImGuiIO& io = ImGui::GetIO();
  if (io.WantTextInput || !editor_has_keyboard(keys_blocked_ || slider_hovered_)) return;
  for (ImGuiKey key : {ImGuiKey_LeftArrow, ImGuiKey_RightArrow, ImGuiKey_UpArrow, ImGuiKey_DownArrow,
                       ImGuiKey_Delete, ImGuiKey_Backspace, ImGuiKey_S, ImGuiKey_L, ImGuiKey_E}) {
    ImGui::SetKeyOwner(key, owner);
  }
  const double step = point_drag::nudge_step(io.KeyShift);
  if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow, ImGuiInputFlags_Repeat, owner)) {
    ImGui::NavMoveRequestCancel();
    if (io.KeyAlt || io.KeyShift) {
      selected_ = index;
      nudge_point_held(ImGuiKey_LeftArrow, index, -step, 0.0);
    } else if (selected_ > 0) {
      --selected_;
      selected_shape_ = -1;
      focus_selected_ = true;
    }
  } else if (ImGui::IsKeyPressed(ImGuiKey_RightArrow, ImGuiInputFlags_Repeat, owner)) {
    ImGui::NavMoveRequestCancel();
    if (io.KeyAlt || io.KeyShift) {
      selected_ = index;
      nudge_point_held(ImGuiKey_RightArrow, index, step, 0.0);
    } else if (selected_ + 1 < int(model_.points.size())) {
      ++selected_;
      selected_shape_ = -1;
      focus_selected_ = true;
    }
  } else if (ImGui::IsKeyPressed(ImGuiKey_UpArrow, ImGuiInputFlags_Repeat, owner)) {
    ImGui::NavMoveRequestCancel();
    selected_ = index;
    nudge_point_held(ImGuiKey_UpArrow, index, 0.0, step);
  } else if (ImGui::IsKeyPressed(ImGuiKey_DownArrow, ImGuiInputFlags_Repeat, owner)) {
    ImGui::NavMoveRequestCancel();
    selected_ = index;
    nudge_point_held(ImGuiKey_DownArrow, index, 0.0, -step);
  } else if (ImGui::IsKeyPressed(ImGuiKey_Delete, ImGuiInputFlags_None, owner) ||
             ImGui::IsKeyPressed(ImGuiKey_Backspace, ImGuiInputFlags_None, owner)) {
    ImGui::NavMoveRequestCancel();
    delete_point(index);
  } else if (ImGui::IsKeyPressed(ImGuiKey_S, ImGuiInputFlags_None, owner)) {
    set_sustain(index);
  } else if (ImGui::IsKeyPressed(ImGuiKey_L, ImGuiInputFlags_None, owner)) {
    set_loop_start(index);
  } else if (ImGui::IsKeyPressed(ImGuiKey_E, ImGuiInputFlags_None, owner)) {
    set_loop_end(index);
  }
}

void SegmentsEditor::handle_shape_keys(int index, ImGuiID owner) {
  const ImGuiIO& io = ImGui::GetIO();
  if (io.WantTextInput || !editor_has_keyboard(keys_blocked_ || slider_hovered_)) return;
  for (ImGuiKey key : {ImGuiKey_UpArrow, ImGuiKey_DownArrow, ImGuiKey_Delete, ImGuiKey_Backspace}) {
    ImGui::SetKeyOwner(key, owner);
  }
  const double step = point_drag::nudge_step(io.KeyShift);
  if (ImGui::IsKeyPressed(ImGuiKey_UpArrow, ImGuiInputFlags_Repeat, owner)) {
    ImGui::NavMoveRequestCancel();
    nudge_shape_held(ImGuiKey_UpArrow, index, step);
  } else if (ImGui::IsKeyPressed(ImGuiKey_DownArrow, ImGuiInputFlags_Repeat, owner)) {
    ImGui::NavMoveRequestCancel();
    nudge_shape_held(ImGuiKey_DownArrow, index, -step);
  } else if (ImGui::IsKeyPressed(ImGuiKey_Delete, ImGuiInputFlags_None, owner) ||
             ImGui::IsKeyPressed(ImGuiKey_Backspace, ImGuiInputFlags_None, owner)) {
    ImGui::NavMoveRequestCancel();
    Model next = model_;
    if (next.points[size_t(index)].shape != 0.0) {
      next.points[size_t(index)].shape = 0.0;
      commit(next);
    }
  }
}

void SegmentsEditor::draw_graph(EditorDraw& ui, const Rect& frame) {
  const Theme& theme = ui.theme();
  const ColorTokens& c = ui.colors();
  const float s = ui.s();
  const Rect plot = plot_inner(frame, s);
  const float border = kTokens.stroke.border * s;
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImGuiIO& io = ImGui::GetIO();
  const point_drag::Domain domain = plot_domain();
  const std::vector<double> cum = cumulative_times();
  const int mode = std::clamp(int(std::lround(param_value("model"))), 0, 2);

  fill::rect(dl, frame.x0, frame.y0, frame.x1, frame.y1, c.bg);
  fill::outline(dl, frame, c.border, border);
  pmo::gui::name_rect("seg/graph", plot);

  for (int i = 0; i <= 4; ++i) {
    const double yv = 0.25 * double(i);
    const ImVec2 p0 = point_drag::to_screen(plot, domain, domain.x_min, yv);
    const ImVec2 p1 = point_drag::to_screen(plot, domain, domain.x_max, yv);
    fill::rect(dl, p0.x, std::round(p0.y), p1.x, std::round(p0.y) + border, c.grid_line);
  }
  const float micro = theme.font_size(FontSize::Micro);
  for (int i = 0; i <= 2; ++i) {
    const double yv = 0.5 * double(i);
    const char* txt = i == 0 ? "0" : i == 1 ? "0.5" : "1";
    const ImVec2 p = point_drag::to_screen(plot, domain, domain.x_min, yv);
    const ImVec2 ts = ui.fonts().mono->CalcTextSizeA(micro, FLT_MAX, 0.0f, txt);
    dl->AddText(ui.fonts().mono, micro, {plot.x0 - ts.x - 6.0f * s, p.y - ts.y * 0.5f}, to_u32(c.ink_muted), txt);
  }
  const std::string end_label = point_drag::format_compact(domain.x_max, 3) + "S";
  const ImVec2 end_ts = ui.fonts().mono->CalcTextSizeA(micro, FLT_MAX, 0.0f, end_label.c_str());
  dl->AddText(ui.fonts().mono, micro, {plot.x0, plot.y1 + 5.0f * s}, to_u32(c.ink_muted), "0S");
  dl->AddText(ui.fonts().mono, micro, {plot.x1 - end_ts.x, plot.y1 + 5.0f * s}, to_u32(c.ink_muted),
              end_label.c_str());

  const auto marker = [&](int pt_idx, const char* tag, bool emphasized) {
    if (pt_idx < 0 || pt_idx >= int(cum.size())) return;
    const float mx = std::round(point_drag::to_screen(plot, domain, cum[size_t(pt_idx)], 0.0).x);
    const Color mc = emphasized ? c.accent : c.ink_muted;
    draw_dashed_vline(dl, mx, plot.y0, plot.y1, mc, std::max(1.0f, border), 4.0f * s);
    const ImVec2 ts = ui.fonts().mono_bold->CalcTextSizeA(micro, FLT_MAX, 0.0f, tag);
    const float tx = std::clamp(mx - ts.x * 0.5f, frame.x0 + 2.0f * s, frame.x1 - ts.x - 2.0f * s);
    dl->AddText(ui.fonts().mono_bold, micro, {tx, frame.y0 + 3.0f * s}, to_u32(mc), tag);
  };
  if (mode == 1) marker(model_.sustain, "S", true);
  if (mode == 2) {
    const float lx = point_drag::to_screen(plot, domain, cum[size_t(model_.loop_start)], 0.0).x;
    const float ex = point_drag::to_screen(plot, domain, cum[size_t(model_.loop_end)], 0.0).x;
    fill::rect(dl, lx, plot.y0, ex, plot.y0 + 2.0f * s, c.accent);
    marker(model_.loop_start, "L", true);
    marker(model_.loop_end, "E", true);
  }

  std::vector<ImVec2> curve_pts;
  curve_pts.reserve(model_.points.size() * size_t(kSegmentSteps) + 1);
  if (!model_.points.empty()) {
    curve_pts.push_back(point_drag::to_screen(plot, domain, cum[0], model_.points[0].level));
    for (size_t i = 1; i < model_.points.size(); ++i) {
      const double t0 = cum[i - 1];
      const double t1 = cum[i];
      const double l0 = model_.points[i - 1].level;
      const double l1 = model_.points[i].level;
      const float shape = float(model_.points[i].shape);
      for (int k = 1; k <= kSegmentSteps; ++k) {
        const float u = float(k) / float(kSegmentSteps);
        const float shaped = pmo::dsp::curve_shape<float>(u, shape);
        const double t = t0 + (t1 - t0) * double(u);
        const double lv = l0 + (l1 - l0) * double(shaped);
        curve_pts.push_back(point_drag::to_screen(plot, domain, t, lv));
      }
    }
  }
  dl->PushClipRect({plot.x0 - 1.0f, plot.y0 - 1.0f}, {plot.x1 + 1.0f, plot.y1 + 1.0f}, true);
  const ImU32 fill_col = to_u32(translucent(c.accent, 0.09f));
  const float base_y = plot.y1;
  for (size_t i = 1; i < curve_pts.size(); ++i) {
    const ImVec2 a = curve_pts[i - 1];
    const ImVec2 b = curve_pts[i];
    if (b.x - a.x < 0.01f) continue;
    dl->AddQuadFilled(a, b, {b.x, base_y}, {a.x, base_y}, fill_col);
  }
  if (curve_pts.size() >= 2) {
    dl->AddPolyline(curve_pts.data(), int(curve_pts.size()), to_u32(c.accent), ImDrawFlags_None,
                    std::max(1.5f, 2.0f * s));
  }
  dl->PopClipRect();

  ImGui::SetCursorScreenPos({plot.x0, plot.y0});
  ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
  ImGui::SetNextItemAllowOverlap();
  ImGui::InvisibleButton("##seg_plot_bg", {std::max(1.0f, plot.w()), std::max(1.0f, plot.h())});
  ImGui::PopItemFlag();
  std::optional<double> insert_request;
  if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
    double tx = 0.0;
    double ty = 0.0;
    point_drag::from_screen(plot, domain, io.MousePos, tx, ty);
    insert_request = tx;
  }

  const float hit = kHandleHit * s;
  for (int i = 1; i < int(model_.points.size()); ++i) {
    const double t0 = cum[size_t(i - 1)];
    const double t1 = cum[size_t(i)];
    const double l0 = model_.points[size_t(i - 1)].level;
    const double l1 = model_.points[size_t(i)].level;
    const double shape = model_.points[size_t(i)].shape;
    const double mid_t = 0.5 * (t0 + t1);
    const double mid_l = l0 + (l1 - l0) * double(pmo::dsp::curve_shape<float>(0.5f, float(shape)));
    const ImVec2 at = point_drag::to_screen(plot, domain, mid_t, mid_l);
    const Rect handle{at.x - hit * 0.5f, at.y - hit * 0.5f, at.x + hit * 0.5f, at.y + hit * 0.5f};
    const std::string name = "seg/shape/" + std::to_string(i);
    ImGui::PushID(100 + i);
    ImGui::SetCursorScreenPos({handle.x0, handle.y0});
    ImGui::InvisibleButton("##sh", {handle.w(), handle.h()}, ImGuiButtonFlags_EnableNav);
    const ImGuiID item_id = ImGui::GetItemID();
    const bool hovered = ImGui::IsItemHovered();
    const bool item_focused = ImGui::IsItemFocused();
    const bool focused = keyboard_focused();
    const bool activated = ImGui::IsItemActivated();
    const bool active = ImGui::IsItemActive();
    const bool dbl_click = hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
    ImGui::PopID();
    if (dbl_click) {
      Model next = model_;
      if (next.points[size_t(i)].shape != 0.0) {
        next.points[size_t(i)].shape = 0.0;
        commit(next);
      }
    } else if (activated) {
      selected_ = i;
      selected_shape_ = i;
      ImGui::SetFocusID(item_id, ImGui::GetCurrentWindow());
      point_drag::begin_drag(drag_, i, 1, 0.0, shape, {0.0, 1.0, -1.0, 1.0}, io.MousePos);
    }
    if (drag_.active && drag_.kind == 1 && drag_.index == i) {
      if (active) {
        double unused_x = 0.0;
        double ns = shape;
        if (point_drag::step_drag(drag_, plot, io.MousePos, io.MouseDelta, io.KeyShift, s, unused_x, ns, true)) {
          Model next = model_;
          next.points[size_t(i)].shape = point_drag::clamp_rounded(ns, -1.0, 1.0, kDecimals);
          if (next.points[size_t(i)].shape != model_.points[size_t(i)].shape) {
            if (commit(next, !drag_.recorded)) drag_.recorded = true;
          }
        }
      } else {
        drag_.reset();
      }
    }
    if (item_focused) {
      selected_ = i;
      selected_shape_ = i;
      handle_shape_keys(i, item_id);
    }
    if (hovered || (drag_.active && drag_.kind == 1 && drag_.index == i))
      ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
    const float r = kShapeRadius * s;
    const ImVec2 diamond[4] = {{at.x, at.y - r}, {at.x + r, at.y}, {at.x, at.y + r}, {at.x - r, at.y}};
    const bool emph = hovered || selected_shape_ == i || (drag_.active && drag_.kind == 1 && drag_.index == i);
    dl->AddConvexPolyFilled(diamond, 4, to_u32(emph ? c.accent : c.panel));
    dl->AddPolyline(diamond, 4, to_u32(emph ? c.accent : c.ink_muted), ImDrawFlags_Closed, std::max(1.0f, 1.4f * s));
    if (focused) draw_focus_ring(dl, {at.x - r - 2.0f * s, at.y - r - 2.0f * s, at.x + r + 2.0f * s, at.y + r + 2.0f * s}, theme);
    pmo::gui::name_rect(name.c_str(), handle);
  }

  int delete_request = -1;
  for (int i = 0; i < int(model_.points.size()); ++i) {
    const double cx = cum[size_t(i)];
    const Point pt = model_.points[size_t(i)];
    const ImVec2 at = point_drag::to_screen(plot, domain, cx, pt.level);
    const Rect handle{at.x - hit * 0.5f, at.y - hit * 0.5f, at.x + hit * 0.5f, at.y + hit * 0.5f};
    const std::string name = "seg/point/" + std::to_string(i);
    ImGui::PushID(i);
    if (focus_selected_ && selected_ == i && selected_shape_ < 0) {
      ImGui::SetKeyboardFocusHere();
      focus_selected_ = false;
    }
    ImGui::SetCursorScreenPos({handle.x0, handle.y0});
    ImGui::InvisibleButton("##pt", {handle.w(), handle.h()}, ImGuiButtonFlags_EnableNav);
    const ImGuiID item_id = ImGui::GetItemID();
    const bool hovered = ImGui::IsItemHovered();
    const bool item_focused = ImGui::IsItemFocused();
    const bool focused = keyboard_focused();
    const bool activated = ImGui::IsItemActivated();
    const bool active = ImGui::IsItemActive();
    const bool right_clicked = hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right);
    ImGui::PopID();
    if (right_clicked) delete_request = i;
    if (activated) {
      selected_ = i;
      selected_shape_ = -1;
      ImGui::SetFocusID(item_id, ImGui::GetCurrentWindow());
      point_drag::begin_drag(drag_, i, 0, pt.time, pt.level, domain, io.MousePos);
    }
    if (drag_.active && drag_.kind == 0 && drag_.index == i) {
      if (active) {
        double nt = pt.time;
        double nl = pt.level;
        if (point_drag::step_drag(drag_, plot, io.MousePos, io.MouseDelta, io.KeyShift, s, nt, nl, i == 0)) {
          Model next = model_;
          if (i > 0)
            next.points[size_t(i)].time =
                point_drag::clamp_rounded(nt, 0.0, segments_block::kMaxSegmentSeconds, kDecimals);
          next.points[size_t(i)].level = point_drag::clamp_rounded(nl, 0.0, 1.0, kDecimals);
          if (next.points[size_t(i)].time != pt.time || next.points[size_t(i)].level != pt.level) {
            if (commit(next, !drag_.recorded)) drag_.recorded = true;
          }
        }
      } else {
        drag_.reset();
      }
    }
    if (item_focused) {
      selected_ = i;
      selected_shape_ = -1;
      handle_point_keys(i, item_id);
    }
    if (hovered || (drag_.active && drag_.kind == 0 && drag_.index == i))
      ImGui::SetMouseCursor(i == 0 ? ImGuiMouseCursor_ResizeNS : ImGuiMouseCursor_ResizeAll);
    const std::vector<double> now_cum = cumulative_times();
    const Point drawn = model_.points[size_t(std::min(i, int(model_.points.size()) - 1))];
    const ImVec2 drawn_at = point_drag::to_screen(plot, domain, now_cum[size_t(std::min(i, int(now_cum.size()) - 1))],
                                                  drawn.level);
    const bool emph = selected_ == i || hovered || (drag_.active && drag_.kind == 0 && drag_.index == i);
    const float radius = (emph ? kHandleRadius + 1.0f : kHandleRadius) * s;
    dl->AddCircleFilled(drawn_at, radius, to_u32(selected_ == i ? c.accent : c.panel), 20);
    dl->AddCircle(drawn_at, radius, to_u32(emph ? c.accent : c.ink), 20, std::max(1.2f, 1.6f * s));
    if (focused) {
      draw_focus_ring(dl,
                      {drawn_at.x - radius - 2.0f * s, drawn_at.y - radius - 2.0f * s, drawn_at.x + radius + 2.0f * s,
                       drawn_at.y + radius + 2.0f * s},
                      theme);
    }
    pmo::gui::name_rect(name.c_str(), handle);
  }
  if (insert_request) insert_at_time(*insert_request);
  else if (delete_request >= 0) delete_point(delete_request);
}

void SegmentsEditor::draw_top_controls(EditorDraw& ui) {
  const float s = ui.s();
  ui.label("MODE");
  const int cur_mode = std::clamp(int(std::lround(param_value("model"))), 0, 2);
  const int picked = ui.choice("seg/model", {"ONE-SHOT", "SUSTAIN", "LOOP"},
                               {"seg/model/one_shot", "seg/model/sustain", "seg/model/loop"}, cur_mode);
  if (picked >= 0) set_param_value("model", double(picked));

  const auto slider = [&](const char* param, const char* name, ValueWidgetState& state) {
    const ParamInfo* info = ed_.param_info(module_, param);
    if (info == nullptr) return;
    double value = param_value(param);
    const ParamFormatSpec fmt = param_format_spec(*info);
    value *= fmt.to_display;
    const Rect r = ui.place(140.0f * s);
    slider_hovered_ = slider_hovered_ || ImGui::IsMouseHoveringRect({r.x0, r.y0}, {r.x1, r.y1});
    ValueWidgetOptions opts;
    opts.label = info->label;
    opts.width = r.w() / s;
    opts.name = name;
    opts.on_before_change = [this, info] {
      if (history_ != nullptr) history_->record("EDIT " + upper_copy(info->label));
    };
    opts.on_change = [this, param, fmt](double v) {
      ed_.set_param(module_, param, v * fmt.to_engine);
      seen_revision_ = ed_.edit_revision();
    };
    ImGui::SetCursorScreenPos({r.x0, r.y0});
    draw_tick_slider(ValueUi{ui.theme(), ui.fonts()}, name, fmt.spec, value, opts, state);
  };
  slider_hovered_ = false;
  slider("rate", "seg/rate", rate_state_);
  slider("velocity_amount", "seg/velocity_amount", vel_state_);
  ui.skip(12.0f);
  ui.next_row();
}

void SegmentsEditor::draw_point_controls(EditorDraw& ui) {
  const float s = ui.s();
  const int n = int(model_.points.size());
  ui.label("SUSTAIN");
  int sus = model_.sustain;
  const Rect sus_r = ui.place(88.0f * s);
  if (draw_stepper("seg/sustain", sus_r, &sus, 0, n - 1, sustain_state_, ui.theme(), ui.fonts())) set_sustain(sus);
  ui.label("LOOP START");
  int ls = model_.loop_start;
  const Rect ls_r = ui.place(88.0f * s);
  if (draw_stepper("seg/loop_start", ls_r, &ls, 0, std::max(0, n - 2), loop_start_state_, ui.theme(), ui.fonts()))
    set_loop_start(ls);
  ui.label("LOOP END");
  int le = model_.loop_end;
  const Rect le_r = ui.place(88.0f * s);
  if (draw_stepper("seg/loop_end", le_r, &le, 1, std::max(1, n - 1), loop_end_state_, ui.theme(), ui.fonts()))
    set_loop_end(le);
  ui.next_row();

  const int idx = std::clamp(selected_, 0, std::max(0, n - 1));
  const Point pt = model_.points.empty() ? Point{} : model_.points[size_t(idx)];
  const auto field = [&](const char* label, const char* key, const char* id, const char* name,
                         std::array<char, 48>& buf, double value, bool locked) {
    if (ImGui::GetActiveID() != ImGui::GetID(id)) {
      std::snprintf(buf.data(), buf.size(), "%s", point_drag::format_compact(value, kDecimals).c_str());
    }
    const float lw = ui.text_width(label);
    const Rect r = ui.place(lw + 6.0f * s + 74.0f * s);
    ui.text({r.x0, r.y0, r.x0 + lw, r.y1}, label, ui.colors().ink_muted);
    const Rect box{r.x0 + lw + 6.0f * s, r.y0, r.x1, r.y1};
    if (locked) {
      fill::rect(ImGui::GetWindowDrawList(), box.x0, box.y0, box.x1, box.y1, ui.colors().panel);
      fill::outline(ImGui::GetWindowDrawList(), box, ui.colors().border_subtle, kTokens.stroke.border * s);
      ui.text({box.x0 + 6.0f * s, box.y0, box.x1 - 4.0f * s, box.y1}, buf.data(), ui.colors().ink_muted, false);
      pmo::gui::name_rect(name, box);
      return;
    }
    if (ui.input(box, id, name, buf.data(), buf.size(), true)) edit_field(key, buf.data());
  };
  field("TIME", "time", "##seg_time", "seg/field/time", field_time_, pt.time, idx == 0);
  field("LEVEL", "level", "##seg_level", "seg/field/level", field_level_, pt.level, false);
  field("SHAPE", "shape", "##seg_shape", "seg/field/shape", field_shape_, pt.shape, idx == 0);
  const bool can_add = n < segments_block::kMaxPoints;
  const bool can_delete = n > segments_block::kMinPoints;
  if (ui.button("seg/add", "ADD", can_add ? ButtonVariant::Secondary : ButtonVariant::Disabled, "add"))
    insert_midpoint();
  if (ui.button("seg/delete", "DELETE", can_delete ? ButtonVariant::Secondary : ButtonVariant::Disabled))
    delete_point(selected_);
  ui.next_row();
}

float SegmentsEditor::draw_body(const Rect& view) {
  EditorDraw ui(look_, view);
  if (!message_.empty()) ui.note("seg/message", message_, true);
  draw_top_controls(ui);
  draw_point_controls(ui);
  const Rect rest = ui.rest();
  const float s = ui.s();
  const std::string hint =
      "DOUBLE-CLICK TO ADD. RIGHT-CLICK OR DELETE TO REMOVE. S SUSTAIN, L/E LOOP. ARROWS NUDGE (SHIFT 10X).";
  const float hint_h = ui.hint_height(hint) + ui.gap();
  const float graph_h = std::max(kSmallestPlot * s, rest.h() - hint_h);
  const Rect frame{rest.x0, rest.y0, rest.x1, rest.y0 + graph_h};
  draw_graph(ui, frame);
  ui.set_y(frame.y1 + ui.gap());
  ui.hint("seg/hint", hint);
  return ui.y();
}

void SegmentsEditor::draw(const char* id) {
  if (!open_ || !sync()) return;
  const EditorFrame frame = begin_editor_window(id, "seg", bypass_module_label(ed_, module_) + " / SEGMENTS",
                                                kDefaultWidth, kDefaultHeight, place_, look_);
  if (!frame.visible) {
    end_editor_window();
    return;
  }
  EditorDraw(look_, frame.body).scroll("##seg_body", frame.body, body_scroll_,
                                       [this](const Rect& view) { return draw_body(view); });
  if (frame.close) close();
  end_editor_window();
}

}
