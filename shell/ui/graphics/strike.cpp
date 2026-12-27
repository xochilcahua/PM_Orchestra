// SPDX-License-Identifier: GPL-3.0-or-later
#include <graphics/builders.h>
#include <graphics/probe.h>
#include <graphics/sampling.h>
#include <strike/strike.h>

#include <numbers>

namespace pmo::ui {

namespace {
constexpr int kColumns = 160;
constexpr float kTailTimeConstants = 9.0f;
constexpr float kFineRate = 192000.0f;
constexpr float kLeadShare = 0.04f;
}

ModuleGraphic strike_graphic(const GraphicSource& s) {
  const int model = s.choice("model");
  const float note = s.value("hardness") + s.value("velocity_to_hardness") * 12.0f;
  const float tail = kTailTimeConstants / (2.0f * std::numbers::pi_v<float> * math::note_to_freq(note));
  const float seconds = (model == strike::StrikeInfo::kMallet ? 0.0f : s.value("length")) + tail;
  const float rate = model == strike::StrikeInfo::kBurst ? kGraphicSampleRate
                                                         : std::max(kFineRate, float(2 * kColumns) / seconds);
  const int frames = std::max(kColumns, int(seconds * rate));
  const int lead = std::max(1, int(float(frames) * kLeadShare));
  std::vector<float> gate(size_t(frames + lead), 1.0f);
  std::fill(gate.begin(), gate.begin() + lead, 0.0f);
  const auto played = probe_module(s, rate, frames + lead, {{"gate", std::move(gate)}});
  Trace trace = trace_of(played[0], kColumns);
  ModuleGraphic g;
  g.axis = trace.axis;
  g.fill_to = trace.axis;
  g.caption = time_caption(double(frames + lead) / double(rate));
  g.lines.push_back({std::move(trace.points), GraphicInk::Accent});
  return g;
}

}
