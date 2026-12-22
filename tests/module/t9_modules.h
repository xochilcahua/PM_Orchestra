// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/lanes.h>
#include <pmo/module.h>

#include <nlohmann/json.hpp>

#include <memory>
#include <span>

namespace t9 {

using pmo::f4;
using pmo::m4;
using pmo::ModuleInfo;
using pmo::ParamInfo;
using pmo::PortInfo;
using pmo::Unit;

template <class T>
inline T one_pole_step(T& y, T x, T coef, T gain) {
  y = y + coef * (x - y);
  return gain * y;
}

struct OnePoleInfo {
  enum In { kIn };
  enum Param { kCoef, kGain };
  enum Out { kOut };
  static constexpr PortInfo inlets[] = {{"in", "In"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr ParamInfo params[] = {{"coef", "Coefficient", 0.0f, 1.0f, 0.5f, Unit::Plain},
                                         {"gain", "Gain", 0.0f, 2.0f, 1.0f, Unit::Plain}};
};

struct OnePoleScalar : OnePoleInfo {
  static constexpr ModuleInfo info = {"t9_one_pole_scalar", "One Pole (scalar)", inlets, outlets, params};
  void prepare(const pmo::Setup&) { y_ = 0.0f; }
  void reset() { y_ = 0.0f; }
  void process(const pmo::LaneIo& io) {
    const float* x = io.in(kIn);
    const float* c = io.param(kCoef);
    const float* g = io.param(kGain);
    float* o = io.out(kOut);
    for (int i = 0; i < io.frames; ++i) o[i] = one_pole_step(y_, x[i], c[i], g[i]);
  }
  float y_ = 0.0f;
};

struct OnePoleSimd : OnePoleInfo {
  static constexpr ModuleInfo info = {"t9_one_pole_simd", "One Pole (SIMD)", inlets, outlets, params};
  void prepare(const pmo::Setup&) { reset(m4::all()); }
  void reset(m4 lanes) { y_ = select(lanes, f4(0.0f), y_); }
  void process(const pmo::GroupIo& io) {
    const f4* x = io.in(kIn);
    const f4* c = io.param(kCoef);
    const f4* g = io.param(kGain);
    f4* o = io.out(kOut);
    f4 y = y_;
    for (int i = 0; i < io.frames; ++i) o[i] = one_pole_step(y, x[i], c[i], g[i]);
    y_ = y;
  }
  f4 y_{0.0f};
};

struct GateProbeInfo {
  enum In { kGate };
  enum Out { kRise, kFall };
  static constexpr PortInfo inlets[] = {{"gate", "Gate"}};
  static constexpr PortInfo outlets[] = {{"rise", "Rise"}, {"fall", "Fall"}};
  static constexpr std::span<const ParamInfo> params{};
};

struct GateProbeScalar : GateProbeInfo {
  static constexpr ModuleInfo info = {"t9_gate_probe_scalar", "Gate Probe (scalar)", inlets, outlets, params};
  void prepare(const pmo::Setup&) { gate_.reset(); }
  void reset() { gate_.reset(); }
  void process(const pmo::LaneIo& io) {
    const float* g = io.in(kGate);
    float* rise = io.out(kRise);
    float* fall = io.out(kFall);
    for (int i = 0; i < io.frames; ++i) {
      const pmo::Edge e = gate_.step(g[i]);
      rise[i] = e == pmo::Edge::Rise ? 1.0f : 0.0f;
      fall[i] = e == pmo::Edge::Fall ? 1.0f : 0.0f;
    }
  }
  pmo::GateReader gate_;
};

struct GateProbeSimd : GateProbeInfo {
  static constexpr ModuleInfo info = {"t9_gate_probe_simd", "Gate Probe (SIMD)", inlets, outlets, params};
  void prepare(const pmo::Setup&) { gate_.reset(m4::all()); }
  void reset(m4 lanes) { gate_.reset(lanes); }
  void process(const pmo::GroupIo& io) {
    const f4* g = io.in(kGate);
    f4* rise = io.out(kRise);
    f4* fall = io.out(kFall);
    for (int i = 0; i < io.frames; ++i) {
      const pmo::GateReader4::Edges e = gate_.step(g[i]);
      rise[i] = select(e.rise, f4(1.0f), f4(0.0f));
      fall[i] = select(e.fall, f4(1.0f), f4(0.0f));
    }
  }
  pmo::GateReader4 gate_;
};

struct TransportProbeInfo {
  enum Out { kTempo, kBeat, kPlaying };
  static constexpr std::span<const PortInfo> inlets{};
  static constexpr PortInfo outlets[] = {{"tempo", "Tempo"}, {"beat", "Beat"}, {"playing", "Playing"}};
  static constexpr std::span<const ParamInfo> params{};
};

struct TransportProbeScalar : TransportProbeInfo {
  static constexpr ModuleInfo info = {"t9_transport_probe_scalar", "Transport Probe (scalar)", inlets, outlets,
                                      params};
  void prepare(const pmo::Setup&) {}
  void reset() {}
  void process(const pmo::LaneIo& io) {
    const pmo::Transport& t = io.transport();
    for (int i = 0; i < io.frames; ++i) {
      io.out(kTempo)[i] = float(t.tempo);
      io.out(kBeat)[i] = float(t.beat);
      io.out(kPlaying)[i] = t.playing ? 1.0f : 0.0f;
    }
  }
};

struct TransportProbeSimd : TransportProbeInfo {
  static constexpr ModuleInfo info = {"t9_transport_probe_simd", "Transport Probe (SIMD)", inlets, outlets, params};
  void prepare(const pmo::Setup&) {}
  void reset(m4) {}
  void process(const pmo::GroupIo& io) {
    const pmo::Transport& t = io.transport();
    for (int i = 0; i < io.frames; ++i) {
      io.out(kTempo)[i] = f4(float(t.tempo));
      io.out(kBeat)[i] = f4(float(t.beat));
      io.out(kPlaying)[i] = f4(t.playing ? 1.0f : 0.0f);
    }
  }
};

struct IoProbeInfo {
  enum In { kA, kB };
  enum Param { kP };
  enum Out { kAConnected, kBConnected, kBCopy, kValue, kSteady, kRate, kMaxFrames };
  static constexpr PortInfo inlets[] = {{"a", "A"}, {"b", "B"}};
  static constexpr PortInfo outlets[] = {{"a_connected", "A connected"}, {"b_connected", "B connected"},
                                         {"b_copy", "B copy"},           {"value", "Value"},
                                         {"steady", "Steady"},           {"rate", "Rate"},
                                         {"max_frames", "Max frames"}};
  static constexpr ParamInfo params[] = {{"p", "P", 0.0f, 10.0f, 3.0f, Unit::Plain}};
};

struct IoProbeScalar : IoProbeInfo {
  static constexpr ModuleInfo info = {"t9_io_probe_scalar", "IO Probe (scalar)", inlets, outlets, params};
  void prepare(const pmo::Setup& s) { setup_ = s; }
  void reset() {}
  void process(const pmo::LaneIo& io) {
    for (int i = 0; i < io.frames; ++i) {
      io.out(kAConnected)[i] = io.connected(kA) ? 1.0f : 0.0f;
      io.out(kBConnected)[i] = io.connected(kB) ? 1.0f : 0.0f;
      io.out(kBCopy)[i] = io.in(kB)[i];
      io.out(kValue)[i] = io.value(kP);
      io.out(kSteady)[i] = io.steady(kP) ? 1.0f : 0.0f;
      io.out(kRate)[i] = setup_.sample_rate;
      io.out(kMaxFrames)[i] = float(setup_.max_frames);
    }
  }
  pmo::Setup setup_{};
};

struct IoProbeSimd : IoProbeInfo {
  static constexpr ModuleInfo info = {"t9_io_probe_simd", "IO Probe (SIMD)", inlets, outlets, params};
  void prepare(const pmo::Setup& s) { setup_ = s; }
  void reset(m4) {}
  void process(const pmo::GroupIo& io) {
    for (int i = 0; i < io.frames; ++i) {
      io.out(kAConnected)[i] = f4(io.connected(kA) ? 1.0f : 0.0f);
      io.out(kBConnected)[i] = f4(io.connected(kB) ? 1.0f : 0.0f);
      io.out(kBCopy)[i] = io.in(kB)[i];
      io.out(kValue)[i] = io.value(kP);
      io.out(kSteady)[i] = f4(io.steady(kP) ? 1.0f : 0.0f);
      io.out(kRate)[i] = f4(setup_.sample_rate);
      io.out(kMaxFrames)[i] = f4(float(setup_.max_frames));
    }
  }
  pmo::Setup setup_{};
};

struct NoiseInfo {
  enum Out { kOut };
  static constexpr std::span<const PortInfo> inlets{};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr std::span<const ParamInfo> params{};
};

struct NoiseScalar : NoiseInfo {
  static constexpr ModuleInfo info = {"t9_noise_scalar", "Noise (scalar)", inlets, outlets, params};
  void prepare(const pmo::Setup&) {}
  void reset() {}
  void process(const pmo::LaneIo& io) {
    float* o = io.out(kOut);
    for (int i = 0; i < io.frames; ++i) o[i] = io.rng().uniform();
  }
};

struct NoiseSimd : NoiseInfo {
  static constexpr ModuleInfo info = {"t9_noise_simd", "Noise (SIMD)", inlets, outlets, params};
  void prepare(const pmo::Setup&) {}
  void reset(m4) {}
  void process(const pmo::GroupIo& io) {
    f4* o = io.out(kOut);
    for (int i = 0; i < io.frames; ++i) o[i] = io.rng().uniform();
  }
};

struct DataGainInfo {
  enum In { kIn };
  enum Out { kOut };
  static constexpr PortInfo inlets[] = {{"in", "In"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr std::span<const ParamInfo> params{};
  struct Data {
    float gain = 1.0f;
  };
  static std::shared_ptr<const Data> load(const pmo::Json& j, const pmo::Setup&) {
    return std::make_shared<const Data>(Data{j.at("gain").get<float>()});
  }
};

struct DataGainScalar : DataGainInfo {
  static constexpr ModuleInfo info = {"t9_data_gain_scalar", "Data Gain (scalar)", inlets, outlets, params};
  void prepare(const pmo::Setup&) {}
  void reset() {}
  void process(const pmo::LaneIo& io) {
    const Data* d = io.data<Data>();
    const float g = d ? d->gain : 1.0f;
    for (int i = 0; i < io.frames; ++i) io.out(kOut)[i] = io.in(kIn)[i] * g;
  }
};

struct DataGainSimd : DataGainInfo {
  static constexpr ModuleInfo info = {"t9_data_gain_simd", "Data Gain (SIMD)", inlets, outlets, params};
  void prepare(const pmo::Setup&) {}
  void reset(m4) {}
  void process(const pmo::GroupIo& io) {
    const Data* d = io.data<Data>();
    const f4 g(d ? d->gain : 1.0f);
    for (int i = 0; i < io.frames; ++i) io.out(kOut)[i] = io.in(kIn)[i] * g;
  }
};

struct Tail {
  enum Out { kOut };
  static constexpr std::span<const PortInfo> inlets{};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr std::span<const ParamInfo> params{};
  static constexpr ModuleInfo info = {"t9_tail", "Tail", inlets, outlets, params};
  void prepare(const pmo::Setup&) {}
  void reset() {}
  void process(const pmo::LaneIo& io) {
    for (int i = 0; i < io.frames; ++i) io.out(kOut)[i] = 0.0f;
  }
  int max_silent_frames() const { return 480; }
};

}
