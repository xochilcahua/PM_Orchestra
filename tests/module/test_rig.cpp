// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/module.h>
#include <pmo/rng.h>
#include <pmo/testing/module_rig.h>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "module/t9_modules.h"
#include "support/bits.h"

using namespace t9;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;

namespace {

constexpr int kBlocks[] = {1, 2, 4, 8, 16, 32, 64};
constexpr int kLaneCounts[] = {1, 3, 4, 5, 16, 128};

LaneSignals signals(int lanes, int frames, uint64_t seed, float lo, float hi) {
  LaneSignals s(lanes, std::vector<float>(frames));
  for (int l = 0; l < lanes; ++l) {
    pmot::XorShift r(seed * 1000003ull + uint64_t(l) + 1);
    for (int i = 0; i < frames; ++i) s[l][i] = lo + (hi - lo) * (0.5f * (r.signed_unit() + 1.0f)) * 0.999f;
  }
  return s;
}

LaneSignals one_pole_reference(const LaneSignals& in, const LaneSignals& coef, const LaneSignals& gain) {
  LaneSignals out(in.size(), std::vector<float>(in[0].size()));
  for (size_t l = 0; l < in.size(); ++l) {
    float y = 0.0f;
    for (size_t i = 0; i < in[l].size(); ++i) out[l][i] = one_pole_step(y, in[l][i], coef[l][i], gain[l][i]);
  }
  return out;
}

struct Diff {
  long count = 0;
  int lane = -1, frame = -1;
};
Diff diff(const LaneSignals& a, const LaneSignals& b) {
  Diff d;
  if (a.size() != b.size()) return {1, -2, -2};
  for (size_t l = 0; l < a.size(); ++l) {
    if (a[l].size() != b[l].size()) return {1, int(l), -2};
    for (size_t i = 0; i < a[l].size(); ++i)
      if (!pmot::same(a[l][i], b[l][i])) {
        if (d.count++ == 0) d.lane = int(l), d.frame = int(i);
      }
  }
  return d;
}

template <class M>
RigResult run_one_pole(int lanes, int block, int frames, const LaneSignals& in, const LaneSignals& coef,
                       const LaneSignals& gain) {
  ModuleRig rig = ModuleRig::of<M>(RigConfig{.lanes = lanes, .block = block});
  rig.set_inlet(OnePoleInfo::kIn, in);
  rig.set_param(OnePoleInfo::kCoef, coef);
  rig.set_param(OnePoleInfo::kGain, gain);
  return rig.run(frames);
}

}

TEST_CASE("rig: scalar and SIMD one-pole are bit-identical to each other and to a plain loop") {
  constexpr int kFrames = 4096;
  for (int lanes : kLaneCounts) {
    const LaneSignals in = signals(lanes, kFrames, 11, -1.0f, 1.0f);
    const LaneSignals coef = signals(lanes, kFrames, 22, 0.01f, 1.0f);
    const LaneSignals gain = signals(lanes, kFrames, 33, 0.0f, 2.0f);
    const LaneSignals ref = one_pole_reference(in, coef, gain);
    for (int block : kBlocks) {
      CAPTURE(lanes);
      CAPTURE(block);
      const RigResult s = run_one_pole<OnePoleScalar>(lanes, block, kFrames, in, coef, gain);
      const RigResult v = run_one_pole<OnePoleSimd>(lanes, block, kFrames, in, coef, gain);
      REQUIRE(s.lanes == lanes);
      REQUIRE(s.frames == kFrames);
      REQUIRE(s.outlets.size() == 1);
      REQUIRE(v.outlets.size() == 1);
      const Diff ds = diff(s.outlets[0], ref), dv = diff(v.outlets[0], ref), dsv = diff(s.outlets[0], v.outlets[0]);
      CAPTURE(ds.lane);
      CAPTURE(ds.frame);
      CAPTURE(dv.lane);
      CAPTURE(dv.frame);
      CHECK(ds.count == 0);
      CHECK(dv.count == 0);
      CHECK(dsv.count == 0);
    }
  }
}

TEST_CASE("rig: run() starts from reset, so two runs give the same output") {
  const int lanes = 5, frames = 1024;
  const LaneSignals in = signals(lanes, frames, 1, -1.0f, 1.0f);
  for (int block : {1, 16, 64}) {
    ModuleRig s = ModuleRig::of<OnePoleScalar>(RigConfig{.lanes = lanes, .block = block});
    ModuleRig v = ModuleRig::of<OnePoleSimd>(RigConfig{.lanes = lanes, .block = block});
    s.set_inlet(OnePoleInfo::kIn, in);
    v.set_inlet(OnePoleInfo::kIn, in);
    const RigResult s1 = s.run(frames), s2 = s.run(frames);
    const RigResult v1 = v.run(frames), v2 = v.run(frames);
    CHECK(diff(s1.outlets[0], s2.outlets[0]).count == 0);
    CHECK(diff(v1.outlets[0], v2.outlets[0]).count == 0);
    const LaneSignals ref = one_pole_reference(in, LaneSignals(lanes, std::vector<float>(frames, 0.5f)),
                                               LaneSignals(lanes, std::vector<float>(frames, 1.0f)));
    CHECK(diff(s1.outlets[0], ref).count == 0);
    CHECK(diff(v1.outlets[0], ref).count == 0);
  }
}

namespace {
constexpr int kProbeBlock = 8, kProbeBlocks = 10, kProbeFrames = kProbeBlock * kProbeBlocks;
LaneSignals probe_param() {
  LaneSignals p(5, std::vector<float>(kProbeFrames));
  for (int i = 0; i < kProbeFrames; ++i) {
    const int b = i / kProbeBlock, k = i % kProbeBlock;
    p[0][i] = 2.0f;
    p[1][i] = b < 3 ? 2.0f : 5.0f;
    p[2][i] = b < 5 ? 2.0f : b == 5 ? 2.0f + 5.0f * float(k + 1) / float(kProbeBlock) : 7.0f;
    p[3][i] = 4.0f;
    p[4][i] = 6.0f;
  }
  return p;
}
bool scalar_steady(int lane, int block) {
  if (block == 0) return false;
  if (lane == 1 && block == 3) return false;
  if (lane == 2 && block == 5) return false;
  return true;
}
bool simd_steady(int lane, int block) {
  if (block == 0) return false;
  if (lane < 4 && (block == 3 || block == 5)) return false;
  return true;
}

template <class M>
void check_io_probe(bool simd) {
  const LaneSignals p = probe_param();
  const LaneSignals a = signals(5, kProbeFrames, 5, -1.0f, 1.0f);
  ModuleRig rig = ModuleRig::of<M>(RigConfig{.lanes = 5, .block = kProbeBlock, .sample_rate = 44100.0f});
  rig.set_inlet(IoProbeInfo::kA, a);
  rig.set_param(IoProbeInfo::kP, p);
  const RigResult r = rig.run(kProbeFrames);
  REQUIRE(r.outlets.size() == 7);
  for (int l = 0; l < 5; ++l)
    for (int i = 0; i < kProbeFrames; ++i) {
      const int b = i / kProbeBlock;
      CAPTURE(l);
      CAPTURE(i);
      REQUIRE(r.outlets[IoProbeInfo::kAConnected][l][i] == 1.0f);
      REQUIRE(r.outlets[IoProbeInfo::kBConnected][l][i] == 0.0f);
      REQUIRE(pmot::bits(r.outlets[IoProbeInfo::kBCopy][l][i]) == 0u);
      REQUIRE(r.outlets[IoProbeInfo::kValue][l][i] == p[l][b * kProbeBlock + kProbeBlock - 1]);
      REQUIRE(r.outlets[IoProbeInfo::kSteady][l][i] == ((simd ? simd_steady(l, b) : scalar_steady(l, b)) ? 1.0f : 0.0f));
      REQUIRE(r.outlets[IoProbeInfo::kRate][l][i] == 44100.0f);
      REQUIRE(r.outlets[IoProbeInfo::kMaxFrames][l][i] == float(kProbeBlock));
    }

  ModuleRig d = ModuleRig::of<M>(RigConfig{.lanes = 3, .block = 4});
  const RigResult rd = d.run(32);
  for (int l = 0; l < 3; ++l)
    for (int i = 0; i < 32; ++i) {
      CAPTURE(l);
      CAPTURE(i);
      REQUIRE(rd.outlets[IoProbeInfo::kAConnected][l][i] == 0.0f);
      REQUIRE(rd.outlets[IoProbeInfo::kValue][l][i] == 3.0f);
      REQUIRE(rd.outlets[IoProbeInfo::kSteady][l][i] == (i < 4 ? 0.0f : 1.0f));
    }
}
}

TEST_CASE("rig: connected, uncabled Inlet, value, steady and Setup (scalar form)") {
  check_io_probe<IoProbeScalar>(false);
}

TEST_CASE("rig: connected, uncabled Inlet, value, steady and Setup (SIMD form)") {
  check_io_probe<IoProbeSimd>(true);
}

TEST_CASE("rig: rng() gives Lane l the generator Rng(seed, module_id, l) in both forms") {
  const int lanes = 5, frames = 256;
  for (int block : {1, 16, 64}) {
    const RigConfig cfg{.lanes = lanes, .block = block, .seed = 42, .module_id = 7};
    ModuleRig s = ModuleRig::of<NoiseScalar>(cfg);
    ModuleRig v = ModuleRig::of<NoiseSimd>(cfg);
    const RigResult rs = s.run(frames), rv = v.run(frames);
    for (int l = 0; l < lanes; ++l) {
      pmo::Rng ref(42, 7, uint32_t(l));
      for (int i = 0; i < frames; ++i) {
        const float want = ref.uniform();
        CAPTURE(block);
        CAPTURE(l);
        CAPTURE(i);
        REQUIRE(pmot::bits(rs.outlets[0][l][i]) == pmot::bits(want));
        REQUIRE(pmot::bits(rv.outlets[0][l][i]) == pmot::bits(want));
      }
    }
    CHECK(diff(s.run(frames).outlets[0], rs.outlets[0]).count == 0);
    CHECK(diff(v.run(frames).outlets[0], rv.outlets[0]).count == 0);
  }
}

TEST_CASE("rig: a Module's data is read by load() and seen through io.data<Data>()") {
  const int lanes = 3, frames = 64;
  const LaneSignals in = signals(lanes, frames, 9, -1.0f, 1.0f);
  auto check = [&](ModuleRig& rig, float gain) {
    rig.set_inlet(DataGainInfo::kIn, in);
    const RigResult r = rig.run(frames);
    for (int l = 0; l < lanes; ++l)
      for (int i = 0; i < frames; ++i) REQUIRE(pmot::bits(r.outlets[0][l][i]) == pmot::bits(in[l][i] * gain));
  };
  ModuleRig s0 = ModuleRig::of<DataGainScalar>(RigConfig{.lanes = lanes, .block = 16});
  ModuleRig v0 = ModuleRig::of<DataGainSimd>(RigConfig{.lanes = lanes, .block = 16});
  check(s0, 1.0f);
  check(v0, 1.0f);
  ModuleRig s1 = ModuleRig::of<DataGainScalar>(RigConfig{.lanes = lanes, .block = 16});
  ModuleRig v1 = ModuleRig::of<DataGainSimd>(RigConfig{.lanes = lanes, .block = 16});
  s1.set_data(R"({"gain": 0.25})");
  v1.set_data(R"({"gain": 0.25})");
  check(s1, 0.25f);
  check(v1, 0.25f);
}

TEST_CASE("rig: max_silent_frames defaults to 0 and reports the Module's own value") {
  CHECK(ModuleRig::of<OnePoleScalar>(RigConfig{.lanes = 3}).max_silent_frames() == 0);
  CHECK(ModuleRig::of<OnePoleSimd>(RigConfig{.lanes = 3}).max_silent_frames() == 0);
  CHECK(ModuleRig::of<Tail>(RigConfig{.lanes = 3}).max_silent_frames() == 480);
}

namespace {
uint32_t u32(const std::vector<uint8_t>& b, size_t at) {
  return uint32_t(b[at]) | uint32_t(b[at + 1]) << 8 | uint32_t(b[at + 2]) << 16 | uint32_t(b[at + 3]) << 24;
}
uint16_t u16(const std::vector<uint8_t>& b, size_t at) { return uint16_t(b[at] | b[at + 1] << 8); }
}

TEST_CASE("rig: write_wav writes one Outlet as 32-bit float, one channel per Lane") {
  const int lanes = 3, frames = 480;
  const LaneSignals in = signals(lanes, frames, 77, -1.0f, 1.0f);
  ModuleRig rig = ModuleRig::of<OnePoleSimd>(RigConfig{.lanes = lanes, .block = 16, .sample_rate = 48000.0f});
  rig.set_inlet(OnePoleInfo::kIn, in);
  const RigResult r = rig.run(frames);
  const std::filesystem::path path = std::filesystem::temp_directory_path() / "pmo_t9_rig_test.wav";
  std::filesystem::remove(path);
  REQUIRE(r.write_wav(path.string(), OnePoleInfo::kOut));

  {
    std::ifstream f(path, std::ios::binary);
    REQUIRE(f);
    const std::vector<uint8_t> b((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    REQUIRE(b.size() > 44);
    CHECK(std::memcmp(&b[0], "RIFF", 4) == 0);
    CHECK(std::memcmp(&b[8], "WAVE", 4) == 0);
    CHECK(u32(b, 4) == b.size() - 8);
    size_t at = 12, data_at = 0, data_size = 0;
    bool fmt_ok = false;
    while (at + 8 <= b.size()) {
      const uint32_t size = u32(b, at + 4);
      if (std::memcmp(&b[at], "fmt ", 4) == 0) {
        const uint16_t tag = u16(b, at + 8);
        CHECK((tag == 3 || tag == 0xFFFE));
        CHECK(u16(b, at + 10) == lanes);
        CHECK(u32(b, at + 12) == 48000u);
        CHECK(u32(b, at + 16) == 48000u * 4u * lanes);
        CHECK(u16(b, at + 20) == 4 * lanes);
        CHECK(u16(b, at + 22) == 32);
        if (tag == 0xFFFE) CHECK(u16(b, at + 32) == 3);
        fmt_ok = true;
      } else if (std::memcmp(&b[at], "data", 4) == 0) {
        data_at = at + 8;
        data_size = size;
      }
      at += 8 + size + (size & 1);
    }
    REQUIRE(fmt_ok);
    REQUIRE(data_at != 0);
    REQUIRE(data_size == size_t(frames) * lanes * 4);
    REQUIRE(data_at + data_size <= b.size());
    for (int i = 0; i < frames; ++i)
      for (int l = 0; l < lanes; ++l) {
        CAPTURE(i);
        CAPTURE(l);
        REQUIRE(u32(b, data_at + (size_t(i) * lanes + l) * 4) == pmot::bits(r.outlets[0][l][i]));
      }
  }
  std::filesystem::remove(path);
}

TEST_CASE("rig: bench() reports a positive time per Lane per second of audio") {
  ModuleRig rig = ModuleRig::of<OnePoleScalar>(RigConfig{.lanes = 4, .block = 16, .sample_rate = 48000.0f});
  const double ns = rig.bench(0.1);
  CHECK(std::isfinite(ns));
  CHECK(ns > 0.0);
  CHECK(ns < 1e9);
}
