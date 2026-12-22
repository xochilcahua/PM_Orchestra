// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/analyze/measure.h>
#include <pmo/testing/module_rig.h>

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "wavetable/wavetable.h"

using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;

namespace {

constexpr double kPi = 3.141592653589793;

std::vector<float> sine_frame() {
  std::vector<float> f(2048);
  for (int i = 0; i < 2048; ++i) f[size_t(i)] = float(std::sin(2.0 * kPi * i / 2048.0));
  return f;
}

std::vector<float> saw_frame() {
  std::vector<float> f(2048, 0.0f);
  for (int k = 1; k <= 1024; ++k)
    for (int i = 0; i < 2048; ++i)
      f[size_t(i)] =
          float(double(f[size_t(i)]) - (2.0 / kPi) * std::sin(2.0 * kPi * k * i / 2048.0) / k);
  return f;
}

std::string num_text(double v) {
  char buf[32];
  std::snprintf(buf, sizeof(buf), "%.9g", v);
  return buf;
}

std::string frames_json(const std::vector<std::vector<float>>& frames) {
  std::string out = "{\"frames\":[";
  for (size_t fi = 0; fi < frames.size(); ++fi) {
    if (fi) out += ",";
    out += "[";
    for (size_t i = 0; i < frames[fi].size(); ++i) {
      if (i) out += ",";
      out += num_text(double(frames[fi][i]));
    }
    out += "]";
  }
  out += "]}";
  return out;
}

double note_of_hz(double hz) { return 69.0 + 12.0 * std::log2(hz / 440.0); }

pmo::testing::RigResult render_case(const std::string& data, int frames, float coarse,
                                    float warp_model, float warp_amount, float quality,
                                    float unison, float detune,
                                    const LaneSignals* frame_sig = nullptr,
                                    const LaneSignals* pitch_sig = nullptr,
                                    const LaneSignals* fm_sig = nullptr) {
  using pmo::wavetable::Wavetable;
  ModuleRig rig = ModuleRig::of<Wavetable>(
      RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f, .seed = 19});
  rig.set_data(data);
  auto lanes = [&](float v) { return LaneSignals(1, std::vector<float>(size_t(frames), v)); };
  if (frame_sig)
    rig.set_param(Wavetable::kFrame, *frame_sig);
  else
    rig.set_param(Wavetable::kFrame, lanes(0.0f));
  rig.set_param(Wavetable::kWarpModel, lanes(warp_model));
  rig.set_param(Wavetable::kWarpAmount, lanes(warp_amount));
  rig.set_param(Wavetable::kQuality, lanes(quality));
  rig.set_param(Wavetable::kCoarse, lanes(coarse));
  rig.set_param(Wavetable::kFine, lanes(0.0f));
  rig.set_param(Wavetable::kUnison, lanes(unison));
  rig.set_param(Wavetable::kDetune, lanes(detune));
  if (pitch_sig) rig.set_inlet(Wavetable::kPitch, *pitch_sig);
  if (fm_sig) rig.set_inlet(Wavetable::kFm, *fm_sig);
  return rig.run(frames);
}

bool write_case(const std::string& dir, const std::string& name, const std::string& data, int frames,
                float coarse, float warp_model, float warp_amount, float quality, float unison,
                float detune, const LaneSignals* frame_sig = nullptr,
                const LaneSignals* pitch_sig = nullptr, const LaneSignals* fm_sig = nullptr) {
  using pmo::wavetable::Wavetable;
  return render_case(data, frames, coarse, warp_model, warp_amount, quality, unison, detune,
                     frame_sig, pitch_sig, fm_sig)
      .write_wav(dir + "/" + name, Wavetable::kOut);
}

bool print_alias(const char* name, const std::string& data, int frames, double hz, float warp_model,
                 float warp_amount, float quality, const LaneSignals* fm_sig = nullptr) {
  using pmo::wavetable::Wavetable;
  const auto r = render_case(data, frames, float(note_of_hz(hz)), warp_model, warp_amount, quality,
                             1.0f, 0.0f, nullptr, nullptr, fm_sig);
  const double a =
      pmo::analyze::alias_level_db(r.outlets[size_t(Wavetable::kOut)][0], 48000.0, hz);
  std::printf("%s f0=%.3f alias_db=%.3f\n", name, hz, a);
  return std::isfinite(a);
}

}

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  const std::string dir = argv[1];
  const std::string saw = frames_json({saw_frame()});
  const std::string sine = frames_json({sine_frame()});
  bool ok = true;
  std::printf("alias measurements (pmo-analyze definition)\n");
  {
    const double freqs[3] = {2003.0, 5003.0, 10003.0};
    for (int i = 0; i < 3; ++i) {
      char name_c[64];
      char name_r[64];
      std::snprintf(name_c, sizeof(name_c), "steady_%d_clean", int(freqs[i]));
      std::snprintf(name_r, sizeof(name_r), "steady_%d_raw", int(freqs[i]));
      ok = print_alias(name_c, saw, 48000, freqs[i], 0.0f, 0.0f, 0.0f) && ok;
      ok = print_alias(name_r, saw, 48000, freqs[i], 0.0f, 0.0f, 1.0f) && ok;
    }
  }
  {
    constexpr int frames = 96000;
    LaneSignals pitch(1, std::vector<float>(size_t(frames)));
    for (int i = 0; i < frames; ++i) {
      const double hz =
          20.0 * std::pow(12000.0 / 20.0, double(i) / double(frames - 1));
      pitch[0][size_t(i)] = float(note_of_hz(hz));
    }
    ok = write_case(dir, "pitch_sweep_clean.wav", saw, frames, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f,
                    nullptr, &pitch) &&
         ok;
    ok = write_case(dir, "pitch_sweep_raw.wav", saw, frames, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 0.0f,
                    nullptr, &pitch) &&
         ok;
  }
  {
    constexpr int frames = 48000;
    LaneSignals fm(1, std::vector<float>(size_t(frames)));
    for (int i = 0; i < frames; ++i)
      fm[0][size_t(i)] =
          float(0.5 * std::sin(2.0 * kPi * 1997.0 * double(i) / 48000.0));
    ok = write_case(dir, "fm_clean.wav", saw, frames, float(note_of_hz(1997.0)), 0.0f, 0.0f,
                    0.0f, 1.0f, 0.0f, nullptr, nullptr, &fm) &&
         ok;
    ok = write_case(dir, "fm_raw.wav", saw, frames, float(note_of_hz(1997.0)), 0.0f, 0.0f,
                    1.0f, 1.0f, 0.0f, nullptr, nullptr, &fm) &&
         ok;
    ok = print_alias("fm_clean", saw, frames, 1997.0, 0.0f, 0.0f, 0.0f, &fm) && ok;
    ok = print_alias("fm_raw", saw, frames, 1997.0, 0.0f, 0.0f, 1.0f, &fm) && ok;
  }
  {
    constexpr int frames = 96000;
    const auto frameset = pmo::wavetable::generated_frames(pmo::wavetable::kSineToSaw);
    LaneSignals frame_sig(1, std::vector<float>(size_t(frames)));
    for (int i = 0; i < frames; ++i)
      frame_sig[0][size_t(i)] =
          float(double(frameset.size() - 1) * double(i) / double(frames - 1));
    ok = write_case(dir, "frame_sweep.wav", frames_json(frameset), frames,
                    float(note_of_hz(220.0)), 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, &frame_sig) &&
         ok;
  }
  const char* warp_names[6] = {"none", "bend", "squeeze", "quantize", "sync", "pulse_width"};
  for (int model = 0; model < 6; ++model) {
    ok = write_case(dir, std::string("warp_") + warp_names[model] + ".wav", saw, 48000,
                    float(note_of_hz(1003.0)), float(model), model == 0 ? 0.0f : 1.0f, 0.0f,
                    1.0f, 0.0f) &&
         ok;
    const std::string alias_name = std::string("warp_") + warp_names[model];
    ok = print_alias(alias_name.c_str(), saw, 48000, 1003.0, float(model),
                     model == 0 ? 0.0f : 1.0f, 0.0f) &&
         ok;
  }
  ok = write_case(dir, "unison7.wav", sine, 96000, float(note_of_hz(440.0)), 0.0f, 0.0f, 0.0f,
                  7.0f, 20.0f) &&
       ok;
  return ok ? 0 : 1;
}
