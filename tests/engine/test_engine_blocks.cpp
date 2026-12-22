// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "engine/t13.h"
using namespace t13;

namespace {
constexpr size_t kTenSeconds = 480000;

Stereo test_input(size_t frames) {
  Stereo s{expected_noise(77, 1, 0.5f, frames), expected_noise(77, 2, 0.5f, frames)};
  return s;
}
std::vector<pmo::Event> events_on(uint32_t id, float a, float b, size_t frames) {
  std::vector<pmo::Event> e;
  std::mt19937 rng(5);
  for (size_t at = 3; at < frames; at += 1 + rng() % 5000) e.push_back(param_event(int(at), id, 0, (e.size() % 2) ? a : b));
  return e;
}

struct Case {
  const char* name;
  Build build;
  std::vector<pmo::Event> events;
};

std::vector<Case> straight(int block, size_t frames) {
  std::vector<Case> c;
  c.push_back({"Audio In through a moving gain",
               Build(block).mod(1, "audio_in").mod(2, "t13_gain").mod(3, "t13_gain", {{"gain", 0.5}}).mod(4, "audio_out")
                   .cable(1, "left", 2, "in").cable(1, "right", 3, "in").cable(2, "out", 4, "left").cable(3, "out", 4, "right"),
               events_on(2, 0.2f, 1.5f, frames)});
  c.push_back({"gliding sine",
               Build(block).mod(1, "t13_sine").mod(2, "audio_out").cable(1, "out", 2, "left"), events_on(1, 48.0f, 80.5f, frames)});
  c.push_back({"noise through a modulated one-pole",
               Build(block).set("seed", 9).mod(1, "t13_noise").mod(2, "t13_sine", {{"note", 10}}).mod(3, "t13_onepole", {{"coef", 0.3}})
                   .mod(4, "audio_out").cable(1, "out", 3, "in").mod_cable(2, "out", 3, "coef", 0.4).cable(3, "out", 4, "left")
                   .cable(1, "out", 4, "right"),
               events_on(3, 0.1f, 0.6f, frames)});
  return c;
}
std::vector<Case> loops(int block, size_t frames) {
  std::vector<Case> c;
  c.push_back({"Audio In into a filtered loop",
               Build(block).mod(1, "audio_in").mod(2, "t13_gain").mod(3, "t13_onepole").mod(4, "t13_gain", {{"gain", -0.7}})
                   .mod(5, "audio_out").cable(1, "left", 2, "in").cable(2, "out", 3, "in").cable(3, "out", 4, "in")
                   .cable(4, "out", 2, "in").cable(2, "out", 5, "left").cable(3, "out", 5, "right"),
               events_on(4, -0.7f, 0.6f, frames)});
  c.push_back({"noise in a loop that modulates itself",
               Build(block).set("seed", 3).mod(1, "t13_noise", {{"level", 0.1}}).mod(2, "t13_simd_sum", {{"k", 0.5}}).mod(3, "audio_out")
                   .cable(1, "out", 2, "a").cable(2, "out", 2, "b").mod_cable(2, "out", 2, "k", 0.3).cable(2, "out", 3, "left"),
               events_on(1, 0.3f, 0.1f, frames)});
  return c;
}
}

TEST_CASE("engine: output does not depend on the host's buffer sizes") {
  const Stereo in = test_input(kTenSeconds);
  std::vector<Case> cases = straight(16, kTenSeconds);
  for (Case& c : loops(16, kTenSeconds)) cases.push_back(std::move(c));
  REQUIRE(cases.size() == 5);
  for (const Case& c : cases) {
    INFO(c.name);
    const pmo::Patch p = c.build.patch();
    const Stereo ref = render(p, kTenSeconds, {.events = c.events, .in = in});
    REQUIRE(rms(ref.l, 1000, 400000) > 0.01);
    const std::pair<const char*, NextSize> hosts[] = {
        {"1", fixed(1)}, {"17", fixed(17)}, {"33", fixed(33)}, {"4096", fixed(4096)},
        {"random 1", random_sizes(1, 64)}, {"random 2", random_sizes(2, 700)}, {"random 3", random_sizes(3, 5000)}};
    for (const auto& [name, sizes] : hosts) {
      INFO("host buffers: ", name);
      const Stereo out = render(p, kTenSeconds, {.events = c.events, .in = in, .sizes = sizes});
      CHECK(first_difference(out.l, ref.l) == -1);
      CHECK(first_difference(out.r, ref.r) == -1);
    }
  }
}

TEST_CASE("engine: without a loop every block size gives the same audio, one block late") {
  constexpr size_t frames = 48000;
  const Stereo in = test_input(frames);
  const std::vector<Case> ref_cases = straight(1, frames);
  for (size_t k = 0; k < ref_cases.size(); ++k) {
    INFO(ref_cases[k].name);
    const Stereo ref = render(ref_cases[k].build.patch(), frames, {.events = ref_cases[k].events, .in = in});
    REQUIRE(rms(ref.l, 1000, 40000) > 0.01);
    for (int block : kBlocks) {
      CAPTURE(block);
      const Case c = std::move(straight(block, frames)[k]);
      const Stereo out = render(c.build.patch(), frames, {.events = c.events, .in = in});
      const size_t later = size_t(block) - 1;
      CHECK(first_difference(out.l, ref.l, later) == -1);
      CHECK(first_difference(out.r, ref.r, later) == -1);
      for (size_t i = 0; i < size_t(block); ++i) { REQUIRE(out.l[i] == 0.0f); REQUIRE(out.r[i] == 0.0f); }
    }
  }
}

TEST_CASE("engine: Audio In to Audio Out takes exactly one block") {
  for (int block : kBlocks) {
    CAPTURE(block);
    const pmo::Patch p = Build(block).mod(1, "audio_in").mod(2, "audio_out").cable(1, "left", 2, "left").cable(1, "right", 2, "right").patch();
    auto e = make_engine(p);
    CHECK(e->latency() == block);
    CHECK(e->internal_rate() == 48000.0);
    for (size_t n : {size_t(0), size_t(1), size_t(63), size_t(64), size_t(777)}) {
      CAPTURE(n);
      Stereo in{std::vector<float>(2000), std::vector<float>(2000)};
      in.l[n] = 0.75f;
      in.r[n + 5] = -0.5f;
      Stereo want{std::vector<float>(2000), std::vector<float>(2000)};
      want.l[n + size_t(block)] = 0.75f;
      want.r[n + 5 + size_t(block)] = -0.5f;
      const Stereo out = render(p, 2000, {.in = in});
      CHECK(first_difference(out.l, want.l) == -1);
      CHECK(first_difference(out.r, want.r) == -1);
    }
  }
}

TEST_CASE("engine: loops render at every block size") {
  for (int block : kBlocks)
    for (const Case& c : loops(block, 48000)) {
      CAPTURE(block);
      INFO(c.name);
      const Stereo out = render(c.build.patch(), 48000, {.events = c.events, .in = test_input(48000)});
      CHECK(rms(out.l, 1000, 40000) > 0.01);
      CHECK(rms(out.l, 1000, 40000) < 10.0);
    }
}

TEST_CASE("engine: each block gets the transport of its first frame") {
  const Build b = Build(16).mod(1, "t13_beat").mod(2, "audio_out").cable(1, "beat", 2, "left").cable(1, "tempo", 2, "right");
  for (int host : {16, 17, 1, 500}) {
    CAPTURE(host);
    const Stereo out = render(b.patch(), 4096, {.sizes = fixed(host), .transport = {.tempo = 90.0, .beat = 2.0, .playing = true}});
    double worst = 0;
    for (size_t i = 16; i < out.l.size(); ++i) {
      const double want = 2.0 + double((i - 16) / 16 * 16) * 90.0 / (60.0 * 48000.0);
      worst = std::max(worst, std::abs(double(out.l[i]) - want));
      REQUIRE(out.r[i] == 90.0f);
    }
    CHECK(worst < 1e-6);
    const Stereo stopped = render(b.patch(), 4096, {.sizes = fixed(host), .transport = {.tempo = 90.0, .beat = 2.0, .playing = false}});
    for (size_t i = 16; i < out.l.size(); ++i) REQUIRE(stopped.l[i] == 2.0f);
  }
}

TEST_CASE("engine: subnormal numbers are flushed while the Engine runs, and only then") {
  const pmo::Patch p = Build().mod(1, "t13_flushes").mod(2, "audio_out").cable(1, "out", 2, "left").patch();
  CHECK(render(p, 64).l[40] == 1.0f);
  volatile float small = 1e-30f;
  volatile float product = small * 1e-10f;
  CHECK(product > 0.0f);
}
