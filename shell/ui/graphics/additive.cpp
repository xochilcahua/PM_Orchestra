// SPDX-License-Identifier: GPL-3.0-or-later
#include <additive/additive.h>
#include <graphics/builders.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace pmo::ui {

namespace {
constexpr float kUnpluggedNote = 60.0f;
constexpr float kBarShare = 0.7f;
constexpr float kFloorDb = -48.0f;

float bar_height(float level) {
  return level <= 0.0f ? 0.0f : std::max(0.0f, 1.0f - 20.0f * std::log10(level) / kFloorDb);
}

}

ModuleGraphic additive_graphic(const GraphicSource& s) {
  const bool organ = s.choice("model") == 1;
  const int count = organ ? 12 : 24;
  std::array<float, 24> spectrum{};
  additive::spectrum_targets(s.value("centroid"), s.value("slope"), s.value("bumps"), organ ? 8 : 24, spectrum.data());
  const float hz = math::note_to_freq(kUnpluggedNote + s.value("coarse") + s.value("fine") * 0.01f);
  std::array<float, 24> level{};
  float loudest = 0.0f;
  for (int k = 0; k < count; ++k) {
    const int from = organ ? additive::kOrganByHarmonic[k] : k;
    if (from < 0 || float(k + 1) > s.value("harmonics")) continue;
    level[size_t(k)] =
        spectrum[size_t(from)] * std::max(0.0f, 1.0f - 2.0f * hz / kGraphicSampleRate * float(k + 1));
    loudest = std::max(loudest, level[size_t(k)]);
  }
  ModuleGraphic g;
  g.axis = 0.0f;
  if (loudest <= 0.0f) return g;
  for (int k = 0; k < count; ++k)
    g.bars.push_back({(float(k) + 0.5f) / float(count), 0.0f, bar_height(level[size_t(k)] / loudest), kBarShare / float(count),
                      k == 0 ? GraphicInk::Accent : GraphicInk::Ink});
  return g;
}

}
