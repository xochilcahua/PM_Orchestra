// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/dsp/adaa.h>
#include <pmo/dsp/dc_blocker.h>
#include <pmo/dsp/delay_line.h>
#include <pmo/dsp/halfband.h>
#include <pmo/dsp/one_pole.h>
#include <pmo/dsp/svf.h>
#include <pmo/lanes.h>
#include <pmo/math.h>

#include <memory>
#include <string>
#include <vector>

#include "support/dsp_common.h"

namespace pmot {

struct Renderer {
  virtual ~Renderer() = default;
  virtual std::string name() const = 0;
  virtual size_t out_len(size_t n_in) const { return n_in; }
  virtual void run1(int lane, const std::vector<float>& in, std::vector<float>& out) const = 0;
  virtual void run4(const std::vector<float> in[4], std::vector<float> out[4]) const = 0;
};

template <class D>
struct RendererT : Renderer {
  void run1(int lane, const std::vector<float>& in, std::vector<float>& out) const override {
    out.assign(out_len(in.size()), 0.0f);
    static_cast<const D*>(this)->template process<float>(lane, &in, &out, in.size());
  }
  void run4(const std::vector<float> in[4], std::vector<float> out[4]) const override {
    for (int l = 0; l < 4; ++l) out[l].assign(out_len(in[0].size()), 0.0f);
    static_cast<const D*>(this)->template process<pmo::f4>(0, in, out, in[0].size());
  }
};

template <class T, class Fn>
inline T lane_val(int lane0, Fn&& fn) {
  return build<T>([&](int l) { return float(fn(lane0 + l)); });
}
template <class T>
inline T load_in(const std::vector<float>* in, size_t n) {
  return build<T>([&](int l) { return in[l][n]; });
}
template <class T>
inline void store_out(std::vector<float>* out, size_t n, T y) {
  for (int l = 0; l < kLanesOf<T>; ++l) out[l][n] = lane(y, l);
}

enum class MathFn { Exp2, Log2, Sin, Cos, TanPi, Tanh, NoteToFreq, DbToGain };
struct MathRenderer : RendererT<MathRenderer> {
  MathFn fn; const char* label;
  MathRenderer(MathFn f, const char* l) : fn(f), label(l) {}
  std::string name() const override { return std::string("math_") + label; }
  template <class T>
  void process(int, const std::vector<float>* in, std::vector<float>* out, size_t n) const {
    for (size_t i = 0; i < n; ++i) {
      const T x = load_in<T>(in, i);
      T y;
      switch (fn) {
        case MathFn::Exp2: y = pmo::math::exp2(x * T(24.0f)); break;
        case MathFn::Log2: y = pmo::math::log2(tabs(x) * T(10000.0f) + T(1e-6f)); break;
        case MathFn::Sin: y = pmo::math::sin(x * T(3.14159265f)); break;
        case MathFn::Cos: y = pmo::math::cos(x * T(3.14159265f)); break;
        case MathFn::TanPi: y = pmo::math::tan_pi(tabs(x) * T(0.49f)); break;
        case MathFn::Tanh: y = pmo::math::tanh(x * T(5.0f)); break;
        case MathFn::NoteToFreq: y = pmo::math::note_to_freq(T(60.0f) + x * T(60.0f)); break;
        case MathFn::DbToGain: y = pmo::math::db_to_gain(x * T(60.0f)); break;
      }
      store_out<T>(out, i, y);
    }
  }
};

struct DelayIntRenderer : RendererT<DelayIntRenderer> {
  std::string name() const override { return "delay_int"; }
  template <class T>
  void process(int, const std::vector<float>* in, std::vector<float>* out, size_t n) const {
    pmo::dsp::DelayLine<T> dl;
    dl.prepare(64);
    for (size_t i = 0; i < n; ++i) {
      dl.push(load_in<T>(in, i));
      store_out<T>(out, i, dl.read(37));
    }
  }
};
struct DelayLagrangeRenderer : RendererT<DelayLagrangeRenderer> {
  std::string name() const override { return "delay_lagrange3"; }
  template <class T>
  void process(int lane0, const std::vector<float>* in, std::vector<float>* out, size_t n) const {
    pmo::dsp::DelayLine<T> dl;
    dl.prepare(64);
    for (size_t i = 0; i < n; ++i) {
      dl.push(load_in<T>(in, i));
      const T D = lane_val<T>(lane0, [&](int a) {
        return 3.0f + 37.0f * float((i * 3 + 500 * size_t(a)) % 1000) / 1000.0f;
      });
      store_out<T>(out, i, dl.read_lagrange3(D));
    }
  }
};

struct SvfRenderer : RendererT<SvfRenderer> {
  pmo::dsp::SvfMode mode; const char* label; bool modulated;
  SvfRenderer(pmo::dsp::SvfMode m, const char* l, bool mod) : mode(m), label(l), modulated(mod) {}
  std::string name() const override { return std::string("svf_") + label + (modulated ? "_mod" : ""); }
  template <class T>
  void process(int lane0, const std::vector<float>* in, std::vector<float>* out, size_t n) const {
    pmo::dsp::Svf<T> f;
    f.prepare(48000.0f);
    const T q = lane_val<T>(lane0, [](int a) { return 0.6 + 1.7 * a; });
    const T gain = lane_val<T>(lane0, [](int a) { return 6.0 - 4.0 * a; });
    if (!modulated) f.set(mode, lane_val<T>(lane0, [](int a) { return 200.0 * (1.0 + 2.5 * a); }), q, gain);
    for (size_t i = 0; i < n; ++i) {
      if (modulated) {
        const T fc = lane_val<T>(lane0, [&](int a) {
          const float u = float((i * 5 + 311 * size_t(a)) % 997) / 997.0f;
          return 100.0f + 9000.0f * u * u;
        });
        f.set(mode, fc, q, gain);
      }
      store_out<T>(out, i, f.process(load_in<T>(in, i)));
    }
  }
};

struct OnePoleRenderer : RendererT<OnePoleRenderer> {
  pmo::dsp::OnePoleMode mode; const char* label; bool modulated;
  OnePoleRenderer(pmo::dsp::OnePoleMode m, const char* l, bool mod) : mode(m), label(l), modulated(mod) {}
  std::string name() const override { return std::string("one_pole_") + label + (modulated ? "_mod" : ""); }
  template <class T>
  void process(int lane0, const std::vector<float>* in, std::vector<float>* out, size_t n) const {
    pmo::dsp::OnePole<T> f;
    f.prepare(48000.0f);
    if (!modulated) f.set(mode, lane_val<T>(lane0, [](int a) { return 150.0 * (1.0 + 3.0 * a); }));
    for (size_t i = 0; i < n; ++i) {
      if (modulated)
        f.set(mode, lane_val<T>(lane0, [&](int a) {
          return 50.0f + 8000.0f * float((i * 7 + 211 * size_t(a)) % 1009) / 1009.0f;
        }));
      store_out<T>(out, i, f.process(load_in<T>(in, i)));
    }
  }
};
struct DcBlockerRenderer : RendererT<DcBlockerRenderer> {
  std::string name() const override { return "dc_blocker"; }
  template <class T>
  void process(int lane0, const std::vector<float>* in, std::vector<float>* out, size_t n) const {
    pmo::dsp::DcBlocker<T> f;
    f.set_pole(lane_val<T>(lane0, [](int a) { return 0.99 + 0.003 * a; }));
    for (size_t i = 0; i < n; ++i) store_out<T>(out, i, f.process(load_in<T>(in, i) + T(0.25f)));
  }
};
struct AdaaRenderer : RendererT<AdaaRenderer> {
  bool tanh_shape;
  explicit AdaaRenderer(bool t) : tanh_shape(t) {}
  std::string name() const override { return tanh_shape ? "adaa_tanh" : "adaa_hard_clip"; }
  template <class T>
  void process(int lane0, const std::vector<float>* in, std::vector<float>* out, size_t n) const {
    pmo::dsp::AdaaHardClip<T> hc;
    pmo::dsp::AdaaTanh<T> th;
    const T gain = lane_val<T>(lane0, [](int a) { return 2.0 + 3.0 * a; });
    for (size_t i = 0; i < n; ++i) {
      const bool hold = ((i >> 3) & 63) == 5;
      const T x = hold ? gain * T(0.5f) : load_in<T>(in, i) * gain;
      store_out<T>(out, i, tanh_shape ? th.process(x) : hc.process(x));
    }
  }
};

struct HalfbandRenderer : RendererT<HalfbandRenderer> {
  enum Kind { Up, Down, Round } kind;
  explicit HalfbandRenderer(Kind k) : kind(k) {}
  std::string name() const override { return kind == Up ? "halfband_up" : kind == Down ? "halfband_down" : "halfband_round"; }
  size_t out_len(size_t n_in) const override { return kind == Up ? 2 * n_in : kind == Down ? n_in / 2 : n_in; }
  template <class T>
  void process(int, const std::vector<float>* in, std::vector<float>* out, size_t n) const {
    pmo::dsp::HalfbandUp<T> up;
    pmo::dsp::HalfbandDown<T> dn;
    if (kind == Up) {
      for (size_t i = 0; i < n; ++i) {
        T a{}, b{};
        up.process(load_in<T>(in, i), a, b);
        store_out<T>(out, 2 * i, a);
        store_out<T>(out, 2 * i + 1, b);
      }
    } else if (kind == Down) {
      for (size_t i = 0; i + 1 < n; i += 2)
        store_out<T>(out, i / 2, dn.process(load_in<T>(in, i), load_in<T>(in, i + 1)));
    } else {
      for (size_t i = 0; i < n; ++i) {
        T a{}, b{};
        up.process(load_in<T>(in, i), a, b);
        store_out<T>(out, i, dn.process(a, b));
      }
    }
  }
};

inline std::vector<std::unique_ptr<Renderer>> all_renderers() {
  using pmo::dsp::OnePoleMode;
  using pmo::dsp::SvfMode;
  std::vector<std::unique_ptr<Renderer>> r;
  r.emplace_back(new MathRenderer(MathFn::Exp2, "exp2"));
  r.emplace_back(new MathRenderer(MathFn::Log2, "log2"));
  r.emplace_back(new MathRenderer(MathFn::Sin, "sin"));
  r.emplace_back(new MathRenderer(MathFn::Cos, "cos"));
  r.emplace_back(new MathRenderer(MathFn::TanPi, "tan_pi"));
  r.emplace_back(new MathRenderer(MathFn::Tanh, "tanh"));
  r.emplace_back(new MathRenderer(MathFn::NoteToFreq, "note_to_freq"));
  r.emplace_back(new MathRenderer(MathFn::DbToGain, "db_to_gain"));
  r.emplace_back(new DelayIntRenderer());
  r.emplace_back(new DelayLagrangeRenderer());
  const struct { SvfMode m; const char* n; } modes[] = {
      {SvfMode::Lowpass, "lowpass"}, {SvfMode::Highpass, "highpass"}, {SvfMode::Bandpass, "bandpass"},
      {SvfMode::Notch, "notch"},     {SvfMode::Peak, "peak"},         {SvfMode::Allpass, "allpass"},
      {SvfMode::Bell, "bell"},       {SvfMode::LowShelf, "low_shelf"}, {SvfMode::HighShelf, "high_shelf"}};
  for (auto& m : modes) r.emplace_back(new SvfRenderer(m.m, m.n, false));
  r.emplace_back(new SvfRenderer(SvfMode::Lowpass, "lowpass", true));
  r.emplace_back(new SvfRenderer(SvfMode::Bell, "bell", true));
  r.emplace_back(new OnePoleRenderer(OnePoleMode::Lowpass, "lowpass", false));
  r.emplace_back(new OnePoleRenderer(OnePoleMode::Highpass, "highpass", false));
  r.emplace_back(new OnePoleRenderer(OnePoleMode::Lowpass, "lowpass", true));
  r.emplace_back(new DcBlockerRenderer());
  r.emplace_back(new AdaaRenderer(false));
  r.emplace_back(new AdaaRenderer(true));
  r.emplace_back(new HalfbandRenderer(HalfbandRenderer::Up));
  r.emplace_back(new HalfbandRenderer(HalfbandRenderer::Down));
  r.emplace_back(new HalfbandRenderer(HalfbandRenderer::Round));
  return r;
}

}
