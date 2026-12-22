// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/dsp/halfband.h>

#include <limits>
#include <vector>

namespace pmo {

class StereoRateConverter {
 public:
  StereoRateConverter(int octaves, int frames_in)
      : up_(size_t(octaves > 0 ? octaves : 0)), down_(size_t(octaves < 0 ? -octaves : 0)), frames_in_(frames_in) {
    const int frames_out = octaves > 0 ? frames_in << octaves : frames_in >> -octaves;
    work_.resize(size_t(frames_in > frames_out ? frames_in : frames_out));
  }

  void reset() {
    for (auto& stage : up_) stage.reset();
    for (auto& stage : down_) stage.reset();
    for (auto& cell : work_) cell = f4(0.0f);
  }

  void process(const float* left_in, const float* right_in, float* left_out, float* right_out) {
    int frames = frames_in_;
    for (int i = 0; i < frames; ++i) work_[size_t(i)] = f4(left_in[i], right_in[i], 0.0f, 0.0f);
    for (auto& stage : up_) {
      for (int i = frames; i-- > 0;) work_[size_t(frames + i)] = work_[size_t(i)];
      for (int i = 0; i < frames; ++i) {
        const f4 in = work_[size_t(frames + i)];
        stage.process(in, work_[size_t(2 * i)], work_[size_t(2 * i + 1)]);
      }
      frames *= 2;
    }
    for (auto& stage : down_) {
      frames /= 2;
      for (int i = 0; i < frames; ++i)
        work_[size_t(i)] = stage.process(work_[size_t(2 * i)], work_[size_t(2 * i + 1)]);
    }
    recover_from_overflow(frames);
    for (int i = 0; i < frames; ++i) {
      alignas(16) float sides[kLanes];
      work_[size_t(i)].store(sides);
      left_out[i] = sides[0];
      right_out[i] = sides[1];
    }
  }

 private:
  void recover_from_overflow(int frames) {
    const f4 largest(std::numeric_limits<float>::max());
    m4 overflowed;
    for (int i = 0; i < frames; ++i) {
      const m4 finite = abs(work_[size_t(i)]) <= largest;
      overflowed = m4(simde_mm_or_ps(overflowed.v, simde_mm_andnot_ps(finite.v, m4::all().v)));
      work_[size_t(i)] = select(finite, work_[size_t(i)], f4(0.0f));
    }
    if (none(overflowed)) return;
    for (auto& stage : up_) stage.reset(overflowed);
    for (auto& stage : down_) stage.reset(overflowed);
  }

  std::vector<dsp::HalfbandUp<f4>> up_;
  std::vector<dsp::HalfbandDown<f4>> down_;
  std::vector<f4> work_;
  int frames_in_;
};

}
