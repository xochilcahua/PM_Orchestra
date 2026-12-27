// SPDX-License-Identifier: GPL-3.0-or-later
#include <graphics/builders.h>
#include <graphics/probe.h>
#include <graphics/sampling.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace pmo::ui {

namespace {
constexpr int kSettling = 1024;
constexpr int kHeard = 8192;
constexpr int kPhaseSteps = 256;
constexpr int kCycles = 2;
}

ModuleGraphic operator_graphic(const GraphicSource& s) {
  const auto played = probe_module(s, kGraphicSampleRate, kSettling + kHeard, {});
  std::array<float, kPhaseSteps> level{}, phase{};
  std::array<int, kPhaseSteps> heard{};
  for (size_t i = kSettling; i < played[0].size(); ++i) {
    if (!std::isfinite(played[0][i]) || !std::isfinite(played[1][i])) continue;
    const size_t step = size_t(std::clamp(played[1][i] * float(kPhaseSteps), 0.0f, float(kPhaseSteps - 1)));
    level[step] += played[0][i];
    phase[step] += played[1][i];
    ++heard[step];
  }
  ModuleGraphic g;
  g.axis = 0.5f;
  GraphicLine line;
  line.ink = GraphicInk::Ink;
  for (int cycle = 0; cycle < kCycles; ++cycle)
    for (size_t step = 0; step < size_t(kPhaseSteps); ++step) {
      if (heard[step] == 0) continue;
      const float count = float(heard[step]);
      line.points.push_back({(float(cycle) + phase[step] / count) / kCycles, bipolar(level[step] / count)});
    }
  g.lines.push_back(std::move(line));
  return g;
}

}
