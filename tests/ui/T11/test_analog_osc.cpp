// SPDX-License-Identifier: GPL-3.0-or-later
#include "graphics_rig.h"

using namespace graphictest;

TEST_CASE("Analog Osc graphic: the waveform the Module plays, against its own Phase Outlet") {
  for (double shape : {0.0, 0.3, 0.5, 0.8, 1.0})
    for (double width : {0.5, 0.15}) {
      INFO("shape ", shape, " width ", width);
      const pmo::PatchModule m =
          module_with("analog_osc", {{"shape", shape}, {"pulse_width", width}, {"coarse", 45.0}});
      const GraphicLine line = graphic_of(m).lines.at(0);
      RealModule real(m);
      const auto outlets = real.run(4096);
      float worst = 0.0f;
      for (size_t i = 4; i + 4 < outlets[0].size(); ++i) {
        const float phase = outlets[1][i];
        const bool near_edge = phase < 0.01f || phase > 0.99f || std::abs(phase - float(width)) < 0.01f;
        if (near_edge) continue;
        for (float cycle : {0.0f, 1.0f})
          worst = std::max(worst, std::abs(outlets[0][i] - (2.0f * drawn_at(line, (phase + cycle) / 2.0f) - 1.0f)));
      }
      CHECK(worst < 0.03f);
    }
}
