// SPDX-License-Identifier: GPL-3.0-or-later
#include <curve_edit/curve_edit_editor.h>

#include <curve/curve.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <patchbay/bypass.h>
#include <patchbay/history.h>
#include <pmo/gui/ui.h>
#include <tad/fill.h>
#include <tad/focus.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <exception>
#include <string>
#include <vector>

namespace pmo::ui {

namespace {

constexpr int kDecimals = 5;
constexpr float kDefaultWidth = 720.0f;
constexpr float kDefaultHeight = 460.0f;
constexpr float kPlotPadLeft = 36.0f;
constexpr float kPlotPadRight = 14.0f;
constexpr float kPlotPadTop = 14.0f;
constexpr float kPlotPadBottom = 24.0f;
constexpr float kHandleRadius = 5.0f;
constexpr float kHandleHit = 12.0f;
constexpr float kSmallestPlot = 160.0f;
constexpr int kCurveSamples = 256;
constexpr double kStepEps = 1e-6;
constexpr point_drag::Domain kCurveDomain{-1.0, 1.0, -1.0, 1.0};

Json default_curve_json() {
  return Json{{"points", Json::array({Json{{"x", -1.0}, {"y", -1.0}}, Json{{"x", 1.0}, {"y", 1.0}}})}};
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

curve_block::CurveData eval_data(const Json& doc) {
  try {
    const auto loaded = curve_block::load_curve_data(doc);
    if (loaded) return *loaded;
  } catch (const std::exception&) {
  }
  return curve_block::default_curve_data();
}

float eval_at(float x, const curve_block::CurveData& data, int model, int outside) {
  const auto modes = curve_block::decode_modes(float(model), float(outside));
  return pmo::dsp::finite(curve_block::eval_curve_sample<float>(x, data, modes));
}

}

void CurveEditEditor::open(uint32_t module) {
  module_ = module;
  open_ = true;
  selected_ = 0;
  hovered_ = -1;
  focus_selected_ = true;
  drag_.reset();
  body_scroll_ = {};
  message_.clear();
  reload_from_patch();
}

void CurveEditEditor::close() {
  open_ = false;
  drag_.reset();
  message_.clear();
}

Json CurveEditEditor::current_data() const {
  const Json* data = ed_.data_of(module_);
  return data != nullptr && data->is_object() ? *data : Json::object();
}

bool CurveEditEditor::sync() {
  const PatchModule* module = ed_.find_module(module_);
  if (module == nullptr || module->type != "curve") {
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

void CurveEditEditor::reload_from_patch() {
  drag_.reset();
  seen_revision_ = ed_.edit_revision();
  source_ = current_data();
  points_.clear();
  const Json candidate = source_.contains("points") ? source_ : default_curve_json();
  try {
    const auto parsed = curve_block::load_curve_data(candidate);
    for (int i = 0; i < parsed->count; ++i) {
      if (candidate.contains("points") && size_t(i) < candidate.at("points").size()) {
        const Json& p = candidate.at("points").at(size_t(i));
        points_.push_back({p.at("x").get<double>(), p.at("y").get<double>(), p});
      } else {
        points_.push_back({double(parsed->x[size_t(i)]), double(parsed->y[size_t(i)])});
      }
    }
    message_.clear();
  } catch (const std::exception& e) {
    message_ = e.what();
    points_ = {{-1.0, -1.0}, {1.0, 1.0}};
  }
  stroke_model_ = -1;
  selected_ = std::clamp(selected_, 0, std::max(0, int(points_.size()) - 1));
  hovered_ = hovered_ < int(points_.size()) ? hovered_ : -1;
}

Json CurveEditEditor::build_json(const std::vector<Point>& pts) const {
  Json doc = source_.is_object() ? source_ : Json::object();
  Json arr = Json::array();
  for (const Point& pt : pts) {
    Json item = pt.keys.is_object() ? pt.keys : Json::object();
    item["x"] = pt.x;
    item["y"] = pt.y;
    arr.push_back(std::move(item));
  }
  doc["points"] = std::move(arr);
  return doc;
}

bool CurveEditEditor::commit_points(const std::vector<Point>& pts, bool new_step) {
  const Json doc = build_json(pts);
  try {
    curve_block::load_curve_data(doc);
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
    if (new_step && history_ != nullptr) history_->record("EDIT CURVE");
    ed_.set_data(module_, doc);
  }
  seen_revision_ = ed_.edit_revision();
  source_ = doc;
  points_ = pts;
  stroke_model_ = -1;
  selected_ = std::clamp(selected_, 0, int(points_.size()) - 1);
  message_.clear();
  return true;
}

int CurveEditEditor::param_choice(const char* param) const {
  const PatchModule* module = ed_.find_module(module_);
  const ParamInfo* info = ed_.param_info(module_, param);
  if (module == nullptr || info == nullptr) return 0;
  const auto it = module->params.find(param);
  const double raw = it != module->params.end() ? it->second : double(info->def);
  return std::clamp(int(std::lround(raw)), int(info->min), int(info->max));
}

bool CurveEditEditor::set_param_choice(const char* param, int value) {
  const ParamInfo* info = ed_.param_info(module_, param);
  if (info == nullptr) return false;
  const int clamped = std::clamp(value, int(info->min), int(info->max));
  if (clamped == param_choice(param)) return false;
  if (history_ != nullptr) history_->record("EDIT " + upper_copy(info->label));
  ed_.set_param(module_, param, double(clamped));
  seen_revision_ = ed_.edit_revision();
  return true;
}

bool CurveEditEditor::insert_at(double raw_x, double raw_y) {
  if (int(points_.size()) >= curve_block::kMaxPoints) {
    message_ = "curve: points must have 2 to 16 entries";
    return false;
  }
  const double y = point_drag::clamp_rounded(raw_y, -1.0, 1.0, kDecimals);
  double x = point_drag::clamp_rounded(raw_x, -1.0, 1.0, kDecimals);
  size_t where = points_.size();
  for (size_t i = 0; i < points_.size(); ++i) {
    if (x < points_[i].x) {
      where = i;
      break;
    }
  }
  const double lo = where == 0 ? -1.0 : points_[where - 1].x + curve_block::kMinPointGap;
  const double hi = where == points_.size() ? 1.0 : points_[where].x - curve_block::kMinPointGap;
  if (point_drag::floor_decimals(hi, kDecimals) < point_drag::ceil_decimals(lo, kDecimals)) {
    message_ = "curve: x must be strictly increasing by at least 1e-4";
    return false;
  }
  x = point_drag::clamp_rounded(x, lo, hi, kDecimals);
  std::vector<Point> next = points_;
  next.insert(next.begin() + ptrdiff_t(where), {x, y});
  if (!commit_points(next)) return false;
  selected_ = int(where);
  focus_selected_ = true;
  return true;
}

bool CurveEditEditor::insert_midpoint() {
  if (int(points_.size()) >= curve_block::kMaxPoints) {
    message_ = "curve: points must have 2 to 16 entries";
    return false;
  }
  int best = -1;
  double widest = 0.0;
  const int after = std::clamp(selected_, 0, int(points_.size()) - 2);
  if (points_[size_t(after + 1)].x - points_[size_t(after)].x >= 2.0 * curve_block::kMinPointGap) {
    best = after;
  } else {
    for (size_t i = 0; i + 1 < points_.size(); ++i) {
      const double gap = points_[i + 1].x - points_[i].x;
      if (gap >= 2.0 * curve_block::kMinPointGap && gap > widest) {
        widest = gap;
        best = int(i);
      }
    }
  }
  if (best < 0) {
    message_ = "curve: x must be strictly increasing by at least 1e-4";
    return false;
  }
  const double mid_x =
      point_drag::round_decimals(0.5 * (points_[size_t(best)].x + points_[size_t(best + 1)].x), kDecimals);
  const curve_block::CurveData data = eval_data(build_json(points_));
  const double mid_y =
      point_drag::clamp_rounded(double(eval_at(float(mid_x), data, param_choice("model"), param_choice("outside"))),
                                -1.0, 1.0, kDecimals);
  return insert_at(mid_x, mid_y);
}

bool CurveEditEditor::delete_point(int index) {
  if (points_.size() <= 2) {
    message_ = "curve: points must have 2 to 16 entries";
    return false;
  }
  if (index < 0 || index >= int(points_.size())) return false;
  std::vector<Point> next = points_;
  next.erase(next.begin() + ptrdiff_t(index));
  if (!commit_points(next)) return false;
  selected_ = std::clamp(index, 0, int(points_.size()) - 1);
  focus_selected_ = true;
  return true;
}

bool CurveEditEditor::reset_curve() {
  const std::vector<Point> identity{{-1.0, -1.0}, {1.0, 1.0}};
  selected_ = 0;
  focus_selected_ = true;
  return commit_points(identity);
}

bool CurveEditEditor::nudge_selected(double dx, double dy, bool new_step) {
  if (selected_ < 0 || selected_ >= int(points_.size())) return false;
  std::vector<Point> next = points_;
  Point& pt = next[size_t(selected_)];
  const double lo = selected_ == 0 ? -1.0 : next[size_t(selected_ - 1)].x + curve_block::kMinPointGap;
  const double hi =
      selected_ + 1 == int(next.size()) ? 1.0 : next[size_t(selected_ + 1)].x - curve_block::kMinPointGap;
  pt.x = point_drag::clamp_rounded(pt.x + dx, lo, hi, kDecimals);
  pt.y = point_drag::clamp_rounded(pt.y + dy, -1.0, 1.0, kDecimals);
  if (pt.x == points_[size_t(selected_)].x && pt.y == points_[size_t(selected_)].y) return false;
  return commit_points(next, new_step);
}

void CurveEditEditor::nudge_held(ImGuiKey key, double dx, double dy) {
  if (nudge_selected(dx, dy, held_key_.starts_undo_step(key, ed_.edit_revision())))
    held_key_.committed(key, ed_.edit_revision());
}

bool CurveEditEditor::edit_field(bool is_y, const std::string& text) {
  double v = 0.0;
  if (!point_drag::parse_finite(text, v)) {
    message_ = "curve: point coordinates must be finite";
    return false;
  }
  if (selected_ < 0 || selected_ >= int(points_.size())) return false;
  std::vector<Point> next = points_;
  Point& pt = next[size_t(selected_)];
  const double rounded = point_drag::round_decimals(v, kDecimals);
  if (is_y)
    pt.y = rounded;
  else
    pt.x = rounded;
  if (pt.x == points_[size_t(selected_)].x && pt.y == points_[size_t(selected_)].y) {
    message_.clear();
    return false;
  }
  return commit_points(next);
}

void CurveEditEditor::handle_point_keys(int index, ImGuiID owner) {
  const ImGuiIO& io = ImGui::GetIO();
  if (io.WantTextInput || !editor_has_keyboard(keys_blocked_)) return;
  for (ImGuiKey key : {ImGuiKey_LeftArrow, ImGuiKey_RightArrow, ImGuiKey_UpArrow, ImGuiKey_DownArrow,
                       ImGuiKey_Delete, ImGuiKey_Backspace}) {
    ImGui::SetKeyOwner(key, owner);
  }
  const double step = point_drag::nudge_step(io.KeyShift);
  if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow, ImGuiInputFlags_Repeat, owner)) {
    ImGui::NavMoveRequestCancel();
    if (io.KeyAlt || io.KeyShift) {
      selected_ = index;
      nudge_held(ImGuiKey_LeftArrow, -step, 0.0);
    } else if (selected_ > 0) {
      --selected_;
      focus_selected_ = true;
    }
  } else if (ImGui::IsKeyPressed(ImGuiKey_RightArrow, ImGuiInputFlags_Repeat, owner)) {
    ImGui::NavMoveRequestCancel();
    if (io.KeyAlt || io.KeyShift) {
      selected_ = index;
      nudge_held(ImGuiKey_RightArrow, step, 0.0);
    } else if (selected_ + 1 < int(points_.size())) {
      ++selected_;
      focus_selected_ = true;
    }
  } else if (ImGui::IsKeyPressed(ImGuiKey_UpArrow, ImGuiInputFlags_Repeat, owner)) {
    ImGui::NavMoveRequestCancel();
    selected_ = index;
    nudge_held(ImGuiKey_UpArrow, 0.0, step);
  } else if (ImGui::IsKeyPressed(ImGuiKey_DownArrow, ImGuiInputFlags_Repeat, owner)) {
    ImGui::NavMoveRequestCancel();
    selected_ = index;
    nudge_held(ImGuiKey_DownArrow, 0.0, -step);
  } else if (ImGui::IsKeyPressed(ImGuiKey_Delete, ImGuiInputFlags_None, owner) ||
             ImGui::IsKeyPressed(ImGuiKey_Backspace, ImGuiInputFlags_None, owner)) {
    ImGui::NavMoveRequestCancel();
    delete_point(index);
  }
}

void CurveEditEditor::build_strokes(const Rect& plot, int model, int outside) {
  ++curve_builds_;
  stroke_plot_ = plot;
  stroke_model_ = model;
  stroke_outside_ = outside;
  strokes_.clear();
  const curve_block::CurveData eval = eval_data(build_json(points_));
  const auto push_point = [&](double x, double y, std::vector<ImVec2>& seg) {
    seg.push_back(point_drag::to_screen(plot, kCurveDomain, x, std::clamp(y, -1.0, 1.0)));
  };
  std::vector<ImVec2> segment;
  const auto flush_segment = [&] {
    if (segment.size() >= 2) strokes_.push_back(segment);
    segment.clear();
  };
  if (model == 2) {
    std::vector<float> xs;
    xs.reserve(size_t(kCurveSamples) + points_.size() + 2);
    for (int i = 0; i <= kCurveSamples; ++i) xs.push_back(-1.0f + 2.0f * float(i) / float(kCurveSamples));
    for (const Point& pt : points_) xs.push_back(float(pt.x));
    std::sort(xs.begin(), xs.end());
    xs.erase(std::unique(xs.begin(), xs.end()), xs.end());
    float prev_y = eval_at(xs.front(), eval, model, outside);
    push_point(double(xs.front()), double(prev_y), segment);
    for (size_t i = 1; i < xs.size(); ++i) {
      const float x = xs[i];
      const float y = eval_at(x, eval, model, outside);
      if (y != prev_y) {
        push_point(double(x), double(prev_y), segment);
        push_point(double(x), double(y), segment);
      } else {
        push_point(double(x), double(y), segment);
      }
      prev_y = y;
    }
    flush_segment();
  } else {
    float prev_x = -1.0f;
    const float first_x = eval.x[0];
    const float last_x = eval.x[size_t(eval.count - 1)];
    const float span = eval.span;
    auto sample_x = [&](float x) {
      const float y = eval_at(x, eval, model, outside);
      if (outside == 2 && span > 0.0f && (x < first_x || x > last_x)) {
        const float p0 = std::floor((prev_x - first_x) / span);
        const float p1 = std::floor((x - first_x) / span);
        if (p0 != p1 && !segment.empty()) {
          const float boundary = first_x + p1 * span;
          push_point(double(boundary), double(eval_at(boundary - float(kStepEps), eval, model, outside)), segment);
          flush_segment();
          push_point(double(boundary), double(eval_at(boundary, eval, model, outside)), segment);
        }
      }
      push_point(double(x), double(y), segment);
      prev_x = x;
    };
    std::vector<float> xs;
    xs.reserve(size_t(kCurveSamples) + points_.size() + 2);
    for (int i = 0; i <= kCurveSamples; ++i) xs.push_back(-1.0f + 2.0f * float(i) / float(kCurveSamples));
    for (const Point& pt : points_) xs.push_back(float(pt.x));
    std::sort(xs.begin(), xs.end());
    xs.erase(std::unique(xs.begin(), xs.end()), xs.end());
    for (float x : xs) sample_x(x);
    flush_segment();
  }
}

void CurveEditEditor::draw_graph(EditorDraw& ui, const Rect& frame) {
  const Theme& theme = ui.theme();
  const ColorTokens& c = ui.colors();
  const float s = ui.s();
  const Rect plot = plot_inner(frame, s);
  const float border = kTokens.stroke.border * s;
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImGuiIO& io = ImGui::GetIO();

  fill::rect(dl, frame.x0, frame.y0, frame.x1, frame.y1, c.bg);
  fill::outline(dl, frame, c.border, border);
  pmo::gui::name_rect("curve_edit/graph", plot);

  for (int i = 0; i <= 4; ++i) {
    const double v = -1.0 + 0.5 * double(i);
    const ImVec2 h0 = point_drag::to_screen(plot, kCurveDomain, -1.0, v);
    const ImVec2 h1 = point_drag::to_screen(plot, kCurveDomain, 1.0, v);
    const ImVec2 v0 = point_drag::to_screen(plot, kCurveDomain, v, -1.0);
    const ImVec2 v1 = point_drag::to_screen(plot, kCurveDomain, v, 1.0);
    const Color grid_col = i == 2 ? c.grid_crosshair : c.grid_line;
    fill::rect(dl, h0.x, std::round(h0.y), h1.x, std::round(h0.y) + border, grid_col);
    fill::rect(dl, std::round(v0.x), v1.y, std::round(v0.x) + border, v0.y, grid_col);
  }

  const float micro = theme.font_size(FontSize::Micro);
  const char* y_labels[3] = {"1", "0", "-1"};
  const double y_vals[3] = {1.0, 0.0, -1.0};
  for (int i = 0; i < 3; ++i) {
    const ImVec2 p = point_drag::to_screen(plot, kCurveDomain, -1.0, y_vals[i]);
    const ImVec2 ts = ui.fonts().mono->CalcTextSizeA(micro, FLT_MAX, 0.0f, y_labels[i]);
    dl->AddText(ui.fonts().mono, micro, {plot.x0 - ts.x - 6.0f * s, p.y - ts.y * 0.5f}, to_u32(c.ink_muted),
                y_labels[i]);
  }
  const char* x_labels[3] = {"-1", "0", "1"};
  const double x_vals[3] = {-1.0, 0.0, 1.0};
  for (int i = 0; i < 3; ++i) {
    const ImVec2 p = point_drag::to_screen(plot, kCurveDomain, x_vals[i], -1.0);
    const ImVec2 ts = ui.fonts().mono->CalcTextSizeA(micro, FLT_MAX, 0.0f, x_labels[i]);
    const float lx = std::clamp(p.x - ts.x * 0.5f, frame.x0 + 2.0f * s, frame.x1 - ts.x - 2.0f * s);
    dl->AddText(ui.fonts().mono, micro, {lx, plot.y1 + 5.0f * s}, to_u32(c.ink_muted), x_labels[i]);
  }

  const int model = param_choice("model");
  const int outside = param_choice("outside");
  if (model != stroke_model_ || outside != stroke_outside_ || plot.x0 != stroke_plot_.x0 || plot.y0 != stroke_plot_.y0 ||
      plot.x1 != stroke_plot_.x1 || plot.y1 != stroke_plot_.y1)
    build_strokes(plot, model, outside);
  dl->PushClipRect({plot.x0 - 1.0f, plot.y0 - 1.0f}, {plot.x1 + 1.0f, plot.y1 + 1.0f}, true);
  const float line_w = std::max(1.5f, 2.0f * s);
  for (const std::vector<ImVec2>& stroke : strokes_)
    dl->AddPolyline(stroke.data(), int(stroke.size()), to_u32(c.accent), ImDrawFlags_None, line_w);
  dl->PopClipRect();

  ImGui::SetCursorScreenPos({plot.x0, plot.y0});
  ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
  ImGui::SetNextItemAllowOverlap();
  ImGui::InvisibleButton("##curve_edit_plot_bg", {std::max(1.0f, plot.w()), std::max(1.0f, plot.h())});
  ImGui::PopItemFlag();
  if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
    double cx = 0.0;
    double cy = 0.0;
    point_drag::from_screen(plot, kCurveDomain, io.MousePos, cx, cy);
    insert_at(cx, cy);
  }

  hovered_ = -1;
  int delete_request = -1;
  const float hit = kHandleHit * s;
  for (int i = 0; i < int(points_.size()); ++i) {
    const Point pt = points_[size_t(i)];
    const ImVec2 at = point_drag::to_screen(plot, kCurveDomain, pt.x, pt.y);
    const Rect handle{at.x - hit * 0.5f, at.y - hit * 0.5f, at.x + hit * 0.5f, at.y + hit * 0.5f};
    const std::string name = "curve_edit/point/" + std::to_string(i);
    ImGui::PushID(i);
    if (focus_selected_ && selected_ == i) {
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
    if (hovered) hovered_ = i;
    if (right_clicked) delete_request = i;
    if (activated) {
      selected_ = i;
      ImGui::SetFocusID(item_id, ImGui::GetCurrentWindow());
      point_drag::begin_drag(drag_, i, 0, pt.x, pt.y, kCurveDomain, io.MousePos);
    }
    if (drag_.active && drag_.index == i) {
      if (active) {
        double nx = pt.x;
        double ny = pt.y;
        if (point_drag::step_drag(drag_, plot, io.MousePos, io.MouseDelta, io.KeyShift, s, nx, ny)) {
          std::vector<Point> next = points_;
          const double lo = i == 0 ? -1.0 : next[size_t(i - 1)].x + curve_block::kMinPointGap;
          const double hi =
              i + 1 == int(next.size()) ? 1.0 : next[size_t(i + 1)].x - curve_block::kMinPointGap;
          next[size_t(i)].x = point_drag::clamp_rounded(nx, lo, hi, kDecimals);
          next[size_t(i)].y = point_drag::clamp_rounded(ny, -1.0, 1.0, kDecimals);
          if (next[size_t(i)].x != pt.x || next[size_t(i)].y != pt.y) {
            if (commit_points(next, !drag_.recorded)) drag_.recorded = true;
          }
        }
      } else {
        drag_.reset();
      }
    }
    if (item_focused) handle_point_keys(i, item_id);
    if (hovered || (drag_.active && drag_.index == i)) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
    const Point drawn = points_[size_t(std::min(i, int(points_.size()) - 1))];
    const ImVec2 drawn_at = point_drag::to_screen(plot, kCurveDomain, drawn.x, drawn.y);
    const bool emph = selected_ == i || hovered || (drag_.active && drag_.index == i);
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
  if (delete_request >= 0) delete_point(delete_request);
}

void CurveEditEditor::draw_controls(EditorDraw& ui) {
  const float s = ui.s();
  ui.label("SHAPE");
  const int model = ui.choice("curve_edit/model", {"LINEAR", "SMOOTH", "STEP"},
                              {"curve_edit/model/linear", "curve_edit/model/smooth", "curve_edit/model/step"},
                              param_choice("model"));
  if (model >= 0) set_param_choice("model", model);
  ui.label("OUTSIDE");
  const int outside = ui.choice("curve_edit/outside", {"HOLD", "LINE", "WRAP"},
                                {"curve_edit/outside/hold", "curve_edit/outside/line", "curve_edit/outside/wrap"},
                                param_choice("outside"));
  if (outside >= 0) set_param_choice("outside", outside);
  ui.next_row();

  const Point cur = points_.empty() ? Point{} : points_[size_t(std::clamp(selected_, 0, int(points_.size()) - 1))];
  const auto field = [&](const char* label, const char* id, const char* name, std::array<char, 48>& buf,
                         double value, bool is_y) {
    if (ImGui::GetActiveID() != ImGui::GetID(id)) {
      std::snprintf(buf.data(), buf.size(), "%s", point_drag::format_compact(value, kDecimals).c_str());
    }
    const float lw = ui.text_width(label);
    const Rect r = ui.place(lw + 6.0f * s + 76.0f * s);
    ui.text({r.x0, r.y0, r.x0 + lw, r.y1}, label, ui.colors().ink_muted);
    if (ui.input({r.x0 + lw + 6.0f * s, r.y0, r.x1, r.y1}, id, name, buf.data(), buf.size(), true)) {
      edit_field(is_y, buf.data());
    }
  };
  field("X", "##curve_edit_x", "curve_edit/field/x", field_x_, cur.x, false);
  field("Y", "##curve_edit_y", "curve_edit/field/y", field_y_, cur.y, true);

  const bool can_add = int(points_.size()) < curve_block::kMaxPoints;
  const bool can_delete = points_.size() > 2;
  if (ui.button("curve_edit/add", "ADD", can_add ? ButtonVariant::Secondary : ButtonVariant::Disabled, "add"))
    insert_midpoint();
  if (ui.button("curve_edit/delete", "DELETE", can_delete ? ButtonVariant::Secondary : ButtonVariant::Disabled))
    delete_point(selected_);
  if (ui.button("curve_edit/reset", "RESET", ButtonVariant::Secondary)) reset_curve();
  ui.next_row();
}

float CurveEditEditor::draw_body(const Rect& view) {
  EditorDraw ui(look_, view);
  if (!message_.empty()) ui.note("curve_edit/message", message_, true);
  draw_controls(ui);
  const Rect rest = ui.rest();
  const float s = ui.s();
  const std::string hint =
      "DOUBLE-CLICK TO ADD. RIGHT-CLICK OR DELETE TO REMOVE. ARROWS NUDGE (SHIFT 10X FINER).";
  const float hint_h = ui.hint_height(hint) + ui.gap();
  const float graph_h = std::max(kSmallestPlot * s, rest.h() - hint_h);
  const Rect frame{rest.x0, rest.y0, rest.x1, rest.y0 + graph_h};
  draw_graph(ui, frame);
  ui.set_y(frame.y1 + ui.gap());
  ui.hint("curve_edit/hint", hint);
  return ui.y();
}

void CurveEditEditor::draw(const char* id) {
  if (!open_ || !sync()) return;
  const EditorFrame frame = begin_editor_window(id, "curve_edit", bypass_module_label(ed_, module_) + " / CURVE",
                                                kDefaultWidth, kDefaultHeight, place_, look_);
  if (!frame.visible) {
    end_editor_window();
    return;
  }
  EditorDraw(look_, frame.body).scroll("##curve_edit_body", frame.body, body_scroll_,
                                       [this](const Rect& view) { return draw_body(view); });
  if (frame.close) close();
  end_editor_window();
}

}
