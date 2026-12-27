// SPDX-License-Identifier: GPL-3.0-or-later
#include "graphics_rig.h"
#include "spectrum.h"

using namespace graphictest;

TEST_CASE("Analog Filter graphic: every model is the Module's response to a quiet signal") {
  constexpr int kFrames = 1 << 16;
  constexpr float kLevel = 1e-2f;
  std::vector<float> impulse(kFrames, 0.0f);
  impulse[0] = kLevel;
  for (int model : {0, 1, 2})
    for (double resonance : {0.0, 0.4})
      for (double drive : {0.0, 0.7})
        for (double cutoff : {60.0, 100.0}) {
          if (model == 2 && resonance > 0.0 && drive > 0.0) continue;
          INFO("model ", model, " resonance ", resonance, " drive ", drive, " cutoff ", cutoff);
          const pmo::PatchModule m = module_with(
              "analog_filter", {{"model", model}, {"resonance", resonance}, {"drive", drive}, {"cutoff", cutoff}});
          const GraphicLine line = graphic_of(m).lines.at(0);
          RealModule real(m);
          real.inlet("in", impulse);
          const std::vector<float> out = real.outlet("out", kFrames);
          for (double note = 24.0; note <= 126.0; note += 6.0) {
            INFO("note ", note);
            const double real_db = std::clamp(magnitude_db(out, note_hz(note), 48000.0, kLevel), -36.0, 24.0);
            const double drawn_db = -36.0 + 60.0 * double(drawn_at(line, float(note / 135.0)));
            CHECK(std::abs(real_db - drawn_db) < 0.4);
          }
        }
}

TEST_CASE("Analog Filter graphic: at full Resonance the peak stands near the Cutoff") {
  for (int model : {0, 1, 2}) {
    INFO("model ", model);
    const GraphicLine line =
        graphic_of(module_with("analog_filter", {{"model", model}, {"resonance", 1.0}, {"cutoff", 69.0}})).lines.at(0);
    const auto top = std::max_element(line.points.begin(), line.points.end(),
                                      [](ImVec2 a, ImVec2 b) { return a.y < b.y; });
    CHECK(std::abs(top->x * 135.0f - 69.0f) < 4.0f);
  }
}

TEST_CASE("Analog Filter graphic: when the Module oscillates by itself, the peak stands at the pitch it plays") {
  constexpr int kFrames = 1 << 16;
  std::vector<float> kick(kFrames, 0.0f);
  kick[0] = 0.1f;
  for (const Params& params : {Params{{"model", 0}, {"resonance", 1.0}}, Params{{"model", 1}, {"resonance", 1.0}},
                               Params{{"model", 2}, {"resonance", 1.0}},
                               Params{{"model", 2}, {"resonance", 0.1655}, {"drive", 0.7}}}) {
    const pmo::PatchModule m = module_with("analog_filter", params);
    INFO("model ", m.params.at("model"), " drive ", m.params.at("drive"));
    RealModule real(m);
    real.inlet("in", kick);
    const std::vector<float> out = real.outlet("out", kFrames);
    int rises = 0;
    for (int i = kFrames / 2 + 1; i < kFrames; ++i) rises += out[size_t(i - 1)] <= 0.0f && out[size_t(i)] > 0.0f;
    const double played = 69.0 + 12.0 * std::log2(double(rises) / (kFrames / 2) * 48000.0 / 440.0);
    const GraphicLine line = graphic_of(m).lines.at(0);
    const auto top = std::max_element(line.points.begin(), line.points.end(),
                                      [](ImVec2 a, ImVec2 b) { return a.y < b.y; });
    CHECK(top->y == 1.0f);
    CHECK(std::abs(double(top->x) * 135.0 - played) < 1.5);
  }
}
