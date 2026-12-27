// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/module.h>

#include <type_traits>

namespace pmo::meter_block {

struct MeterInfo {
  enum In { kIn };
  enum Param { kVoice, kScale, kHold };
  enum Out { kOut };
  static constexpr PortInfo inlets[] = {{"in", "In"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr const char* voice_options[] = {"Newest",  "Sum",     "Voice 1",
                                                  "Voice 2", "Voice 3", "Voice 4"};
  static constexpr const char* scale_options[] = {"dB", "Plain"};
  static constexpr ParamInfo params[] = {
      {"voice", "Show", 0.0f, 5.0f, 0.0f, Unit::Choice, voice_options},
      {"scale", "Scale", 0.0f, 1.0f, 0.0f, Unit::Choice, scale_options},
      {"hold", "Peak Hold", 0.0f, 10.0f, 1.0f, Unit::Seconds, {}, Curve::middle(0.5f)}};
};

template <class Io>
inline void process_meter(const Io& io) {
  if (io.frames <= 0) return;
  using T = std::remove_pointer_t<decltype(io.out(0))>;
  const T* in = io.in(MeterInfo::kIn);
  T* out = io.out(MeterInfo::kOut);
  for (int i = 0; i < io.frames; ++i) out[i] = in[i];
}

struct MeterScalar : MeterInfo {
  static constexpr ModuleInfo info = {
      "meter", "Meter", inlets, outlets, params, "Looking",
      "Passes a signal through unchanged and displays its level and value."};
  void prepare(const pmo::Setup&) {}
  void reset() {}
  void process(const pmo::LaneIo& io) { process_meter(io); }
};

struct Meter : MeterInfo {
  static constexpr ModuleInfo info = {
      "meter", "Meter", inlets, outlets, params, "Looking",
      "Passes a signal through unchanged and displays its level and value."};
  void prepare(const pmo::Setup&) {}
  void reset(m4) {}
  void process(const pmo::GroupIo& io) { process_meter(io); }
};

}
