// SPDX-License-Identifier: GPL-3.0-or-later
#include <delay/delay.h>
#include <graphics/builders.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <string>

namespace pmo::ui {

namespace {

constexpr int kClickFrames = 1024;
constexpr int kMostRepeats = 64;
constexpr float kFewestRepeats = 4.0f;
constexpr float kQuietest = 0.005f;
constexpr float kLeft = 0.04f;

using Click = std::array<float, kClickFrames>;

struct Loop {
  float feedback;
  delay::SaturationConsts<float> saturation;
  bool low_cut;
  bool high_cut;
  dsp::Svf<float> hp;
  dsp::Svf<float> lp;

  explicit Loop(const GraphicSource& s)
      : feedback(s.value("feedback")),
        saturation(delay::make_saturation(s.value("drive"))),
        low_cut(s.value("low_cut") > delay::kCutMin),
        high_cut(s.value("high_cut") < delay::kCutMax) {
    hp.prepare(kGraphicSampleRate);
    lp.prepare(kGraphicSampleRate);
    hp.set(dsp::SvfMode::Highpass, math::note_to_freq(s.value("low_cut")), delay::kQ);
    lp.set(dsp::SvfMode::Lowpass, math::note_to_freq(s.value("high_cut")), delay::kQ);
  }

  void pass(Click& click, float gain) {
    hp.reset();
    lp.reset();
    delay::Saturator<float> saturator;
    for (float& v : click) {
      v = std::clamp(saturator.step(v * gain, saturation, true), -delay::kLimit, delay::kLimit);
      if (low_cut) v = hp.process(v);
      if (high_cut) v = lp.process(v);
      v = std::clamp(v, -delay::kLimit, delay::kLimit);
    }
  }
};

float level_of(const Click& click) {
  float energy = 0.0f;
  for (float v : click) energy += v * v;
  return std::sqrt(energy);
}

std::string beats_caption(double beats) {
  char text[32];
  std::snprintf(text, sizeof text, "%.3g BEATS", beats);
  return text;
}

}

ModuleGraphic delay_graphic(const GraphicSource& s) {
  const bool ping_pong = s.choice("model") == 1;
  const bool tempo = s.choice("sync") == 1;
  const float time = tempo ? float(delay::kDivisionBeats[size_t(s.choice("division"))]) : s.value("time");
  const float usual = tempo ? 4.0f : 2.0f;
  const float window = std::clamp(usual, kFewestRepeats * time, float(kMostRepeats) * time);
  const float angle = s.value("mix") * 0.5f * std::numbers::pi_v<float>;
  const float wet = std::sin(angle), dry = std::cos(angle);
  struct Repeat {
    float at;
    float level;
    bool right;
  };
  std::vector<Repeat> repeats;
  Loop loop(s);
  Click click{};
  click[0] = 1.0f;
  float loudest = std::max(1.0f, dry);
  for (int i = 1; float(i) * time < window * 1.0001f && i <= kMostRepeats; ++i) {
    loop.pass(click, i == 1 ? loop.saturation.makeup : loop.feedback);
    const float level = level_of(click) * wet;
    if (level < kQuietest) break;
    repeats.push_back({float(i) * time / window, level, i % 2 == 1});
    loudest = std::max(loudest, level);
  }
  ModuleGraphic g;
  const float axis = ping_pong ? 0.5f : 0.0f;
  g.axis = axis;
  g.caption = tempo ? beats_caption(double(window)) : time_caption(double(window));
  const float up = 1.0f - axis;
  const auto x_of = [](float at) { return kLeft + at * (1.0f - kLeft); };
  g.bars.push_back({x_of(0.0f), axis, axis + up * dry / loudest, 0.0f, GraphicInk::Accent});
  for (const Repeat& r : repeats) {
    const float height = up * r.level / loudest;
    g.bars.push_back(
        {x_of(r.at), axis, ping_pong && r.right ? axis - height : axis + height, 0.0f, GraphicInk::Ink});
  }
  return g;
}

}
