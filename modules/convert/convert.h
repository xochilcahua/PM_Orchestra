// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/dsp/finite.h>
#include <pmo/dsp/lane_mask.h>
#include <pmo/math.h>
#include <pmo/module.h>

#include <type_traits>

namespace pmo::convert {

inline constexpr float kDbPerLog2 = 6.02059991327962390427f;

struct ConvertInfo {
  enum In { kIn };
  enum Param { kModel };
  enum Out { kOut };
  static constexpr PortInfo inlets[] = {{"in", "In"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr const char* model_options[] = {
      "Note to Hz", "Hz to Note", "dB to Gain", "Gain to dB", "Semitones to Ratio",
      "Ratio to Semitones"};
  static constexpr ParamInfo params[] = {
      {"model", "Model", 0.0f, 5.0f, 0.0f, Unit::Choice, model_options}};
};

template <class Io>
inline void process_convert(const Io& io) {
  if (io.frames <= 0) return;
  using T = std::remove_pointer_t<decltype(io.out(0))>;
  using Cond = pmo::dsp::LaneMask<T>;
  const T model = io.value(ConvertInfo::kModel);
  const Cond m_n2hz = model == T(0.0f);
  const Cond m_hz2n = model == T(1.0f);
  const Cond m_db2g = model == T(2.0f);
  const Cond m_g2db = model == T(3.0f);
  const Cond m_st2r = model == T(4.0f);
  const Cond m_r2st = model == T(5.0f);
  const bool any_n2hz = pmo::dsp::mask_any(m_n2hz);
  const bool any_hz2n = pmo::dsp::mask_any(m_hz2n);
  const bool any_db2g = pmo::dsp::mask_any(m_db2g);
  const bool any_g2db = pmo::dsp::mask_any(m_g2db);
  const bool any_st2r = pmo::dsp::mask_any(m_st2r);
  const bool any_r2st = pmo::dsp::mask_any(m_r2st);
  const T* in_p = io.in(ConvertInfo::kIn);
  T* out = io.out(ConvertInfo::kOut);
  for (int i = 0; i < io.frames; ++i) {
    const T x = pmo::dsp::finite(in_p[i]);
    T r = T(0.0f);
    if (any_n2hz) r = math::select(m_n2hz, math::note_to_freq(x), r);
    if (any_hz2n) {
      const T note = math::max(T(69.0f) + T(12.0f) * math::log2(x / T(440.0f)), T(-120.0f));
      r = math::select(m_hz2n, math::select(x > T(0.0f), note, T(-120.0f)), r);
    }
    if (any_db2g) r = math::select(m_db2g, math::db_to_gain(x), r);
    if (any_g2db) {
      const T db = math::max(T(kDbPerLog2) * math::log2(x), T(-120.0f));
      r = math::select(m_g2db, math::select(x > T(0.0f), db, T(-120.0f)), r);
    }
    if (any_st2r) r = math::select(m_st2r, math::exp2(x / T(12.0f)), r);
    if (any_r2st) {
      const T st = math::max(T(12.0f) * math::log2(x), T(-120.0f));
      r = math::select(m_r2st, math::select(x > T(0.0f), st, T(-120.0f)), r);
    }
    out[i] = pmo::dsp::finite(r);
  }
}

struct ConvertScalar : ConvertInfo {
  static constexpr ModuleInfo info = {
      "convert", "Convert", inlets, outlets, params, "Math",
      "Converts between MIDI notes and Hz, dB and gain, or semitones and ratios."};
  void prepare(const pmo::Setup&) {}
  void reset() {}
  void process(const pmo::LaneIo& io) { process_convert(io); }
};

struct Convert : ConvertInfo {
  static constexpr ModuleInfo info = {
      "convert", "Convert", inlets, outlets, params, "Math",
      "Converts between MIDI notes and Hz, dB and gain, or semitones and ratios."};
  void prepare(const pmo::Setup&) {}
  void reset(m4) {}
  void process(const pmo::GroupIo& io) { process_convert(io); }
};

}
