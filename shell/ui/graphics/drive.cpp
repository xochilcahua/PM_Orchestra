// SPDX-License-Identifier: GPL-3.0-or-later
#include <drive/drive.h>
#include <graphics/builders.h>
#include <graphics/sampling.h>

namespace pmo::ui {

namespace {

constexpr int kSteps = 480;
constexpr int kRampSamples = 64;
constexpr int kBitCrush = 6;
constexpr int kRateCrush = 7;

struct Transfer {
  int model;
  float gain;
  float bias;
  float crush;
  float level;

  float limit() const { return model >= 3 && model <= 5 ? 2.0f : 1.0f; }
  float out(float in) const {
    const float driven = in * gain;
    if (model >= kBitCrush) {
      const float y = model == kBitCrush ? drive::crush_bits(driven, drive::crush_steps(crush)) : driven;
      return drive::bias_squash(drive::steady_limited(y, limit()), bias) * level;
    }
    const float most = drive::shape_limit<float>(model);
    const float y = drive::shape_f<float>(model, std::clamp(driven + bias, -most, most));
    return drive::steady_limited(y, limit()) * level;
  }
};

}

ModuleGraphic drive_graphic(const GraphicSource& s) {
  const Transfer transfer{s.choice("model"), math::db_to_gain(s.value("drive")), s.value("bias"), s.value("crush"),
                          s.value("level")};
  std::vector<ImVec2> points;
  if (transfer.model == kRateCrush) {
    const int hold = std::max(1, int(std::floor(transfer.crush + 0.5f)));
    for (int i = 0; i < kRampSamples; i += hold) {
      const float out = transfer.out(2.0f * float(i) / float(kRampSamples) - 1.0f);
      points.push_back({float(i) / float(kRampSamples), out});
      points.push_back({float(std::min(i + hold, kRampSamples)) / float(kRampSamples), out});
    }
  } else {
    for (int i = 0; i <= kSteps; ++i) {
      const float x = float(i) / float(kSteps);
      const float out = transfer.out(2.0f * x - 1.0f);
      if (transfer.model == kBitCrush && !points.empty() && points.back().y != out)
        points.push_back({x, points.back().y});
      points.push_back({x, out});
    }
  }
  float reach = 1.0f;
  for (const ImVec2& p : points) reach = std::max(reach, std::abs(p.y));
  for (ImVec2& p : points) p.y = bipolar(p.y / reach);
  ModuleGraphic g;
  g.axis = 0.5f;
  g.columns = {0.5f};
  if (transfer.model == kRateCrush) g.caption = std::to_string(kRampSamples) + " SAMPLES";
  g.lines.push_back({std::move(points), GraphicInk::Accent});
  return g;
}

}
