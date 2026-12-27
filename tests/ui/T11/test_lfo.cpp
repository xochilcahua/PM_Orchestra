// SPDX-License-Identifier: GPL-3.0-or-later
#include "graphics_rig.h"

using namespace graphictest;

namespace {
constexpr float kRate = 48000.0f;
constexpr int kCycle = 480;
}

TEST_CASE("LFO graphic: two cycles of what the Module puts out") {
  for (int shape = 0; shape < 4; ++shape)
    for (double offset : {0.0, 0.3, 1.0}) {
      INFO("shape ", shape, " offset ", offset);
      const pmo::PatchModule m = module_with("lfo", {{"shape", shape}, {"rate", 100.0}, {"phase_offset", offset}});
      const GraphicLine line = graphic_of(m).lines.at(0);
      const std::vector<float> out = RealModule(m, kRate).outlet("out", 2 * kCycle);
      float worst = 0.0f;
      for (int i = 3; i + 3 < 2 * kCycle; ++i) {
        const float drawn = drawn_at(line, float(i) / float(2 * kCycle)) * 2.0f - 1.0f;
        const auto [low, high] = std::minmax_element(out.begin() + i - 2, out.begin() + i + 3);
        worst = std::max({worst, *low - drawn, drawn - *high});
      }
      CHECK(worst < 0.01f);
    }
}

TEST_CASE("LFO graphic: random shapes hold and glide like the Module") {
  for (int shape : {4, 5}) {
    const pmo::PatchModule m = module_with("lfo", {{"shape", shape}, {"rate", 100.0}});
    const GraphicLine line = graphic_of(m, 7).lines.at(0);
    const std::vector<float> out = RealModule(m, kRate, 7).outlet("out", 8 * kCycle);
    for (int cycle = 0; cycle < 8; ++cycle) {
      const auto drawn = [&](float phase) { return drawn_at(line, (float(cycle) + phase) / 8.0f) * 2.0f - 1.0f; };
      const auto real = [&](float phase) { return out[size_t((float(cycle) + phase) * kCycle)]; };
      const float drawn_span = drawn(0.99f) - drawn(0.01f), real_span = real(0.99f) - real(0.01f);
      for (float phase : {0.1f, 0.25f, 0.5f, 0.75f, 0.9f}) {
        CHECK(std::abs(drawn(phase)) <= 1.0f);
        if (shape == 4) {
          CHECK(std::abs(drawn(phase) - drawn(0.5f)) < 1e-3f);
          CHECK(real(phase) == real(0.5f));
        } else if (std::abs(real_span) > 0.05f && std::abs(drawn_span) > 0.05f) {
          CHECK((drawn(phase) - drawn(0.01f)) / drawn_span ==
                doctest::Approx((real(phase) - real(0.01f)) / real_span).epsilon(0.05));
        }
      }
    }
  }
}
