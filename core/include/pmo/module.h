// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/lanes.h>
#include <pmo/rng.h>

#include <nlohmann/json_fwd.hpp>

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <span>

namespace pmo {

using Json = nlohmann::json;

enum class Unit : uint8_t {
  Plain,
  Semitones,
  Decibels,
  Seconds,
  Hertz,
  Choice,
};

struct Curve {
  enum class Kind : uint8_t { Linear, Logarithmic, Middle, TwoSided, Core };

  Kind kind = Kind::Linear;
  float a = 0.0f;
  float b = 0.0f;

  static constexpr Curve linear() { return {}; }
  static constexpr Curve logarithmic() { return {Kind::Logarithmic}; }
  static constexpr Curve middle(float value) { return {Kind::Middle, value}; }
  static constexpr Curve two_sided(float half_way) { return {Kind::TwoSided, half_way}; }
  static constexpr Curve core(float low, float high) { return {Kind::Core, low, high}; }

  constexpr Curve scaled(double factor) const { return {kind, float(a * factor), float(b * factor)}; }
  constexpr bool operator==(const Curve&) const = default;
};

struct PortInfo {
  const char* id;
  const char* label;
  int copies = -1;
  bool only_scales = false;
};

struct ParamInfo {
  const char* id;
  const char* label;
  float min, max, def;
  Unit unit = Unit::Plain;
  std::span<const char* const> options = {};
  Curve curve = {};
  bool structural = false;
  bool jump = false;
};

struct ModuleInfo {
  const char* type;
  const char* label;
  std::span<const PortInfo> inlets, outlets;
  std::span<const ParamInfo> params;
  const char* group = "";
  const char* help = "";
  bool runs_by_itself = false;
};

struct Setup {
  float sample_rate;
  int max_frames;
  std::span<const int> structural = {};
};

inline constexpr int kEventWaiting = std::numeric_limits<int>::max();

struct Transport {
  double tempo = 120.0;
  double beat = 0.0;
  bool playing = false;
};

using LaneBits = uint8_t;
inline constexpr LaneBits kAllLanes = 0xF;

struct GroupSignals;

class LaneIo {
 public:
  int frames;

  const float* in(int inlet) const { return in_ + inlet * stride_; }
  inline bool connected(int inlet) const;
  const float* param(int p) const { return param_ + p * stride_; }
  float value(int p) const { return param(p)[frames - 1]; }
  inline bool steady(int p) const;
  float* out(int outlet) const { return out_ + outlet * stride_; }
  inline Rng& rng() const;
  inline const Transport& transport() const;
  template <class D>
  inline const D* data() const;

  LaneIo(const GroupSignals& s, int lane, bool fresh, const float* in, const float* param, float* out,
         ptrdiff_t stride);

 private:
  const float* in_;
  const float* param_;
  float* out_;
  ptrdiff_t stride_;
  const GroupSignals* s_;
  int lane_;
  bool fresh_;
};

class GroupRng {
 public:
  explicit GroupRng(Rng* lanes) : lanes_(lanes) {}
  f4 uniform() const {
    return {lanes_[0].uniform(), lanes_[1].uniform(), lanes_[2].uniform(), lanes_[3].uniform()};
  }
  void uniform2(f4& a, f4& b) const {
    float a0, a1, a2, a3, b0, b1, b2, b3;
    lanes_[0].uniform2(a0, b0);
    lanes_[1].uniform2(a1, b1);
    lanes_[2].uniform2(a2, b2);
    lanes_[3].uniform2(a3, b3);
    a = f4(a0, a1, a2, a3);
    b = f4(b0, b1, b2, b3);
  }

 private:
  Rng* lanes_;
};

class GroupIo {
 public:
  int frames;

  inline const f4* in(int inlet) const;
  inline bool connected(int inlet) const;
  inline const f4* param(int p) const;
  f4 value(int p) const { return param(p)[frames - 1]; }
  inline bool steady(int p) const;
  inline LaneBits steady_lanes(int p) const;
  inline LaneBits fresh() const;
  inline const GroupSignals& signals() const;
  inline f4* out(int outlet) const;
  inline GroupRng rng() const;
  inline const Transport& transport() const;
  template <class D>
  inline const D* data() const;

  GroupIo(const GroupSignals& s, LaneBits fresh);

 private:
  const GroupSignals* s_;
  LaneBits fresh_;
};

enum class Edge : uint8_t { None, Rise, Fall };

class GateReader {
 public:
  Edge step(float gate) {
    const bool was = high_;
    high_ = gate > 0.5f;
    return high_ == was ? Edge::None : high_ ? Edge::Rise : Edge::Fall;
  }
  bool high() const { return high_; }
  void set_high(bool high) { high_ = high; }
  void reset() { high_ = false; }

 private:
  bool high_ = false;
};

class GateReader4 {
 public:
  struct Edges {
    m4 rise, fall;
  };
  Edges step(f4 gate) {
    const m4 was = high_;
    high_ = gate > f4(0.5f);
    return {m4(simde_mm_andnot_ps(was.v, high_.v)), m4(simde_mm_andnot_ps(high_.v, was.v))};
  }
  m4 high() const { return high_; }
  void reset(m4 lanes) { high_ = m4(simde_mm_andnot_ps(lanes.v, high_.v)); }

 private:
  m4 high_;
};

template <class M>
concept ScalarModule = std::default_initializable<M> && requires(M m, const Setup& setup, const LaneIo& io) {
  { M::info } -> std::convertible_to<const ModuleInfo&>;
  m.prepare(setup);
  m.reset();
  m.process(io);
};

template <class M>
concept SimdModule = std::default_initializable<M> && requires(M m, const Setup& setup, const GroupIo& io) {
  { M::info } -> std::convertible_to<const ModuleInfo&>;
  m.prepare(setup);
  m.reset(m4{});
  m.process(io);
};

}

#include <pmo/module_instance.h>

#define PMO_MODULE(M) \
  [[maybe_unused]] static const bool pmo_registered_##M = ::pmo::detail::register_module(::pmo::entry_of<M>())
