// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/module.h>
#include <pmo/module_instance.h>
#include <pmo/registry.h>
#include <pmo/rng.h>
#include <pmo/testing/module_rig.h>

#include <array>
#include <cstring>
#include <memory>
#include <string_view>
#include <vector>

#include "module/t9_modules.h"

namespace {

using pmo::f4;
using pmo::GroupSignals;
using pmo::LaneBits;
using pmo::ModuleInfo;
using pmo::PortInfo;
using pmo::Registry;
using pmo::RegistryEntry;
using pmo::Rng;
using pmo::Transport;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;

struct StereoInfo {
  enum In { kLeftIn, kRightIn };
  enum Out { kLeftOut, kRightOut, kLeftConnected, kRightConnected };
  static constexpr PortInfo inlets[] = {{"left", "Left"}, {"right", "Right", 0}};
  static constexpr PortInfo outlets[] = {{"left", "Left"},
                                         {"right", "Right"},
                                         {"left_connected", "Left connected"},
                                         {"right_connected", "Right connected"}};
  static constexpr std::span<const pmo::ParamInfo> params{};
};

struct StereoScalar : StereoInfo {
  static constexpr ModuleInfo info = {"t9_round2_stereo_scalar", "Stereo copies (scalar)", inlets, outlets, params};
  void prepare(const pmo::Setup&) {}
  void reset() {}
  void process(const pmo::LaneIo& io) {
    for (int i = 0; i < io.frames; ++i) {
      io.out(kLeftOut)[i] = io.in(kLeftIn)[i];
      io.out(kRightOut)[i] = io.in(kRightIn)[i];
      io.out(kLeftConnected)[i] = io.connected(kLeftIn) ? 1.0f : 0.0f;
      io.out(kRightConnected)[i] = io.connected(kRightIn) ? 1.0f : 0.0f;
    }
  }
};

struct StereoSimd : StereoInfo {
  static constexpr ModuleInfo info = {"t9_round2_stereo_simd", "Stereo copies (SIMD)", inlets, outlets, params};
  void prepare(const pmo::Setup&) {}
  void reset(pmo::m4) {}
  void process(const pmo::GroupIo& io) {
    for (int i = 0; i < io.frames; ++i) {
      io.out(kLeftOut)[i] = io.in(kLeftIn)[i];
      io.out(kRightOut)[i] = io.in(kRightIn)[i];
      io.out(kLeftConnected)[i] = f4(io.connected(kLeftIn) ? 1.0f : 0.0f);
      io.out(kRightConnected)[i] = f4(io.connected(kRightIn) ? 1.0f : 0.0f);
    }
  }
};

void check_signals(const LaneSignals& actual, const LaneSignals& expected) {
  REQUIRE(actual.size() == expected.size());
  for (size_t l = 0; l < expected.size(); ++l) {
    CAPTURE(l);
    CHECK(actual[l] == expected[l]);
  }
}

template <class M>
void check_stereo_copies() {
  constexpr int lanes = 2;
  constexpr int frames = 4;
  const LaneSignals left{{1.0f, 2.0f, 3.0f, 4.0f}, {5.0f, 6.0f, 7.0f, 8.0f}};
  const LaneSignals right{{-1.0f, -2.0f, -3.0f, -4.0f}, {-5.0f, -6.0f, -7.0f, -8.0f}};
  const LaneSignals zero(lanes, std::vector<float>(frames, 0.0f));
  const LaneSignals one(lanes, std::vector<float>(frames, 1.0f));

  const auto check = [&](const RigResult& r, const LaneSignals& expected_left, const LaneSignals& expected_right,
                         const LaneSignals& left_connected, const LaneSignals& right_connected) {
    REQUIRE(r.outlets.size() == 4);
    check_signals(r.outlets[StereoInfo::kLeftOut], expected_left);
    check_signals(r.outlets[StereoInfo::kRightOut], expected_right);
    check_signals(r.outlets[StereoInfo::kLeftConnected], left_connected);
    check_signals(r.outlets[StereoInfo::kRightConnected], right_connected);
  };

  {
    ModuleRig rig = ModuleRig::of<M>(RigConfig{.lanes = lanes, .block = frames});
    rig.set_inlet(StereoInfo::kLeftIn, left);
    check(rig.run(frames), left, left, one, zero);
  }
  {
    ModuleRig rig = ModuleRig::of<M>(RigConfig{.lanes = lanes, .block = frames});
    rig.set_inlet(StereoInfo::kLeftIn, left);
    rig.set_inlet(StereoInfo::kRightIn, right);
    check(rig.run(frames), left, right, one, one);
  }
  {
    ModuleRig rig = ModuleRig::of<M>(RigConfig{.lanes = lanes, .block = frames});
    check(rig.run(frames), zero, zero, zero, zero);
  }
}

namespace bad_copies {

static constexpr std::span<const PortInfo> outlets{};
static constexpr std::span<const pmo::ParamInfo> params{};

static constexpr PortInfo out_of_range_inlets[] = {{"left", "Left"}, {"right", "Right", 2}};
static constexpr ModuleInfo out_of_range_info = {"t9_round2_copies_out_of_range", "Copies out of range",
                                                 out_of_range_inlets, outlets, params};

static constexpr PortInfo self_inlets[] = {{"left", "Left"}, {"right", "Right", 1}};
static constexpr ModuleInfo self_info = {"t9_round2_copies_self", "Copies itself", self_inlets, outlets, params};

static constexpr PortInfo chained_inlets[] = {{"left", "Left"}, {"middle", "Middle", 0}, {"right", "Right", 1}};
static constexpr ModuleInfo chained_info = {"t9_round2_copies_chained", "Copies a copy", chained_inlets, outlets,
                                            params};

static constexpr std::span<const PortInfo> no_inlets{};
static constexpr PortInfo copied_outlets[] = {{"out", "Out", 0}};
static constexpr ModuleInfo outlet_copies_info = {"t9_round2_copies_outlet", "Outlet copies", no_inlets,
                                                  copied_outlets, params};

void check_rejected(const ModuleInfo& info, std::string_view inlet, std::string_view reason) {
  Registry registry;
  registry.add(RegistryEntry{.info = &info});
  const std::vector<std::string> messages = registry.check();
  REQUIRE(messages.size() == 1);
  CHECK(messages[0].find(info.type) != std::string::npos);
  CHECK(messages[0].find(inlet) != std::string::npos);
  CHECK(messages[0].find("copies") != std::string::npos);
  CHECK(messages[0].find(reason) != std::string::npos);
}

}

template <class M>
void check_partial_reset() {
  constexpr int lanes = pmo::kLanes;
  constexpr int block = 8;
  constexpr int blocks = 6;
  constexpr int reset_block = 2;
  constexpr LaneBits reset_lanes = 0b0101;

  const RegistryEntry entry = pmo::entry_of<M>();
  std::unique_ptr<pmo::ModuleInstance> baseline = entry.make(lanes);
  std::unique_ptr<pmo::ModuleInstance> partial = entry.make(lanes);
  REQUIRE(baseline != nullptr);
  REQUIRE(partial != nullptr);
  baseline->prepare(pmo::Setup{48000.0f, block});
  partial->prepare(pmo::Setup{48000.0f, block});

  std::array<f4, block> in;
  std::array<f4, block> coef;
  std::array<f4, block> gain;
  coef.fill(f4(0.5f));
  gain.fill(f4(1.0f));
  std::array<f4, block> baseline_out;
  std::array<f4, block> partial_out;
  std::array<const f4*, 1> ins{in.data()};
  std::array<const f4*, 2> params{coef.data(), gain.data()};
  std::array<f4*, 1> baseline_outs{baseline_out.data()};
  std::array<f4*, 1> partial_outs{partial_out.data()};
  bool connected[] = {true};
  LaneBits steady[] = {pmo::kAllLanes, pmo::kAllLanes};
  Rng baseline_rngs[pmo::kLanes];
  Rng partial_rngs[pmo::kLanes];
  Transport transport;

  GroupSignals a;
  a.frames = block;
  a.inlets = ins.data();
  a.connected = connected;
  a.params = params.data();
  a.steady = steady;
  a.outlets = baseline_outs.data();
  a.rngs = baseline_rngs;
  a.transport = &transport;
  GroupSignals b = a;
  b.outlets = partial_outs.data();
  b.rngs = partial_rngs;

  bool reset_changed_output = false;
  for (int block_index = 0; block_index < blocks; ++block_index) {
    for (int i = 0; i < block; ++i) {
      const float base = 0.125f * float(block_index + 1) + 0.03125f * float(i);
      in[i] = f4(base + 0.25f, base - 0.5f, base + 0.75f, base - 1.0f);
    }
    if (block_index == reset_block) partial->reset(0, reset_lanes);
    baseline->process(0, pmo::kAllLanes, a);
    partial->process(0, pmo::kAllLanes, b);

    for (int i = 0; i < block; ++i) {
      float expected[pmo::kLanes];
      float actual[pmo::kLanes];
      baseline_out[size_t(i)].store(expected);
      partial_out[size_t(i)].store(actual);
      for (int lane = 0; lane < lanes; ++lane) {
        CAPTURE(block_index);
        CAPTURE(i);
        CAPTURE(lane);
        if (((reset_lanes >> lane) & 1) == 0) {
          CHECK(std::memcmp(&expected[lane], &actual[lane], sizeof(float)) == 0);
        } else if (block_index >= reset_block) {
          reset_changed_output |= std::memcmp(&expected[lane], &actual[lane], sizeof(float)) != 0;
        }
      }
    }
  }
  CHECK(reset_changed_output);
}

}

TEST_CASE("module_api_round2: an uncabled stereo copy hears its source, but connected() reports only its own Cable") {
  SUBCASE("scalar") { check_stereo_copies<StereoScalar>(); }
  SUBCASE("SIMD") { check_stereo_copies<StereoSimd>(); }
}

TEST_CASE("module_api_round2: Registry::check() rejects invalid Inlet copies") {
  Registry valid;
  valid.add(pmo::entry_of<StereoScalar>());
  CHECK(valid.check().empty());

  SUBCASE("index outside the Inlet array") {
    bad_copies::check_rejected(bad_copies::out_of_range_info, "right", "out of range");
  }
  SUBCASE("Inlet copies itself") { bad_copies::check_rejected(bad_copies::self_info, "right", "itself"); }
  SUBCASE("Inlet copies another copy") {
    bad_copies::check_rejected(bad_copies::chained_info, "right", "also copies");
  }
  SUBCASE("Outlet sets copies") { bad_copies::check_rejected(bad_copies::outlet_copies_info, "out", "Inlet"); }
}

TEST_CASE("module_api_round2: partial reset leaves every other Lane bit-identical") {
  SUBCASE("scalar") { check_partial_reset<t9::OnePoleScalar>(); }
  SUBCASE("SIMD") { check_partial_reset<t9::OnePoleSimd>(); }
}
