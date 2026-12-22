// SPDX-License-Identifier: GPL-3.0-or-later
// Ported from sst-filters include/sst/filters/CytomicSVF.h (commit 67fcbae3, Surge Synth Team),
// itself an implementation of Andrew Simper's "Solving the continuous SVF equations using
// trapezoidal integration and equivalent currents" (Cytomic, SvfLinearTrapOptimised2.pdf). That
// header is available under MIT for copying; the original header follows.
/*
 * sst-filters - A header-only collection of SIMD filter
 * implementations by the Surge Synth Team
 *
 * Copyright 2019-2025, various authors, as described in the GitHub
 * transaction log.
 *
 * sst-filters is released under the Gnu General Public Licens
 * version 3 or later. Some of the filters in this package
 * originated in the version of Surge open sourced in 2018.
 *
 * All source in sst-filters available at
 * https://github.com/surge-synthesizer/sst-filters
 */

/*
 * An important note on licensing. sst-filters is, by and large,
 * GPL3 code, but Andy kindly made his entire work on this filter
 * available to everyone, so this header file is available
 * for you to copy in an MIT licensed context. You will have to
 * implement your own FastTan SSE or use tanh below, but basically
 * go ahead and use it however you want, in the same spirit as Andy's
 * sharing the work.
 */
#pragma once
#include <pmo/lanes.h>
#include <pmo/math.h>

#include <type_traits>

namespace pmo::dsp {

enum class SvfMode { Lowpass, Highpass, Bandpass, Notch, Peak, Allpass, Bell, LowShelf, HighShelf };

namespace wide {
template <class T> struct WideT;
template <> struct WideT<float> { using type = double; };
struct D4 { simde__m128d lo, hi; };
template <> struct WideT<f4> { using type = D4; };
template <class T> using W = typename WideT<T>::type;

inline double widen(float x) { return double(x); }
inline D4 widen(f4 x) {
  return {simde_mm_cvtps_pd(x.v), simde_mm_cvtps_pd(simde_mm_movehl_ps(x.v, x.v))};
}
inline float narrow(double x) { return float(x); }
inline f4 narrow(D4 x) { return f4(simde_mm_movelh_ps(simde_mm_cvtpd_ps(x.lo), simde_mm_cvtpd_ps(x.hi))); }
template <class T> inline W<T> one();
template <> inline double one<float>() { return 1.0; }
template <> inline D4 one<f4>() { return {simde_mm_set1_pd(1.0), simde_mm_set1_pd(1.0)}; }
inline D4 operator+(D4 a, D4 b) { return {simde_mm_add_pd(a.lo, b.lo), simde_mm_add_pd(a.hi, b.hi)}; }
inline D4 operator*(D4 a, D4 b) { return {simde_mm_mul_pd(a.lo, b.lo), simde_mm_mul_pd(a.hi, b.hi)}; }
inline double recip(double x) { return 1.0 / x; }
inline D4 recip(D4 x) { return {simde_mm_div_pd(one<f4>().lo, x.lo), simde_mm_div_pd(one<f4>().hi, x.hi)}; }
}

template <class T>
class Svf {
 public:
  void prepare(float sample_rate) {
    inv_fs_ = 1.0f / sample_rate;
    reset();
  }
  void reset() { ic1_ = T(); ic2_ = T(); }
  void reset(m4 lanes) requires std::is_same_v<T, f4> {
    ic1_ = select(lanes, T(), ic1_);
    ic2_ = select(lanes, T(), ic2_);
  }

  void set(SvfMode mode, T cutoff_hz, T q, T gain_db = T(0.0f)) {
    using math::max;
    using math::min;
    const T g = math::tan_pi(min(max(cutoff_hz * T(inv_fs_), T(0.0f)), T(0.499f)));
    T k = T(1.0f) / max(q, T(0.05f));
    T amp = T(1.0f);
    if (mode == SvfMode::Bell || mode == SvfMode::LowShelf || mode == SvfMode::HighShelf) {
      amp = math::db_to_gain(gain_db * T(0.5f));
      if (mode == SvfMode::Bell) k = k / amp;
    }
    const wide::W<T> gw = wide::widen(g), kw = wide::widen(k);
    const wide::W<T> a1 = wide::recip(wide::one<T>() + gw * (gw + kw));
    a1_ = wide::narrow(a1);
    a2_ = wide::narrow(gw * a1);
    a3_ = wide::narrow(gw * (gw * a1));
    const T zero = T(0.0f), one = T(1.0f);
    switch (mode) {
      case SvfMode::Lowpass:   m0_ = zero; m1_ = zero; m2_ = one; break;
      case SvfMode::Bandpass:  m0_ = zero; m1_ = one; m2_ = zero; break;
      case SvfMode::Highpass:  m0_ = one; m1_ = zero - k; m2_ = T(-1.0f); break;
      case SvfMode::Notch:     m0_ = one; m1_ = zero - k; m2_ = zero; break;
      case SvfMode::Peak:      m0_ = one; m1_ = zero - k; m2_ = T(-2.0f); break;
      case SvfMode::Allpass:   m0_ = one; m1_ = T(-2.0f) * k; m2_ = zero; break;
      case SvfMode::Bell:      m0_ = one; m1_ = k * (amp * amp - one); m2_ = zero; break;
      case SvfMode::LowShelf:  m0_ = one; m1_ = k * (amp - one); m2_ = amp * amp - one; break;
      case SvfMode::HighShelf: m0_ = amp * amp; m1_ = (k * (one - amp)) * amp; m2_ = one - amp * amp; break;
    }
  }

  struct Taps { T v1, v2; };

  Taps process_taps(T x) {
    const T v3 = x - ic2_;
    const T v1 = a1_ * ic1_ + a2_ * v3;
    const T v2 = ic2_ + (a2_ * ic1_ + a3_ * v3);
    ic1_ = T(2.0f) * v1 - ic1_;
    ic2_ = T(2.0f) * v2 - ic2_;
    return {v1, v2};
  }

  T process(T x) {
    const Taps t = process_taps(x);
    return m0_ * x + (m1_ * t.v1 + m2_ * t.v2);
  }

 private:
  float inv_fs_ = 1.0f / 48000.0f;
  T a1_ = T(1.0f), a2_ = T(0.0f), a3_ = T(0.0f);
  T m0_ = T(0.0f), m1_ = T(0.0f), m2_ = T(1.0f);
  T ic1_ = T(), ic2_ = T();
};

}
