// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/testing/module_rig.h>

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "analog_filter/analog_filter.h"

using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;

namespace {

struct XorShift {
  uint64_t s;
  uint32_t next() {
    s ^= s << 13;
    s ^= s >> 7;
    s ^= s << 17;
    return uint32_t(s >> 32);
  }
};

bool write_case(const std::string& dir, const std::string& name, int model, bool noise_input,
                bool selfosc, float drive) {
  constexpr int kFrames = 480000;
  constexpr float kSr = 48000.0f;
  LaneSignals in(1, std::vector<float>(size_t(kFrames), 0.0f));
  LaneSignals cutoff(1, std::vector<float>(size_t(kFrames)));
  if (selfosc) {
    in[0][0] = 1.0f;
    for (int i = 0; i < kFrames; ++i) cutoff[0][size_t(i)] = 69.0f;
  } else if (noise_input) {
    XorShift rng{0x243f6a8885a308d3ull};
    for (int i = 0; i < kFrames; ++i) {
      in[0][size_t(i)] = float(int(rng.next() % 2000001u) - 1000000) * 1.0e-6f;
      const double u = double(i) / double(kFrames);
      const double sweep = (u < 0.5) ? (2.0 * u) : (2.0 - 2.0 * u);
      cutoff[0][size_t(i)] = float(33.0 + sweep * (105.0 - 33.0));
    }
  } else {
    double phase = 0.0;
    for (int i = 0; i < kFrames; ++i) {
      phase += 110.0 / double(kSr);
      if (phase >= 1.0) phase -= 1.0;
      in[0][size_t(i)] = float(2.0 * phase - 1.0);
      const double u = double(i) / double(kFrames);
      const double sweep = (u < 0.5) ? (2.0 * u) : (2.0 - 2.0 * u);
      cutoff[0][size_t(i)] = float(39.0 + sweep * (99.0 - 39.0));
    }
  }
  ModuleRig rig = ModuleRig::of<pmo::analog_filter::AnalogFilter>(
      RigConfig{.lanes = 1, .block = 16, .sample_rate = kSr, .seed = 37});
  rig.set_inlet(pmo::analog_filter::AnalogFilter::kIn, in);
  rig.set_param(pmo::analog_filter::AnalogFilter::kModel,
                LaneSignals(1, std::vector<float>(size_t(kFrames), float(model))));
  rig.set_param(pmo::analog_filter::AnalogFilter::kCutoff, cutoff);
  rig.set_param(pmo::analog_filter::AnalogFilter::kResonance,
                LaneSignals(1, std::vector<float>(size_t(kFrames), selfosc ? 1.0f : 0.9f)));
  rig.set_param(pmo::analog_filter::AnalogFilter::kDrive,
                LaneSignals(1, std::vector<float>(size_t(kFrames), drive)));
  return rig.run(kFrames).write_wav(dir + "/" + name, pmo::analog_filter::AnalogFilter::kOut);
}

}

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  const std::string dir = argv[1];
  bool ok = true;
  const struct {
    const char* tag;
    int model;
  } models[] = {{"transistor", 0}, {"diode", 1}, {"sallen_key", 2}};
  for (const auto& m : models) {
    const std::string base = std::string("analog_") + m.tag;
    ok = write_case(dir, base + "_saw_sweep.wav", m.model, false, false, 0.3f) && ok;
    ok = write_case(dir, base + "_noise_sweep.wav", m.model, true, false, 0.3f) && ok;
    ok = write_case(dir, base + "_selfosc440.wav", m.model, false, true, 0.0f) && ok;
    ok = write_case(dir, base + "_maxdrive.wav", m.model, true, false, 1.0f) && ok;
  }
  return ok ? 0 : 1;
}
