// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "engine/t13.h"
using namespace t13;

namespace {
constexpr size_t kFrames = 5000;
constexpr int kBlock = 16;
constexpr uint64_t kSeed = 42;

Build noises(int count) {
  Build b(kBlock);
  b.set("seed", kSeed).mod(90, "audio_out");
  for (int i = 1; i <= count; ++i) b.mod(uint32_t(i), "t13_noise", {{"level", 0.7}});
  return b;
}
std::vector<float> noise(uint32_t id) { return expected_noise(kSeed, id, 0.7f, kFrames); }
Stereo play(const Build& b) { return render(b.patch(), kFrames + kBlock); }
float clamp1(float x) { return x < -1.0f ? -1.0f : x > 1.0f ? 1.0f : x; }
}

TEST_CASE("engine: Cables into one Inlet are summed in drawing order") {
  const auto a = noise(1), b = noise(2), c = noise(3);
  std::vector<float> two(kFrames), abc(kFrames), cba(kFrames);
  size_t differ = 0;
  for (size_t i = 0; i < kFrames; ++i) {
    two[i] = a[i] + b[i];
    abc[i] = (a[i] + b[i]) + c[i];
    cba[i] = (c[i] + b[i]) + a[i];
    differ += abc[i] != cba[i];
  }
  REQUIRE(differ > 100);
  Stereo out = play(noises(3).mod(10, "t13_gain").mod(11, "t13_gain").cable(1, "out", 10, "in").cable(2, "out", 10, "in")
                        .cable(1, "out", 11, "in").cable(2, "out", 11, "in").cable(3, "out", 11, "in")
                        .cable(10, "out", 90, "left").cable(11, "out", 90, "right"));
  CHECK(first_difference(out.l, two, kBlock) == -1);
  CHECK(first_difference(out.r, abc, kBlock) == -1);
  out = play(noises(3).mod(11, "t13_gain").cable(3, "out", 11, "in").cable(2, "out", 11, "in").cable(1, "out", 11, "in").cable(11, "out", 90, "left"));
  CHECK(first_difference(out.l, cba, kBlock) == -1);
}

TEST_CASE("engine: a Cable into a Parameter adds Cable Amount times its signal, then clamps") {
  const auto a = noise(1), b = noise(2);
  for (float amount : {1.0f, 0.5f, -2.0f, 0.0f}) {
    CAPTURE(amount);
    std::vector<float> one(kFrames), two(kFrames);
    size_t clamped = 0;
    for (size_t i = 0; i < kFrames; ++i) {
      one[i] = clamp1(0.25f + amount * a[i]);
      two[i] = clamp1((0.25f + amount * a[i]) + 0.5f * b[i]);
      clamped += std::abs(one[i]) == 1.0f;
    }
    if (amount == -2.0f) REQUIRE(clamped > 100);
    Stereo out = play(noises(1).mod(10, "t13_probe").mod_cable(1, "out", 10, "value", amount)
                          .cable(10, "value", 90, "left").cable(10, "value_steady", 90, "right"));
    CHECK(first_difference(out.l, one, kBlock) == -1);
    if (amount != 0.0f) CHECK(silent(out.r));
    out = play(noises(2).mod(10, "t13_probe").mod_cable(1, "out", 10, "value", amount).mod_cable(2, "out", 10, "value", 0.5)
                   .cable(10, "value", 90, "left"));
    CHECK(first_difference(out.l, two, kBlock) == -1);
  }
}

TEST_CASE("engine: Cables add to a ramp that is under way") {
  const pmo::Patch p = noises(1).mod(10, "t13_probe").mod(11, "t13_probe").mod_cable(1, "out", 10, "value", 0.5)
                           .cable(10, "value", 90, "left").cable(11, "value", 90, "right").patch();
  const Stereo out = render(p, kFrames + kBlock, {.events = {param_event(100, 10, 0, 0.9f), param_event(100, 11, 0, 0.9f)}});
  const auto a = noise(1);
  REQUIRE(out.r[kBlock + 200] > 0.3f);
  REQUIRE(out.r[kBlock + 200] < 0.9f);
  for (size_t i = 0; i < kFrames; ++i) REQUIRE(out.l[i + kBlock] == clamp1(out.r[i + kBlock] + 0.5f * a[i]));
}

TEST_CASE("engine: Cable Amount scales a Cable into an Inlet") {
  const auto a = noise(1);
  for (float amount : {0.25f, -2.0f, 0.5f, 0.0f}) {
    CAPTURE(amount);
    std::vector<float> expected(kFrames);
    for (size_t i = 0; i < kFrames; ++i) expected[i] = amount * a[i];
    const Stereo out = play(noises(1).mod(10, "t13_gain").cable(1, "out", 10, "in", amount)
                                .cable(10, "out", 90, "left"));
    CHECK(first_difference(out.l, expected, kBlock) == -1);
  }
}

TEST_CASE("engine: an uncabled right Inlet copies left, and is not connected") {
  const auto a = noise(1), b = noise(2);
  std::vector<float> sum(kFrames);
  for (size_t i = 0; i < kFrames; ++i) sum[i] = a[i] + b[i];
  auto one = [] { return noises(2).mod(10, "t13_probe").cable(1, "out", 10, "left"); };

  Stereo out = play(one().cable(10, "left", 90, "left").cable(10, "right", 90, "right"));
  CHECK(first_difference(out.l, a, kBlock) == -1);
  CHECK(first_difference(out.r, a, kBlock) == -1);
  out = play(one().cable(10, "left_on", 90, "left").cable(10, "right_on", 90, "right"));
  CHECK(out.l[100] == 1.0f);
  CHECK(silent(out.r));
  out = play(one().cable(2, "out", 10, "left").cable(10, "left", 90, "left").cable(10, "right", 90, "right"));
  CHECK(first_difference(out.l, sum, kBlock) == -1);
  CHECK(first_difference(out.r, sum, kBlock) == -1);
  out = play(one().cable(2, "out", 10, "right").cable(10, "left", 90, "left").cable(10, "right", 90, "right"));
  CHECK(first_difference(out.l, a, kBlock) == -1);
  CHECK(first_difference(out.r, b, kBlock) == -1);
  out = play(one().cable(2, "out", 10, "right").cable(10, "right_on", 90, "left"));
  CHECK(out.l[100] == 1.0f);
  out = play(noises(1).mod(10, "t13_probe").cable(1, "out", 10, "right").cable(10, "left", 90, "left").cable(10, "right", 90, "right"));
  CHECK(silent(out.l));
  CHECK(first_difference(out.r, a, kBlock) == -1);
}

TEST_CASE("engine: Audio Out copies left to right as well") {
  Stereo out = play(noises(1).cable(1, "out", 90, "left"));
  CHECK(first_difference(out.l, noise(1), kBlock) == -1);
  CHECK(first_difference(out.r, noise(1), kBlock) == -1);
  out = play(noises(1).cable(1, "out", 90, "right"));
  CHECK(silent(out.l));
  CHECK(first_difference(out.r, noise(1), kBlock) == -1);
}

TEST_CASE("engine: an Inlet with no Cable reads zeros and is not connected") {
  Stereo out = play(noises(0).mod(10, "t13_probe").cable(10, "left", 90, "left").cable(10, "right", 90, "right"));
  CHECK(silent(out.l));
  CHECK(silent(out.r));
  out = play(noises(0).mod(10, "t13_probe").cable(10, "left_on", 90, "left").cable(10, "right_on", 90, "right"));
  CHECK(silent(out.l));
  CHECK(silent(out.r));
}

TEST_CASE("engine: a Patch without Audio Out, or without any Module, is silent") {
  CHECK(silent(render(Build().patch(), 500).l));
  const Stereo out = render(Build().mod(1, "t13_noise").mod(2, "t13_gain").cable(1, "out", 2, "in").patch(), 500);
  CHECK(silent(out.l));
  CHECK(silent(out.r));
}

TEST_CASE("engine: a Choice Parameter refuses a Cable when the Patch loads") {
  pmo::Patch p;
  const auto b = noises(1).mod(10, "t13_probe").mod_cable(1, "out", 10, "model");
  const pmo::LoadResult r = pmo::load_patch(b.json(), pmo::Registry::global(), p);
  CHECK_FALSE(r.ok);
  CHECK(r.error.find("Choice") != std::string::npos);
}

TEST_CASE("engine: compile() reports what it cannot build") {
  const pmo::Patch good = noises(1).cable(1, "out", 90, "left").patch();
  pmo::Patch unknown = good;
  unknown.modules.back().type = "t13_no_such_module";
  const pmo::CompileResult r = pmo::compile(unknown, pmo::Registry::global(), 48000.0);
  CHECK(r.schedule == nullptr);
  CHECK(r.error.find("t13_no_such_module") != std::string::npos);

  pmo::Patch data = Build().mod(1, "t13_loaded").data(3.5).mod(2, "audio_out").cable(1, "value", 2, "left").patch();
  data.modules.front().data = "not a number";
  const pmo::CompileResult d = pmo::compile(data, pmo::Registry::global(), 48000.0);
  CHECK(d.schedule == nullptr);
  CHECK(d.error.find("a number is needed") != std::string::npos);
}

TEST_CASE("engine: a Module gets its data, the internal rate and the block size") {
  auto b = [] { return Build(32).mod(1, "t13_loaded").data(3.5).mod(2, "audio_out"); };
  Stereo out = render(b().cable(1, "value", 2, "left").cable(1, "load_rate", 2, "right").patch(), 200);
  CHECK(out.l[100] == 3.5f);
  CHECK(out.r[100] == 48000.0f);
  out = render(b().cable(1, "rate", 2, "left").cable(1, "frames", 2, "right").patch(), 200);
  CHECK(out.l[100] == 48000.0f);
  CHECK(out.r[100] == 32.0f);
}

TEST_CASE("engine: several Audio Outs are summed in order of Module id") {
  const auto a = noise(1), b = noise(2), c = noise(3);
  std::vector<float> want(kFrames);
  for (size_t i = 0; i < kFrames; ++i) want[i] = (c[i] + a[i]) + b[i];
  Build outs(kBlock);
  outs.set("seed", kSeed).mod(7, "audio_out").mod(5, "audio_out").mod(6, "audio_out");
  for (uint32_t i = 1; i <= 3; ++i) outs.mod(i, "t13_noise", {{"level", 0.7}});
  outs.cable(1, "out", 6, "left").cable(2, "out", 7, "left").cable(3, "out", 5, "left");
  for (int order = 0; order < 2; ++order) {
    CAPTURE(order);
    const Stereo out = play(outs);
    CHECK(first_difference(out.l, want, kBlock) == -1);
    CHECK(first_difference(out.r, want, kBlock) == -1);
    outs.reverse_modules();
  }
}

TEST_CASE("engine: the noise of a Module depends on the seed and its id") {
  for (uint64_t seed : {uint64_t(0), uint64_t(1), ~uint64_t(0)}) {
    CAPTURE(seed);
    const Stereo out = play(Build(kBlock).set("seed", seed).mod(1, "t13_noise").mod(4000000000u, "t13_noise").mod(90, "audio_out")
                                .cable(1, "out", 90, "left").cable(4000000000u, "out", 90, "right"));
    CHECK(first_difference(out.l, expected_noise(seed, 1, 1.0f, kFrames), kBlock) == -1);
    CHECK(first_difference(out.r, expected_noise(seed, 4000000000u, 1.0f, kFrames), kBlock) == -1);
  }
}
