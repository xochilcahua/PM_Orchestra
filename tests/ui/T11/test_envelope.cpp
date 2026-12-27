// SPDX-License-Identifier: GPL-3.0-or-later
#include "graphics_rig.h"

using namespace graphictest;

TEST_CASE("Envelope graphic: the curve is the level the Module puts out") {
  for (const Params& params : {Params{}, Params{{"attack", 0.4}, {"decay", 0.5}, {"release", 0.8}, {"sustain", 0.3}},
                               Params{{"delay", 0.3}, {"attack", 0.4}, {"attack_curve", 1.0}, {"decay", 0.6},
                                      {"decay_curve", 0.8}, {"release", 0.5}, {"release_curve", -1.0}},
                               Params{{"attack", 0.0}, {"decay", 0.0}, {"sustain", 0.8}, {"release", 0.0}}}) {
    const pmo::PatchModule m = module_with("envelope", params);
    const ModuleGraphic g = graphic_of(m);
    REQUIRE(g.lines.size() == 1);
    const GraphicLine& line = g.lines[0];
    const double moving = m.params.at("delay") + m.params.at("attack") + m.params.at("decay") + m.params.at("release");
    const double hold = std::max(0.05, moving * 0.25), total = moving + hold;
    const float rate = 8000.0f;
    const int frames = int(total * rate);
    std::vector<float> gate(size_t(frames), 0.0f);
    for (int i = 0; i < int((total - m.params.at("release")) * rate); ++i) gate[size_t(i)] = 1.0f;
    RealModule real(m, rate);
    real.inlet("gate", gate);
    const std::vector<float> out = real.outlet("out", frames);
    float worst = 0.0f;
    for (int i = 4; i + 4 < frames; ++i) {
      const float drawn = drawn_at(line, float((i + 1) / rate / total));
      const float low = *std::min_element(out.begin() + i - 3, out.begin() + i + 4);
      const float high = *std::max_element(out.begin() + i - 3, out.begin() + i + 4);
      worst = std::max({worst, low - drawn, drawn - high});
    }
    CHECK(worst < 0.01f);
  }
}
