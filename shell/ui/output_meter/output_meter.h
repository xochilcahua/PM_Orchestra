// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <atomic>
#include <cstdint>

namespace pmo::ui {

struct MeterLevels {
  float peak[2] = {0.0f, 0.0f};
  float rms[2] = {0.0f, 0.0f};
};

class MeterFeed {
 public:
  MeterFeed() noexcept;
  void clear() noexcept;
  void publish(float peak_l, float peak_r, float rms_l, float rms_r) noexcept;
  MeterLevels read() const noexcept;

 private:
  enum Channel { kPeakL, kPeakR, kRmsL, kRmsR };
  std::array<std::atomic<uint32_t>, 4> values_;
};

float meter_fraction(float level);
void draw_output_meter(const char* id, const MeterFeed& feed, float x, float y, float width, float height);

}
