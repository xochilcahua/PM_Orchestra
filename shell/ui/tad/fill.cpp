// SPDX-License-Identifier: GPL-3.0-or-later
#include <tad/fill.h>

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>

namespace pmo::ui::fill {

namespace {

constexpr float kThinnestArea = 6.0f;
thread_local KeptColors* current_kept_colors = nullptr;

float density() {
  if (ImGui::GetCurrentContext() == nullptr) return 1.0f;
  const float scale = ImGui::GetIO().DisplayFramebufferScale.x;
  return scale > 0.0f ? scale : 1.0f;
}

float whole(float v) { return std::floor(v + 0.501f); }

void add(ImDrawList* dl, float x0, float y0, float x1, float y1, ImU32 c) {
  if (x1 > x0 && y1 > y0) dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), c);
}

}

KeptColors::KeptColors(ImDrawList* dl, std::vector<std::pair<int, int>>* ranges)
    : prev_(current_kept_colors), dl_(dl), ranges_(ranges) {
  current_kept_colors = this;
}

KeptColors::~KeptColors() { current_kept_colors = prev_; }

KeepColor::KeepColor(ImDrawList* dl) {
  if (dl != nullptr && current_kept_colors != nullptr && current_kept_colors->dl_ == dl) {
    dl_ = dl;
    begin_ = dl->VtxBuffer.Size;
  }
}

KeepColor::~KeepColor() {
  if (dl_ != nullptr && current_kept_colors != nullptr && current_kept_colors->dl_ == dl_ &&
      current_kept_colors->ranges_ != nullptr && dl_->VtxBuffer.Size > begin_)
    current_kept_colors->ranges_->emplace_back(begin_, dl_->VtxBuffer.Size);
}

void snap_span(float& lo, float& hi, float density) {
  const float width = hi - lo;
  lo = whole(lo * density) / density;
  hi = width * density < kThinnestArea ? lo + std::max(1.0f, whole(width * density)) / density
                                       : whole(hi * density) / density;
}

float line_width(float width) { return std::max(1.0f, whole(width * density())) / density(); }

float shift(float distance) {
  if (distance == 0.0f) return 0.0f;
  return distance > 0.0f ? line_width(distance) : -line_width(-distance);
}

gui::Rect snapped(const gui::Rect& r) {
  gui::Rect out = r;
  snap_span(out.x0, out.x1, density());
  snap_span(out.y0, out.y1, density());
  return out;
}

void rect(ImDrawList* dl, float x0, float y0, float x1, float y1, ImU32 c) {
  if (x1 <= x0 || y1 <= y0) return;
  const gui::Rect r = snapped({x0, y0, x1, y1});
  add(dl, r.x0, r.y0, r.x1, r.y1, c);
}

void rect(ImDrawList* dl, float x0, float y0, float x1, float y1, Color c) { rect(dl, x0, y0, x1, y1, to_u32(c)); }

void outline(ImDrawList* dl, const gui::Rect& body, ImU32 c, float t) {
  if (body.x1 <= body.x0 || body.y1 <= body.y0) return;
  const gui::Rect r = snapped(body);
  const float w = line_width(t);
  add(dl, r.x0, r.y0, r.x1, r.y0 + w, c);
  add(dl, r.x0, r.y1 - w, r.x1, r.y1, c);
  add(dl, r.x0, r.y0 + w, r.x0 + w, r.y1 - w, c);
  add(dl, r.x1 - w, r.y0 + w, r.x1, r.y1 - w, c);
}

void outline(ImDrawList* dl, const gui::Rect& r, Color c, float t) { outline(dl, r, to_u32(c), t); }

void line(ImDrawList* dl, ImVec2 a, ImVec2 b, ImU32 c, float t, bool square_caps) {
  const float w = line_width(t), d = density();
  const auto edge = [&](float centre) { return whole((centre - w * 0.5f) * d) / d; };
  const auto end = [&](float at) { return whole(at * d) / d; };
  const auto span = [&](float from, float to) {
    const auto [lo, hi] = std::minmax({from, to});
    return square_caps ? ImVec2(edge(lo), edge(hi) + w) : ImVec2(end(lo), end(hi));
  };
  if (std::abs(a.y - b.y) <= std::abs(a.x - b.x)) {
    const ImVec2 x = span(a.x, b.x);
    add(dl, x.x, edge(a.y), x.y, edge(a.y) + w, c);
  } else {
    const ImVec2 y = span(a.y, b.y);
    add(dl, edge(a.x), y.x, edge(a.x) + w, y.y, c);
  }
}

void push_input_frame(const char* id, const gui::Rect& r, Color resting, Color lit) {
  const bool raised = ImGui::GetActiveID() == ImGui::GetID(id) ||
                      (ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect({r.x0, r.y0}, {r.x1, r.y1}));
  rect(ImGui::GetWindowDrawList(), r.x0, r.y0, r.x1, r.y1, raised ? lit : resting);
  for (const ImGuiCol frame : {ImGuiCol_FrameBg, ImGuiCol_FrameBgHovered, ImGuiCol_FrameBgActive})
    ImGui::PushStyleColor(frame, IM_COL32_BLACK_TRANS);
}

void item_outline(Color c, float t) {
  const ImVec2 lo = ImGui::GetItemRectMin(), hi = ImGui::GetItemRectMax();
  outline(ImGui::GetWindowDrawList(), {lo.x, lo.y, hi.x, hi.y}, c, t);
}

void ring(ImDrawList* dl, const gui::Rect& body, ImU32 c, float gap, float t) {
  const gui::Rect r = snapped(body);
  const float off = line_width(gap) + line_width(t);
  outline(dl, {r.x0 - off, r.y0 - off, r.x1 + off, r.y1 + off}, c, t);
}

void bottom_line(ImDrawList* dl, const gui::Rect& body, Color c, float t) {
  const gui::Rect r = snapped(body);
  add(dl, r.x0, r.y1 - line_width(t), r.x1, r.y1, to_u32(c));
}

}
