// SPDX-License-Identifier: GPL-3.0-or-later
#include <graphics/builders.h>
#include <graphics/probe_lane.h>
#include <reverb/reverb.h>

#include <algorithm>
#include <cmath>

namespace pmo::ui {

namespace {

constexpr float kSlice = 0.01f;
constexpr float kFloorDb = -72.0f;
constexpr float kShortest = 1.0f;
constexpr float kLongest = 3.0f;
constexpr int kSliceFrames = int(kSlice * kGraphicSampleRate);
constexpr int kSlicesPerStep = 5;

float height_of(float energy) {
  return std::clamp(1.0f - 10.0f * std::log10(std::max(energy, 1e-12f)) / kFloorDb, 0.0f, 1.0f);
}

class ReverbJob final : public GraphicJob {
 public:
  explicit ReverbJob(const GraphicSource& s)
      : seconds_(std::clamp(s.value("predelay") + s.value("decay"), kShortest, kLongest)),
        slices_(int(seconds_ / kSlice)),
        mix_(s.value("mix")),
        sounding_(params_but_mix(s.module)),
        seed_(s.seed) {
    PatchModule wet = s.module;
    wet.params["mix"] = 1.0;
    probe_ = std::make_unique<LaneProbe<reverb::ReverbScalar>>(GraphicSource{wet, s.entry, s.seed, s.data}, true);
  }

  bool step() override {
    if (probe_ == nullptr) return true;
    const int now = std::min(kSlicesPerStep, slices_ - int(energies_.size()));
    const size_t from = probe_->played()[0].size();
    probe_->play(now * kSliceFrames);
    for (int n = 0; n < now; ++n) {
      float energy = 0.0f;
      for (size_t i = from + size_t(n * kSliceFrames); i < from + size_t((n + 1) * kSliceFrames); ++i)
        for (const auto& side : probe_->played()) energy += 0.5f * side[i] * side[i];
      energies_.push_back(energy);
    }
    if (int(energies_.size()) < slices_) return false;
    probe_.reset();
    return true;
  }

  ModuleGraphic result() override {
    ModuleGraphic g;
    g.axis = 0.0f;
    g.fill_to = 0.0f;
    g.caption = time_caption(double(seconds_));
    GraphicLine line;
    line.ink = GraphicInk::Ink;
    for (int n = 0; n < slices_; ++n)
      line.points.push_back({(float(n) + 0.5f) / float(slices_), height_of(energies_[size_t(n)] * mix_ * mix_)});
    g.bars.push_back({0.0f, 0.0f, height_of((1.0f - mix_) * (1.0f - mix_)), 0.0f, GraphicInk::Accent});
    g.lines.push_back(std::move(line));
    return g;
  }

  bool reuse(const GraphicSource& s) override {
    if (probe_ != nullptr || s.seed != seed_ || params_but_mix(s.module) != sounding_) return false;
    mix_ = s.value("mix");
    return true;
  }

 private:
  static std::map<std::string, double> params_but_mix(const PatchModule& module) {
    std::map<std::string, double> params = module.params;
    params.erase("mix");
    return params;
  }

  float seconds_;
  int slices_;
  float mix_;
  std::map<std::string, double> sounding_;
  uint64_t seed_;
  std::vector<float> energies_;
  std::unique_ptr<LaneProbe<reverb::ReverbScalar>> probe_;
};

}

std::unique_ptr<GraphicJob> reverb_job(const GraphicSource& s) { return std::make_unique<ReverbJob>(s); }

}
