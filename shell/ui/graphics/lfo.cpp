// SPDX-License-Identifier: GPL-3.0-or-later
#include <graphics/builders.h>
#include <graphics/sampling.h>
#include <lfo/lfo.h>
#include <pmo/rng.h>

#include <array>

namespace pmo::ui {

namespace {

constexpr int kSteps = 128;
constexpr int kPeriodicCycles = 2;
constexpr int kRandomCycles = 8;
enum Shape { Sine, Triangle, Saw, Square, SampleAndHold, SmoothRandom };

float periodic(int shape, float phase) {
  switch (shape) {
    case Sine: return math::sin(lfo::kTwoPi * phase);
    case Triangle: return phase < 0.5f ? -1.0f + 4.0f * phase : 3.0f - 4.0f * phase;
    case Saw: return 2.0f * phase - 1.0f;
    default: return phase < 0.5f ? 1.0f : -1.0f;
  }
}

}

ModuleGraphic lfo_graphic(const GraphicSource& s) {
  const int shape = s.choice("shape");
  const float raw_offset = s.value("phase_offset");
  const float offset = raw_offset >= 1.0f ? 0.0f : raw_offset;
  const bool random = shape >= SampleAndHold;
  const int cycles = random ? kRandomCycles : kPeriodicCycles;
  std::array<float, kRandomCycles + 3> draws{};
  Rng rng(s.seed, s.module.id);
  for (float& d : draws) d = 2.0f * rng.uniform() - 1.0f;
  std::vector<float> jumps;
  for (int half = 1; half <= 2 * cycles + 1; ++half) jumps.push_back((float(half) * 0.5f - offset) / float(cycles));
  ModuleGraphic g;
  g.axis = 0.5f;
  GraphicLine line;
  line.ink = GraphicInk::Ink;
  line.points = sample_curve(kSteps, jumps, [&](float x) {
    const double at = double(x) * cycles + double(offset);
    const float phase = wrapped(at);
    const size_t cycle = size_t(at);
    if (shape == SampleAndHold) return bipolar(draws[cycle]);
    if (shape == SmoothRandom) {
      const float blend = 0.5f - 0.5f * math::cos(lfo::kPi * phase);
      return bipolar(draws[cycle] + (draws[cycle + 1] - draws[cycle]) * blend);
    }
    return bipolar(periodic(shape, phase));
  });
  g.lines.push_back(std::move(line));
  return g;
}

}
