// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/analyze/wav.h>
#include <pmo/testing/module_rig.h>

#include <cmath>
#include <string>
#include <vector>

#include "reverb/reverb.h"

using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;

namespace {

LaneSignals impulse(int frames) {
  LaneSignals s(1, std::vector<float>(size_t(frames), 0.0f));
  s[0][0] = 1.0f;
  return s;
}

LaneSignals pluck(int frames) {
  LaneSignals s(1, std::vector<float>(size_t(frames), 0.0f));
  const double notes[] = {220.0, 330.0, 440.0, 554.37, 659.25};
  for (size_t n = 0; n < 5; ++n) {
    const size_t start = n * 24000;
    for (size_t i = start; i < s[0].size() && i - start < 22000; ++i) {
      const double t = double(i - start) / 48000.0;
      double v = 0.0;
      for (int h = 1; h <= 6; ++h)
        v += std::exp(-3.0 * double(h) * t) * std::sin(2.0 * 3.141592653589793 * notes[n] * double(h) * t) / double(h);
      s[0][i] += float(0.5 * v);
    }
  }
  return s;
}

bool write_stereo(const std::string& dir, const std::string& name, const RigResult& r,
                  pmo::analyze::WavFormat fmt = pmo::analyze::WavFormat::Float32) {
  pmo::analyze::Audio audio;
  audio.sample_rate = r.sample_rate;
  audio.channels = {r.outlets[size_t(pmo::reverb::Reverb::kOutL)][0], r.outlets[size_t(pmo::reverb::Reverb::kOutR)][0]};
  std::string err;
  return pmo::analyze::write_wav(dir + "/" + name, audio, fmt, &err);
}

ModuleRig make_rig(int frames) {
  return ModuleRig::of<pmo::reverb::ReverbScalar>(
      RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f, .seed = 19});
}

void put_params(ModuleRig& rig, int frames, float model, float decay, float damping) {
  auto put = [&](int p, float v) {
    rig.set_param(p, LaneSignals(1, std::vector<float>(size_t(frames), v)));
  };
  put(pmo::reverb::Reverb::kModel, model);
  put(pmo::reverb::Reverb::kSize, 0.5f);
  put(pmo::reverb::Reverb::kDecay, decay);
  put(pmo::reverb::Reverb::kDiffusion, 1.0f);
  put(pmo::reverb::Reverb::kBuildup, 1.0f);
  put(pmo::reverb::Reverb::kDamping, damping);
  put(pmo::reverb::Reverb::kModulation, 0.0f);
  put(pmo::reverb::Reverb::kPredelay, 0.0f);
  put(pmo::reverb::Reverb::kWidth, 1.0f);
  put(pmo::reverb::Reverb::kMix, 1.0f);
}

bool render_case(const std::string& dir, const std::string& name, float decay, float size, float damping,
                 float model, const LaneSignals& input, int frames,
                 pmo::analyze::WavFormat fmt = pmo::analyze::WavFormat::Float32) {
  ModuleRig rig = make_rig(frames);
  rig.set_inlet(pmo::reverb::Reverb::kInL, input);
  rig.set_inlet(pmo::reverb::Reverb::kInR, input);
  put_params(rig, frames, model, decay, damping);
  if (size != 0.5f)
    rig.set_param(pmo::reverb::Reverb::kSize, LaneSignals(1, std::vector<float>(size_t(frames), size)));
  return write_stereo(dir, name, rig.run(frames), fmt);
}

bool render_size_sweep(const std::string& dir) {
  constexpr int kFrames = 8 * 48000;
  LaneSignals size_sig(1, std::vector<float>(size_t(kFrames)));
  for (int i = 0; i < kFrames; ++i)
    size_sig[0][size_t(i)] = i < 2 * 48000 ? 0.0f : (i < 4 * 48000 ? 1.0f : 0.0f);
  ModuleRig rig = make_rig(kFrames);
  const LaneSignals in = impulse(kFrames);
  rig.set_inlet(pmo::reverb::Reverb::kInL, in);
  rig.set_inlet(pmo::reverb::Reverb::kInR, in);
  put_params(rig, kFrames, 1.0f, 10.0f, 0.0f);
  rig.set_param(pmo::reverb::Reverb::kSize, size_sig);
  return write_stereo(dir, "vast_size_sweep.wav", rig.run(kFrames));
}

}

int main(int argc, char** argv) {
  if (argc != 2 && argc != 3) return 2;
  const std::string dir = argv[1];
  const std::string part = argc == 3 ? argv[2] : "all";
  bool ok = true;
  if (part == "vast") {
    ok = render_case(dir, "vast_impulse_decay5.wav", 5.0f, 0.5f, 0.0f, 1.0f, impulse(10 * 48000), 10 * 48000) && ok;
    ok = render_case(dir, "vast_impulse_decay30.wav", 30.0f, 0.5f, 0.0f, 1.0f, impulse(45 * 48000), 45 * 48000,
                     pmo::analyze::WavFormat::Pcm16) && ok;
    ok = render_case(dir, "vast_impulse_decay60.wav", 60.0f, 0.5f, 0.0f, 1.0f, impulse(75 * 48000), 75 * 48000,
                     pmo::analyze::WavFormat::Pcm16) && ok;
    ok = render_case(dir, "vast_pluck.wav", 5.0f, 0.5f, 0.2f, 1.0f, pluck(10 * 48000), 10 * 48000) && ok;
    ok = render_size_sweep(dir) && ok;
    return ok ? 0 : 1;
  }
  ok = render_case(dir, "space_impulse_decay0p5.wav", 0.5f, 0.5f, 0.0f, 0.0f, impulse(3 * 48000), 3 * 48000) && ok;
  ok = render_case(dir, "space_impulse_decay2.wav", 2.0f, 0.5f, 0.0f, 0.0f, impulse(6 * 48000), 6 * 48000) && ok;
  ok = render_case(dir, "space_impulse_decay10.wav", 10.0f, 0.5f, 0.0f, 0.0f, impulse(18 * 48000), 18 * 48000) && ok;
  ok = render_case(dir, "space_impulse_size_min.wav", 2.0f, 0.0f, 0.0f, 0.0f, impulse(6 * 48000), 6 * 48000) && ok;
  ok = render_case(dir, "space_impulse_size_max.wav", 2.0f, 1.0f, 0.0f, 0.0f, impulse(6 * 48000), 6 * 48000) && ok;
  ok = render_case(dir, "space_impulse_damping_min.wav", 2.0f, 0.5f, 0.0f, 0.0f, impulse(6 * 48000), 6 * 48000) && ok;
  ok = render_case(dir, "space_impulse_damping_max.wav", 2.0f, 0.5f, 1.0f, 0.0f, impulse(6 * 48000), 6 * 48000) && ok;
  ok = render_case(dir, "space_pluck.wav", 2.0f, 0.5f, 0.2f, 0.0f, pluck(6 * 48000), 6 * 48000) && ok;
  if (part == "all") {
    ok = render_case(dir, "vast_impulse_decay5.wav", 5.0f, 0.5f, 0.0f, 1.0f, impulse(10 * 48000), 10 * 48000) && ok;
    ok = render_case(dir, "vast_impulse_decay30.wav", 30.0f, 0.5f, 0.0f, 1.0f, impulse(45 * 48000), 45 * 48000,
                     pmo::analyze::WavFormat::Pcm16) && ok;
    ok = render_case(dir, "vast_impulse_decay60.wav", 60.0f, 0.5f, 0.0f, 1.0f, impulse(75 * 48000), 75 * 48000,
                     pmo::analyze::WavFormat::Pcm16) && ok;
    ok = render_case(dir, "vast_pluck.wav", 5.0f, 0.5f, 0.2f, 1.0f, pluck(10 * 48000), 10 * 48000) && ok;
    ok = render_size_sweep(dir) && ok;
  }
  return ok ? 0 : 1;
}
