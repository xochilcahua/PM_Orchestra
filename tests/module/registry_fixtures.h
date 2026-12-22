// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/lanes.h>
#include <pmo/module.h>

#include <span>

namespace t9_registry {

struct FixtureA {
  static constexpr pmo::PortInfo inlets[] = {{"in", "In"}};
  static constexpr pmo::PortInfo outlets[] = {{"left", "Left"}, {"right", "Right"}};
  static constexpr pmo::ParamInfo params[] = {{"cutoff", "Cutoff", 0.0f, 135.0f, 100.0f, pmo::Unit::Semitones}};
  static constexpr pmo::ModuleInfo info = {"t9_fixture_a", "Fixture A", inlets, outlets, params};
  void prepare(const pmo::Setup&) {}
  void reset() {}
  void process(const pmo::LaneIo& io) {
    for (int i = 0; i < io.frames; ++i) io.out(0)[i] = io.out(1)[i] = io.in(0)[i];
  }
};

struct FixtureB {
  static constexpr pmo::PortInfo inlets[] = {{"in", "In"}};
  static constexpr pmo::PortInfo outlets[] = {{"out", "Out"}};
  static constexpr const char* models[] = {"Plain", "Bright", "Dark"};
  static constexpr pmo::ParamInfo params[] = {{"model", "Model", 0.0f, 2.0f, 1.0f, pmo::Unit::Choice, models}};
  static constexpr pmo::ModuleInfo info = {"t9_fixture_b", "Fixture B", inlets, outlets, params};
  void prepare(const pmo::Setup&) {}
  void reset(pmo::m4) {}
  void process(const pmo::GroupIo& io) {
    for (int i = 0; i < io.frames; ++i) io.out(0)[i] = io.in(0)[i];
  }
};

struct FixtureDup {
  static constexpr std::span<const pmo::PortInfo> inlets{};
  static constexpr pmo::PortInfo outlets[] = {{"out", "Out"}};
  static constexpr std::span<const pmo::ParamInfo> params{};
  static constexpr pmo::ModuleInfo info = {"t9_fixture_a", "Fixture Duplicate", inlets, outlets, params};
  void prepare(const pmo::Setup&) {}
  void reset() {}
  void process(const pmo::LaneIo& io) {
    for (int i = 0; i < io.frames; ++i) io.out(0)[i] = 0.0f;
  }
};

}
