// SPDX-License-Identifier: GPL-3.0-or-later
#include <graphics/mode_table.h>

#include <algorithm>
#include <cmath>

namespace pmo::ui {

namespace {

constexpr double kMiddleC = 261.6255653005986;
constexpr double kRoomDb = 6.0;
constexpr double kRoomPitch = 1.4;
constexpr float kShortestBar = 0.02f;

double level_db(double gain) { return 20.0 * std::log10(std::max(std::abs(gain), 1e-12)); }

}

double mode_pitch(const modetable::Mode& mode) { return mode.fixed ? mode.hz / kMiddleC : mode.ratio; }

ModeGraphRange mode_graph_range(const modetable::Table& table) {
  ModeGraphRange range;
  double loudest = 0.0;
  for (const modetable::Mode& m : table.modes) {
    range.low = std::min(range.low, mode_pitch(m) / kRoomPitch);
    range.high = std::max(range.high, mode_pitch(m) * kRoomPitch);
    loudest = std::max(loudest, level_db(m.gain));
  }
  range.top_db = loudest + kRoomDb;
  return range;
}

ModuleGraphic mode_table_graphic(const modetable::Table& table, const ModeGraphRange& range, int sounding,
                                 int highlighted) {
  ModuleGraphic g;
  g.axis = 0.0f;
  const auto across = [&](double pitch) { return float(std::log(pitch / range.low) / std::log(range.high / range.low)); };
  for (double octave = 1.0; octave < range.high; octave *= 2.0) g.columns.push_back(across(octave));
  for (size_t i = 0; i < table.modes.size(); ++i) {
    const modetable::Mode& m = table.modes[i];
    const float height = std::max(kShortestBar, float(1.0 - (range.top_db - level_db(m.gain)) / kModeGraphDb));
    const GraphicInk ink = int(i) == highlighted ? GraphicInk::Accent
                           : int(i) >= sounding  ? GraphicInk::Muted
                                                 : GraphicInk::Ink;
    g.bars.push_back({across(mode_pitch(m)), 0.0f, height, 0.0f, ink, true});
    if (int(i) == highlighted) g.handles.push_back({{}, {}, {g.bars.back().x, height}, 0.0f, 0.0f});
  }
  return g;
}

}
