// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "helpers.h"

#include <pmo/engine.h>

#include <chrono>

#if defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(undefined_behavior_sanitizer)
#define PMO_VOICES_TIMING_SANITIZED 1
#endif
#endif
#ifdef __SANITIZE_ADDRESS__
#define PMO_VOICES_TIMING_SANITIZED 1
#endif

namespace {

struct Hold {
  enum In { kGate };
  enum Out { kOut };
  static constexpr pmo::PortInfo inlets[] = {{"gate", "Gate"}};
  static constexpr pmo::PortInfo outlets[] = {{"out", "Out"}};
  static constexpr pmo::ModuleInfo info = {"voices_hold", "Hold", inlets, outlets, {}};
  void prepare(const pmo::Setup&) {}
  void reset() {}
  void process(const pmo::LaneIo& io) {
    std::fill_n(io.out(kOut), io.frames, 0.0f);
  }
  int max_silent_frames() const { return 480000; }
};
PMO_MODULE(Hold);

constexpr int kVoices = 128;
constexpr int kBlock = 16;
constexpr int kHolds = 18;
constexpr int kSeconds = 2;

pmo::Patch make_patch() {
  pmo::Patch patch;
  patch.settings.polyphony = kVoices;
  patch.settings.block_size = kBlock;
  patch.settings.safety_limiter = false;
  auto add = [&](uint32_t id, const char* type) {
    pmo::PatchModule module;
    module.id = id;
    module.type = type;
    patch.modules.push_back(module);
  };
  auto cable = [&](uint32_t from, const char* outlet, uint32_t to, const char* inlet) {
    pmo::PatchCable c;
    c.from.module = from;
    c.from.outlet = outlet;
    c.to.module = to;
    c.to.inlet = inlet;
    patch.cables.push_back(c);
  };
  add(1, "note_in");
  for (int i = 0; i < kHolds; ++i) add(uint32_t(2 + i), "voices_hold");
  const uint32_t out = uint32_t(2 + kHolds);
  add(out, "audio_out");
  cable(1, "gate", 2, "gate");
  for (int i = 0; i + 1 < kHolds; ++i) cable(uint32_t(2 + i), "out", uint32_t(3 + i), "gate");
  cable(uint32_t(1 + kHolds), "out", out, "left");
  return patch;
}

double percent_per_second(bool released) {
  const pmo::Patch patch = make_patch();
  pmo::CompileResult compiled = pmo::compile(patch, pmo::Registry::global(), 48000.0);
  REQUIRE(compiled.schedule != nullptr);
  pmo::Engine engine(std::move(compiled.schedule));
  std::vector<float> zeros(size_t(kBlock), 0.0f);
  std::vector<float> left(size_t(kBlock), 0.0f);
  std::vector<float> right(size_t(kBlock), 0.0f);
  const float* in[2] = {zeros.data(), zeros.data()};
  float* to[2] = {left.data(), right.data()};
  std::vector<pmo::Event> on;
  for (int key = 0; key < kVoices; ++key) {
    pmo::Event e;
    e.kind = pmo::Event::NoteOn;
    e.frame = 0;
    e.key = key;
    e.velocity = 0.8f;
    on.push_back(e);
  }
  engine.process(in, to, kBlock, pmo::Transport{}, on);
  if (released) {
    std::vector<pmo::Event> off;
    for (int key = 0; key < kVoices; ++key) {
      pmo::Event e;
      e.kind = pmo::Event::NoteOff;
      e.frame = 0;
      e.key = key;
      e.release_velocity = 0.5f;
      off.push_back(e);
    }
    engine.process(in, to, kBlock, pmo::Transport{}, off);
  }
  const int blocks = kSeconds * 48000 / kBlock;
  const auto start = std::chrono::steady_clock::now();
  for (int b = 0; b < blocks; ++b)
    engine.process(in, to, kBlock, pmo::Transport{}, {});
  const double seconds =
      std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
  return seconds / double(kSeconds) * 100.0;
}

}

TEST_CASE("voices: end_of_block with max_silent_frames at 128 released Voices and 20 Modules") {
  double gated = 1e9;
  double released = 1e9;
  for (int run = 0; run < 3; ++run) {
    gated = std::min(gated, percent_per_second(false));
    released = std::min(released, percent_per_second(true));
  }
  const double cost = released - gated;
  MESSAGE("end_of_block 20 Modules 128 released Voices: " << cost << " percent of one core");
  std::printf("BENCH voices_end_of_block_20_modules_128_voices_percent_one_core=%.4f\n", cost);
  CHECK(std::isfinite(cost));
#ifndef PMO_VOICES_TIMING_SANITIZED
  CHECK(cost <= 2.0);
#endif
}
