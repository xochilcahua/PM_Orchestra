// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace pmo::ui {

inline float wrapped(double phase) { return float(phase - std::floor(phase)); }

template <class F>
std::vector<ImVec2> sample_curve(int steps, std::vector<float> jumps, F&& height) {
  constexpr float kNudge = 1e-4f;
  std::sort(jumps.begin(), jumps.end());
  std::vector<ImVec2> points;
  points.reserve(size_t(steps) + 1 + 2 * jumps.size());
  size_t next = 0;
  for (int i = 0; i <= steps; ++i) {
    const float x = float(i) / float(steps);
    for (; next < jumps.size() && jumps[next] <= x + kNudge; ++next) {
      const float at = jumps[next];
      if (at <= kNudge || at >= 1.0f - kNudge) continue;
      points.push_back({at, height(at - kNudge)});
      points.push_back({at, height(at + kNudge)});
    }
    if (!points.empty() && std::abs(points.back().x - x) <= kNudge) continue;
    const float inside = std::clamp(x, kNudge, 1.0f - kNudge);
    points.push_back({x, height(inside)});
  }
  return points;
}

struct Trace {
  std::vector<ImVec2> points;
  float axis = 0.0f;
};

inline constexpr float kSmallestDip = 0.08f;

inline Trace trace_of(const std::vector<float>& samples, int columns) {
  Trace trace;
  if (samples.size() < 2) return trace;
  const auto [low_at, high_at] = std::minmax_element(samples.begin(), samples.end());
  const float reach = std::max(*high_at, -*low_at);
  if (!(reach > 0.0f)) {
    trace.points = {{0.0f, 0.0f}, {1.0f, 0.0f}};
    return trace;
  }
  const float bottom = std::min(*low_at, -kSmallestDip * reach);
  const float top = std::max(*high_at, kSmallestDip * reach);
  const auto height = [&](float v) { return (v - bottom) / (top - bottom); };
  trace.axis = height(0.0f);
  const float last = float(samples.size() - 1);
  if (samples.size() <= size_t(2 * columns)) {
    for (size_t i = 0; i < samples.size(); ++i) trace.points.push_back({float(i) / last, height(samples[i])});
    return trace;
  }
  for (int c = 0; c < columns; ++c) {
    const auto from = samples.begin() + ptrdiff_t(size_t(c) * samples.size() / size_t(columns));
    const auto to = samples.begin() + ptrdiff_t(size_t(c + 1) * samples.size() / size_t(columns));
    auto [low, high] = std::minmax_element(from, to);
    if (high < low) std::swap(low, high);
    trace.points.push_back({float(low - samples.begin()) / last, height(*low)});
    if (high != low) trace.points.push_back({float(high - samples.begin()) / last, height(*high)});
  }
  return trace;
}

inline float bipolar(float value) { return 0.5f + 0.5f * value; }

}
