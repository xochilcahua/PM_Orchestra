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
inline constexpr BypassRoute kRoute[] = {{"in", "out1"}};
inline constexpr BypassRoute kCrossfade[] = {{"left_a", "left"}, {"right_a", "right"}};
inline constexpr BypassRoute kMidSide[] = {{"a", "out_a"}, {"b", "out_b"}};

struct Entry {
  std::string_view type;
  BypassKind kind;
  const BypassRoute* routes;
  std::size_t route_count;
};

inline constexpr Entry kRules[] = {
    {"accumulate", BypassKind::Silence, nullptr, 0},
    {"additive", BypassKind::Silence, nullptr, 0},
    {"analog_filter", BypassKind::Pass, kInOut, 1},
    {"analog_osc", BypassKind::Silence, nullptr, 0},
    {"audio_in", BypassKind::Forbidden, nullptr, 0},
    {"audio_out", BypassKind::Forbidden, nullptr, 0},
    {"blown", BypassKind::Pass, kInOut, 1},
    {"cc_in", BypassKind::Silence, nullptr, 0},
    {"chance", BypassKind::Silence, nullptr, 0},
    {"chorus", BypassKind::Pass, kStereo, 2},
    {"clock", BypassKind::Silence, nullptr, 0},
    {"comb", BypassKind::Pass, kInOut, 1},
    {"compare", BypassKind::Silence, nullptr, 0},
    {"compressor", BypassKind::Pass, kStereo, 2},
    {"convert", BypassKind::Silence, nullptr, 0},
    {"counter", BypassKind::Silence, nullptr, 0},
    {"crossfade", BypassKind::Pass, kCrossfade, 2},
    {"curve", BypassKind::Pass, kInOut, 1},
    {"delay", BypassKind::Pass, kStereo, 2},
    {"divider", BypassKind::Silence, nullptr, 0},
    {"drive", BypassKind::Pass, kInOut, 1},
    {"edge", BypassKind::Silence, nullptr, 0},
    {"envelope", BypassKind::Silence, nullptr, 0},
    {"eq", BypassKind::Pass, kStereo, 2},
    {"expression", BypassKind::Silence, nullptr, 0},
    {"filter", BypassKind::Pass, kInOut, 1},
    {"follower", BypassKind::Silence, nullptr, 0},
    {"freq_shifter", BypassKind::Pass, kFreq, 2},
    {"function", BypassKind::Silence, nullptr, 0},
    {"gate_delay", BypassKind::Silence, nullptr, 0},
    {"gate_length", BypassKind::Silence, nullptr, 0},
    {"hold", BypassKind::Pass, kInOut, 1},
    {"lfo", BypassKind::Silence, nullptr, 0},
    {"logic", BypassKind::Silence, nullptr, 0},
    {"math", BypassKind::Silence, nullptr, 0},
    {"meter", BypassKind::Pass, kInOut, 1},
    {"mid_side", BypassKind::Pass, kMidSide, 2},
    {"mixer", BypassKind::Pass, kMixer, 2},
    {"modal", BypassKind::Pass, kModal, 2},
    {"noise", BypassKind::Silence, nullptr, 0},
    {"note_in", BypassKind::Forbidden, nullptr, 0},
    {"one_pole", BypassKind::Pass, kInOut, 1},
    {"operator", BypassKind::Silence, nullptr, 0},
    {"pan", BypassKind::Pass, kModal, 2},
    {"particles", BypassKind::Silence, nullptr, 0},
    {"phaser", BypassKind::Pass, kStereo, 2},
    {"quantizer", BypassKind::Silence, nullptr, 0},
    {"random", BypassKind::Silence, nullptr, 0},
    {"range", BypassKind::Pass, kInOut, 1},
    {"reverb", BypassKind::Pass, kStereo, 2},
    {"rhythm", BypassKind::Silence, nullptr, 0},
    {"route", BypassKind::Pass, kRoute, 1},
    {"scope", BypassKind::Pass, kInOut, 1},
    {"segments", BypassKind::Silence, nullptr, 0},
    {"select", BypassKind::Silence, nullptr, 0},
    {"sequencer", BypassKind::Silence, nullptr, 0},
    {"slew", BypassKind::Pass, kInOut, 1},
    {"statistics", BypassKind::Silence, nullptr, 0},
    {"string", BypassKind::Pass, kModal, 2},
    {"strike", BypassKind::Silence, nullptr, 0},
    {"timer", BypassKind::Silence, nullptr, 0},
    {"transport", BypassKind::Silence, nullptr, 0},
    {"table", BypassKind::Silence, nullptr, 0},
    {"values", BypassKind::Silence, nullptr, 0},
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
