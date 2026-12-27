// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "formula.h"

#include <pmo/dsp/finite.h>
#include <pmo/dsp/lane_mask.h>
#include <pmo/math.h>
#include <pmo/module.h>

#include <array>
#include <cstdint>
#include <memory>
#include <type_traits>

namespace pmo::expression_block {

const Program& default_program();
std::shared_ptr<const Program> load_expression_data(const Json& data, const Setup& setup);

inline int fade_frames_for(float sample_rate) {
  const double sr = sample_rate > 0.0f ? double(sample_rate) : 48000.0;
  const double x = 0.005 * sr;
  const double f = double(int64_t(x));
  const int n = int((x - f >= 0.5) ? f + 1.0 : f);
  return n > 1 ? n : 1;
}

inline void store_val(float v, float* dst) { dst[0] = v; }
inline void store_val(f4 v, float* dst) { v.store(dst); }
inline float load_val(const float* src, float) { return src[0]; }
inline f4 load_val(const float* src, f4) { return f4::load(src); }
inline bool mask_lane(bool m, int) { return m; }
inline bool mask_lane(const m4& m, int l) { return m[l]; }

struct ExpressionInfo {
  enum In { kA, kB, kC, kD };
  enum Param { kX, kY };
  enum Out { kOut };
  static constexpr PortInfo inlets[] = {{"a", "A"}, {"b", "B"}, {"c", "C"}, {"d", "D"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr ParamInfo params[] = {
      {"x", "X", -100.0f, 100.0f, 0.0f, Unit::Plain, {}, Curve::two_sided(1.0f)},
      {"y", "Y", -100.0f, 100.0f, 0.0f, Unit::Plain, {}, Curve::two_sided(1.0f)}};
};

template <class T>
struct ExpressionState {
  static constexpr int kWidth = std::is_same_v<T, f4> ? pmo::kLanes : 1;
  using Cond = pmo::dsp::LaneMask<T>;

  int fade_frames = 240;
  std::array<float, kWidth> prev_out{};
  std::array<float, kWidth> fade_from{};
  std::array<int, kWidth> fade_pos{};
  std::array<bool, kWidth> fade_active{};
  std::array<const Program*, kWidth> seen_data{};
  std::array<uint64_t, kWidth> seen_rev{};
  std::array<bool, kWidth> has_seen{};

  void prepare_state(float sr) {
    fade_frames = fade_frames_for(sr);
    default_program();
    reset_all();
  }

  void reset_lane_index(int l) {
    const size_t idx = size_t(l);
    prev_out[idx] = 0.0f;
    fade_from[idx] = 0.0f;
    fade_pos[idx] = 0;
    fade_active[idx] = false;
    seen_data[idx] = nullptr;
    seen_rev[idx] = 0;
    has_seen[idx] = false;
  }

  void reset_all() {
    for (int l = 0; l < kWidth; ++l) reset_lane_index(l);
  }

  void reset_lanes(Cond lanes) {
    for (int l = 0; l < kWidth; ++l) {
      if (mask_lane(lanes, l)) reset_lane_index(l);
    }
  }
};

template <class Io, class T>
inline void eval_program(const Program& prog, const Io& io, int offset, int frames, T* out) {
  using Cond = pmo::dsp::LaneMask<T>;
  alignas(16) T stack[kMaxStack][pmo::kMaxFrames];
  const T zero(0.0f);
  const T one(1.0f);
  const T half(0.5f);
  int sp = 0;

  for (uint8_t pc = 0; pc < prog.count; ++pc) {
    const Instr ins = prog.code[pc];
    switch (ins.op) {
      case Op::Const: {
        const T c(prog.consts[ins.arg]);
        T* dst = stack[sp++];
        for (int i = 0; i < frames; ++i) dst[i] = c;
        break;
      }
      case Op::Var: {
        const T* src = ins.arg < 4 ? (io.in(ins.arg) + offset) : (io.param(ins.arg - 4) + offset);
        T* dst = stack[sp++];
        for (int i = 0; i < frames; ++i) dst[i] = pmo::dsp::finite(src[i]);
        break;
      }
      case Op::Neg: {
        T* dst = stack[sp - 1];
        for (int i = 0; i < frames; ++i) dst[i] = -dst[i];
        break;
      }
      case Op::Add: {
        T* a = stack[sp - 2];
        const T* b = stack[sp - 1];
        for (int i = 0; i < frames; ++i) a[i] = a[i] + b[i];
        --sp;
        break;
      }
      case Op::Sub: {
        T* a = stack[sp - 2];
        const T* b = stack[sp - 1];
        for (int i = 0; i < frames; ++i) a[i] = a[i] - b[i];
        --sp;
        break;
      }
      case Op::Mul: {
        T* a = stack[sp - 2];
        const T* b = stack[sp - 1];
        for (int i = 0; i < frames; ++i) a[i] = a[i] * b[i];
        --sp;
        break;
      }
      case Op::Div: {
        T* a = stack[sp - 2];
        const T* b = stack[sp - 1];
        for (int i = 0; i < frames; ++i) {
          const T ca = pmo::dsp::finite(a[i]);
          const T cb = pmo::dsp::finite(b[i]);
          const Cond bz = cb == zero;
          const T safe_b = math::select(bz, one, cb);
          a[i] = pmo::dsp::finite(math::select(bz, zero, ca / safe_b));
        }
        --sp;
        break;
      }
      case Op::Mod: {
        T* a = stack[sp - 2];
        const T* b = stack[sp - 1];
        for (int i = 0; i < frames; ++i) {
          const T ca = pmo::dsp::finite(a[i]);
          const T cb = pmo::dsp::finite(b[i]);
          const Cond bz = cb == zero;
          const T safe_b = math::select(bz, one, cb);
          const T rem = ca - safe_b * math::floor(ca / safe_b);
          const Cond ok_pos =
              pmo::dsp::mask_and(cb > zero, pmo::dsp::mask_and(rem >= zero, rem < cb));
          const Cond ok_neg =
              pmo::dsp::mask_and(cb < zero, pmo::dsp::mask_and(rem <= zero, rem > cb));
          a[i] = pmo::dsp::finite(math::select(pmo::dsp::mask_or(ok_pos, ok_neg), rem, zero));
        }
        --sp;
        break;
      }
      case Op::Pow: {
        T* a = stack[sp - 2];
        const T* b = stack[sp - 1];
        const T two(2.0f);
        const T three(3.0f);
        const T four(4.0f);
        const T five(5.0f);
        const T six(6.0f);
        const T seven(7.0f);
        const T eight(8.0f);
        for (int i = 0; i < frames; ++i) {
          const T ca = pmo::dsp::finite(a[i]);
          const T cb = pmo::dsp::finite(b[i]);
          const Cond bz = cb == zero;
          const Cond az = ca == zero;
          const T ab = math::abs(cb);
          const Cond is_int = cb == math::floor(cb);
          const T half_b = cb * half;
          const Cond is_even_int = pmo::dsp::mask_and(is_int, half_b == math::floor(half_b));
          const Cond is_small_int =
              pmo::dsp::mask_and(is_int, pmo::dsp::mask_and(ab >= one, ab <= eight));
          const T a2 = ca * ca;
          const T a3 = a2 * ca;
          const T a4 = a2 * a2;
          const T a6 = a4 * a2;
          const T a8 = a4 * a4;
          T prod = one;
          prod = math::select(ab == one, ca, prod);
          prod = math::select(ab == two, a2, prod);
          prod = math::select(ab == three, a3, prod);
          prod = math::select(ab == four, a4, prod);
          prod = math::select(ab == five, a4 * ca, prod);
          prod = math::select(ab == six, a6, prod);
          prod = math::select(ab == seven, a6 * ca, prod);
          prod = math::select(ab == eight, a8, prod);
          const Cond prod_zero = prod == zero;
          const T inv_prod =
              math::select(prod_zero, zero, one / math::select(prod_zero, one, prod));
          const T exact = math::select(cb < zero, inv_prod, prod);
          const T mag = math::exp2(cb * math::log2(math::abs(ca)));
          const Cond neg_result =
              pmo::dsp::mask_and(ca < zero, pmo::dsp::mask_not(is_even_int));
          const T general = math::select(neg_result, -mag, mag);
          const T val = math::select(is_small_int, exact, general);
          a[i] = pmo::dsp::finite(math::select(bz, one, math::select(az, zero, val)));
        }
        --sp;
        break;
      }
      case Op::Lt: {
        T* a = stack[sp - 2];
        const T* b = stack[sp - 1];
        for (int i = 0; i < frames; ++i) a[i] = math::select(a[i] < b[i], one, zero);
        --sp;
        break;
      }
      case Op::Le: {
        T* a = stack[sp - 2];
        const T* b = stack[sp - 1];
        for (int i = 0; i < frames; ++i) a[i] = math::select(a[i] <= b[i], one, zero);
        --sp;
        break;
      }
      case Op::Gt: {
        T* a = stack[sp - 2];
        const T* b = stack[sp - 1];
        for (int i = 0; i < frames; ++i) a[i] = math::select(a[i] > b[i], one, zero);
        --sp;
        break;
      }
      case Op::Ge: {
        T* a = stack[sp - 2];
        const T* b = stack[sp - 1];
        for (int i = 0; i < frames; ++i) a[i] = math::select(a[i] >= b[i], one, zero);
        --sp;
        break;
      }
      case Op::Eq: {
        T* a = stack[sp - 2];
        const T* b = stack[sp - 1];
        for (int i = 0; i < frames; ++i) a[i] = math::select(a[i] == b[i], one, zero);
        --sp;
        break;
      }
      case Op::Ne: {
        T* a = stack[sp - 2];
        const T* b = stack[sp - 1];
        for (int i = 0; i < frames; ++i) a[i] = math::select(a[i] != b[i], one, zero);
        --sp;
        break;
      }
      case Op::Abs: {
        T* a = stack[sp - 1];
        for (int i = 0; i < frames; ++i) a[i] = math::abs(a[i]);
        break;
      }
      case Op::Sqrt: {
        T* a = stack[sp - 1];
        for (int i = 0; i < frames; ++i) {
          const T ca = pmo::dsp::finite(a[i]);
          const Cond neg = ca < zero;
          const T safe = math::select(neg, zero, ca);
          a[i] = pmo::dsp::finite(math::select(neg, zero, math::sqrt(safe)));
        }
        break;
      }
      case Op::Floor: {
        T* a = stack[sp - 1];
        for (int i = 0; i < frames; ++i) a[i] = math::floor(a[i]);
        break;
      }
      case Op::Exp2: {
        T* a = stack[sp - 1];
        for (int i = 0; i < frames; ++i) {
          a[i] = pmo::dsp::finite(math::exp2(pmo::dsp::finite(a[i])));
        }
        break;
      }
      case Op::Log2: {
        T* a = stack[sp - 1];
        for (int i = 0; i < frames; ++i) {
          const T ca = pmo::dsp::finite(a[i]);
          const Cond lez = ca <= zero;
          const T safe = math::select(lez, one, ca);
          a[i] = pmo::dsp::finite(math::select(lez, zero, math::log2(safe)));
        }
        break;
      }
      case Op::Sin: {
        T* a = stack[sp - 1];
        for (int i = 0; i < frames; ++i) a[i] = math::sin(a[i]);
        break;
      }
      case Op::Cos: {
        T* a = stack[sp - 1];
        for (int i = 0; i < frames; ++i) a[i] = math::cos(a[i]);
        break;
      }
      case Op::TanPi: {
        T* a = stack[sp - 1];
        for (int i = 0; i < frames; ++i) {
          a[i] = pmo::dsp::finite(math::tan_pi(pmo::dsp::finite(a[i])));
        }
        break;
      }
      case Op::Tanh: {
        T* a = stack[sp - 1];
        for (int i = 0; i < frames; ++i) a[i] = math::tanh(a[i]);
        break;
      }
      case Op::Atan: {
        T* a = stack[sp - 1];
        for (int i = 0; i < frames; ++i) a[i] = math::atan(a[i]);
        break;
      }
      case Op::NoteToFreq: {
        T* a = stack[sp - 1];
        for (int i = 0; i < frames; ++i) a[i] = math::note_to_freq(pmo::dsp::finite(a[i]));
        break;
      }
      case Op::DbToGain: {
        T* a = stack[sp - 1];
        for (int i = 0; i < frames; ++i) a[i] = math::db_to_gain(pmo::dsp::finite(a[i]));
        break;
      }
      case Op::Min: {
        T* a = stack[sp - 2];
        const T* b = stack[sp - 1];
        for (int i = 0; i < frames; ++i) a[i] = math::min(a[i], b[i]);
        --sp;
        break;
      }
      case Op::Max: {
        T* a = stack[sp - 2];
        const T* b = stack[sp - 1];
        for (int i = 0; i < frames; ++i) a[i] = math::max(a[i], b[i]);
        --sp;
        break;
      }
      case Op::Select: {
        T* c = stack[sp - 3];
        const T* u = stack[sp - 2];
        const T* v = stack[sp - 1];
        for (int i = 0; i < frames; ++i) c[i] = math::select(c[i] > half, u[i], v[i]);
        sp -= 2;
        break;
      }
    }
  }
  const T* top = stack[0];
  for (int i = 0; i < frames; ++i) out[i] = pmo::dsp::finite(top[i]);
}

template <class Io>
inline void process_expression(const Io& io,
                               ExpressionState<std::remove_pointer_t<decltype(io.out(0))>>& state) {
  if (io.frames <= 0) return;
  using T = std::remove_pointer_t<decltype(io.out(0))>;
  constexpr int kWidth = ExpressionState<T>::kWidth;

  const Program* raw = io.template data<Program>();
  const Program& prog = raw ? *raw : default_program();
  const Program* ptr = &prog;
  const uint64_t rev = prog.revision;

  bool any_fade = false;
  for (int l = 0; l < kWidth; ++l) {
    const size_t idx = size_t(l);
    if (!state.has_seen[idx]) {
      state.seen_data[idx] = ptr;
      state.seen_rev[idx] = rev;
      state.has_seen[idx] = true;
    } else if (state.seen_data[idx] != ptr || state.seen_rev[idx] != rev) {
      state.fade_from[idx] = state.prev_out[idx];
      state.fade_pos[idx] = 0;
      state.fade_active[idx] = true;
      state.seen_data[idx] = ptr;
      state.seen_rev[idx] = rev;
    }
    if (state.fade_active[idx]) any_fade = true;
  }

  T* out = io.out(ExpressionInfo::kOut);
  const float inv_fade_f = 1.0f / float(state.fade_frames);
  int offset = 0;
  while (offset < io.frames) {
    const int chunk =
        (io.frames - offset) < pmo::kMaxFrames ? (io.frames - offset) : pmo::kMaxFrames;
    eval_program(prog, io, offset, chunk, out + offset);
    if (any_fade) {
      for (int i = 0; i < chunk; ++i) {
        if (!any_fade) break;
        alignas(16) float v[kWidth];
        store_val(out[offset + i], v);
        any_fade = false;
        for (int l = 0; l < kWidth; ++l) {
          const size_t idx = size_t(l);
          if (state.fade_active[idx]) {
            const int pos = state.fade_pos[idx] + 1;
            const float t = pos >= state.fade_frames ? 1.0f : float(pos) * inv_fade_f;
            v[l] = state.fade_from[idx] + (v[l] - state.fade_from[idx]) * t;
            state.fade_pos[idx] = pos;
            if (pos >= state.fade_frames)
              state.fade_active[idx] = false;
            else
              any_fade = true;
          }
        }
        out[offset + i] = pmo::dsp::finite(load_val(v, T{}));
      }
    }
    offset += chunk;
  }
  alignas(16) float last[kWidth];
  store_val(out[io.frames - 1], last);
  for (int l = 0; l < kWidth; ++l) state.prev_out[size_t(l)] = last[l];
}

struct ExpressionScalar : ExpressionInfo {
  static constexpr ModuleInfo info = {
      "expression", "Expression", inlets, outlets, params, "Math",
      "Compiles and evaluates a typed math formula per sample on four Inlets and two Parameters."};
  static std::shared_ptr<const Program> load(const Json& data, const Setup& setup) {
    return load_expression_data(data, setup);
  }
  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset() { state_.reset_all(); }
  void process(const pmo::LaneIo& io) { process_expression(io, state_); }

 private:
  ExpressionState<float> state_;
};

struct Expression : ExpressionInfo {
  static constexpr ModuleInfo info = {
      "expression", "Expression", inlets, outlets, params, "Math",
      "Compiles and evaluates a typed math formula per sample on four Inlets and two Parameters."};
  static std::shared_ptr<const Program> load(const Json& data, const Setup& setup) {
    return load_expression_data(data, setup);
  }
  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset(m4 lanes) { state_.reset_lanes(lanes); }
  void process(const pmo::GroupIo& io) { process_expression(io, state_); }

 private:
  ExpressionState<f4> state_;
};

}
