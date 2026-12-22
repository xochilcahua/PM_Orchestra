// SPDX-License-Identifier: GPL-3.0-or-later
// Ported from stmlib dsp/limiter.h and dsp/dsp.h, commit d18def816c51d1da0c108236928b2bbd25c17481.
// Copyright 2015 Emilie Gillet.
//
// Author: Emilie Gillet (emilie.o.gillet@gmail.com)
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
// THE SOFTWARE.
//
// See http://creativecommons.org/licenses/MIT/ for more information.
//
// -----------------------------------------------------------------------------
//
// Limiter.
//
// Copyright 2012 Emilie Gillet.
//
// Author: Emilie Gillet (emilie.o.gillet@gmail.com)
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
// THE SOFTWARE.
//
// See http://creativecommons.org/licenses/MIT/ for more information.
//
// -----------------------------------------------------------------------------
//
// DSP utility routines.
#pragma once
#include <algorithm>
#include <cmath>

namespace pmo::dsp {

inline float soft_limit(float x) { return x * (27.0f + x * x) / (27.0f + 9.0f * x * x); }

inline float soft_clip(float x) {
  if (x < -3.0f) return -1.0f;
  if (x > 3.0f) return 1.0f;
  return soft_limit(x);
}

class SafetyLimiter {
 public:
  void prepare(float sample_rate) {
    attack_ = at_rate(kAttack, sample_rate);
    release_ = at_rate(kRelease, sample_rate);
    reset();
  }

  void reset() { peak_ = 0.5f; }

  void process(float* left, float* right, int frames) {
    for (int i = 0; i < frames; ++i) {
      const float l = finite_or_zero(left[i]), r = finite_or_zero(right[i]);
      const float error = std::min(std::max(std::fabs(l), std::fabs(r)), kLoudest) - peak_;
      peak_ += (error > 0.0f ? attack_ : release_) * error;
      const float gain = peak_ <= 1.0f ? 1.0f : 1.0f / peak_;
      left[i] = std::clamp(soft_clip(l * gain), -kCeiling, kCeiling);
      right[i] = std::clamp(soft_clip(r * gain), -kCeiling, kCeiling);
    }
  }

 private:
  static constexpr double kStmlibRate = 48000.0;
  static constexpr double kAttack = 0.05, kRelease = 0.00002;
  static constexpr float kLoudest = 100.0f, kCeiling = 1.0f;

  static float finite_or_zero(float x) { return std::isfinite(x) ? x : 0.0f; }
  static float at_rate(double coefficient, float sample_rate) {
    return float(-std::expm1(std::log1p(-coefficient) * kStmlibRate / double(sample_rate)));
  }

  float attack_ = float(kAttack), release_ = float(kRelease), peak_ = 0.5f;
};

}
