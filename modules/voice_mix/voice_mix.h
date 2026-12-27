// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/dsp/pan.h>
#include <pmo/math.h>
#include <pmo/module.h>

namespace pmo::voice_mix {

inline constexpr float kMaxTailMin = 0.0f;
inline constexpr float kMaxTailMax = 60.0f;
inline constexpr float kMaxTailDefault = 20.0f;

struct VoiceMixInfo {
  enum In { kLeft, kRight, kPan };
  enum Param { kMaxTail };
  enum Out { kOutLeft, kOutRight };
  static constexpr PortInfo inlets[] = {{"left", "Left"}, {"right", "Right", kLeft}, {"pan", "Pan"}};
  static constexpr PortInfo outlets[] = {{"left", "Left"}, {"right", "Right"}};
  static constexpr ParamInfo params[] = {
      {"max_tail", "Max Tail", kMaxTailMin, kMaxTailMax, kMaxTailDefault, Unit::Seconds, {}, Curve::middle(8.0f)}};
};

struct VoiceMix : VoiceMixInfo {
  static constexpr ModuleInfo info = {"voice_mix", "Voice Mix", inlets, outlets, params, "Voices and I/O", "Sums all Voices into one stereo signal; per-Voice Pan; Max Tail."};
  void prepare(const Setup&) {}
  void reset() {}
  void process(const LaneIo& io) {
    const float* left = io.in(kLeft);
    const float* right = io.in(kRight);
    const float* pan = io.in(kPan);
    float* out_left = io.out(kOutLeft);
    float* out_right = io.out(kOutRight);
    for (int i = 0; i < io.frames; ++i) {
      float gl = 0.0f, gr = 0.0f;
      dsp::equal_power_pan(pan[i], gl, gr);
      out_left[i] = left[i] * gl;
      out_right[i] = right[i] * gr;
    }
  }
};

}
