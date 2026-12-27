// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/dsp/finite.h>
#include <pmo/module.h>

#include <span>
#include <type_traits>

namespace pmo::values {

struct ValuesInfo {
  enum Param { kValue1, kValue2, kValue3, kValue4 };
  enum Out { kOut1, kOut2, kOut3, kOut4 };
  static constexpr std::span<const PortInfo> inlets{};
  static constexpr PortInfo outlets[] = {
      {"out1", "1"}, {"out2", "2"}, {"out3", "3"}, {"out4", "4"}};
  static constexpr ParamInfo params[] = {
      {"value1", "Value 1", -100.0f, 100.0f, 0.0f, Unit::Plain, {}, Curve::two_sided(1.0f)},
      {"value2", "Value 2", -100.0f, 100.0f, 0.0f, Unit::Plain, {}, Curve::two_sided(1.0f)},
      {"value3", "Value 3", -100.0f, 100.0f, 0.0f, Unit::Plain, {}, Curve::two_sided(1.0f)},
      {"value4", "Value 4", -100.0f, 100.0f, 0.0f, Unit::Plain, {}, Curve::two_sided(1.0f)}};
};

template <class Io>
inline void process_values(const Io& io) {
  if (io.frames <= 0) return;
  using T = std::remove_pointer_t<decltype(io.out(0))>;
  for (int k = 0; k < 4; ++k) {
    const T* val = io.param(k);
    T* out = io.out(k);
    for (int i = 0; i < io.frames; ++i) out[i] = pmo::dsp::finite(val[i]);
  }
}

struct ValuesScalar : ValuesInfo {
  static constexpr ModuleInfo info = {
      "values", "Values", inlets, outlets, params, "Modulation",
      "Outputs four constant or modulated control values."};
  void prepare(const pmo::Setup&) {}
  void reset() {}
  void process(const pmo::LaneIo& io) { process_values(io); }
};

struct Values : ValuesInfo {
  static constexpr ModuleInfo info = {
      "values", "Values", inlets, outlets, params, "Modulation",
      "Outputs four constant or modulated control values."};
  void prepare(const pmo::Setup&) {}
  void reset(m4) {}
  void process(const pmo::GroupIo& io) { process_values(io); }
};

}
