// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/testing/module_rig.h>

#include "module/t9_modules.h"

using namespace t9;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;

namespace {
pmo::Transport transport_at(int b) {
  pmo::Transport t;
  t.tempo = 90.0 + 0.5 * b;
  t.beat = 3.0 + 0.125 * b;
  t.playing = b % 3 != 0;
  return t;
}

template <class M>
void check_transport() {
  constexpr int kFrames = 512;
  for (int block : {1, 2, 4, 8, 16, 32, 64}) {
    ModuleRig rig = ModuleRig::of<M>(RigConfig{.lanes = 5, .block = block});
    rig.set_transport(transport_at);
    const RigResult r = rig.run(kFrames);
    REQUIRE(r.outlets.size() == 3);
    for (int l = 0; l < 5; ++l)
      for (int i = 0; i < kFrames; ++i) {
        const pmo::Transport want = transport_at(i / block);
        CAPTURE(block);
        CAPTURE(l);
        CAPTURE(i);
        REQUIRE(r.outlets[TransportProbeInfo::kTempo][l][i] == float(want.tempo));
        REQUIRE(r.outlets[TransportProbeInfo::kBeat][l][i] == float(want.beat));
        REQUIRE(r.outlets[TransportProbeInfo::kPlaying][l][i] == (want.playing ? 1.0f : 0.0f));
      }
  }
}
}

TEST_CASE("rig_transport: scalar form reads the transport of every block") { check_transport<TransportProbeScalar>(); }
TEST_CASE("rig_transport: SIMD form reads the transport of every block") { check_transport<TransportProbeSimd>(); }
