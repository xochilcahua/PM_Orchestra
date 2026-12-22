// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/testing/module_rig.h>

#include <string>
#include <vector>

#include "note_in/note_in.h"

using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;
using pmo::note_in::NoteIn;

TEST_CASE("note_in: the standalone Module writes neutral Pitch, Gate and expression Outlets on every Lane") {
  ModuleRig rig = ModuleRig::of<NoteIn>(RigConfig{.lanes = 4, .block = 16, .sample_rate = 48000.0f, .seed = 7});
  const RigResult r = rig.run(128);
  const float want[6] = {60.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
  for (size_t o = 0; o < 6; ++o)
    for (int l = 0; l < 4; ++l)
      for (size_t i = 0; i < 128; ++i) {
        CAPTURE(o);
        CAPTURE(l);
        CAPTURE(i);
        REQUIRE(r.outlets[o][size_t(l)][i] == want[o]);
      }
}

TEST_CASE("note_in: six Outlets are declared with their labels") {
  REQUIRE(NoteIn::info.outlets.size() == 6);
  const char* ids[] = {"pitch", "gate", "velocity", "pressure", "slide", "release_velocity"};
  const char* labels[] = {"Pitch", "Gate", "Velocity", "Pressure", "Slide", "Release Velocity"};
  for (size_t i = 0; i < 6; ++i) {
    CAPTURE(i);
    CHECK(std::string(NoteIn::info.outlets[i].id) == ids[i]);
    CHECK(std::string(NoteIn::info.outlets[i].label) == labels[i]);
  }
  CHECK(NoteIn::info.inlets.size() == 0);
  CHECK(NoteIn::info.params.size() == 0);
  CHECK(std::string(NoteIn::info.type) == "note_in");
}

TEST_CASE("note_in: the standalone Module writes every Outlet frame even over previous contents") {
  constexpr int kBlock = 16;
  constexpr ptrdiff_t kStride = 4 * kBlock;
  std::vector<float> out(size_t(kStride) * 6, 3.0f);
  pmo::GroupSignals signals{};
  signals.frames = kBlock;
  pmo::LaneIo io(signals, 0, false, nullptr, nullptr, out.data(), kStride);
  NoteIn module;
  module.prepare(pmo::Setup{48000.0f, kBlock});
  module.reset();
  module.process(io);
  const float want[6] = {60.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
  for (int o = 0; o < 6; ++o)
    for (int i = 0; i < kBlock; ++i) {
      CAPTURE(o);
      CAPTURE(i);
      REQUIRE(out[size_t(o) * size_t(kStride) + size_t(i)] == want[o]);
    }
}

