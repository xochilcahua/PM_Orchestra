// SPDX-License-Identifier: GPL-3.0-or-later
#include <envelope/envelope.h>
#include <pmo/dsp/envelope_curve.h>
#include <graphics/builders.h>

#include <algorithm>

namespace pmo::ui {

namespace {

constexpr int kSegmentSteps = 24;
constexpr float kShortestHold = 0.05f;

}

ModuleGraphic envelope_graphic(const GraphicSource& s) {
  const float delay = s.value("delay"), attack = s.value("attack"), decay = s.value("decay");
  const float sustain = s.value("sustain"), release = s.value("release");
  const float moving = delay + attack + decay + release;
  const float hold = std::max(kShortestHold, moving * 0.25f);
  const float total = moving + hold;
  ModuleGraphic g;
  g.axis = 0.0f;
  g.fill_to = 0.0f;
  GraphicLine line;
  line.points.push_back({0.0f, 0.0f});
  float time = delay;
  line.points.push_back({time / total, 0.0f});
  const auto segment = [&](float seconds, float from, float to, float curve) {
    for (int i = 1; i <= kSegmentSteps; ++i) {
      const float frac = float(i) / float(kSegmentSteps);
      line.points.push_back(
          {(time + seconds * frac) / total, from + (to - from) * pmo::dsp::curve_shape<float>(frac, curve)});
    }
    time += seconds;
  };
  segment(attack, 0.0f, 1.0f, s.value("attack_curve"));
  segment(decay, 1.0f, sustain, -s.value("decay_curve"));
  time += hold;
  line.points.push_back({time / total, sustain});
  segment(release, sustain, 0.0f, -s.value("release_curve"));
  g.lines.push_back(std::move(line));
  return g;
}

}
