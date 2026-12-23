// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace pmo {

enum class BypassKind : uint8_t { Unset, Forbidden, Silence, Pass };

struct BypassRoute {
  std::string_view inlet;
  std::string_view outlet;
};

struct BypassRule {
  BypassKind kind = BypassKind::Unset;
  const BypassRoute* routes = nullptr;
  std::size_t route_count = 0;
};

namespace bypass_detail {

inline constexpr BypassRoute kInOut[] = {{"in", "out"}};
inline constexpr BypassRoute kStereo[] = {{"left", "left"}, {"right", "right"}};
inline constexpr BypassRoute kModal[] = {{"in", "left"}, {"in", "right"}};
inline constexpr BypassRoute kFreq[] = {{"in", "up"}, {"in", "down"}};
inline constexpr BypassRoute kMixer[] = {{"in1_l", "left"}, {"in1_r", "right"}};

struct Entry {
  std::string_view type;
  BypassKind kind;
  const BypassRoute* routes;
  std::size_t route_count;
};

inline constexpr Entry kRules[] = {
    {"additive", BypassKind::Silence, nullptr, 0},
    {"analog_filter", BypassKind::Pass, kInOut, 1},
    {"analog_osc", BypassKind::Silence, nullptr, 0},
    {"audio_in", BypassKind::Forbidden, nullptr, 0},
    {"audio_out", BypassKind::Forbidden, nullptr, 0},
    {"blown", BypassKind::Pass, kInOut, 1},
    {"chorus", BypassKind::Pass, kStereo, 2},
    {"compressor", BypassKind::Pass, kStereo, 2},
    {"delay", BypassKind::Pass, kStereo, 2},
    {"drive", BypassKind::Pass, kInOut, 1},
    {"envelope", BypassKind::Silence, nullptr, 0},
    {"eq", BypassKind::Pass, kStereo, 2},
    {"filter", BypassKind::Pass, kInOut, 1},
    {"freq_shifter", BypassKind::Pass, kFreq, 2},
    {"lfo", BypassKind::Silence, nullptr, 0},
    {"mixer", BypassKind::Pass, kMixer, 2},
    {"modal", BypassKind::Pass, kModal, 2},
    {"noise", BypassKind::Silence, nullptr, 0},
    {"note_in", BypassKind::Forbidden, nullptr, 0},
    {"operator", BypassKind::Silence, nullptr, 0},
    {"particles", BypassKind::Silence, nullptr, 0},
    {"phaser", BypassKind::Pass, kStereo, 2},
    {"reverb", BypassKind::Pass, kStereo, 2},
    {"strike", BypassKind::Silence, nullptr, 0},
    {"vca", BypassKind::Pass, kInOut, 1},
    {"voice_mix", BypassKind::Forbidden, nullptr, 0},
    {"wavetable", BypassKind::Silence, nullptr, 0},
};

}

inline BypassRule bypass_rule_for(std::string_view type) {
  for (const bypass_detail::Entry& entry : bypass_detail::kRules)
    if (entry.type == type) return {entry.kind, entry.routes, entry.route_count};
  return {};
}

}
