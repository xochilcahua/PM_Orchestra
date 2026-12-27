// SPDX-License-Identifier: GPL-3.0-or-later
#include <graphics/builders.h>
#include <graphics/probe.h>
#include <graphics/sampling.h>
#include <pmo/math.h>

namespace pmo::ui {

namespace {
constexpr int kColumns = 160;
constexpr float kPeriods = 3.0f;
constexpr float kSettling = 0.5f;
constexpr float kLoudest = 1.0f;
}

ModuleGraphic blown_graphic(const GraphicSource& s) {
  const float period = kGraphicSampleRate / math::note_to_freq(s.value("pitch"));
  const int shown = std::max(8, int(period * kPeriods));
  const int settling = int(kSettling * kGraphicSampleRate);
  const auto played = probe_module(s, kGraphicSampleRate, settling + shown + int(period) + 2, {});
  const std::vector<float>& out = played[0];
  size_t start = size_t(settling);
  for (size_t i = start + 1; i < start + size_t(period) + 1; ++i)
    if (out[i - 1] <= 0.0f && out[i] > 0.0f) {
      start = i;
      break;
    }
  GraphicLine line;
  line.ink = GraphicInk::Ink;
  const int step = std::max(1, shown / (2 * kColumns));
  for (int i = 0; i <= shown; i += step)
    line.points.push_back(
        {std::min(1.0f, float(i) / float(shown)), std::clamp(bipolar(out[start + size_t(i)] / kLoudest), 0.0f, 1.0f)});
  ModuleGraphic g;
  g.axis = 0.5f;
  g.lines.push_back(std::move(line));
  return g;
}

}
