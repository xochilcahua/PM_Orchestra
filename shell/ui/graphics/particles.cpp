// SPDX-License-Identifier: GPL-3.0-or-later
#include <graphics/builders.h>
#include <graphics/probe.h>
#include <graphics/sampling.h>

namespace pmo::ui {

namespace {
constexpr int kColumns = 200;
constexpr float kShortest = 0.05f;
constexpr float kLongest = 1.0f;
}

ModuleGraphic particles_graphic(const GraphicSource& s) {
  const float seconds = std::clamp(s.value("decay"), kShortest, kLongest);
  const auto played = probe_module(s, kGraphicSampleRate, int(seconds * kGraphicSampleRate), {{"shake", {1.0f}}});
  Trace trace = trace_of(played[0], kColumns);
  ModuleGraphic g;
  g.axis = trace.axis;
  g.caption = time_caption(double(seconds));
  g.lines.push_back({std::move(trace.points), GraphicInk::Ink});
  return g;
}

}
