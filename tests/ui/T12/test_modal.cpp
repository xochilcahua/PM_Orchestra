// SPDX-License-Identifier: GPL-3.0-or-later
#include "../T11/graphics_rig.h"
#include "../T11/spectrum.h"

using namespace graphictest;

namespace {

pmo::Json two_bodies() {
  return pmo::Json::parse(R"({"table_a":{"name":"Bars","shape":"none","modes":[
      {"ratio":1,"gain":1,"t60":1,"k":1},{"ratio":3.9,"gain":0.5,"t60":0.6,"k":2},{"ratio":9.2,"gain":0.2,"t60":0.4,"k":3}]},
      "table_b":{"name":"Tube","shape":"none","modes":[{"ratio":2,"gain":0.3,"t60":0.8,"k":1}]}})");
}

double knocked_level(const std::vector<float>& out, double hz, double t60) {
  const double ring_time = t60 / std::log(1000.0) * 48000.0;
  return 2.0 * std::pow(10.0, magnitude_db(out, hz, 48000.0) / 20.0) / ring_time;
}

}

TEST_CASE("Modal graphic: each line stands at a mode's pitch, as high as the knock makes it ring") {
  constexpr int kFrames = 48000 * 2;
  for (const Params& params : {Params{}, Params{{"tone", 0.5}, {"damping", 0.4}, {"pitch", 60.0}, {"stretch", 0.1}}}) {
    pmo::PatchModule m = module_with("modal", params);
    m.data = two_bodies();
    const ModuleGraphic g = graphic_of(m);
    REQUIRE(g.bars.size() == 4);
    CHECK(g.caption == "BARS + TUBE");
    std::vector<float> knock(kFrames, 0.0f);
    knock[0] = 1.0f;
    RealModule real(m);
    real.inlet("in", knock);
    const std::vector<float> out = real.outlet("left", kFrames);
    const double ratios[] = {2.0, 1.0, 3.9, 9.2}, t60s[] = {0.8, 1.0, 0.6, 0.4};
    double levels[4], loudest = 0.0;
    for (int i = 0; i < 4; ++i) {
      const double hz = note_hz(m.params.at("pitch")) * std::pow(ratios[i], 1.0 + m.params.at("stretch"));
      CHECK(double(g.bars[size_t(i)].x) == doctest::Approx(std::log(hz / 20.0) / std::log(1000.0)).epsilon(0.002));
      levels[i] = knocked_level(out, hz, t60s[i] * std::pow(ratios[i], -m.params.at("damping")));
      loudest = std::max(loudest, levels[i]);
    }
    for (int i = 0; i < 4; ++i)
      CHECK(std::abs(20.0 * std::log10(levels[i] / loudest) - 48.0 * (double(g.bars[size_t(i)].to) - 1.0)) < 0.6);
  }
}

TEST_CASE("Modal graphic: without a table it shows the built-in one, and Modes limits the lines") {
  CHECK(graphic_of(module_with("modal")).caption == "HARMONIC");
  CHECK(graphic_of(module_with("modal", {{"modes", 4}, {"position", 0.1}})).bars.size() == 5);
}
