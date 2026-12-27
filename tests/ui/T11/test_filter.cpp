// SPDX-License-Identifier: GPL-3.0-or-later
#include "graphics_rig.h"
#include "spectrum.h"

using namespace graphictest;

TEST_CASE("Filter graphic: every response is the Module's own frequency response") {
  constexpr int kFrames = 1 << 16;
  std::vector<float> impulse(kFrames, 0.0f);
  impulse[0] = 1.0f;
  for (int response = 0; response < 9; ++response)
    for (int slope : {0, 1})
      for (double resonance : {0.0, 0.8})
        for (double cutoff : {60.0, 110.0}) {
          INFO("response ", response, " slope ", slope, " resonance ", resonance, " cutoff ", cutoff);
          const pmo::PatchModule m = module_with(
              "filter", {{"response", response}, {"slope", slope}, {"resonance", resonance}, {"cutoff", cutoff},
                         {"gain", 9.0}});
          const GraphicLine line = graphic_of(m).lines.at(0);
          RealModule real(m);
          real.inlet("in", impulse);
          const std::vector<float> out = real.outlet("out", kFrames);
          const double low = response >= 6 ? -15.0 : -36.0, high = response >= 6 ? 15.0 : 24.0;
          for (double note = 30.0; note <= 126.0; note += 8.0) {
            INFO("note ", note);
            const double real_db = std::clamp(magnitude_db(out, note_hz(note), 48000.0), low, high);
            const double drawn_db = low + (high - low) * double(drawn_at(line, float(note / 135.0)));
            CHECK(std::abs(real_db - drawn_db) < 0.3);
          }
        }
}

TEST_CASE("Filter graphic: the handle stands on the curve at the cutoff") {
  const ModuleGraphic g = graphic_of(module_with("filter", {{"cutoff", 90.5}, {"resonance", 0.7}}));
  REQUIRE(g.handles.size() == 1);
  CHECK(g.handles[0].x_param == "cutoff");
  CHECK(g.handles[0].y_param == "resonance");
  CHECK(g.handles[0].at.x == doctest::Approx(90.5 / 135.0));
  CHECK(g.handles[0].at.y == doctest::Approx(drawn_at(g.lines[0], g.handles[0].at.x)).epsilon(0.001));
  CHECK(graphic_of(module_with("filter", {{"response", 6}})).handles[0].y_param == "gain");
}
