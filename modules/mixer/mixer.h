// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/dsp/pan.h>
#include <pmo/math.h>
#include <pmo/module.h>

#include <type_traits>

namespace pmo::mixer {

inline constexpr float kLevelMinDb = -60.0f;
inline constexpr float kLevelMaxDb = 6.0f;

template <class T>
inline T level_gain(T db) {
  return math::select(db <= T(kLevelMinDb), T(0.0f), math::db_to_gain(db));
}

template <class T>
inline void strip_gains(T level_db, T pan, T& left, T& right) {
  T pl, pr;
  dsp::equal_power_pan(pan, pl, pr);
  const T g = level_gain(level_db);
  left = pl * g;
  right = pr * g;
}

template <class T>
struct MixerState {
  T gl[4] = {};
  T gr[4] = {};
  T cached_level[4] = {};
  T cached_pan[4] = {};
  bool valid[4] = {};
  void reset() {
    for (int s = 0; s < 4; ++s) valid[s] = false;
  }
};

inline bool same_value(float a, float b) { return a == b; }
inline bool same_value(f4 a, f4 b) { return none(a != b); }

struct MixerInfo {
  enum In { kIn1L, kIn1R, kIn2L, kIn2R, kIn3L, kIn3R, kIn4L, kIn4R };
  enum Param { kLevel1, kLevel2, kLevel3, kLevel4, kPan1, kPan2, kPan3, kPan4, kOffset };
  enum Out { kLeft, kRight };
  static constexpr PortInfo inlets[] = {{"in1_l", "In 1 L"},          {"in1_r", "In 1 R", kIn1L},
                                        {"in2_l", "In 2 L"},          {"in2_r", "In 2 R", kIn2L},
                                        {"in3_l", "In 3 L"},          {"in3_r", "In 3 R", kIn3L},
                                        {"in4_l", "In 4 L"},          {"in4_r", "In 4 R", kIn4L}};
  static constexpr PortInfo outlets[] = {{"left", "Left"}, {"right", "Right"}};
  static constexpr ParamInfo params[] = {
      {"level1", "Level 1", kLevelMinDb, kLevelMaxDb, 0.0f, Unit::Decibels, {}, Curve::middle(-12.0f)},
      {"level2", "Level 2", kLevelMinDb, kLevelMaxDb, 0.0f, Unit::Decibels, {}, Curve::middle(-12.0f)},
      {"level3", "Level 3", kLevelMinDb, kLevelMaxDb, 0.0f, Unit::Decibels, {}, Curve::middle(-12.0f)},
      {"level4", "Level 4", kLevelMinDb, kLevelMaxDb, 0.0f, Unit::Decibels, {}, Curve::middle(-12.0f)},
      {"pan1", "Pan 1", -1.0f, 1.0f, 0.0f, Unit::Plain},
      {"pan2", "Pan 2", -1.0f, 1.0f, 0.0f, Unit::Plain},
      {"pan3", "Pan 3", -1.0f, 1.0f, 0.0f, Unit::Plain},
      {"pan4", "Pan 4", -1.0f, 1.0f, 0.0f, Unit::Plain},
      {"offset", "Offset", -1.0f, 1.0f, 0.0f, Unit::Plain}};
};

template <class Io>
inline void process_mixer(const Io& io, MixerState<std::remove_pointer_t<decltype(io.out(0))>>& state) {
  using T = std::remove_pointer_t<decltype(io.out(0))>;
  T* out_l = io.out(MixerInfo::kLeft);
  T* out_r = io.out(MixerInfo::kRight);
  for (int s = 0; s < 4; ++s) {
    const T* in_l = io.in(MixerInfo::kIn1L + s * 2);
    const T* in_r = io.in(MixerInfo::kIn1L + s * 2 + 1);
    const T level = io.value(MixerInfo::kLevel1 + s);
    const T pan = io.value(MixerInfo::kPan1 + s);
    const bool steady = io.steady(MixerInfo::kLevel1 + s) && io.steady(MixerInfo::kPan1 + s);
    const bool cached = state.valid[s] && same_value(state.cached_level[s], level) &&
                        same_value(state.cached_pan[s], pan);
    if (steady) {
      if (!cached) {
        strip_gains(level, pan, state.gl[s], state.gr[s]);
        state.cached_level[s] = level;
        state.cached_pan[s] = pan;
        state.valid[s] = true;
      }
      if (s == 0) {
        for (int i = 0; i < io.frames; ++i) {
          out_l[i] = in_l[i] * state.gl[s];
          out_r[i] = in_r[i] * state.gr[s];
        }
      } else {
        for (int i = 0; i < io.frames; ++i) {
          out_l[i] += in_l[i] * state.gl[s];
          out_r[i] += in_r[i] * state.gr[s];
        }
      }
    } else {
      const T* levels = io.param(MixerInfo::kLevel1 + s);
      const T* pans = io.param(MixerInfo::kPan1 + s);
      for (int i = 0; i < io.frames; ++i) {
        T gl, gr;
        strip_gains(levels[i], pans[i], gl, gr);
        if (s == 0) {
          out_l[i] = in_l[i] * gl;
          out_r[i] = in_r[i] * gr;
        } else {
          out_l[i] += in_l[i] * gl;
          out_r[i] += in_r[i] * gr;
        }
      }
      strip_gains(level, pan, state.gl[s], state.gr[s]);
      state.cached_level[s] = level;
      state.cached_pan[s] = pan;
      state.valid[s] = true;
    }
  }
  const T* offset = io.param(MixerInfo::kOffset);
  for (int i = 0; i < io.frames; ++i) {
    out_l[i] += offset[i];
    out_r[i] += offset[i];
  }
}

struct MixerScalar : MixerInfo {
  static constexpr ModuleInfo info = {"mixer", "Mixer", inlets, outlets, params, "Utilities", "Four stereo channels with level and pan."};
  void prepare(const pmo::Setup&) { reset(); }
  void reset() { state_.reset(); }
  void process(const pmo::LaneIo& io) { process_mixer(io, state_); }

 private:
  MixerState<float> state_;
};

struct Mixer : MixerInfo {
  static constexpr ModuleInfo info = {"mixer", "Mixer", inlets, outlets, params, "Utilities", "Four stereo channels with level and pan."};
  void prepare(const pmo::Setup&) { reset(m4::all()); }
  void reset(m4) { state_.reset(); }
  void process(const pmo::GroupIo& io) { process_mixer(io, state_); }

 private:
  MixerState<f4> state_;
};

}
