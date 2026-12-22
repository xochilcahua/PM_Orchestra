// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/testing/module_rig.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "filter/filter.h"

using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;

namespace {

constexpr double kPi = 3.14159265358979323846;

struct XorShift {
  uint64_t s;
  uint32_t next() {
    s ^= s << 13;
    s ^= s >> 7;
    s ^= s << 17;
    return uint32_t(s >> 32);
  }
};

bool write_sweep(const std::string& dir, const std::string& name, int response, bool slope24,
                 float resonance) {
  constexpr int kFrames = 480000;
  constexpr float kSr = 48000.0f;
  LaneSignals in(1, std::vector<float>(size_t(kFrames)));
  LaneSignals cutoff(1, std::vector<float>(size_t(kFrames)));
  XorShift rng{0x123456789abcdef0ull};
  for (int i = 0; i < kFrames; ++i) {
    in[0][size_t(i)] = float(int(rng.next() % 2000001u) - 1000000) * 1.0e-6f;
    const double u = double(i) / double(kFrames);
    const double sweep = (u < 0.5) ? (2.0 * u) : (2.0 - 2.0 * u);
    cutoff[0][size_t(i)] = float(21.0 + sweep * (103.0 - 21.0));
  }
  ModuleRig rig = ModuleRig::of<pmo::filter::Filter>(
      RigConfig{.lanes = 1, .block = 16, .sample_rate = kSr, .seed = 19});
  rig.set_inlet(pmo::filter::Filter::kIn, in);
  rig.set_param(pmo::filter::Filter::kResponse,
                LaneSignals(1, std::vector<float>(size_t(kFrames), float(response))));
  rig.set_param(pmo::filter::Filter::kSlope,
                LaneSignals(1, std::vector<float>(size_t(kFrames), slope24 ? 1.0f : 0.0f)));
  rig.set_param(pmo::filter::Filter::kCutoff, cutoff);
  rig.set_param(pmo::filter::Filter::kResonance,
                LaneSignals(1, std::vector<float>(size_t(kFrames), resonance)));
  rig.set_param(pmo::filter::Filter::kGain,
                LaneSignals(1, std::vector<float>(size_t(kFrames), 6.0f)));
  return rig.run(kFrames).write_wav(dir + "/" + name, pmo::filter::Filter::kOut);
}

double dtft_db(const std::vector<float>& h, double f, double fs) {
  const double w = 2.0 * kPi * f / fs;
  const double sre = std::cos(w), sim = -std::sin(w);
  double pre = 1.0, pim = 0.0, are = 0.0, aim = 0.0;
  for (size_t i = 0; i < h.size(); ++i) {
    are += double(h[i]) * pre;
    aim += double(h[i]) * pim;
    const double nre = pre * sre - pim * sim;
    pim = pre * sim + pim * sre;
    pre = nre;
    if ((i & 1023) == 1023) {
      const double m = std::sqrt(pre * pre + pim * pim);
      if (m > 0.0) {
        pre /= m;
        pim /= m;
      }
    }
  }
  const double mag = std::sqrt(are * are + aim * aim);
  return 20.0 * std::log10(std::max(mag, 1.0e-300));
}

bool write_magnitude(const std::string& dir) {
  constexpr int kFrames = 262144;
  constexpr float kSr = 48000.0f;
  const char* names[9] = {"lowpass", "highpass", "bandpass", "notch", "peak",
                          "allpass", "bell", "lowshelf", "highshelf"};
  std::FILE* fp = std::fopen((dir + "/filter_magnitude.txt").c_str(), "wb");
  if (!fp) return false;
  bool ok = true;
  for (int response = 0; response < 9 && ok; ++response) {
    for (bool slope24 : {false, true}) {
      LaneSignals in(1, std::vector<float>(size_t(kFrames), 0.0f));
      in[0][0] = 1.0f;
      ModuleRig rig = ModuleRig::of<pmo::filter::Filter>(
          RigConfig{.lanes = 1, .block = 16, .sample_rate = kSr, .seed = 19});
      rig.set_inlet(pmo::filter::Filter::kIn, in);
      auto param = [&](int p, float v) {
        rig.set_param(p, LaneSignals(1, std::vector<float>(size_t(kFrames), v)));
      };
      param(pmo::filter::Filter::kResponse, float(response));
      param(pmo::filter::Filter::kSlope, slope24 ? 1.0f : 0.0f);
      param(pmo::filter::Filter::kCutoff, 83.14f);
      param(pmo::filter::Filter::kResonance, 0.5f);
      param(pmo::filter::Filter::kGain, 9.0f);
      const pmo::testing::RigResult r = rig.run(kFrames);
      const int outlets[4] = {pmo::filter::Filter::kOut, pmo::filter::Filter::kLP,
                              pmo::filter::Filter::kBP, pmo::filter::Filter::kHP};
      const char* onames[4] = {"out", "lp", "bp", "hp"};
      for (int o = 0; o < 4; ++o) {
        const std::vector<float>& h = r.outlets[size_t(outlets[o])][0];
        for (double f = 20.0; f <= 20000.0; f *= 1.2589254117941673) {
          std::fprintf(fp, "%s slope%s %s %.1f %.4f\n", names[response], slope24 ? "24" : "12",
                       onames[o], f, dtft_db(h, f, kSr));
        }
      }
    }
  }
  ok = std::fclose(fp) == 0 && ok;
  return ok;
}

}

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  const std::string dir = argv[1];
  bool ok = true;
  const struct {
    const char* name;
    int response;
    bool slope24;
  } cases[] = {{"filter_lp12_sweep.wav", 0, false},
               {"filter_lp24_sweep.wav", 0, true},
               {"filter_hp12_sweep.wav", 1, false},
               {"filter_hp24_sweep.wav", 1, true},
               {"filter_bp12_sweep.wav", 2, false},
               {"filter_bp24_sweep.wav", 2, true},
               {"filter_notch12_sweep.wav", 3, false},
               {"filter_peak24_sweep.wav", 4, true},
               {"filter_allpass12_sweep.wav", 5, false},
               {"filter_bell12_sweep.wav", 6, false},
               {"filter_lowshelf24_sweep.wav", 7, true},
               {"filter_highshelf12_sweep.wav", 8, false}};
  for (const auto& c : cases) ok = write_sweep(dir, c.name, c.response, c.slope24, 0.7f) && ok;
  ok = write_magnitude(dir) && ok;
  return ok ? 0 : 1;
}
