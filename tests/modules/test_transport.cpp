// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/testing/module_rig.h>

#include <cmath>
#include <functional>
#include <limits>
#include <string>
#include <vector>

#include "block_checks.h"
#include "module_checks.h"
#include "transport/transport.h"

using namespace pmot::block_checks;
using namespace pmot::module_checks;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;
using pmo::transport_block::Transport;
using pmo::transport_block::TransportScalar;

namespace {

constexpr float kSr = 48000.0f;
constexpr int kBlock = 16;

struct Ids {
  int tempo = find_outlet<Transport>("tempo");
  int beat = find_outlet<Transport>("beat");
  int phase = find_outlet<Transport>("phase");
  int playing = find_outlet<Transport>("playing");
};

template <class M = Transport>
RigResult run_transport(int frames, int lanes, int block, float sr,
                        std::function<pmo::Transport(int)> transport) {
  ModuleRig rig =
      ModuleRig::of<M>(RigConfig{.lanes = lanes, .block = block, .sample_rate = sr, .seed = 302});
  rig.set_transport(std::move(transport));
  return rig.run(frames);
}

}

TEST_CASE("transport: ports, group match spec") {
  const Ids ids;
  CHECK(std::string(Transport::info.type) == "transport");
  CHECK(std::string(Transport::info.group) == "Clock");
  CHECK(Transport::info.inlets.size() == 0);
  CHECK(Transport::info.outlets.size() == 4);
  CHECK(Transport::info.params.size() == 0);
  CHECK(std::string(Transport::info.outlets[size_t(ids.tempo)].label) == "Tempo");
  CHECK(std::string(Transport::info.outlets[size_t(ids.beat)].label) == "Beat");
  CHECK(std::string(Transport::info.outlets[size_t(ids.phase)].label) == "Beat Phase");
  CHECK(std::string(Transport::info.outlets[size_t(ids.playing)].label) == "Playing");
}

TEST_CASE("transport: outputs tempo, beat, double-precision phase and playing state") {
  const Ids ids;
  constexpr int kFrames = 256;

  SUBCASE("playing advances beat and phase in double precision") {
    const double base_beat = 100000.25;
    const double tempo = 120.0;
    const double inc = (tempo / 60.0) / double(kSr);
    const RigResult r = run_transport<Transport>(kFrames, 4, kBlock, kSr, [&](int block) {
      return pmo::Transport{tempo, base_beat + double(block * kBlock) * inc, true};
    });
    require_finite_bounded(r, 1.0e6);
    for (int i = 0; i < kFrames; ++i) {
      const double b = base_beat + double(i) * inc;
      const double p = b - std::floor(b);
      CAPTURE(i);
      CHECK(r.outlets[size_t(ids.tempo)][0][size_t(i)] == float(tempo));
      CHECK(r.outlets[size_t(ids.playing)][0][size_t(i)] == 1.0f);
      require_close_abs(r.outlets[size_t(ids.beat)][0][size_t(i)], b, 1e-2);
      require_close_abs(r.outlets[size_t(ids.phase)][0][size_t(i)], p, 1e-6);
      CHECK(r.outlets[size_t(ids.phase)][0][size_t(i)] >= 0.0f);
      CHECK(r.outlets[size_t(ids.phase)][0][size_t(i)] < 1.0f);
    }
    for (int l = 1; l < 4; ++l) {
      for (size_t o = 0; o < 4; ++o) {
        CAPTURE(o);
        CAPTURE(l);
        require_bit_exact(LaneSignals{r.outlets[o][0]}, LaneSignals{r.outlets[o][size_t(l)]});
      }
    }
  }

  SUBCASE("stopped holds beat steady and playing is 0") {
    const RigResult r = run_transport<Transport>(kFrames, 1, kBlock, kSr, [](int) {
      return pmo::Transport{95.5, 4.75, false};
    });
    for (int i = 0; i < kFrames; ++i) {
      CHECK(r.outlets[size_t(ids.tempo)][0][size_t(i)] == 95.5f);
      CHECK(r.outlets[size_t(ids.beat)][0][size_t(i)] == 4.75f);
      CHECK(r.outlets[size_t(ids.phase)][0][size_t(i)] == 0.75f);
      CHECK(r.outlets[size_t(ids.playing)][0][size_t(i)] == 0.0f);
    }
  }

  SUBCASE("negative beat wraps phase to 0 .. 1 and large beat clamps to 1e6") {
    const RigResult r = run_transport<Transport>(64, 1, kBlock, kSr, [](int block) {
      if (block == 0) return pmo::Transport{120.0, -0.25, false};
      if (block == 1) return pmo::Transport{120.0, 2.0e6, false};
      return pmo::Transport{120.0, -2.0e6, false};
    });
    CHECK(r.outlets[size_t(ids.beat)][0][0] == -0.25f);
    CHECK(r.outlets[size_t(ids.phase)][0][0] == 0.75f);
    CHECK(r.outlets[size_t(ids.beat)][0][16] == 1.0e6f);
    CHECK(r.outlets[size_t(ids.phase)][0][16] >= 0.0f);
    CHECK(r.outlets[size_t(ids.phase)][0][16] < 1.0f);
    CHECK(r.outlets[size_t(ids.beat)][0][32] == -1.0e6f);
    CHECK(r.outlets[size_t(ids.phase)][0][32] >= 0.0f);
    CHECK(r.outlets[size_t(ids.phase)][0][32] < 1.0f);
  }
}

TEST_CASE("transport: bad host values stay finite within 1e6 and recover cleanly") {
  const Ids ids;
  for (float bad : bad_inlet_values()) {
    const RigResult r = run_transport<Transport>(64, 1, kBlock, kSr, [bad](int block) {
      if (block == 0) return pmo::Transport{double(bad), double(bad), true};
      return pmo::Transport{128.0, 3.25, true};
    });
    require_finite_bounded(r, 1.0e6);
    CHECK(r.outlets[size_t(ids.tempo)][0][16] == 128.0f);
    require_close_abs(r.outlets[size_t(ids.beat)][0][16], 3.25, 1e-5);
    require_close_abs(r.outlets[size_t(ids.phase)][0][16], 0.25, 1e-5);
    CHECK(r.outlets[size_t(ids.playing)][0][16] == 1.0f);
  }
}

TEST_CASE("transport: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes") {
  constexpr int kFrames = 512;
  auto transport = [](int block) {
    const bool playing = (block % 8) < 5;
    const double tempo = (block % 2 == 0) ? 120.0 : 140.0;
    const double beat = playing ? double(block * kBlock) * (tempo / 60.0) / double(kSr) : 1.5;
    return pmo::Transport{tempo, beat, playing};
  };
  for (int lanes : {1, 4, 5, 16}) {
    const RigResult rs = run_transport<TransportScalar>(kFrames, lanes, kBlock, kSr, transport);
    const RigResult rv = run_transport<Transport>(kFrames, lanes, kBlock, kSr, transport);
    CAPTURE(lanes);
    require_bit_exact_all(rs, rv);
  }
}

TEST_CASE("transport: block sizes 1 and 64 give bit-identical output") {
  constexpr int kFrames = 512;
  auto tr1 = [](int block) { return pmo::Transport{175.78125, double(block) / 16384.0, true}; };
  auto tr64 = [](int block) { return pmo::Transport{175.78125, double(block * 64) / 16384.0, true}; };
  const RigResult r1 = run_transport<Transport>(kFrames, 4, 1, kSr, tr1);
  const RigResult r64 = run_transport<Transport>(kFrames, 4, 64, kSr, tr64);
  require_bit_exact_all(r1, r64);
}

TEST_CASE("transport: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical") {
  check_reset_one_lane_leaves_others_bit_identical<Transport>();
}

TEST_CASE("transport: CPU bench at 48 kHz, block 16, 16 Lanes is within budget") {
  ModuleRig rig = ModuleRig::of<Transport>(RigConfig{.lanes = 16, .block = kBlock, .sample_rate = kSr});
  rig.set_transport([](int block) {
    return pmo::Transport{120.0, double(block * kBlock) * 2.0 / double(kSr), true};
  });
  check_bench_budget(rig, 1.0, "transport");
}
