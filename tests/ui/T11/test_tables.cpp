// SPDX-License-Identifier: GPL-3.0-or-later
#include "graphics_rig.h"
#include "spectrum.h"

using namespace graphictest;

namespace {

float worst_against_phase(const GraphicLine& line, const std::vector<std::vector<float>>& outlets, float cycles,
                          size_t from, const std::vector<float>& edges) {
  float worst = 0.0f;
  for (size_t i = from; i < outlets[0].size(); ++i) {
    const float phase = outlets[1][i];
    const bool near_edge = std::any_of(edges.begin(), edges.end(),
                                       [&](float e) { return std::abs(phase - e) < 0.012f; });
    if (near_edge) continue;
    worst = std::max(worst, std::abs(outlets[0][i] - (2.0f * drawn_at(line, phase / cycles) - 1.0f)));
  }
  return worst;
}

}

TEST_CASE("Wavetable graphic: the Frame and Warp the Module reads") {
  for (const char* table : {"sine_to_saw", "akwf_epiano"})
    for (double frame : {0.0, 2.5, 511.0})
      for (int warp = 0; warp < 6; ++warp) {
        INFO(table, " frame ", frame, " warp ", warp);
        pmo::PatchModule m = module_with(
            "wavetable", {{"frame", frame}, {"warp_model", warp}, {"warp_amount", 0.8}, {"quality", 1}, {"coarse", 33.0}});
        m.data = pmo::Json{{"factory", table}};
        const ModuleGraphic g = graphic_of(m);
        REQUIRE(g.lines.size() == 1);
        const auto outlets = RealModule(m).run(4800);
        std::vector<float> edges{0.0f, 1.0f, 0.5f};
        for (int i = 1; i < 24; ++i) edges.push_back(float(i) / 24.0f);
        if (warp != 3 && warp != 4) edges = {0.0f, 1.0f, 0.5f};
        CHECK(worst_against_phase(g.lines[0], outlets, 1.0f, 64, edges) < 0.08f);
      }
}

TEST_CASE("Wavetable graphic: names its table, and says so when there is none") {
  CHECK(graphic_of(sounding("wavetable")).caption == "ELECTRIC PIANO");
  const ModuleGraphic none = graphic_of(module_with("wavetable"));
  CHECK(none.caption == "NO TABLE");
  CHECK(none.lines.empty());
}

TEST_CASE("Operator graphic: two cycles as played at middle C, with Feedback, Warp and Level") {
  for (const Params& params : {Params{}, Params{{"ratio", 7.0}, {"level", 0.4}}, Params{{"feedback", 0.8}},
                               Params{{"warp_model", 2}, {"warp_amount", 0.7}}}) {
    pmo::PatchModule m = module_with("operator", params);
    const GraphicLine line = graphic_of(m).lines.at(0);
    const auto outlets = RealModule(m).run(9600);
    CHECK(worst_against_phase(line, outlets, 2.0f, 4800, {0.0f, 1.0f}) < 0.05f);
  }
}

TEST_CASE("Additive graphic: bars are the harmonics in the sound") {
  constexpr int kFrames = 48000;
  for (const Params& params : {Params{}, Params{{"centroid", 0.2}, {"slope", 0.7}, {"bumps", 0.6}},
                               Params{{"harmonics", 5}, {"centroid", 0.1}},
                               Params{{"model", 1}, {"centroid", 0.4}, {"slope", 0.3}}}) {
    const pmo::PatchModule m = module_with("additive", params);
    const ModuleGraphic g = graphic_of(m);
    std::vector<float> out = RealModule(m).outlet("out", 2 * kFrames);
    out.erase(out.begin(), out.begin() + kFrames);
    for (int i = 0; i < kFrames; ++i) out[size_t(i)] *= 0.5f - 0.5f * std::cos(2.0f * 3.14159265f * float(i) / kFrames);
    std::vector<double> real;
    for (size_t k = 0; k < g.bars.size(); ++k)
      real.push_back(std::pow(10.0, magnitude_db(out, double(k + 1) * note_hz(60.0), 48000.0) / 20.0));
    const double loudest = *std::max_element(real.begin(), real.end());
    for (size_t k = 0; k < g.bars.size(); ++k) {
      const double real_db = std::max(-48.0, 20.0 * std::log10(real[k] / loudest));
      CHECK(std::abs(real_db - 48.0 * (double(g.bars[k].to) - 1.0)) < 0.5);
    }
  }
}
