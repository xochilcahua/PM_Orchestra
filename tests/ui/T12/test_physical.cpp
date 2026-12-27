// SPDX-License-Identifier: GPL-3.0-or-later
#include "../T11/graphics_rig.h"

using namespace graphictest;

namespace {

std::vector<float> scaled(std::vector<float> out) {
  const auto [low_at, high_at] = std::minmax_element(out.begin(), out.end());
  const float reach = std::max(*high_at, -*low_at);
  const float bottom = std::min(*low_at, -0.08f * reach), top = std::max(*high_at, 0.08f * reach);
  for (float& v : out) v = (v - bottom) / (top - bottom);
  return out;
}

}

TEST_CASE("Strike graphic: the hit the Module puts out") {
  for (const Params& params : {Params{}, Params{{"hardness", 110.0}}, Params{{"model", 1}, {"length", 0.02}},
                               Params{{"model", 1}, {"length", 0.004}, {"hardness", 100.0}}}) {
    const pmo::PatchModule m = module_with("strike", params);
    const GraphicLine line = graphic_of(m).lines.at(0);
    const double tail = 9.0 / (2.0 * 3.14159265 * 440.0 * std::pow(2.0, (m.params.at("hardness") - 69.0) / 12.0));
    const double seconds = (m.params.at("model") == 0.0 ? 0.0 : m.params.at("length")) + tail;
    const float rate = 1536000.0f;
    const int hit = int(seconds * rate), lead = int(float(hit) * 0.04f), frames = hit + lead;
    std::vector<float> gate(size_t(frames), 1.0f);
    std::fill(gate.begin(), gate.begin() + lead, 0.0f);
    RealModule real(m, rate);
    real.inlet("gate", gate);
    std::vector<float> out = real.outlet("out", frames);
    out.resize(size_t(frames));
    out = scaled(out);
    float worst = 0.0f;
    int worst_at = 0;
    for (int i = 0; i < frames; ++i) {
      const float drawn = drawn_at(line, float(i) / float(frames - 1));
      const int from = std::max(0, i - frames / 100), to = std::min(frames, i + frames / 100 + 1);
      const auto [low, high] = std::minmax_element(out.begin() + from, out.begin() + to);
      const float off = std::max(*low - drawn, drawn - *high);
      if (off > worst) worst_at = i;
      worst = std::max(worst, off);
    }
    INFO("model ", m.params.at("model"), ", hardness ", m.params.at("hardness"), ", at ", worst_at, " of ", frames);
    CHECK(worst < 0.03f);
  }
}

TEST_CASE("Strike and Particles graphics: the noise is the Module's own, at its real length and level") {
  for (const char* type : {"strike", "particles"}) {
    INFO(type);
    const bool strike = std::string(type) == "strike";
    const pmo::PatchModule m = strike ? module_with("strike", {{"model", 2}, {"length", 0.05}})
                                      : module_with("particles", {{"decay", 0.3}, {"density", 300.0}});
    const GraphicLine line = graphic_of(m, 11).lines.at(0);
    const int length = strike ? int((0.05f + 9.0f / (2.0f * 3.14159265f * 440.0f)) * 48000.0f) : 14400;
    const int lead = strike ? int(float(length) * 0.04f) : 0;
    std::vector<float> trigger(size_t(length + lead), strike ? 1.0f : 0.0f);
    if (strike) std::fill(trigger.begin(), trigger.begin() + lead, 0.0f);
    else trigger[0] = 1.0f;
    RealModule real(m, 48000.0f, 11);
    real.inlet(strike ? "gate" : "shake", trigger);
    std::vector<float> out = real.outlet("out", length + lead);
    out.resize(size_t(length + lead));
    out = scaled(out);
    REQUIRE(line.points.size() > 200);
    for (const ImVec2& p : line.points)
      CHECK(std::abs(out[size_t(std::lround(p.x * float(out.size() - 1)))] - p.y) < 0.001f);
  }
}

TEST_CASE("Blown graphic: three periods of the settled tone, for every Model") {
  for (int model : {0, 1, 2}) {
    INFO("model ", model);
    const pmo::PatchModule m = module_with("blown", {{"model", model}, {"pitch", 57.0}, {"breath_noise", 0.0}});
    const GraphicLine line = graphic_of(m).lines.at(0);
    const int shown = int(48000.0 / 220.0 * 3.0);
    const std::vector<float> out = RealModule(m).outlet("out", 48000);
    float best = 1.0f;
    for (int start = 24000; start < 24000 + 400; ++start) {
      float worst = 0.0f;
      for (int i = 0; i <= shown; i += 3)
        worst = std::max(worst, std::abs(out[size_t(start + i)] -
                                         (2.0f * drawn_at(line, float(i) / float(shown)) - 1.0f)));
      best = std::min(best, worst);
    }
    CHECK(best < 0.02f);
    CHECK(*std::max_element(out.begin() + 24000, out.end()) > 0.05f);
  }
}
