// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/module.h>

namespace uitest {

struct TestOsc {
  enum Param { kFreq, kDetune };
  static constexpr pmo::PortInfo outlets[] = {{"out", "Out"}};
  static constexpr pmo::ParamInfo params[] = {{"freq", "Freq", 0.0f, 127.0f, 60.0f, pmo::Unit::Semitones},
                                              {"detune", "Detune", -1.0f, 1.0f, 0.0f}};
  static constexpr pmo::ModuleInfo info = {"t_osc", "Test Osc", {}, outlets, params};
  void prepare(const pmo::Setup&) {}
  void reset() {}
  void process(const pmo::LaneIo& io) {
    for (int i = 0; i < io.frames; ++i) io.out(0)[i] = 0.0f;
  }
};

struct TestFilter {
  static constexpr pmo::PortInfo inlets[] = {{"in", "In"}};
  static constexpr pmo::PortInfo outlets[] = {{"out", "Out"}};
  static constexpr const char* models[] = {"Transistor", "Diode", "Sallen-Key"};
  static constexpr pmo::ParamInfo params[] = {{"cutoff", "Cutoff", 0.0f, 127.0f, 100.0f, pmo::Unit::Semitones},
                                              {"res", "Resonance", 0.0f, 1.0f, 0.2f},
                                              {"drive", "Drive", -24.0f, 24.0f, 0.0f, pmo::Unit::Decibels},
                                              {"model", "Model", 0.0f, 2.0f, 0.0f, pmo::Unit::Choice, models}};
  static constexpr pmo::ModuleInfo info = {"t_filter", "Test Filter", inlets, outlets, params};
  void prepare(const pmo::Setup&) {}
  void reset() {}
  void process(const pmo::LaneIo& io) {
    for (int i = 0; i < io.frames; ++i) io.out(0)[i] = io.in(0)[i];
  }
};

struct TestAmp {
  static constexpr pmo::PortInfo inlets[] = {{"in", "In"}};
  static constexpr pmo::PortInfo outlets[] = {{"out", "Out"}};
  static constexpr pmo::ParamInfo params[] = {{"level", "Level", 0.0f, 2.0f, 1.0f},
                                              {"release", "Release Time", 0.0f, 30.0f, 0.5f, pmo::Unit::Seconds, {}, pmo::Curve::middle(0.3f)}};
  static constexpr pmo::ModuleInfo info = {"t_amp", "Test Amp", inlets, outlets, params};
  void prepare(const pmo::Setup&) {}
  void reset() {}
  void process(const pmo::LaneIo& io) {
    for (int i = 0; i < io.frames; ++i) io.out(0)[i] = io.in(0)[i] * io.param(0)[i];
  }
};

}
