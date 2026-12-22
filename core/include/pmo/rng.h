// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>

namespace pmo {

class Rng {
 public:
  Rng() { seed(0, 0, 0); }
  explicit Rng(uint64_t patch_seed, uint32_t module_id = 0, uint32_t lane = 0) {
    seed(patch_seed, module_id, lane);
  }

  void seed(uint64_t patch_seed, uint32_t module_id = 0, uint32_t lane = 0) {
    uint64_t h = mix(patch_seed + kGamma);
    h = mix(h + kGamma + module_id);
    h = mix(h + kGamma + lane);
    uint64_t x = h;
    const uint64_t a = splitmix(x), b = splitmix(x);
    s_[0] = uint32_t(a);
    s_[1] = uint32_t(a >> 32);
    s_[2] = uint32_t(b);
    s_[3] = uint32_t(b >> 32);
    if ((s_[0] | s_[1] | s_[2] | s_[3]) == 0) s_[0] = 1;
  }

  uint32_t next_u32() {
    const uint32_t result = rotl(s_[1] * 5u, 7) * 9u;
    const uint32_t t = s_[1] << 9;
    s_[2] ^= s_[0];
    s_[3] ^= s_[1];
    s_[1] ^= s_[2];
    s_[0] ^= s_[3];
    s_[2] ^= t;
    s_[3] = rotl(s_[3], 11);
    return result;
  }

  uint32_t state_word(int i) const { return s_[i]; }
  void set_state_word(int i, uint32_t v) { s_[i] = v; }

  float uniform() { return float(next_u32() >> 8) * (1.0f / 16777216.0f); }
  float uniform_signed() { return float(int32_t(next_u32() >> 8) - 8388608) * (1.0f / 8388608.0f); }
  void uniform2(float& a, float& b) {
    uint32_t s0 = s_[0], s1 = s_[1], s2 = s_[2], s3 = s_[3];
    const auto step = [&]() {
      const uint32_t result = rotl(s1 * 5u, 7) * 9u;
      const uint32_t t = s1 << 9;
      s2 ^= s0;
      s3 ^= s1;
      s1 ^= s2;
      s0 ^= s3;
      s2 ^= t;
      s3 = rotl(s3, 11);
      return result;
    };
    const uint32_t r1 = step();
    const uint32_t r2 = step();
    s_[0] = s0;
    s_[1] = s1;
    s_[2] = s2;
    s_[3] = s3;
    a = float(r1 >> 8) * (1.0f / 16777216.0f);
    b = float(r2 >> 8) * (1.0f / 16777216.0f);
  }

 private:
  static constexpr uint64_t kGamma = 0x9E3779B97F4A7C15ull;
  static uint64_t mix(uint64_t z) {
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
  }
  static uint64_t splitmix(uint64_t& x) { x += kGamma; return mix(x); }
  static uint32_t rotl(uint32_t x, int k) { return (x << k) | (x >> (32 - k)); }

  uint32_t s_[4];
};

}
