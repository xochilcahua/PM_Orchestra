// SPDX-License-Identifier: GPL-3.0-or-later
#include <eq/eq.h>
#include <graphics/builders.h>
#include <graphics/response.h>

namespace pmo::ui {

ModuleGraphic eq_graphic(const GraphicSource& s) {
  struct Band {
    dsp::SvfMode mode;
    const char* note_param;
    const char* gain_param;
    float note;
    float q;
    float gain;
  };
  const auto band = [&](dsp::SvfMode mode, const char* note, const char* gain, float q) {
    return Band{mode, note, gain, s.value(note), q, s.value(gain)};
  };
  const Band bands[] = {band(dsp::SvfMode::LowShelf, "low_freq", "low_gain", eq::kShelfQ),
                        band(dsp::SvfMode::Bell, "bell1_freq", "bell1_gain", s.value("bell1_q")),
                        band(dsp::SvfMode::Bell, "bell2_freq", "bell2_gain", s.value("bell2_q")),
                        band(dsp::SvfMode::HighShelf, "high_freq", "high_gain", eq::kShelfQ)};
  const auto db_at = [&](float note) {
    float db = 0.0f;
    for (const Band& b : bands) db += svf_response_db(b.mode, note, b.note, b.q, b.gain);
    return db;
  };
  ModuleGraphic g;
  g.columns = response_columns();
  g.axis = kGainRange.height(0.0f);
  g.fill_to = g.axis;
  std::vector<float> notes;
  for (const Band& b : bands) {
    notes.push_back(b.note);
    g.handles.push_back({b.note_param, b.gain_param, {b.note / kHighestNote, kGainRange.height(b.gain)},
                         kHighestNote, kGainRange.high_db - kGainRange.low_db});
  }
  g.lines.push_back(response_line(kGainRange, notes, db_at));
  return g;
}

}
