// SPDX-License-Identifier: GPL-3.0-or-later
#include "engine/t57.h"

#include <pmo/module.h>

#include <algorithm>

namespace t57 {
using namespace pmo;

struct Probe {
  enum In { kIn };
  enum Param { kMode, kGain };
  enum Out { kOut, kState };
  static constexpr PortInfo inlets[] = {{"in", "In"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}, {"state", "Prepared"}};
  static constexpr const char* mode_options[] = {"First", "Second", "Third"};
  static constexpr ParamInfo params[] = {
      {"mode", "Mode", 0.0f, 2.0f, 0.0f, Unit::Choice, mode_options, Curve::linear(), true},
      {"gain", "Gain", 0.0f, 2.0f, 1.0f}};
  static constexpr ModuleInfo info = {"t57_probe", "Structural Probe", inlets, outlets, params};

  Probe() { live.fetch_add(1, std::memory_order_relaxed); }
  Probe(const Probe& other) : prepared_(other.prepared_), gain_(other.gain_) {
    live.fetch_add(1, std::memory_order_relaxed);
  }
  Probe(Probe&& other) noexcept : prepared_(other.prepared_), gain_(other.gain_) {
    live.fetch_add(1, std::memory_order_relaxed);
  }
  ~Probe() { live.fetch_sub(1, std::memory_order_relaxed); }
  Probe& operator=(const Probe& other) {
    prepared_ = other.prepared_;
    gain_ = other.gain_;
    return *this;
  }

  void prepare(const Setup& setup) {
    prepared_ = size_t(kMode) < setup.structural.size() ? setup.structural[kMode] : 0;
    const float gains[] = {0.25f, 0.5f, 0.75f};
    gain_ = gains[size_t(std::clamp(prepared_, 0, 2))];
    prepares.fetch_add(1, std::memory_order_relaxed);
    last_prepared.store(prepared_, std::memory_order_relaxed);
  }
  void reset() {}
  void process(const LaneIo& io) {
    const float* in = io.in(kIn);
    const float* gain = io.param(kGain);
    float* out = io.out(kOut);
    float* state = io.out(kState);
    for (int i = 0; i < io.frames; ++i) {
      out[i] = in[i] * gain[i] * gain_;
      state[i] = float(prepared_);
    }
  }

 private:
  int prepared_ = 0;
  float gain_ = 0.25f;
};
PMO_MODULE(Probe);

struct SimdProbe {
  enum In { kIn };
  enum Param { kMode };
  enum Out { kOut, kState };
  static constexpr PortInfo inlets[] = {{"in", "In"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}, {"state", "Prepared"}};
  static constexpr const char* mode_options[] = {"First", "Second", "Third"};
  static constexpr ParamInfo params[] = {
      {"mode", "Mode", 0.0f, 2.0f, 0.0f, Unit::Choice, mode_options, Curve::linear(), true}};
  static constexpr ModuleInfo info = {"t57_simd_probe", "SIMD Structural Probe", inlets, outlets, params};

  SimdProbe() { live.fetch_add(1, std::memory_order_relaxed); }
  SimdProbe(const SimdProbe& other) : prepared_(other.prepared_), gain_(other.gain_) {
    live.fetch_add(1, std::memory_order_relaxed);
  }
  SimdProbe(SimdProbe&& other) noexcept : prepared_(other.prepared_), gain_(other.gain_) {
    live.fetch_add(1, std::memory_order_relaxed);
  }
  ~SimdProbe() { live.fetch_sub(1, std::memory_order_relaxed); }
  SimdProbe& operator=(const SimdProbe& other) {
    prepared_ = other.prepared_;
    gain_ = other.gain_;
    return *this;
  }

  void prepare(const Setup& setup) {
    prepared_ = size_t(kMode) < setup.structural.size() ? setup.structural[kMode] : 0;
    const float gains[] = {0.25f, 0.5f, 0.75f};
    gain_ = gains[size_t(std::clamp(prepared_, 0, 2))];
    prepares.fetch_add(1, std::memory_order_relaxed);
    last_prepared.store(prepared_, std::memory_order_relaxed);
  }
  void reset(m4) {}
  void process(const GroupIo& io) {
    const f4* in = io.in(kIn);
    f4* out = io.out(kOut);
    f4* state = io.out(kState);
    for (int i = 0; i < io.frames; ++i) {
      out[i] = in[i] * f4(gain_);
      state[i] = f4(float(prepared_));
    }
  }

 private:
  int prepared_ = 0;
  float gain_ = 0.25f;
};
PMO_MODULE(SimdProbe);

struct Tap {
  enum In { kIn };
  enum Out { kOut };
  static constexpr PortInfo inlets[] = {{"in", "In"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr ModuleInfo info = {"t57_tap", "Tap", inlets, outlets, {}};
  void prepare(const Setup&) { pos_ = 0; }
  void reset() { pos_ = 0; }
  void process(const LaneIo& io) {
    const float* in = io.in(kIn);
    float* out = io.out(kOut);
    for (int i = 0; i < io.frames; ++i) {
      out[i] = in[i];
      if (pos_ < tap.size()) tap[pos_] = in[i];
      ++pos_;
    }
  }

 private:
  size_t pos_ = 0;
};
PMO_MODULE(Tap);

struct NoteInProbe {
  enum In { kPitch, kGate, kPressure, kSlide };
  enum Out { kOut };
  static constexpr PortInfo inlets[] = {{"pitch", "Pitch"},
                                        {"gate", "Gate"},
                                        {"pressure", "Pressure"},
                                        {"slide", "Slide"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr ModuleInfo info = {"t57_note_in_probe", "Note In Probe", inlets, outlets, {}};
  void prepare(const Setup&) {}
  void reset() {}
  void process(const LaneIo& io) {
    const int n = io.frames - 1;
    if (note_in_log != nullptr)
      note_in_log->lanes.push_back({io.in(kPitch)[n], io.in(kGate)[n], io.in(kPressure)[n],
                                    io.in(kSlide)[n]});
    float* out = io.out(kOut);
    for (int i = 0; i < io.frames; ++i) out[i] = 1.0f;
  }
};
PMO_MODULE(NoteInProbe);

struct TransportProbe {
  enum Param { kMode };
  enum Out { kOut };
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr const char* mode_options[] = {"Old", "New"};
  static constexpr ParamInfo params[] = {
      {"mode", "Mode", 0.0f, 1.0f, 0.0f, Unit::Choice, mode_options, Curve::linear(), true}};
  static constexpr ModuleInfo info = {"t57_transport", "Transport Probe", {}, outlets, params};
  void prepare(const Setup& setup) {
    prepared_ = size_t(kMode) < setup.structural.size() ? setup.structural[kMode] : 0;
  }
  void reset() {}
  void process(const LaneIo& io) {
    const Transport& transport = io.transport();
    const float value = transport.tempo + 100.0f * float(transport.beat);
    float* out = io.out(kOut);
    for (int i = 0; i < io.frames; ++i) out[i] = prepared_ == 0 ? value : 0.0f;
  }

 private:
  int prepared_ = 0;
};
PMO_MODULE(TransportProbe);

struct RngProbe {
  enum Param { kMode };
  enum Out { kOut };
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr const char* mode_options[] = {"Old", "New"};
  static constexpr ParamInfo params[] = {
      {"mode", "Mode", 0.0f, 1.0f, 1.0f, Unit::Choice, mode_options, Curve::linear(), true}};
  static constexpr ModuleInfo info = {"t57_rng", "RNG Probe", {}, outlets, params};
  RngProbe() { live.fetch_add(1, std::memory_order_relaxed); }
  RngProbe(const RngProbe& other) : prepared_(other.prepared_) {
    live.fetch_add(1, std::memory_order_relaxed);
  }
  RngProbe(RngProbe&& other) noexcept : prepared_(other.prepared_) {
    live.fetch_add(1, std::memory_order_relaxed);
  }
  ~RngProbe() { live.fetch_sub(1, std::memory_order_relaxed); }
  RngProbe& operator=(const RngProbe& other) {
    prepared_ = other.prepared_;
    return *this;
  }
  void prepare(const Setup& setup) {
    prepared_ = size_t(kMode) < setup.structural.size() ? setup.structural[kMode] : 0;
    prepares.fetch_add(1, std::memory_order_relaxed);
    last_prepared.store(prepared_, std::memory_order_relaxed);
  }
  void reset() {}
  void process(const LaneIo& io) {
    const float v = io.rng().uniform() + float(prepared_);
    float* out = io.out(kOut);
    for (int i = 0; i < io.frames; ++i) out[i] = v;
  }

 private:
  int prepared_ = 0;
};
PMO_MODULE(RngProbe);

}
