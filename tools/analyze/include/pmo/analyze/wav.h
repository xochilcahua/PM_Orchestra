// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <string>
#include <vector>

namespace pmo::analyze {

struct Audio {
  double sample_rate = 48000.0;
  std::vector<std::vector<float>> channels;
};

enum class WavFormat { Pcm16, Pcm24, Float32 };

bool read_wav(const std::string& path, Audio& out, std::string* err = nullptr);
bool write_wav(const std::string& path, const Audio& in, WavFormat fmt, std::string* err = nullptr);

}
