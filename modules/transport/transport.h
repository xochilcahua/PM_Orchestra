// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/dsp/finite.h>
#include <pmo/module.h>

#include <cmath>
#include <type_traits>

namespace pmo::transport_block {

inline constexpr float kMaxPhase = 0.99999994f;

struct TransportInfo {
  enum Out { kTempo, kBeat, kPhase, kPlaying };
  static constexpr PortInfo outlets[] = {
      {"tempo", "Tempo"}, {"beat", "Beat"}, {"phase", "Beat Phase"}, {"playing", "Playing"}};
};

template <class Io>
inline void process_transport(const Io& io, double sample_rate) {
  if (io.frames <= 0) return;
  using T = std::remove_pointer_t<decltype(io.out(0))>;
  const pmo::Transport& tr = io.transport();
  const float tempo_val = pmo::dsp::finite(float(tr.tempo));
  const float playing_val = tr.playing ? 1.0f : 0.0f;
  const double beat_step = tr.playing ? (tr.tempo / (60.0 * sample_rate)) : 0.0;
  T* tempo_out = io.out(TransportInfo::kTempo);
  T* beat_out = io.out(TransportInfo::kBeat);
  T* phase_out = io.out(TransportInfo::kPhase);
  T* playing_out = io.out(TransportInfo::kPlaying);
  for (int i = 0; i < io.frames; ++i) {
    const double b = tr.beat + double(i) * beat_step;
    const double frac = b - std::floor(b);
    float ph = float(frac);
    if (ph >= 1.0f) ph = kMaxPhase;
    if (ph < 0.0f) ph = 0.0f;
    tempo_out[i] = T(tempo_val);
    beat_out[i] = T(pmo::dsp::finite(float(b)));
    phase_out[i] = T(pmo::dsp::finite(ph));
    playing_out[i] = T(playing_val);
  }
}

struct TransportScalar : TransportInfo {
  static constexpr ModuleInfo info = {
      "transport", "Transport", {}, outlets, {}, "Clock",
      "Outputs host tempo, beat position, beat phase, and play state."};
  void prepare(const pmo::Setup& setup) {
    sample_rate_ = setup.sample_rate > 0.0f ? double(setup.sample_rate) : 48000.0;
  }
  void reset() {}
  void process(const pmo::LaneIo& io) { process_transport(io, sample_rate_); }

 private:
  double sample_rate_ = 48000.0;
};

struct Transport : TransportInfo {
  static constexpr ModuleInfo info = {
      "transport", "Transport", {}, outlets, {}, "Clock",
      "Outputs host tempo, beat position, beat phase, and play state."};
  void prepare(const pmo::Setup& setup) {
    sample_rate_ = setup.sample_rate > 0.0f ? double(setup.sample_rate) : 48000.0;
  }
  void reset(m4) {}
  void process(const pmo::GroupIo& io) { process_transport(io, sample_rate_); }

 private:
  double sample_rate_ = 48000.0;
};

}
