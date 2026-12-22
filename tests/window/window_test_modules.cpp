// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/module.h>

namespace pmo::window_test {

struct TestString {
  enum In { kIn };
  enum Param { kGain };
  enum Out { kOut };
  static constexpr pmo::PortInfo inlets[] = {{"in", "In"}};
  static constexpr pmo::PortInfo outlets[] = {{"out", "Out"}};
  static constexpr pmo::ParamInfo params[] = {{"gain", "Gain", -1.0f, 1.0f, 0.5f}};
  static constexpr pmo::ModuleInfo info = {"t_string", "String", inlets, outlets, params};
  void prepare(const pmo::Setup&) {}
  void reset() {}
  void process(const pmo::LaneIo& io) {
    for (int i = 0; i < io.frames; ++i) io.out(kOut)[i] = io.in(kIn)[i] * io.param(kGain)[i];
  }
};

PMO_MODULE(TestString);

}
