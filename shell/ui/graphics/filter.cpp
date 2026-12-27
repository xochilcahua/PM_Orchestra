// SPDX-License-Identifier: GPL-3.0-or-later
#include <filter/filter.h>
#include <graphics/builders.h>
#include <graphics/response.h>

namespace pmo::ui {

ModuleGraphic filter_graphic(const GraphicSource& s) {
  const int response = s.choice("response");
  const bool steep = s.choice("slope") != 0;
  const bool with_gain = response >= 6;
  const float cutoff = s.value("cutoff");
  const float gain = s.value("gain") * (steep ? 0.5f : 1.0f);
  const float q = filter::stage_q<float>(response, steep, filter::q_from_resonance(s.value("resonance")));
  const dsp::SvfMode mode = filter::mode_of(response);
  const ResponseRange range = with_gain ? kGainRange : kFilterRange;
  const auto db_at = [&](float note) {
    return svf_response_db(mode, note, cutoff, q, gain) * (steep ? 2.0f : 1.0f);
  };
  ModuleGraphic g;
  g.columns = response_columns();
  g.axis = range.height(0.0f);
  g.fill_to = with_gain ? range.height(0.0f) : 0.0f;
  g.lines.push_back(response_line(range, {cutoff}, db_at));
  g.handles.push_back({"cutoff", with_gain ? "gain" : "resonance",
                       {cutoff / kHighestNote, range.height(db_at(cutoff))},
                       kHighestNote, with_gain ? range.high_db - range.low_db : 1.0f});
  return g;
}

}
