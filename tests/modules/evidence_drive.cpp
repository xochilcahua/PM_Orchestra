// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/analyze/wav.h>
#include <pmo/testing/module_rig.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "drive/drive.h"

using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;

namespace {

constexpr double kPi = 3.141592653589793;
const double kFolderX[] = {-10.0, -2.0, -1.0919091909190919, -0.815881588158816, -0.5986598659865987,
                           -0.3598359835983597, -0.11981198119811971, 0.11981198119811971,
                           0.3598359835983597, 0.5986598659865987, 0.8158815881588157,
                           1.0919091909190919, 2.0, 10.0};
const double kFolderY[] = {1.0, 0.9, -0.679765619488133, 0.5309659972270625, -0.6255506631744251,
                           0.5991799179917987, -0.5990599059905986, 0.5990599059905986,
                           -0.5991799179917987, 0.6255506631744251, -0.5309659972270642,
                           0.679765619488133, -0.9, -1.0};

double naive_shape(int model, double x, double drive_db, double bias) {
  const double g = std::pow(10.0, drive_db / 20.0);
  const double u = (x + bias) * g;
  switch (model) {
    case 0: return std::tanh(u);
    case 1: return std::min(1.0, std::max(-1.0, u));
    case 2: return u >= 0.0 ? std::tanh(u) : std::tanh(1.8 * u);
    case 3: {
      const double c = std::min(10.0, std::max(-10.0, u));
      for (int i = 0; i < 13; ++i) {
        if (c >= kFolderX[i] && c < kFolderX[i + 1]) {
          const double t = (c - kFolderX[i]) / (kFolderX[i + 1] - kFolderX[i]);
          return kFolderY[i] + t * (kFolderY[i + 1] - kFolderY[i]);
        }
      }
      return kFolderY[13];
    }
    case 4: return std::sin(kPi * u / 2.0);
    case 5: return std::fabs(std::min(1.0, std::max(-1.0, u)));
    case 6: {
      const double steps = 128.0;
      return std::min(1.0, std::max(-1.0, std::round(u * steps) / steps));
    }
    default: return x;
  }
}

LaneSignals constant(int frames, float v) {
  return LaneSignals(1, std::vector<float>(size_t(frames), v));
}

bool write_naive(const std::string& path, int model, const std::vector<float>& in,
                 const std::vector<float>& drive, const std::vector<float>& bias) {
  std::vector<float> out(in.size());
  double held = 0.0;
  double counter = 0.0;
  for (size_t i = 0; i < in.size(); ++i) {
    double y = 0.0;
    if (model == 7) {
      const double g = std::pow(10.0, double(drive[i]) / 20.0);
      counter += 1.0;
      if (counter >= 8.0) {
        held = (double(in[i]) + double(bias[i])) * g;
        counter -= 8.0;
      }
      y = held;
    } else {
      y = naive_shape(model, double(in[i]), double(drive[i]), double(bias[i]));
    }
    out[i] = float(y);
  }
  pmo::analyze::Audio audio;
  audio.sample_rate = 48000.0;
  audio.channels = {out};
  return pmo::analyze::write_wav(path, audio, pmo::analyze::WavFormat::Float32);
}

bool write_shape(const std::string& dir, const char* name, int model, const std::vector<float>& in,
                 const std::vector<float>& drive, const std::vector<float>& bias) {
  const int frames = int(in.size());
  ModuleRig rig = ModuleRig::of<pmo::drive::Drive>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f});
  rig.set_inlet(pmo::drive::Drive::kIn, LaneSignals{in});
  rig.set_param(pmo::drive::Drive::kModel, constant(frames, float(model)));
  rig.set_param(pmo::drive::Drive::kDrive, LaneSignals{drive});
  rig.set_param(pmo::drive::Drive::kBias, LaneSignals{bias});
  rig.set_param(pmo::drive::Drive::kCrush, constant(frames, 8.0f));
  rig.set_param(pmo::drive::Drive::kLevel, constant(frames, 1.0f));
  if (!rig.run(frames).write_wav(dir + "/drive_" + name + ".wav", pmo::drive::Drive::kOut)) return false;
  return write_naive(dir + "/drive_" + name + "_naive.wav", model, in, drive, bias);
}

}

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  const std::string dir = argv[1];
  constexpr int kFrames = 96000;
  std::vector<float> in;
  std::vector<float> drive;
  std::vector<float> zero(size_t(kFrames), 0.0f);
  std::vector<float> bias_sweep;
  in.resize(size_t(kFrames));
  drive.resize(size_t(kFrames));
  bias_sweep.resize(size_t(kFrames));
  for (int i = 0; i < kFrames; ++i) {
    in[size_t(i)] = float(0.8 * std::sin(2.0 * kPi * 220.0 * double(i) / 48000.0));
    drive[size_t(i)] = float(-24.0 + 48.0 * double(i) / double(kFrames - 1));
    bias_sweep[size_t(i)] = float(-1.0 + 2.0 * double(i) / double(kFrames - 1));
  }
  struct Named { const char* name; int model; };
  const Named shapes[] = {{"soft", 0},       {"hard", 1},        {"asymmetric", 2}, {"westcoast_fold", 3},
                          {"sine_fold", 4},  {"rectifier", 5},   {"bit_crush", 6},  {"rate_crush", 7}};
  for (const auto& s : shapes)
    if (!write_shape(dir, s.name, s.model, in, drive, zero)) return 1;
  if (!write_shape(dir, "bias_sweep", 0, in, drive, bias_sweep)) return 1;
  return 0;
}
