// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "engine/t13.h"

#include <limits>
using namespace t13;

TEST_CASE("engine: non-finite host input is heard as 0, in every rate class") {
  constexpr float inf = std::numeric_limits<float>::infinity();
  constexpr size_t frames = 8000;
  Stereo hurt{expected_noise(3, 1, 0.5f, frames), expected_noise(3, 2, 0.5f, frames)};
  Stereo zeroed = hurt;
  const float bad[] = {std::numeric_limits<float>::quiet_NaN(), inf, -inf};
  for (size_t i = 0; i < 3; ++i) {
    hurt.l[2000 + 100 * i] = hurt.r[2050 + 100 * i] = bad[i];
    zeroed.l[2000 + 100 * i] = zeroed.r[2050 + 100 * i] = 0.0f;
  }
  for (const char* rate_class : {"eco", "normal", "high"})
    for (int block : {1, 16}) {
      CAPTURE(rate_class);
      CAPTURE(block);
      const pmo::Patch p = Build(block).set("rate_class", rate_class).mod(1, "audio_in").mod(2, "t13_onepole", {{"coef", 0.5}}).mod(3, "audio_out")
                               .cable(1, "left", 2, "in").cable(2, "out", 3, "left").cable(1, "right", 3, "right").patch();
      const Stereo out = render(p, frames, {.in = hurt}), want = render(p, frames, {.in = zeroed});
      REQUIRE(rms(want.l, 4000, 3000) > 0.01);
      CHECK(first_difference(out.l, want.l) == -1);
      CHECK(first_difference(out.r, want.r) == -1);
    }
}
