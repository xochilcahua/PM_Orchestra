// SPDX-License-Identifier: GPL-3.0-or-later
// Ported from sst-basic-blocks dsp/PinkNoise.h at 50cedabd79b863e530e1906da2826946f1039c15 (GPL-3.0-or-later), rewritten one sample at a time for four Lanes.
/*
 * sst-basic-blocks - an open source library of core audio utilities
 * built by Surge Synth Team.
 *
 * Provides a collection of tools useful on the audio thread for blocks,
 * modulation, etc... or useful for adapting code to multiple environments.
 *
 * Copyright 2023, various authors, as described in the GitHub
 * transaction log. Parts of this code are derived from similar
 * functions original in Surge or ShortCircuit.
 *
 * sst-basic-blocks is released under the GNU General Public Licence v3
 * or later (GPL-3.0-or-later). The license is found in the "LICENSE"
 * file in the root of this repository, or at
 * https://www.gnu.org/licenses/gpl-3.0.en.html.
 *
 * A very small number of explicitly chosen header files can also be
 * used in an MIT/BSD context. Please see the README.md file in this
 * repo or the comments in the individual files. Only headers with an
 * explicit mention that they are dual licensed may be copied and reused
 * outside the GPL3 terms.
 *
 * All source in sst-basic-blocks available at
 * https://github.com/surge-synthesizer/sst-basic-blocks
 */

/*
 * The pink noise algorithms in this header are "A New Shade of Pink" by
 * Stefan Stenzel (https://github.com/Stenzel/newshadeofpink), released
 * by the original author into the public domain. This file is a
 * single-header C++20 reformulation of the float variants (pink.h and
 * pink-low.h in that repo). Algorithm details:
 * http://www.dspbricks.com/articles/pink-noise/
 * As such this file may be used outside a GPL context
 */
#pragma once
#include <array>
#include <bit>
#include <cstdint>

#include <pmo/dsp/u4.h>

namespace pmo::dsp {

namespace detail {
inline constexpr double pink_fcoef(double scale, double c, int m, int shift) {
  return scale * c * static_cast<double>(2 * ((m >> shift) & 1) - 1);
}
inline constexpr float pink_fir_a(double scale, float bias, int n) {
  return static_cast<float>(pink_fcoef(scale, 1.190566, n, 0) + pink_fcoef(scale, 0.162580, n, 1) +
                            pink_fcoef(scale, 0.002208, n, 2) + pink_fcoef(scale, 0.025475, n, 3) +
                            pink_fcoef(scale, -0.001522, n, 4) + pink_fcoef(scale, 0.007322, n, 5) - bias);
}
inline constexpr float pink_fir_b(double scale, int n) {
  return static_cast<float>(pink_fcoef(scale, 0.001774, n, 0) + pink_fcoef(scale, 0.004529, n, 1) +
                            pink_fcoef(scale, -0.001561, n, 2) + pink_fcoef(scale, 0.000776, n, 3) +
                            pink_fcoef(scale, -0.000486, n, 4) + pink_fcoef(scale, 0.002017, n, 5));
}
inline constexpr std::array<float, 64> make_pink_fir_a(double scale, float bias) {
  std::array<float, 64> r{};
  for (int i = 0; i < 64; ++i) r[i] = pink_fir_a(scale, bias, i);
  return r;
}
inline constexpr std::array<float, 64> make_pink_fir_b(double scale) {
  std::array<float, 64> r{};
  for (int i = 0; i < 64; ++i) r[i] = pink_fir_b(scale, i);
  return r;
}
inline constexpr float pink_bias_default = 3.0f;
inline constexpr std::array<float, 64> pink_fir_a_default = make_pink_fir_a(0.0625, pink_bias_default);
inline constexpr std::array<float, 64> pink_fir_b_default = make_pink_fir_b(0.0625);
inline constexpr std::array<uint64_t, 4096> make_pink_pair() {
  std::array<uint64_t, 4096> r{};
  for (int i = 0; i < 4096; ++i) {
    const uint64_t a = std::bit_cast<uint32_t>(pink_fir_a_default[size_t(i & 63)]);
    const uint64_t b = std::bit_cast<uint32_t>(pink_fir_b_default[size_t((i >> 6) & 63)]);
    r[size_t(i)] = a | (b << 32);
  }
  return r;
}
inline constexpr std::array<uint64_t, 4096> pink_pair_default = make_pink_pair();
inline constexpr std::array<uint32_t, 256> pink_mask_table = [] {
  constexpr uint32_t outer[16] = {0u,    0x08u, 0x04u, 0x08u, 0x02u, 0x08u, 0x04u, 0x08u,
                                  0x01u, 0x08u, 0x04u, 0x08u, 0x02u, 0x08u, 0x04u, 0x08u};
  constexpr uint32_t inner[16] = {0u,      0x4000u, 0x2000u, 0x4000u, 0x1000u, 0x4000u,
                                  0x2000u, 0x4000u, 0x0800u, 0x4000u, 0x2000u, 0x4000u,
                                  0x1000u, 0x4000u, 0x2000u, 0x4000u};
  std::array<uint32_t, 256> r{};
  for (int i = 0; i < 16; ++i)
    for (int j = 0; j < 16; ++j) r[i * 16 + j] = (j == 0) ? (outer[i] << 7) : inner[j];
  return r;
}();
}

class PinkNoise4 {
 public:
  void seed_lane(int lane, uint32_t seed) {
    const uint32_t s = seed ? seed : 0x5EED41F5u;
    lfsr_.set_lane(lane, s);
    accu_bits_.set_lane(lane, bits_of(f4(detail::pink_bias_default))[lane]);
    inc_.set_lane(lane, 0x04CCCCu);
    dec_.set_lane(lane, 0x04CCCCu);
    pncnt_[lane] = 0;
    pos_[lane] = 16;
  }

  f4 next() {
    uint32_t masks[4];
    for (int l = 0; l < 4; ++l) {
      if (pos_[l] >= 16) {
        masks[l] = detail::pink_mask_table[pncnt_[l]++];
        pos_[l] = 0;
      } else {
        constexpr uint32_t fixed[16] = {0u,      0x040000u, 0x020000u, 0x040000u, 0x010000u, 0x040000u,
                                        0x020000u, 0x040000u, 0x008000u, 0x040000u, 0x020000u, 0x040000u,
                                        0x010000u, 0x040000u, 0x020000u, 0x040000u};
        masks[l] = fixed[pos_[l]];
      }
      ++pos_[l];
    }
    const u4 mask(masks[0], masks[1], masks[2], masks[3]);
    const u4 bit = shift_right_arithmetic<31>(lfsr_);
    dec_ = and_not(mask, dec_);
    lfsr_ = shift_left<1>(lfsr_);
    dec_ = dec_ | (inc_ & mask);
    inc_ = inc_ ^ (bit & mask);
    const f4 sample = float_of_bits(accu_bits_);
    accu_bits_ = accu_bits_ + (inc_ - dec_);
    lfsr_ = lfsr_ ^ (bit & u4(0x46000001u));
    alignas(16) uint32_t idxv[4];
    (lfsr_ & u4(0xFFFu)).store(idxv);
    float a[4], b[4];
    for (int l = 0; l < 4; ++l) {
      const uint64_t p = detail::pink_pair_default[idxv[l]];
      a[l] = std::bit_cast<float>(uint32_t(p));
      b[l] = std::bit_cast<float>(uint32_t(p >> 32));
    }
    return (sample + f4(a[0], a[1], a[2], a[3])) + f4(b[0], b[1], b[2], b[3]);
  }

 private:
  u4 lfsr_{};
  u4 inc_{};
  u4 dec_{};
  u4 accu_bits_{};
  uint8_t pncnt_[4] = {};
  uint8_t pos_[4] = {16, 16, 16, 16};
};

}
