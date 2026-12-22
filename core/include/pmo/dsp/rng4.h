// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/dsp/u4.h>
#include <pmo/rng.h>

namespace pmo::dsp {

class Xoshiro128StarStar4 {
 public:
  void load(const Rng* rngs) {
    for (int k = 0; k < 4; ++k)
      s_[k] = u4(rngs[0].state_word(k), rngs[1].state_word(k), rngs[2].state_word(k), rngs[3].state_word(k));
  }
  void store(Rng* rngs) const {
    for (int k = 0; k < 4; ++k)
      for (int l = 0; l < 4; ++l) rngs[l].set_state_word(k, s_[k][l]);
  }
  void seed_lane(int lane, const Rng& rng) {
    for (int k = 0; k < 4; ++k) s_[k].set_lane(lane, rng.state_word(k));
  }
  u4 next_u32() {
    const u4 result = multiply_by_9(rotate_left<7>(multiply_by_5(s_[1])));
    const u4 t = shift_left<9>(s_[1]);
    s_[2] = s_[2] ^ s_[0];
    s_[3] = s_[3] ^ s_[1];
    s_[1] = s_[1] ^ s_[2];
    s_[0] = s_[0] ^ s_[3];
    s_[2] = s_[2] ^ t;
    s_[3] = rotate_left<11>(s_[3]);
    return result;
  }
  f4 uniform() { return to_f4(shift_right_logical<8>(next_u32())) * f4(1.0f / 16777216.0f); }
  f4 uniform_signed() {
    return to_f4(shift_right_logical<8>(next_u32()) - u4(8388608u)) * f4(1.0f / 8388608.0f);
  }

 private:
  u4 s_[4];
};

}
