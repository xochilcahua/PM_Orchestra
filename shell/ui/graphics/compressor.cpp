// SPDX-License-Identifier: GPL-3.0-or-later
#include <compressor/compressor.h>
#include <graphics/builders.h>
#include <graphics/compressor.h>

#include <algorithm>
#include <cmath>
#include <string>

namespace pmo::ui {

namespace {
constexpr float kLowDb = -60.0f;
constexpr float kHighDb = 12.0f;
constexpr int kSteps = 72;
float height_of(float db) { return std::clamp((db - kLowDb) / (kHighDb - kLowDb), 0.0f, 1.0f); }

class BandCurve {
 public:
  BandCurve(const GraphicSource& s, const std::string& band)
      : consts_(compressor::make_band_consts(s.value(band + "_upper_threshold"), s.value(band + "_upper_ratio"),
                                             s.value(band + "_lower_threshold"), s.value(band + "_lower_ratio"),
                                             s.value(band + "_gain"))),
        input_(math::db_to_gain(s.value("input_gain"))),
        output_(math::db_to_gain(s.value("output_gain"))),
        mix_(s.value("mix")) {}

  float height(float x) const {
    const float in = math::db_to_gain(kLowDb + x * (kHighDb - kLowDb)) * input_;
    const float wet = in * compressor::band_gain(consts_, in * in) * consts_.gain * output_;
    const float out = std::min(in + (wet - in) * mix_, compressor::kCeiling);
    return height_of(20.0f * std::log10(std::max(out, 1e-6f)));
  }

  GraphicLine line(GraphicInk ink) const {
    GraphicLine line;
    line.ink = ink;
    for (int i = 0; i <= kSteps; ++i) {
      const float x = float(i) / float(kSteps);
      line.points.push_back({x, height(x)});
    }
    return line;
  }

 private:
  compressor::BandConsts<float> consts_;
  float input_;
  float output_;
  float mix_;
};

GraphicLine unchanged() { return {{{0.0f, 0.0f}, {1.0f, 1.0f}}, GraphicInk::Muted, true}; }
}

ModuleGraphic compressor_band_graphic(const GraphicSource& s, const std::string& band) {
  ModuleGraphic g;
  g.lines.push_back(unchanged());
  if (s.choice("bands") == 1)
    for (const char* other : {"low", "mid", "high"})
      if (band != other) g.lines.push_back(BandCurve(s, other).line(GraphicInk::Muted));
  const BandCurve curve(s, band);
  g.lines.push_back(curve.line(GraphicInk::Accent));
  for (const char* side : {"_upper_threshold", "_lower_threshold"}) {
    const std::string param = band + side;
    const float x = height_of(s.value(param) - s.value("input_gain"));
    g.handles.push_back({param, band + "_gain", {x, curve.height(x)}, kHighDb - kLowDb, kHighDb - kLowDb});
  }
  return g;
}

ModuleGraphic compressor_graphic(const GraphicSource& s) {
  ModuleGraphic g;
  g.lines.push_back(unchanged());
  if (s.choice("bands") == 1) {
    g.lines.push_back(BandCurve(s, "low").line(GraphicInk::Muted));
    g.lines.push_back(BandCurve(s, "high").line(GraphicInk::Ink));
  }
  g.lines.push_back(BandCurve(s, "mid").line(GraphicInk::Accent));
  return g;
}

}
