// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "schedule.h"

#include <cstddef>
#include <cstdint>

namespace pmo::detail {

inline constexpr int kExtraPitchBend = 0;
inline constexpr int kExtraModWheel = 1;
inline constexpr int kExtraExpression = 2;
inline constexpr uint8_t kExtraPitchBendBit = 1;
inline constexpr uint8_t kExtraModWheelBit = 2;
inline constexpr uint8_t kExtraExpressionBit = 4;

inline size_t extra_index(int lane, int slot, int block) {
  return (size_t(lane) * 3 + size_t(slot)) * size_t(block);
}

inline bool extra_used(const CompiledSchedule::Impl& impl, int slot) {
  return (impl.note_out_extra_used & uint8_t(1u << slot)) != 0;
}

inline LaneBits active_bits_of(const CompiledSchedule::Impl& impl, int group) {
  LaneBits bits = 0;
  for (int l = 0; l < kLanes; ++l) {
    const int lane = group * kLanes + l;
    if (lane < impl.polyphony && impl.lane_owner[size_t(lane)] >= 0) bits = LaneBits(bits | (1u << l));
  }
  return bits;
}

inline float clamp_slot(float value) {
  if (!(value > 0.0f)) return 0.0f;
  if (value > 1.0f) return 1.0f;
  return value;
}

}
