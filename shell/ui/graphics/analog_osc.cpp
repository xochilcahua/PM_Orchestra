// SPDX-License-Identifier: GPL-3.0-or-later
#include <analog_osc/analog_osc.h>
#include <graphics/builders.h>
#include <graphics/sampling.h>

namespace pmo::ui {

namespace {
constexpr int kSteps = 96;
constexpr float kCycles = 2.0f;
}

ModuleGraphic analog_osc_graphic(const GraphicSource& s) {
  const float shape = std::clamp(s.value("shape"), 0.0f, 1.0f);
  const float triangle = shape <= 0.5f ? 2.0f * shape : 2.0f - 2.0f * shape;
  const float pulse = shape <= 0.5f ? 0.0f : 2.0f * shape - 1.0f;
  const float hz = math::note_to_freq(s.value("coarse") + s.value("fine") * 0.01f);
  const float width = analog_osc::clamp_pw(s.value("pulse_width"), std::min(hz / kGraphicSampleRate, 0.25f));
  ModuleGraphic g;
  g.axis = 0.5f;
  GraphicLine line;
  line.ink = GraphicInk::Ink;
  line.points = sample_curve(kSteps, {width / kCycles, 1.0f / kCycles, (1.0f + width) / kCycles}, [&](float x) {
    return analog_osc::naive_value(wrapped(double(x) * kCycles), width, triangle, pulse);
  });
  g.lines.push_back(std::move(line));
  return g;
}

}
