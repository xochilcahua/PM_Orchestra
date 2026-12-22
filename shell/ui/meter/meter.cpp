// SPDX-License-Identifier: GPL-3.0-or-later
#include "meter.h"

#include <imgui.h>
#include <pmo/gui/ui.h>

#include <algorithm>
#include <bit>
#include <cmath>

namespace pmo::ui {

using gui::Rect;

namespace {

static_assert(std::atomic<uint32_t>::is_always_lock_free);

uint32_t bits_of(float value) { return std::bit_cast<uint32_t>(value); }
float float_of(uint32_t bits) { return std::bit_cast<float>(bits); }

float meter_fraction(float level) {
  if (!(level > 0.0f)) return 0.0f;
  const double db = 20.0 * std::log10(std::max(double(level), 1e-9));
  return float(std::clamp((db + 60.0) / 66.0, 0.0, 1.0));
}

}

MeterFeed::MeterFeed() noexcept {
  for (auto& value : values_) value.store(0, std::memory_order_relaxed);
}

void MeterFeed::clear() noexcept {
  for (auto& value : values_) value.store(0, std::memory_order_relaxed);
}

void MeterFeed::publish(float peak_l, float peak_r, float rms_l, float rms_r) noexcept {
  values_[kPeakL].store(bits_of(peak_l), std::memory_order_release);
  values_[kPeakR].store(bits_of(peak_r), std::memory_order_release);
  values_[kRmsL].store(bits_of(rms_l), std::memory_order_release);
  values_[kRmsR].store(bits_of(rms_r), std::memory_order_release);
}

MeterLevels MeterFeed::read() const noexcept {
  MeterLevels levels;
  levels.peak[0] = float_of(values_[kPeakL].load(std::memory_order_acquire));
  levels.peak[1] = float_of(values_[kPeakR].load(std::memory_order_acquire));
  levels.rms[0] = float_of(values_[kRmsL].load(std::memory_order_acquire));
  levels.rms[1] = float_of(values_[kRmsR].load(std::memory_order_acquire));
  return levels;
}

void draw_output_meter(const char* id, const MeterFeed& feed, float x, float y, float width, float height) {
  constexpr ImGuiWindowFlags kFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
                                      ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoNav |
                                      ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoInputs;
  ImGui::SetNextWindowPos(ImVec2(x, y));
  ImGui::SetNextWindowSize(ImVec2(width, height));
  if (!ImGui::Begin(id, nullptr, kFlags)) {
    ImGui::End();
    return;
  }
  const ImVec2 pos = ImGui::GetWindowPos();
  const ImVec2 size = ImGui::GetWindowSize();
  const Rect outer{pos.x, pos.y, pos.x + size.x, pos.y + size.y};
  name_rect("meter", outer);
  const float pad_x = 5.0f;
  const float pad_y = 5.0f;
  const float gap = 3.0f;
  const float row_h = std::max(2.0f, (size.y - 2.0f * pad_y - gap) * 0.5f);
  const float bx0 = pos.x + pad_x;
  const float bx1 = pos.x + size.x - pad_x;
  const Rect left{bx0, pos.y + pad_y, bx1, pos.y + pad_y + row_h};
  const Rect right{bx0, left.y1 + gap, bx1, left.y1 + gap + row_h};
  name_rect("meter/left", left);
  name_rect("meter/right", right);
  const MeterLevels levels = feed.read();
  ImDrawList* draw = ImGui::GetWindowDrawList();
  const ImU32 background = IM_COL32(22, 22, 22, 255);
  const ImU32 border = IM_COL32(72, 72, 72, 255);
  const ImU32 peak_color = IM_COL32(58, 122, 78, 255);
  const ImU32 rms_color = IM_COL32(98, 218, 126, 255);
  const Rect rows[2] = {left, right};
  for (int channel = 0; channel < 2; ++channel) {
    const Rect& r = rows[channel];
    draw->AddRectFilled(ImVec2(r.x0, r.y0), ImVec2(r.x1, r.y1), background);
    const float peak_w = r.w() * meter_fraction(levels.peak[channel]);
    const float rms_w = r.w() * meter_fraction(levels.rms[channel]);
    if (peak_w > 0.0f) draw->AddRectFilled(ImVec2(r.x0, r.y0), ImVec2(r.x0 + peak_w, r.y1), peak_color);
    if (rms_w > 0.0f) draw->AddRectFilled(ImVec2(r.x0, r.y0), ImVec2(r.x0 + rms_w, r.y1), rms_color);
    draw->AddRect(ImVec2(r.x0, r.y0), ImVec2(r.x1, r.y1), border);
  }
  ImGui::End();
}

}
