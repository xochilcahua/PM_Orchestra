// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "engine/t13.h"
using namespace t13;

namespace {
Build tangle() {
  Build b;
  b.mod(40, "t13_noise").mod(3, "t13_sine").mod(17, "t13_onepole").mod(8, "t13_gain").mod(5, "t13_gain").mod(29, "t13_simd_sum")
      .mod(11, "audio_in").mod(2, "audio_out").mod(60, "audio_out");
  return b.cable(40, "out", 17, "in").cable(3, "out", 8, "in").cable(11, "left", 5, "in").cable(17, "out", 29, "a").cable(8, "out", 29, "b")
      .cable(5, "out", 29, "b").mod_cable(3, "out", 17, "coef", 0.2).cable(29, "out", 5, "in").cable(29, "out", 2, "left")
      .cable(5, "out", 2, "right").cable(40, "out", 60, "left");
}
}

TEST_CASE("engine: two processes print the same schedule, whatever the order of the Modules") {
  Scratch tmp;
  spit(tmp("a.json"), tangle().json());
  spit(tmp("b.json"), tangle().reverse_modules().json());
  for (const char* n : {"a", "b"})
    REQUIRE(std::system((quoted(PMO_DUMP_EXE) + " " + quoted(tmp(std::string(n) + ".json")) + " > " + quoted(tmp(std::string(n) + ".txt"))).c_str()) == 0);
  const std::string a = slurp(tmp("a.txt"));
  CHECK(a.size() > 100);
  CHECK(std::count(a.begin(), a.end(), '\n') >= 9);
  CHECK(a == slurp(tmp("b.txt")));
}

TEST_CASE("engine: the order of the Modules does not change the sound either") {
  const Stereo in{expected_noise(1, 1, 0.1f, 4000), expected_noise(1, 2, 0.1f, 4000)};
  const Stereo a = render(tangle().patch(), 4000, {.in = in});
  CHECK(rms(a.l, 100, 3000) > 0.01);
  CHECK(a == render(tangle().reverse_modules().patch(), 4000, {.in = in}));
}

TEST_CASE("engine: the dump shows a different Patch, and leaves out a Module without Cables") {
  auto dump_of = [](const Build& b) {
    const pmo::CompileResult c = pmo::compile(b.patch(), pmo::Registry::global(), 48000.0);
    REQUIRE(c.schedule != nullptr);
    return pmo::dump(*c.schedule);
  };
  const std::string plain = dump_of(tangle());
  CHECK(plain != dump_of(tangle().cable(3, "out", 60, "right")));
  CHECK(plain == dump_of(tangle().mod(1, "t13_noise").mod(99, "t13_sine")));
}
