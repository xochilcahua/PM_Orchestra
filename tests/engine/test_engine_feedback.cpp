// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "engine/t13.h"
using namespace t13;

namespace {
constexpr int kAt = 5;

enum class Extra { None, Before, Between, After };
Build loop(int block, bool gain_last, Extra extra = Extra::None, uint32_t extra_id = 100) {
  Build b(block);
  auto unrelated = [&] {
    b.cable(extra_id, "out", extra_id + 1, "in").cable(extra_id + 1, "out", 9, "left");
  };
  if (extra != Extra::None) b.mod(extra_id, "t13_const").mod(extra_id + 1, "t13_gain");
  b.mod(10, "t13_impulse", {{"at", kAt}}).mod(20, "t13_gain").mod(30, "t13_gain", {{"gain", 0.5}}).mod(9, "audio_out");
  if (extra == Extra::Before) unrelated();
  b.cable(10, "out", 20, "in");
  if (gain_last) b.cable(20, "out", 30, "in"); else b.cable(30, "out", 20, "in");
  if (extra == Extra::Between) unrelated();
  if (gain_last) b.cable(30, "out", 20, "in"); else b.cable(20, "out", 30, "in");
  if (extra == Extra::After) unrelated();
  return b.cable(20, "out", 9, "left").cable(30, "out", 9, "right");
}

Stereo expected(int block, bool gain_last, size_t frames) {
  Stereo w{std::vector<float>(frames), std::vector<float>(frames)};
  float tap = 1.0f;
  for (size_t at = size_t(kAt + block); at < frames; at += size_t(block), tap *= 0.5f) {
    w.l[at] = tap;
    const size_t heard = gain_last ? at : at + size_t(block);
    if (heard < frames) w.r[heard] = 0.5f * tap;
  }
  return w;
}
void check(const Build& b, const Stereo& want) {
  const Stereo out = render(b.patch(), want.l.size());
  CHECK(first_difference(out.l, want.l) == -1);
  CHECK(first_difference(out.r, want.r) == -1);
}
}

TEST_CASE("engine: a loop has taps exactly one block apart, at every block size") {
  for (int block : kBlocks) {
    CAPTURE(block);
    check(loop(block, true), expected(block, true, size_t(block) * 20));
  }
}

TEST_CASE("engine: the Cable that closes the loop in drawing order is the Feedback Cable") {
  for (int block : kBlocks) {
    CAPTURE(block);
    check(loop(block, false), expected(block, false, size_t(block) * 20));
  }
}

TEST_CASE("engine: unrelated Modules and Cables do not move the Feedback Cable") {
  for (bool gain_last : {true, false})
    for (Extra extra : {Extra::Before, Extra::Between, Extra::After})
      for (uint32_t id : {1u, 15u, 25u, 100u}) {
        CAPTURE(gain_last);
        CAPTURE(int(extra));
        CAPTURE(id);
        check(loop(16, gain_last, extra, id), expected(16, gain_last, 320));
        check(loop(16, gain_last, extra, id).reverse_modules(), expected(16, gain_last, 320));
      }
}

TEST_CASE("engine: only one Cable of a longer loop is delayed") {
  const Build b = Build(16).mod(1, "t13_impulse").mod(2, "t13_gain").mod(3, "t13_gain", {{"gain", 0.5}}).mod(4, "t13_gain").mod(5, "audio_out")
                      .cable(1, "out", 2, "in").cable(4, "out", 2, "in").cable(2, "out", 3, "in").cable(3, "out", 4, "in")
                      .cable(3, "out", 5, "left").cable(4, "out", 5, "right");
  Stereo w{std::vector<float>(200), std::vector<float>(200)};
  float tap = 0.5f;
  for (size_t at = 16; at < 200; at += 16, tap *= 0.5f) {
    w.l[at] = tap;
    if (at + 16 < 200) w.r[at + 16] = tap;
  }
  check(b, w);
}

TEST_CASE("engine: a Cable from a Module to itself") {
  for (int block : kBlocks) {
    CAPTURE(block);
    const Build b = Build(block).mod(1, "t13_impulse").mod(2, "t13_simd_sum", {{"k", 0.5}}).mod(3, "audio_out")
                        .cable(1, "out", 2, "a").cable(2, "out", 2, "b").cable(2, "out", 3, "left").cable(2, "out", 3, "right");
    Stereo w{std::vector<float>(size_t(block) * 12), {}};
    float tap = 1.0f;
    for (size_t at = size_t(block); at < w.l.size(); at += size_t(block), tap *= 0.5f) w.l[at] = tap;
    w.r = w.l;
    check(b, w);
  }
}

TEST_CASE("engine: a Feedback Cable into a Parameter reads the previous block") {
  const Build b = Build(16).mod(1, "t13_const", {{"value", 0.5}}).mod(2, "t13_gain").mod(3, "audio_out")
                      .cable(1, "out", 2, "in").mod_cable(2, "out", 2, "gain", 0.5).cable(2, "out", 3, "left");
  const Stereo out = render(b.patch(), 400);
  float y = 0.0f;
  for (size_t block = 1; block < 25; ++block) {
    y = 0.5f * (1.0f + 0.5f * y);
    for (size_t i = 0; i < 16; ++i) REQUIRE(out.l[block * 16 + i] == y);
  }
}
