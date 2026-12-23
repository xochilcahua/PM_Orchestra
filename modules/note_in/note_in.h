// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/module.h>

#include <span>

namespace pmo::note_in {

struct NoteInInfo {
  enum Out {
    kPitch,
    kGate,
    kVelocity,
    kPressure,
    kSlide,
    kReleaseVelocity,
    kPitchBend,
    kModWheel,
    kExpression
  };
  enum Param { kBendToPitch };
  static constexpr std::span<const PortInfo> inlets{};
  static constexpr PortInfo outlets[] = {
      {"pitch", "Pitch"},         {"gate", "Gate"},
      {"velocity", "Velocity"},   {"pressure", "Pressure"},
      {"slide", "Slide"},         {"release_velocity", "Release Velocity"},
      {"pitch_bend", "Pitch Bend"}, {"mod_wheel", "Mod Wheel"},
      {"expression", "Expression"}};
  static constexpr const char* bend_to_pitch_options[] = {"Off", "On"};
  static constexpr ParamInfo params[] = {
      {"bend_to_pitch", "Bend to Pitch", 0.0f, 1.0f, 1.0f, Unit::Choice, bend_to_pitch_options}};
};

struct NoteIn : NoteInInfo {
  static constexpr ModuleInfo info = {"note_in",
                                      "Note In",
                                      inlets,
                                      outlets,
                                      params,
                                      "Voices and I/O",
                                      "Turns notes into per-Voice signals: Pitch, Gate, Velocity, Pressure, Slide, Release Velocity, Pitch Bend, Mod Wheel, Expression."};
  void prepare(const Setup&) {}
  void reset() {}
  void process(const LaneIo& io) {
    for (int i = 0; i < io.frames; ++i) {
      io.out(kPitch)[i] = 60.0f;
      io.out(kGate)[i] = 0.0f;
      io.out(kVelocity)[i] = 0.0f;
      io.out(kPressure)[i] = 0.0f;
      io.out(kSlide)[i] = 0.0f;
      io.out(kReleaseVelocity)[i] = 0.0f;
      io.out(kPitchBend)[i] = 0.0f;
      io.out(kModWheel)[i] = 0.0f;
      io.out(kExpression)[i] = 1.0f;
    }
  }
};

}
