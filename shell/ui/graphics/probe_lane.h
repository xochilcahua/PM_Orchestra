// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <graphics/graphic.h>
#include <pmo/denormals.h>

#include <algorithm>
#include <memory>

namespace pmo::ui {

template <class Body>
class LaneProbe {
 public:
  LaneProbe(const GraphicSource& s, bool click) {
    const ModuleInfo& info = *s.entry.info;
    in_count_ = info.inlets.size();
    in_.assign(in_count_ * kBlock, 0.0f);
    out_.assign(info.outlets.size() * kBlock, 0.0f);
    played_.resize(info.outlets.size());
    for (const ParamInfo& p : info.params) params_.insert(params_.end(), kBlock, s.value(p.id));
    steady_.assign(info.params.size(), kAllLanes);
    connected_.reset(new bool[in_count_ + 1]());
    std::fill_n(connected_.get(), in_count_, click);
    data_ = s.data;
    if (click)
      for (size_t n = 0; n < in_count_; ++n) in_[n * kBlock] = 1.0f;
    body.prepare(Setup{kGraphicSampleRate, kBlock});
    body.reset();
  }

  void play(int frames) {
    const DenormalGuard guard;
    GroupSignals signals;
    signals.connected = connected_.get();
    signals.steady = steady_.data();
    signals.transport = &transport_;
    signals.data = data_;
    for (int start = 0; start < frames; start += kBlock) {
      signals.frames = std::min(kBlock, frames - start);
      body.process(LaneIo(signals, 0, true, in_.data(), params_.data(), out_.data(), kBlock));
      for (size_t n = 0; n < played_.size(); ++n)
        played_[n].insert(played_[n].end(), out_.begin() + ptrdiff_t(n * kBlock),
                          out_.begin() + ptrdiff_t(n * kBlock) + signals.frames);
      std::fill(in_.begin(), in_.end(), 0.0f);
    }
  }

  const std::vector<std::vector<float>>& played() const { return played_; }

  Body body;

 private:
  static constexpr int kBlock = 16;
  size_t in_count_ = 0;
  std::vector<float> in_;
  std::vector<float> params_;
  std::vector<float> out_;
  std::vector<LaneBits> steady_;
  std::unique_ptr<bool[]> connected_;
  Transport transport_;
  const void* data_ = nullptr;
  std::vector<std::vector<float>> played_;
};

}
