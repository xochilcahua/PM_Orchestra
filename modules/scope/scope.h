// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/module.h>

#include <type_traits>

namespace pmo::scope_block {

struct ScopeInfo {
  enum In { kIn };
  enum Param { kVoice, kTime, kTrigger, kLevel, kScale, kHold };
  enum Out { kOut };
  static constexpr PortInfo inlets[] = {{"in", "In"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr const char* voice_options[] = {"Newest",  "Sum",     "Voice 1",
                                                  "Voice 2", "Voice 3", "Voice 4"};
  static constexpr const char* trigger_options[] = {"Free", "Rise", "Fall", "Auto"};
  static constexpr const char* hold_options[] = {"Off", "On"};
  static constexpr ParamInfo params[] = {
      {"voice", "Show", 0.0f, 5.0f, 0.0f, Unit::Choice, voice_options},
      {"time", "Time", 0.001f, 1.0f, 0.02f, Unit::Seconds, {}, Curve::logarithmic()},
      {"trigger", "Trigger", 0.0f, 3.0f, 3.0f, Unit::Choice, trigger_options},
      {"level", "Level", -10.0f, 10.0f, 0.0f, Unit::Plain, {}, Curve::two_sided(0.5f)},
      {"scale", "Scale", 0.01f, 100.0f, 1.0f, Unit::Plain, {}, Curve::logarithmic()},
      {"hold", "Hold", 0.0f, 1.0f, 0.0f, Unit::Choice, hold_options}};
};

template <class Io>
inline void process_scope(const Io& io) {
  if (io.frames <= 0) return;
  using T = std::remove_pointer_t<decltype(io.out(0))>;
  const T* in = io.in(ScopeInfo::kIn);
  T* out = io.out(ScopeInfo::kOut);
  for (int i = 0; i < io.frames; ++i) out[i] = in[i];
}

struct ScopeScalar : ScopeInfo {
  static constexpr ModuleInfo info = {
      "scope", "Scope", inlets, outlets, params, "Looking",
      "Passes a signal through unchanged and draws it over time."};
  void prepare(const pmo::Setup&) {}
  void reset() {}
  void process(const pmo::LaneIo& io) { process_scope(io); }
};

struct Scope : ScopeInfo {
  static constexpr ModuleInfo info = {
      "scope", "Scope", inlets, outlets, params, "Looking",
      "Passes a signal through unchanged and draws it over time."};
  void prepare(const pmo::Setup&) {}
  void reset(m4) {}
  void process(const pmo::GroupIo& io) { process_scope(io); }
};

}
