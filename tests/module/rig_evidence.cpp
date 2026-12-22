// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/testing/module_rig.h>

#include <cstdio>
#include <string>
#include <vector>

#include "module/t9_modules.h"
#include "support/bits.h"

using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;

namespace {
constexpr int kRate = 48000;

template <class M>
ModuleRig make_rig(int lanes) {
  LaneSignals in(lanes, std::vector<float>(kRate)), coef = in;
  for (int l = 0; l < lanes; ++l) {
    pmot::XorShift r(uint64_t(l) + 1);
    for (int i = 0; i < kRate; ++i) {
      in[l][i] = 0.5f * r.signed_unit();
      coef[l][i] = (1.0f - 0.95f * float(i) / float(kRate)) / float(1 + l % 4);
    }
  }
  ModuleRig rig = ModuleRig::of<M>(RigConfig{.lanes = lanes, .block = 16, .sample_rate = float(kRate)});
  rig.set_inlet(t9::OnePoleInfo::kIn, in);
  rig.set_param(t9::OnePoleInfo::kCoef, coef);
  return rig;
}

template <class M>
bool bench(const char* name) {
  const double ns = make_rig<M>(16).bench(1.0);
  std::printf("%s: %.1f ns per Lane per second of audio (48000 Hz, block 16, 16 Lanes)\n", name, ns);
  return ns > 0.0;
}
}

int main(int argc, char** argv) {
  if (argc != 2) {
    std::fprintf(stderr, "usage: t9_rig_evidence <output dir>\n");
    return 2;
  }
  const std::string wav = std::string(argv[1]) + "/one_pole.wav";
  if (!make_rig<t9::OnePoleSimd>(4).run(kRate).write_wav(wav, t9::OnePoleInfo::kOut)) {
    std::fprintf(stderr, "cannot write %s\n", wav.c_str());
    return 1;
  }
  const bool ok_scalar = bench<t9::OnePoleScalar>("one-pole, scalar form");
  const bool ok_simd = bench<t9::OnePoleSimd>("one-pole, SIMD form");
  return ok_scalar && ok_simd ? 0 : 1;
}
