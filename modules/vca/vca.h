// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/module.h>

#include <type_traits>

namespace pmo::vca {

struct VcaInfo {
  enum In { kIn };
  enum Param { kGain };
  enum Out { kOut };
  static constexpr PortInfo inlets[] = {{"in", "In"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr ParamInfo params[] = {{"gain", "Gain", -1.0f, 1.0f, 0.0f, Unit::Plain, {}, Curve::two_sided(0.3f)}};
};

template <class Io>
inline void process_vca(const Io& io) {
  using T = std::remove_pointer_t<decltype(io.out(0))>;
  const T* in = io.in(VcaInfo::kIn);
  const T* gain = io.param(VcaInfo::kGain);
  T* out = io.out(VcaInfo::kOut);
  for (int i = 0; i < io.frames; ++i) out[i] = in[i] * gain[i];
}

struct VcaScalar : VcaInfo {
  static constexpr ModuleInfo info = {"vca", "VCA", inlets, outlets, params, "Utilities", "Gain; also ring modulation and tremolo."};
  void prepare(const pmo::Setup&) {}
  void reset() {}
  void process(const pmo::LaneIo& io) { process_vca(io); }
};

struct Vca : VcaInfo {
  static constexpr ModuleInfo info = {"vca", "VCA", inlets, outlets, params, "Utilities", "Gain; also ring modulation and tremolo."};
  void prepare(const pmo::Setup&) {}
  void reset(m4) {}
  void process(const pmo::GroupIo& io) { process_vca(io); }
};

}
