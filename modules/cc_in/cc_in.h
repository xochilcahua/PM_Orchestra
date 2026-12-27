// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/dsp/finite.h>
#include <pmo/dsp/lane_mask.h>
#include <pmo/math.h>
#include <pmo/module.h>

#include <span>
#include <type_traits>

namespace pmo::cc_in_block {

struct CcInInfo {
  enum Param { kCc, kChannel, kResolution, kSmooth };
  enum Out { kOut };
  static constexpr std::span<const PortInfo> inlets{};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr const char* channel_options[] = {
      "All", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12", "13", "14", "15", "16"};
  static constexpr const char* resolution_options[] = {"7-bit", "14-bit"};
  static constexpr ParamInfo params[] = {
      {"cc", "CC", 0.0f, 127.0f, 1.0f, Unit::Plain, {}, Curve::linear(), false, true},
      {"channel", "Channel", 0.0f, 16.0f, 0.0f, Unit::Choice, channel_options},
      {"resolution", "Resolution", 0.0f, 1.0f, 0.0f, Unit::Choice, resolution_options},
      {"smooth", "Smooth", 0.0f, 1.0f, 0.005f, Unit::Seconds, {}, Curve::middle(0.02f)}};
};

template <class T>
inline T round_half_up(T x) {
  const T f = math::floor(x);
  return math::select(x - f >= T(0.5f), f + T(1.0f), f);
}

template <class Io>
inline void process_cc_in(const Io& io) {
  if (io.frames <= 0) return;
  using T = std::remove_pointer_t<decltype(io.out(0))>;
  const T* cc_p = io.param(CcInInfo::kCc);
  T* out = io.out(CcInInfo::kOut);
  for (int i = 0; i < io.frames; ++i) {
    const T cc = math::min(math::max(round_half_up(pmo::dsp::finite(cc_p[i])), T(0.0f)), T(127.0f));
    const T rest = math::select(cc == T(11.0f), T(1.0f), T(0.0f));
    out[i] = math::min(math::max(pmo::dsp::finite(rest), T(0.0f)), T(1.0f));
  }
}

struct CcInScalar : CcInInfo {
  static constexpr ModuleInfo info = {
      "cc_in", "CC In", inlets, outlets, params, "MIDI",
      "Turns any MIDI Control Change into a smoothed 0..1 signal."};
  void prepare(const pmo::Setup&) {}
  void reset() {}
  void process(const pmo::LaneIo& io) { process_cc_in(io); }
};

struct CcIn : CcInInfo {
  static constexpr ModuleInfo info = {
      "cc_in", "CC In", inlets, outlets, params, "MIDI",
      "Turns any MIDI Control Change into a smoothed 0..1 signal."};
  void prepare(const pmo::Setup&) {}
  void reset(m4) {}
  void process(const pmo::GroupIo& io) { process_cc_in(io); }
};

}
