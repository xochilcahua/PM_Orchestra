// SPDX-License-Identifier: GPL-3.0-or-later
// Ported from STK src/Clarinet.cpp, Saxofony.cpp, Flute.cpp, Brass.cpp and include/Clarinet.h, ReedTable.h, Saxofony.h, Flute.h, JetTable.h, Brass.h at 6aacd357d76250bb7da2b1ddf675651828784bbc (MIT-style; see STK_LICENSE.txt); reference faustlibraries physmodels.lib brassLipsTable at c0af057525166fea01a83c8b86e2079a450edee2 (LGPL-2.1-or-later with exception). The original STK headers follow.
/***************************************************/
/*! \class Clarinet
    \brief STK clarinet physical model class.

    This class implements a simple clarinet
    physical model, as discussed by Smith (1986),
    McIntyre, Schumacher, Woodhouse (1983), and
    others.

    This is a digital waveguide model, making its
    use possibly subject to patents held by Stanford
    University, Yamaha, and others.

    Control Change Numbers: 
       - Reed Stiffness = 2
       - Noise Gain = 4
       - Vibrato Frequency = 11
       - Vibrato Gain = 1
       - Breath Pressure = 128

    by Perry R. Cook and Gary P. Scavone, 1995--2023.
*/
/***************************************************/
/***************************************************/
/*! \class Saxofony
    \brief STK faux conical bore reed instrument class.

    This class implements a "hybrid" digital
    waveguide instrument that can generate a
    variety of wind-like sounds.  It has also been
    referred to as the "blowed string" model.  The
    waveguide section is essentially that of a
    string, with one rigid and one lossy
    termination.  The non-linear function is a
    reed table.  The string can be "blown" at any
    point between the terminations, though just as
    with strings, it is impossible to excite the
    system at either end.  If the excitation is
    placed at the string mid-point, the sound is
    that of a clarinet.  At points closer to the
    "bridge", the sound is closer to that of a
    saxophone.  See Scavone (2002) for more details.

    This is a digital waveguide model, making its
    use possibly subject to patents held by Stanford
    University, Yamaha, and others.

    Control Change Numbers: 
       - Reed Stiffness = 2
       - Reed Aperture = 26
       - Noise Gain = 4
       - Blow Position = 11
       - Vibrato Frequency = 29
       - Vibrato Gain = 1
       - Breath Pressure = 128

    by Perry R. Cook and Gary P. Scavone, 1995--2023.
*/
/***************************************************/
/***************************************************/
/*! \class Flute
    \brief STK flute physical model class.

    This class implements a simple flute
    physical model, as discussed by Karjalainen,
    Smith, Waryznyk, etc.  The jet model uses
    a polynomial, a la Cook.

    This is a digital waveguide model, making its
    use possibly subject to patents held by Stanford
    University, Yamaha, and others.

    Control Change Numbers: 
       - Jet Delay = 2
       - Noise Gain = 4
       - Vibrato Frequency = 11
       - Vibrato Gain = 1
       - Breath Pressure = 128

    by Perry R. Cook and Gary P. Scavone, 1995--2023.
*/
/***************************************************/
/***************************************************/
/*! \class Brass
    \brief STK simple brass instrument class.

    This class implements a simple brass instrument
    waveguide model, a la Cook (TBone, HosePlayer).

    This is a digital waveguide model, making its
    use possibly subject to patents held by
    Stanford University, Yamaha, and others.

    Control Change Numbers: 
       - Lip Tension = 2
       - Slide Length = 4
       - Vibrato Frequency = 11
       - Vibrato Gain = 1
       - Volume = 128

    by Perry R. Cook and Gary P. Scavone, 1995--2023.
*/
/***************************************************/
/***************************************************/
/*! \class ReedTable
    \brief STK reed table class.

    This class implements a simple one breakpoint,
    non-linear reed function, as described by
    Smith (1986).  This function is based on a
    memoryless non-linear spring model of the reed
    (the reed mass is ignored) which saturates when
    the reed collides with the mouthpiece facing.

    See McIntyre, Schumacher, & Woodhouse (1983),
    Smith (1986), Hirschman, Cook, Scavone, and
    others for more information.

    by Perry R. Cook and Gary P. Scavone, 1995--2023.
*/
/***************************************************/
/***************************************************/
/*! \class JetTable
    \brief STK jet table class.

    This class implements a flue jet non-linear
    function, computed by a polynomial calculation.
    Contrary to the name, this is not a "table".

    Consult Fletcher and Rossing, Karjalainen,
    Cook, and others for more information.

    by Perry R. Cook and Gary P. Scavone, 1995--2023.
*/
/***************************************************/
#pragma once
#include <pmo/dsp/delay_line.h>
#include <pmo/math.h>
#include <pmo/module.h>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <type_traits>
#include <vector>

namespace pmo::blown {

namespace dmath {

constexpr double kPi = 3.14159265358979323846;
constexpr double kTwoPi = 6.283185307179586476925286766559;

inline double sin_poly(double x) {
  const double x2 = x * x;
  double p = 1.0 / 6227020800.0;
  p = p * x2 - 1.0 / 39916800.0;
  p = p * x2 + 1.0 / 362880.0;
  p = p * x2 - 1.0 / 5040.0;
  p = p * x2 + 1.0 / 120.0;
  p = p * x2 - 1.0 / 6.0;
  p = p * x2 + 1.0;
  return p * x;
}

inline double cos_poly(double x) {
  const double x2 = x * x;
  double p = 1.0 / 479001600.0;
  p = p * x2 - 1.0 / 3628800.0;
  p = p * x2 + 1.0 / 40320.0;
  p = p * x2 - 1.0 / 720.0;
  p = p * x2 + 1.0 / 24.0;
  p = p * x2 - 0.5;
  return p * x2 + 1.0;
}

inline void sincos(double x, double& s, double& c) {
  const long long turns = static_cast<long long>(x * (1.0 / kTwoPi) + (x >= 0.0 ? 0.5 : -0.5));
  const double r = x - double(turns) * kTwoPi;
  const long long q = static_cast<long long>(r * (2.0 / kPi) + (r >= 0.0 ? 0.5 : -0.5));
  const double y = r - double(q) * (kPi * 0.5);
  const double sp = sin_poly(y);
  const double cp = cos_poly(y);
  const int m = int((q % 4 + 4) % 4);
  if (m == 0) {
    s = sp;
    c = cp;
  } else if (m == 1) {
    s = cp;
    c = -sp;
  } else if (m == 2) {
    s = -sp;
    c = -cp;
  } else {
    s = -cp;
    c = sp;
  }
}

inline double cos(double x) {
  const long long turns = static_cast<long long>(x * (1.0 / kTwoPi) + (x >= 0.0 ? 0.5 : -0.5));
  const double r = x - double(turns) * kTwoPi;
  const long long q = static_cast<long long>(r * (2.0 / kPi) + (r >= 0.0 ? 0.5 : -0.5));
  const double y = r - double(q) * (kPi * 0.5);
  const int m = int((q % 4 + 4) % 4);
  if (m == 0) return cos_poly(y);
  if (m == 1) return -sin_poly(y);
  if (m == 2) return -cos_poly(y);
  return sin_poly(y);
}

inline double sqrt(double x) {
  if (!(x > 0.0)) return 0.0;
  if (x >= 1.0e-11) {
    const double y = std::sqrt(x);
    const double q = x / y;
    uint64_t yb = 0, qb = 0;
    std::memcpy(&yb, &y, sizeof(yb));
    std::memcpy(&qb, &q, sizeof(qb));
    const uint64_t mask = uint64_t(0) - (yb & 1u);
    const uint64_t out = (yb & ~mask) | (qb & mask);
    double result = 0.0;
    std::memcpy(&result, &out, sizeof(result));
    return result;
  }
  double y = x >= 1.0 ? x * 0.5 : 1.0;
  for (int i = 0; i < 24; ++i) y = 0.5 * (y + x / y);
  return y;
}

inline double atan_positive(double a) {
  const bool inverse = a > 1.0;
  const double u = inverse ? 1.0 / a : a;
  const double y = u / (1.0 + sqrt(1.0 + u * u));
  const double y2 = y * y;
  double p = 0.0;
  for (int n = 12; n >= 0; --n) {
    const double c = (n & 1) ? -1.0 / double(2 * n + 1) : 1.0 / double(2 * n + 1);
    p = p * y2 + c;
  }
  const double r = 2.0 * y * p;
  return inverse ? kPi * 0.5 - r : r;
}

inline double atan_ratio(double y, double x) {
  if (x <= 0.0) return kPi * 0.5;
  return atan_positive(y / x);
}

inline simde__m128d select_sqrt_quotient(simde__m128d y, simde__m128d q) {
  const simde__m128i yb = simde_mm_castpd_si128(y);
  const simde__m128i qb = simde_mm_castpd_si128(q);
  const simde__m128i lsb = simde_mm_and_si128(yb, simde_mm_set_epi32(0, 1, 0, 1));
  const simde__m128i mask = simde_mm_sub_epi64(simde_mm_setzero_si128(), lsb);
  const simde__m128i out =
      simde_mm_or_si128(simde_mm_andnot_si128(mask, yb), simde_mm_and_si128(mask, qb));
  return simde_mm_castsi128_pd(out);
}

inline simde__m128d atan_ratio_pair_v(simde__m128d yv, simde__m128d xv) {
  const simde__m128d ones = simde_mm_set1_pd(1.0);
  const simde__m128d half_pi = simde_mm_set1_pd(kPi * 0.5);
  const simde__m128d nonpos = simde_mm_cmple_pd(xv, simde_mm_setzero_pd());
  const simde__m128d denom =
      simde_mm_or_pd(simde_mm_and_pd(nonpos, ones), simde_mm_andnot_pd(nonpos, xv));
  const simde__m128d av = simde_mm_div_pd(yv, denom);
  const simde__m128d inv_mask = simde_mm_cmpgt_pd(av, ones);
  const simde__m128d inv_av = simde_mm_div_pd(ones, av);
  const simde__m128d u = simde_mm_or_pd(simde_mm_and_pd(inv_mask, inv_av),
                                        simde_mm_andnot_pd(inv_mask, av));
  const simde__m128d sq = simde_mm_add_pd(ones, simde_mm_mul_pd(u, u));
  const simde__m128d sy = simde_mm_sqrt_pd(sq);
  const simde__m128d qv = simde_mm_div_pd(sq, sy);
  const simde__m128d sv = select_sqrt_quotient(sy, qv);
  const simde__m128d z = simde_mm_div_pd(u, simde_mm_add_pd(ones, sv));
  const simde__m128d z2 = simde_mm_mul_pd(z, z);
  simde__m128d p = simde_mm_set1_pd(1.0 / 25.0);
  p = simde_mm_add_pd(simde_mm_mul_pd(p, z2), simde_mm_set1_pd(-1.0 / 23.0));
  p = simde_mm_add_pd(simde_mm_mul_pd(p, z2), simde_mm_set1_pd(1.0 / 21.0));
  p = simde_mm_add_pd(simde_mm_mul_pd(p, z2), simde_mm_set1_pd(-1.0 / 19.0));
  p = simde_mm_add_pd(simde_mm_mul_pd(p, z2), simde_mm_set1_pd(1.0 / 17.0));
  p = simde_mm_add_pd(simde_mm_mul_pd(p, z2), simde_mm_set1_pd(-1.0 / 15.0));
  p = simde_mm_add_pd(simde_mm_mul_pd(p, z2), simde_mm_set1_pd(1.0 / 13.0));
  p = simde_mm_add_pd(simde_mm_mul_pd(p, z2), simde_mm_set1_pd(-1.0 / 11.0));
  p = simde_mm_add_pd(simde_mm_mul_pd(p, z2), simde_mm_set1_pd(1.0 / 9.0));
  p = simde_mm_add_pd(simde_mm_mul_pd(p, z2), simde_mm_set1_pd(-1.0 / 7.0));
  p = simde_mm_add_pd(simde_mm_mul_pd(p, z2), simde_mm_set1_pd(1.0 / 5.0));
  p = simde_mm_add_pd(simde_mm_mul_pd(p, z2), simde_mm_set1_pd(-1.0 / 3.0));
  p = simde_mm_add_pd(simde_mm_mul_pd(p, z2), ones);
  const simde__m128d r = simde_mm_mul_pd(simde_mm_mul_pd(simde_mm_set1_pd(2.0), z), p);
  const simde__m128d flipped = simde_mm_sub_pd(half_pi, r);
  const simde__m128d pos_out =
      simde_mm_or_pd(simde_mm_and_pd(inv_mask, flipped), simde_mm_andnot_pd(inv_mask, r));
  return simde_mm_or_pd(simde_mm_and_pd(nonpos, half_pi), simde_mm_andnot_pd(nonpos, pos_out));
}

inline void atan_ratio_pair(double y0, double x0, double y1, double x1, double& out0, double& out1) {
  const simde__m128d res =
      atan_ratio_pair_v(simde_mm_set_pd(y1, y0), simde_mm_set_pd(x1, x0));
  double out[2];
  simde_mm_storeu_pd(out, res);
  out0 = out[0];
  out1 = out[1];
}

}

#if defined(_MSC_VER)
#define PMO_BLOWN_NOINLINE __declspec(noinline)
#define PMO_BLOWN_INLINE __forceinline
#else
#define PMO_BLOWN_NOINLINE __attribute__((noinline))
#define PMO_BLOWN_INLINE inline __attribute__((always_inline))
#endif

class Delay {
 public:
  void prepare(int max_delay) {
    size_t n = 8;
    while (n < size_t(max_delay) + 8) n <<= 1;
    buf_.assign(n, 0.0f);
    mask_ = n - 1;
    total_ = 0;
    start_ = 0;
  }
  void reset() { start_ = total_; }
  void push(float x) {
    buf_[size_t(total_) & mask_] = x;
    ++total_;
  }
  PMO_BLOWN_INLINE float read(float delay) const {
    if (delay >= 1.0f) {
      const LagrangeTap l = lagrange_tap(delay);
      if (l.whole + 2 < int64_t(total_ - start_)) {
        const size_t newest = size_t(total_) - 1 - size_t(l.whole);
        const float* b = buf_.data();
        const size_t m = mask_;
        return ((b[(newest + 1) & m] * l.w0 + b[newest & m] * l.w1) +
                b[(newest - 1) & m] * l.w2) +
               b[(newest - 2) & m] * l.w3;
      }
    }
    return read_slow(delay);
  }

 private:
  struct LagrangeTap {
    int64_t whole;
    float w0;
    float w1;
    float w2;
    float w3;
  };
  static PMO_BLOWN_INLINE LagrangeTap lagrange_tap(float delay) {
    const float fl = math::floor(delay);
    const float f = delay - fl;
    const float fm1 = f - 1.0f;
    const float fm2 = f - 2.0f;
    const float fp1 = f + 1.0f;
    return {
        int64_t(int(fl)),
        -(f * fm1 * fm2) * (1.0f / 6.0f),
        (fp1 * fm1 * fm2) * 0.5f,
        -(fp1 * f * fm2) * 0.5f,
        (fp1 * f * fm1) * (1.0f / 6.0f),
    };
  }
  PMO_BLOWN_NOINLINE float read_slow(float delay) const {
    if (!(delay >= 0.0f)) return 0.0f;
    if (delay < 1.0f) {
      const float a = tap(0);
      const float b = tap(1);
      return a + (b - a) * delay;
    }
    const LagrangeTap l = lagrange_tap(delay);
    return ((tap(l.whole - 1) * l.w0 + tap(l.whole) * l.w1) + tap(l.whole + 1) * l.w2) +
           tap(l.whole + 2) * l.w3;
  }
  float tap(int64_t lag) const {
    if (lag < 0 || total_ == 0) return 0.0f;
    const int64_t pos = int64_t(total_) - 1 - lag;
    if (pos < int64_t(start_)) return 0.0f;
    return buf_[size_t(pos) & mask_];
  }
  std::vector<float> buf_;
  size_t mask_ = 0;
  uint64_t total_ = 0;
  uint64_t start_ = 0;
};

inline constexpr double kPi = 3.14159265358979323846;
inline constexpr double kTargetRms = 0.25;
inline constexpr double kReedLoss = 0.95;
inline constexpr double kJetBell = -0.95;
inline constexpr float kJetReflection = 0.5f;
inline constexpr double kJetDelayPeriods = 0.4839;
inline constexpr double kJetBorePeriods = 0.5135;
inline constexpr double kJetOneTapPeriod = 32.0;
inline constexpr double kJetLongPeriod = 28.0;
inline constexpr double kDcCutoffOfPitch = 0.01;
inline constexpr double kLipDcCutoffOfPitch = 0.1;
inline constexpr double kLipBorePeriods = 1.0;
inline constexpr double kLipLengthTrim = 1.0046;
inline constexpr double kLipResonance = 0.8;
inline constexpr double kLipMaxResRatio = 0.499;
inline constexpr double kLipLoss = 0.95;
inline constexpr double kLipDamping = 0.003;
inline constexpr double kLipCompliance = 0.05;
inline constexpr double kLipRestOpening = 0.5;
inline constexpr double kLipRawRms = 0.285593;
inline constexpr double kReedOutGain = 0.2688;
inline constexpr double kJetOutGain = 0.2150;
inline constexpr double kMaxLossMakeup = 1.05;
inline constexpr float kReedMouth = 0.82f;
inline constexpr float kReedPressureRatio = 0.75f;
inline constexpr float kReedLipBreath = 0.06f;
inline constexpr float kReedRest = 0.45f;
inline constexpr float kReedRestPerBreath = -0.2f;
inline constexpr float kReedNoise = 1.5f;
inline constexpr float kJetMouth = 1.28f;
inline constexpr float kJetBias = 0.9f;
inline constexpr float kJetDrive = 1.48f;
inline constexpr float kJetLipBreath = 0.19f;
inline constexpr float kDefaultBreath = 0.8f;
inline constexpr float kToneOfBreath = 1.1f;
inline constexpr float kToneCutoffOfPitch = 2.0f;
inline constexpr float kAttackPeriods = 6.0f;
inline constexpr float kReedAttack = 1.0f;

struct BlownInfo {
  enum In { kIn };
  enum Param { kModel, kPitch, kBreath, kBreathNoise, kTension, kTaper, kBrightness, kLevel };
  enum Out { kOut };
  static constexpr PortInfo inlets[] = {{"in", "In"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr const char* model_options[] = {"Reed", "Jet", "Lip"};
  static constexpr ParamInfo params[] = {
      {"model", "Model", 0.0f, 2.0f, 0.0f, Unit::Choice, model_options},
      {"pitch", "Pitch", 0.0f, 127.0f, 69.0f, Unit::Semitones, {}},
      {"breath", "Breath", 0.0f, 1.2f, 0.8f},
      {"breath_noise", "Breath Noise", 0.0f, 1.0f, 0.02f, Unit::Plain, {}, Curve::middle(0.25f)},
      {"tension", "Tension", 0.0f, 1.0f, 0.5f},
      {"taper", "Taper", 0.0f, 0.5f, 0.35f},
      {"brightness", "Brightness", 1.0f, 100.0f, 10.0f, Unit::Plain, {}, Curve::middle(14.0f)},
      {"level", "Level", 0.0f, 2.0f, 1.0f, Unit::Plain, {}, Curve::middle(0.5f)}};
};

struct BlownCoeffs {
  double f0 = 440.0;
  double pole = 0.5;
  double lp_gain = 0.5;
  double dc_r = 0.999;
  double bore_delay = 100.0;
  double jet_delay = 10.0;
  float jet_short_lag = 0.0f;
  float jet_short_share = 0.0f;
  double reed_delay_a = 100.0;
  double reed_delay_b = 10.0;
  double lip_a1 = 0.0;
  double lip_a2 = 0.0;
  double lip_gain = 0.0;
  double loss = 0.0;
  float tone_coeff = 0.0f;
  float attack_coeff = 0.0f;
};

inline float above(float x, float edge) { return math::max(x - edge, 0.0f); }

inline float audible_brightness(float brightness, int model) {
  return model == 2 ? brightness : brightness + 4.0f / (brightness + 2.0f);
}

inline float audible_taper(float taper) {
  return taper < 0.35f ? 0.16f + taper * (0.19f / 0.35f) : taper;
}

struct Valve {
  int model = -1;
  float tension = -1.0f;
  float taper = -1.0f;
  float reed_rest = 0.0f;
  float jet_bias = 0.0f;
  float jet_drive = 0.0f;
  float jet_slope = 1.0f;
  float tone = 0.0f;
  double out_scale = 0.0;

  void set(int new_model, float new_tension, float new_taper) {
    if (new_tension == tension && new_taper == taper && new_model == model) return;
    model = new_model;
    tension = new_tension;
    taper = new_taper;
    const float firm = 2.0f * tension - 1.0f;
    if (model == 0) {
      const float conical = above(0.35f, audible_taper(taper));
      reed_rest = kReedRest + (firm < 0.0f ? 0.3f : 0.15f) * firm - 2.0f * conical;
      tone = -0.8f * firm;
      out_scale = kReedOutGain * double((1.0f + 0.15f * firm) * (1.0f - 0.8f * conical));
    } else if (model == 1) {
      jet_bias = kJetBias + (firm < 0.0f ? 0.03f : 0.15f) * firm;
      jet_drive = kJetDrive * (1.0f + (firm < 0.0f ? 0.1f : 0.2f) * firm);
      jet_slope = kJetMouth * (3.0f * jet_bias * jet_bias - 1.0f);
      tone = 0.8f * firm;
      out_scale = kJetOutGain * double(1.0f - 0.15f * above(firm, 0.0f));
    } else {
      out_scale = kTargetRms / kLipRawRms;
    }
  }
};

inline double loss_makeup(double cutoff_of_pitch) {
  const double inverse_gain = 1.0 + 0.5 / (cutoff_of_pitch * cutoff_of_pitch);
  return inverse_gain < kMaxLossMakeup ? inverse_gain : kMaxLossMakeup;
}

inline double jet_bore_periods(double period) {
  return period < kJetOneTapPeriod ? kJetBorePeriods + 1.0 : kJetBorePeriods;
}

inline void set_short_tap(BlownCoeffs& c, double period) {
  c.jet_short_share = 0.0f;
  if (period >= kJetOneTapPeriod || period <= kJetLongPeriod) return;
  const float x = float((period - kJetLongPeriod) / (kJetOneTapPeriod - kJetLongPeriod));
  c.jet_short_share = x * x * (3.0f - 2.0f * x);
  c.jet_short_lag = float(c.bore_delay - period);
}

inline void set_pitch_followers(BlownCoeffs& c, double w) {
  const float wc = kToneCutoffOfPitch * float(w);
  c.tone_coeff = wc / (1.0f + wc);
  c.attack_coeff = float(w) * (1.0f / (2.0f * float(kPi) * kAttackPeriods));
}

using v2 = simde__m128d;

inline v2 v2_set(double lo, double hi) { return simde_mm_set_pd(hi, lo); }
inline v2 v2_load(const double* p) { return simde_mm_loadu_pd(p); }
inline void v2_store(v2 v, double* p) { simde_mm_storeu_pd(p, v); }
inline v2 v2_add(v2 a, v2 b) { return simde_mm_add_pd(a, b); }
inline v2 v2_sub(v2 a, v2 b) { return simde_mm_sub_pd(a, b); }
inline v2 v2_mul(v2 a, v2 b) { return simde_mm_mul_pd(a, b); }
inline v2 v2_div(v2 a, v2 b) { return simde_mm_div_pd(a, b); }
inline v2 v2_select(simde__m128d mask, v2 a, v2 b) {
  return simde_mm_or_pd(simde_mm_and_pd(mask, a), simde_mm_andnot_pd(mask, b));
}
inline v2 v2_max(v2 a, v2 b) { return v2_select(simde_mm_cmplt_pd(a, b), b, a); }
inline v2 v2_min(v2 a, v2 b) { return v2_select(simde_mm_cmplt_pd(b, a), b, a); }

inline void store_pair(v2 v, double& lo, double& hi) {
  simde_mm_storel_pd(&lo, v);
  simde_mm_storeh_pd(&hi, v);
}

inline v2 sin_poly_y2(v2 x, v2 x2) {
  v2 p = simde_mm_set1_pd(1.0 / 6227020800.0);
  p = v2_add(v2_mul(p, x2), simde_mm_set1_pd(-1.0 / 39916800.0));
  p = v2_add(v2_mul(p, x2), simde_mm_set1_pd(1.0 / 362880.0));
  p = v2_add(v2_mul(p, x2), simde_mm_set1_pd(-1.0 / 5040.0));
  p = v2_add(v2_mul(p, x2), simde_mm_set1_pd(1.0 / 120.0));
  p = v2_add(v2_mul(p, x2), simde_mm_set1_pd(-1.0 / 6.0));
  p = v2_add(v2_mul(p, x2), simde_mm_set1_pd(1.0));
  return v2_mul(p, x);
}

inline v2 cos_poly_y2(v2 x2) {
  v2 p = simde_mm_set1_pd(1.0 / 479001600.0);
  p = v2_add(v2_mul(p, x2), simde_mm_set1_pd(-1.0 / 3628800.0));
  p = v2_add(v2_mul(p, x2), simde_mm_set1_pd(1.0 / 40320.0));
  p = v2_add(v2_mul(p, x2), simde_mm_set1_pd(-1.0 / 720.0));
  p = v2_add(v2_mul(p, x2), simde_mm_set1_pd(1.0 / 24.0));
  p = v2_add(v2_mul(p, x2), simde_mm_set1_pd(-0.5));
  return v2_add(v2_mul(p, x2), simde_mm_set1_pd(1.0));
}

inline void range_reduce2(v2 x, v2& y, simde__m128i& q_i) {
  const v2 zero = simde_mm_setzero_pd();
  const v2 pos_half = simde_mm_set1_pd(0.5);
  const v2 neg_half = simde_mm_set1_pd(-0.5);
  const v2 turns_bias = v2_select(simde_mm_cmpge_pd(x, zero), pos_half, neg_half);
  const simde__m128i turns_i =
      simde_mm_cvttpd_epi32(v2_add(v2_mul(x, simde_mm_set1_pd(1.0 / dmath::kTwoPi)), turns_bias));
  const v2 r =
      v2_sub(x, v2_mul(simde_mm_cvtepi32_pd(turns_i), simde_mm_set1_pd(dmath::kTwoPi)));
  const v2 q_bias = v2_select(simde_mm_cmpge_pd(r, zero), pos_half, neg_half);
  q_i = simde_mm_cvttpd_epi32(v2_add(v2_mul(r, simde_mm_set1_pd(2.0 / dmath::kPi)), q_bias));
  y = v2_sub(r, v2_mul(simde_mm_cvtepi32_pd(q_i), simde_mm_set1_pd(dmath::kPi * 0.5)));
}

inline void quadrant_masks(simde__m128i q_i, v2& odd_mask, v2& high_mask) {
  const simde__m128i q_dup = simde_mm_shuffle_epi32(q_i, 0x50);
  const simde__m128i one_i = simde_mm_set1_epi32(1);
  const simde__m128i two_i = simde_mm_set1_epi32(2);
  odd_mask =
      simde_mm_castsi128_pd(simde_mm_cmpeq_epi32(simde_mm_and_si128(q_dup, one_i), one_i));
  high_mask =
      simde_mm_castsi128_pd(simde_mm_cmpeq_epi32(simde_mm_and_si128(q_dup, two_i), two_i));
}

inline v2 cos_pair(v2 x) {
  v2 y;
  simde__m128i q_i;
  range_reduce2(x, y, q_i);
  v2 odd_mask, high_mask;
  quadrant_masks(q_i, odd_mask, high_mask);
  const v2 y2 = v2_mul(y, y);
  const int odd_bits = simde_mm_movemask_pd(odd_mask);
  v2 p;
  if (odd_bits == 0) p = cos_poly_y2(y2);
  else if (odd_bits == 3) p = sin_poly_y2(y, y2);
  else p = v2_select(odd_mask, sin_poly_y2(y, y2), cos_poly_y2(y2));
  const v2 neg_mask = simde_mm_xor_pd(odd_mask, high_mask);
  return simde_mm_xor_pd(p, simde_mm_and_pd(neg_mask, simde_mm_set1_pd(-0.0)));
}

inline void sincos_pair(v2 x, v2& sout, v2& cout) {
  v2 y;
  simde__m128i q_i;
  range_reduce2(x, y, q_i);
  const v2 y2 = v2_mul(y, y);
  const v2 sp = sin_poly_y2(y, y2);
  const v2 cp = cos_poly_y2(y2);
  v2 odd_mask, high_mask;
  quadrant_masks(q_i, odd_mask, high_mask);
  const v2 sign_bit = simde_mm_set1_pd(-0.0);
  const v2 odd_sign = simde_mm_and_pd(odd_mask, sign_bit);
  const v2 s_neg = simde_mm_and_pd(high_mask, sign_bit);
  const v2 c_neg = simde_mm_xor_pd(odd_sign, s_neg);
  sout = simde_mm_xor_pd(v2_select(odd_mask, cp, sp), s_neg);
  cout = simde_mm_xor_pd(v2_select(odd_mask, sp, cp), c_neg);
}

inline v2 sqrt_pair_exact(v2 x) {
  if (simde_mm_movemask_pd(simde_mm_cmpge_pd(x, simde_mm_set1_pd(1.0e-11))) != 3) {
    double xa[2];
    v2_store(x, xa);
    return v2_set(dmath::sqrt(xa[0]), dmath::sqrt(xa[1]));
  }
  const v2 y = simde_mm_sqrt_pd(x);
  const v2 q = v2_div(x, y);
  return dmath::select_sqrt_quotient(y, q);
}

struct SteadyKey {
  int model = -1;
  float pitch = 0.0f;
  float tension = 0.0f;
  float taper = 0.0f;
  float brightness = 0.0f;
  bool operator==(const SteadyKey&) const = default;
};

class BlownEngine {
 public:
  void prepare(const Setup& setup) {
    sample_rate_ = setup.sample_rate;
    const double sr = double(sample_rate_);
    const double fmin = double(math::note_to_freq(0.0f));
    const int max_bore = int(2.2 * sr / fmin) + 64;
    const int max_jet = int(0.8 * sr / fmin) + 64;
    bore_.prepare(max_bore);
    jet_.prepare(max_jet);
    reed_a_.prepare(max_bore);
    reed_b_.prepare(max_bore);
    reset();
  }
  void reset() {
    bore_.reset();
    jet_.reset();
    reed_a_.reset();
    reed_b_.reset();
    lp_state_ = 0.0;
    dc_x1_ = 0.0;
    dc_y1_ = 0.0;
    lip_y1_ = 0.0;
    lip_y2_ = 0.0;
    tone_state_ = 0.0f;
    settled_breath_ = 0.0f;
    active_model_ = -1;
    cache_model_ = -1;
    cache_tension_ = -1.0f;
    valve_ = Valve{};
    steady_key_ = SteadyKey{};
    cur_f0_ = 440.0;
    cur_bore_delay_ = 100.0;
  }
  int max_silent_frames() const {
    const double f0 = cur_f0_;
    if (!(f0 > 0.0)) return 0;
    double longest = double(sample_rate_) / f0;
    if (active_model_ == 1 && cur_bore_delay_ > longest) longest = cur_bore_delay_;
    int p = int(longest);
    if (double(p) < longest) ++p;
    return p + 4;
  }
  void process(const LaneIo& io);

 private:
  template <bool Guarded>
  void process_frames(const LaneIo& io);
  void compute_coeffs(BlownCoeffs& c, float pitch, float tension, float taper, float brightness,
                      int model);
  void compute_coeffs2(BlownCoeffs& c0, BlownCoeffs& c1, float pitch0, float pitch1,
                       float tension0, float tension1, float taper0, float taper1,
                       float brightness0, float brightness1, int model);
  float attack(const BlownCoeffs& c, float breath, float per_breath);
  float radiate(const BlownCoeffs& c, float tone, float p, float breath);
  Delay bore_;
  Delay jet_;
  pmo::dsp::DelayLine<float> reed_a_;
  pmo::dsp::DelayLine<float> reed_b_;
  float sample_rate_ = 48000.0f;
  int active_model_ = -1;
  int cache_model_ = -1;
  float cache_tension_ = -1.0f;
  Valve valve_;
  SteadyKey steady_key_;
  BlownCoeffs steady_coeffs_;
  double cache_tf_ = 0.0;
  double cur_f0_ = 440.0;
  double cur_bore_delay_ = 100.0;
  double lp_state_ = 0.0;
  double dc_x1_ = 0.0;
  double dc_y1_ = 0.0;
  double lip_y1_ = 0.0;
  double lip_y2_ = 0.0;
  float tone_state_ = 0.0f;
  float settled_breath_ = 0.0f;
};

inline void BlownEngine::compute_coeffs(BlownCoeffs& c, float pitch, float tension, float taper,
                                        float brightness, int model) {
  const double sr = double(sample_rate_);
  c.f0 = double(math::note_to_freq(pitch));
  const double f0 = c.f0;
  const double period = sr / f0;
  const double fc =
      math::min(audible_brightness(brightness, model) * float(f0), 0.48f * sample_rate_);
  const double z = 2.0 * kPi * fc / sr;
  const double x = 2.0 - dmath::cos(z);
  double rad = x * x - 1.0;
  if (rad < 0.0) rad = 0.0;
  c.pole = x - dmath::sqrt(rad);
  c.lp_gain = 1.0 - c.pole;
  c.dc_r = 1.0 - 2.0 * kPi * f0 * (model == 2 ? kLipDcCutoffOfPitch : kDcCutoffOfPitch) / sr;
  if (c.dc_r > 0.999999) c.dc_r = 0.999999;
  if (c.dc_r < 0.0) c.dc_r = 0.0;
  const double w = 2.0 * kPi * f0 / sr;
  double sinw = 0.0, cosw = 0.0;
  dmath::sincos(w, sinw, cosw);
  double pd_loss = 0.0;
  double pd_dc = 0.0;
  if (model == 2) {
    double theta_loss = 0.0, theta_dc = 0.0;
    dmath::atan_ratio_pair(c.pole * sinw, 1.0 - c.pole * cosw, c.dc_r * sinw,
                           1.0 - c.dc_r * cosw, theta_loss, theta_dc);
    pd_loss = theta_loss / w;
    const double num_phase = kPi * 0.5 - 0.5 * w;
    pd_dc = -(num_phase - theta_dc) / w;
  } else {
    pd_loss = dmath::atan_ratio(c.pole * sinw, 1.0 - c.pole * cosw) / w;
    pd_dc = -kDcCutoffOfPitch / w;
  }
  if (model != 2) {
    c.loss = (model == 0 ? -kReedLoss : kJetBell) * loss_makeup(fc / f0);
    set_pitch_followers(c, w);
  }
  if (model == 0) {
    const double total = period - pd_loss - pd_dc;
    const double min_seg = total > 4.0 ? 2.0 : 0.5 * total;
    double seg_b = double(audible_taper(taper)) * total;
    if (seg_b < min_seg) seg_b = min_seg;
    if (seg_b > total - min_seg) seg_b = total - min_seg;
    c.reed_delay_a = (total - seg_b) - 1.0;
    c.reed_delay_b = seg_b - 1.0;
    if (c.reed_delay_a < 1.0) c.reed_delay_a = 1.0;
    if (c.reed_delay_b < 1.0) c.reed_delay_b = 1.0;
  } else if (model == 1) {
    const double bore_len = jet_bore_periods(period) * period;
    c.bore_delay = bore_len - pd_loss - pd_dc - 1.0;
    if (c.bore_delay < 1.0) c.bore_delay = 1.0;
    c.jet_delay = kJetDelayPeriods * period;
    set_short_tap(c, period);
  } else {
    const double len = kLipBorePeriods * kLipLengthTrim * period;
    c.bore_delay = len - pd_loss - pd_dc - 1.0;
    if (c.bore_delay < 1.0) c.bore_delay = 1.0;
    const double tension_factor = 0.5 * double(math::exp2(2.0f * tension));
    double f_res = f0 * tension_factor * kLipResonance;
    const double max_lip_res = kLipMaxResRatio * sr;
    if (f_res > max_lip_res) f_res = max_lip_res;
    const double u = (f0 / 440.0) * (44100.0 / sr);
    double r = 1.0 - kLipDamping * u;
    if (r < 0.0) r = 0.0;
    if (r > 0.999999) r = 0.999999;
    const double w0 = 2.0 * kPi * f_res / sr;
    c.lip_a1 = 2.0 * r * dmath::cos(w0);
    c.lip_a2 = -r * r;
    c.lip_gain = kLipCompliance * u * u;
  }
}

inline void BlownEngine::compute_coeffs2(BlownCoeffs& c0, BlownCoeffs& c1, float pitch0,
                                         float pitch1, float tension0, float tension1,
                                         float taper0, float taper1, float brightness0,
                                         float brightness1, int model) {
  const double sr = double(sample_rate_);
  alignas(16) float pv[4] = {pitch0, pitch1, pitch0, pitch0};
  alignas(16) float fv[4] = {};
  math::note_to_freq(f4::load(pv)).store(fv);
  c0.f0 = double(fv[0]);
  c1.f0 = double(fv[1]);
  const double f0a[2] = {c0.f0, c1.f0};
  const float bra[2] = {audible_brightness(brightness0, model),
                        audible_brightness(brightness1, model)};
  double fca[2];
  for (int l = 0; l < 2; ++l)
    fca[l] = double(math::min(bra[l] * float(f0a[l]), 0.48f * sample_rate_));
  const v2 f0 = v2_load(f0a);
  const v2 fc = v2_load(fca);
  const v2 period = v2_div(v2_set(sr, sr), f0);
  const v2 two_pi = v2_set(2.0 * kPi, 2.0 * kPi);
  const v2 srv = v2_set(sr, sr);
  const v2 z = v2_div(v2_mul(two_pi, fc), srv);
  const v2 x = v2_sub(v2_set(2.0, 2.0), cos_pair(z));
  const v2 rad = v2_max(v2_sub(v2_mul(x, x), v2_set(1.0, 1.0)), v2_set(0.0, 0.0));
  const v2 pole = v2_sub(x, sqrt_pair_exact(rad));
  const v2 lp_gain = v2_sub(v2_set(1.0, 1.0), pole);
  const double dc_ratio = model == 2 ? kLipDcCutoffOfPitch : kDcCutoffOfPitch;
  const v2 dc_r_raw = v2_sub(v2_set(1.0, 1.0),
                             v2_div(v2_mul(v2_mul(two_pi, f0), v2_set(dc_ratio, dc_ratio)), srv));
  const v2 dc_r =
      v2_min(v2_max(dc_r_raw, v2_set(0.0, 0.0)), v2_set(0.999999, 0.999999));
  const v2 w = v2_div(v2_mul(two_pi, f0), srv);
  v2 sinw, cosw;
  sincos_pair(w, sinw, cosw);
  const v2 ones = v2_set(1.0, 1.0);
  const v2 zeros = simde_mm_setzero_pd();
  v2 pd_loss, pd_dc;
  if (model == 2) {
    const v2 tl =
        dmath::atan_ratio_pair_v(v2_mul(pole, sinw), v2_sub(ones, v2_mul(pole, cosw)));
    const v2 td =
        dmath::atan_ratio_pair_v(v2_mul(dc_r, sinw), v2_sub(ones, v2_mul(dc_r, cosw)));
    pd_loss = v2_div(tl, w);
    const v2 np = v2_sub(simde_mm_set1_pd(kPi * 0.5), v2_mul(simde_mm_set1_pd(0.5), w));
    pd_dc = v2_div(simde_mm_xor_pd(v2_sub(np, td), simde_mm_set1_pd(-0.0)), w);
  } else {
    const v2 tl =
        dmath::atan_ratio_pair_v(v2_mul(pole, sinw), v2_sub(ones, v2_mul(pole, cosw)));
    pd_loss = v2_div(tl, w);
    pd_dc = v2_div(simde_mm_set1_pd(-kDcCutoffOfPitch), w);
  }
  store_pair(pole, c0.pole, c1.pole);
  store_pair(lp_gain, c0.lp_gain, c1.lp_gain);
  store_pair(dc_r, c0.dc_r, c1.dc_r);
  if (model != 2) {
    const double end = model == 0 ? -kReedLoss : kJetBell;
    const v2 pitch_of_cutoff = v2_div(f0, fc);
    const v2 inverse_gain = v2_add(
        ones, v2_mul(simde_mm_set1_pd(0.5), v2_mul(pitch_of_cutoff, pitch_of_cutoff)));
    store_pair(v2_mul(simde_mm_set1_pd(end),
                      v2_min(inverse_gain, simde_mm_set1_pd(kMaxLossMakeup))),
               c0.loss, c1.loss);
    double w0a = 0.0, w1a = 0.0;
    store_pair(w, w0a, w1a);
    set_pitch_followers(c0, w0a);
    set_pitch_followers(c1, w1a);
  }
  if (model == 0) {
    const v2 tap = v2_set(double(audible_taper(taper0)), double(audible_taper(taper1)));
    const v2 total = v2_sub(v2_sub(period, pd_loss), pd_dc);
    const v2 min_seg =
        v2_select(simde_mm_cmpgt_pd(total, simde_mm_set1_pd(4.0)), simde_mm_set1_pd(2.0),
                  v2_mul(simde_mm_set1_pd(0.5), total));
    v2 seg_b = v2_mul(tap, total);
    seg_b = v2_max(seg_b, min_seg);
    seg_b = v2_min(seg_b, v2_sub(total, min_seg));
    const v2 da = v2_max(v2_sub(v2_sub(total, seg_b), ones), ones);
    const v2 db = v2_max(v2_sub(seg_b, ones), ones);
    store_pair(da, c0.reed_delay_a, c1.reed_delay_a);
    store_pair(db, c0.reed_delay_b, c1.reed_delay_b);
  } else if (model == 1) {
    double p0 = 0.0, p1 = 0.0;
    store_pair(period, p0, p1);
    const v2 bore_len =
        v2_mul(v2_set(jet_bore_periods(p0), jet_bore_periods(p1)), period);
    const v2 bd = v2_max(v2_sub(v2_sub(v2_sub(bore_len, pd_loss), pd_dc), ones), ones);
    const v2 jd = v2_mul(simde_mm_set1_pd(kJetDelayPeriods), period);
    store_pair(bd, c0.bore_delay, c1.bore_delay);
    store_pair(jd, c0.jet_delay, c1.jet_delay);
    set_short_tap(c0, p0);
    set_short_tap(c1, p1);
  } else {
    const v2 len = v2_mul(v2_mul(simde_mm_set1_pd(kLipBorePeriods),
                                 simde_mm_set1_pd(kLipLengthTrim)),
                          period);
    const v2 bd = v2_max(v2_sub(v2_sub(v2_sub(len, pd_loss), pd_dc), ones), ones);
    double tf[2];
    if (tension0 == tension1) {
      if (cache_model_ != model || tension0 != cache_tension_) {
        cache_tf_ = 0.5 * double(math::exp2(2.0f * tension0));
        cache_model_ = model;
        cache_tension_ = tension0;
      }
      tf[0] = cache_tf_;
      tf[1] = cache_tf_;
    } else {
      tf[0] = 0.5 * double(math::exp2(2.0f * tension0));
      tf[1] = 0.5 * double(math::exp2(2.0f * tension1));
    }
    const v2 tfv = v2_load(tf);
    const v2 fres = v2_min(v2_mul(v2_mul(f0, tfv), simde_mm_set1_pd(kLipResonance)),
                           simde_mm_set1_pd(kLipMaxResRatio * sr));
    const v2 u = v2_mul(v2_div(f0, simde_mm_set1_pd(440.0)),
                        simde_mm_set1_pd(44100.0 / sr));
    const v2 r =
        v2_min(v2_max(v2_sub(ones, v2_mul(simde_mm_set1_pd(kLipDamping), u)), zeros),
               simde_mm_set1_pd(0.999999));
    const v2 w0 = v2_div(v2_mul(two_pi, fres), srv);
    const v2 a1 = v2_mul(v2_mul(simde_mm_set1_pd(2.0), r), cos_pair(w0));
    const v2 a2 = v2_sub(zeros, v2_mul(r, r));
    const v2 lg = v2_mul(v2_mul(simde_mm_set1_pd(kLipCompliance), u), u);
    store_pair(bd, c0.bore_delay, c1.bore_delay);
    store_pair(a1, c0.lip_a1, c1.lip_a1);
    store_pair(a2, c0.lip_a2, c1.lip_a2);
    store_pair(lg, c0.lip_gain, c1.lip_gain);
  }
}

template <bool Guarded>
inline float reed_read(pmo::dsp::DelayLine<float>& line, float delay) {
  if constexpr (Guarded) return line.read_lagrange3_guarded(delay);
  else return line.read_lagrange3_clean(delay);
}

inline float BlownEngine::attack(const BlownCoeffs& c, float breath, float per_breath) {
  settled_breath_ += c.attack_coeff * (breath - settled_breath_);
  return math::max((breath - settled_breath_) * per_breath, 0.0f);
}

inline float BlownEngine::radiate(const BlownCoeffs& c, float tone, float p, float breath) {
  tone_state_ += c.tone_coeff * (p - tone_state_);
  const float high = p - tone_state_;
  const float amount = math::min(
      math::max(tone + kToneOfBreath * (breath - kDefaultBreath), -1.0f), 1.0f);
  return amount > 0.0f ? p + amount * (1.6f * high - 0.55f * p)
                       : p + amount * (high - 0.15f * p);
}

template <bool Guarded>
PMO_BLOWN_NOINLINE inline void BlownEngine::process_frames(const LaneIo& io) {
  const int model = int(io.value(BlownInfo::kModel));
  const float* breath_p = io.param(BlownInfo::kBreath);
  const float* noise_p = io.param(BlownInfo::kBreathNoise);
  const float* level_p = io.param(BlownInfo::kLevel);
  const float* pitch_p = io.param(BlownInfo::kPitch);
  const float* tension_p = io.param(BlownInfo::kTension);
  const float* taper_p = io.param(BlownInfo::kTaper);
  const float* bright_p = io.param(BlownInfo::kBrightness);
  const float* in = io.in(BlownInfo::kIn);
  float* out = io.out(BlownInfo::kOut);
  if (model != active_model_) {
    if (active_model_ >= 0) {
      bore_.reset();
      jet_.reset();
      reed_a_.reset();
      reed_b_.reset();
      lp_state_ = 0.0;
      dc_x1_ = 0.0;
      dc_y1_ = 0.0;
      lip_y1_ = 0.0;
      lip_y2_ = 0.0;
      tone_state_ = 0.0f;
      settled_breath_ = 0.0f;
    }
    active_model_ = model;
  }
  const bool tension_steady = io.steady(BlownInfo::kTension);
  const bool taper_steady = io.steady(BlownInfo::kTaper);
  const bool steady = io.steady(BlownInfo::kPitch) && io.steady(BlownInfo::kBrightness) &&
                      (tension_steady || model != 2) && (taper_steady || model != 0);
  if (steady) {
    const SteadyKey key = {model, pitch_p[0], model == 2 ? tension_p[0] : 0.0f,
                           model == 0 ? taper_p[0] : 0.0f, bright_p[0]};
    if (!(key == steady_key_)) {
      compute_coeffs(steady_coeffs_, key.pitch, key.tension, key.taper, key.brightness, model);
      steady_key_ = key;
    }
  }
  const BlownCoeffs& steady_c = steady_coeffs_;
  const bool valve_steady = tension_steady && taper_steady;
  if (valve_steady) valve_.set(model, tension_p[0], taper_p[0]);
  auto frame = [&](const BlownCoeffs& c, int i) {
    if (!valve_steady) valve_.set(model, tension_p[i], taper_p[i]);
    const Valve& valve = valve_;
    const float noise = noise_p[i] * io.rng().uniform_signed();
    const float closed = math::min(math::max(1.0f - breath_p[i] * 10.0f, 0.0f), 1.0f);
    const float damp = 1.0f - 0.9f * closed;
    float p_in = 0.0f;
    if (model == 0) {
      const float d0 = reed_read<Guarded>(reed_a_, float(c.reed_delay_a));
      const float d1 = reed_read<Guarded>(reed_b_, float(c.reed_delay_b));
      const double lp = c.lp_gain * double(d0) + c.pole * lp_state_;
      lp_state_ = lp;
      const double dc = (lp - dc_x1_) + c.dc_r * dc_y1_;
      dc_x1_ = lp;
      dc_y1_ = dc;
      const float temp = float(c.loss * dc) * damp;
      const float last = temp - d1 * damp;
      const float breath = breath_p[i];
      const float mouth = kReedMouth * breath;
      const float per_breath = 1.0f / (breath + kReedLipBreath + closed);
      const float opening_per_pressure = (kReedPressureRatio / kReedMouth) * per_breath;
      const float rest =
          math::min(math::max(valve.reed_rest + kReedRestPerBreath * (breath - kDefaultBreath) -
                                  kReedAttack * attack(c, breath, per_breath),
                              -0.9f),
                    0.9f);
      const float delta = mouth - last;
      const float rr = math::min(
          math::max(rest + (1.0f - rest) * opening_per_pressure * delta, 0.0f), 1.0f);
      const float hiss = kReedNoise * noise * (1.0f - rr) * mouth;
      reed_b_.push(temp);
      reed_a_.push(mouth - delta * rr - temp + hiss + in[i]);
      p_in = radiate(c, valve.tone, last, breath);
    } else if (model == 1) {
      float ret = bore_.read(float(c.bore_delay));
      if (c.jet_short_share > 0.0f)
        ret += c.jet_short_share * (bore_.read(c.jet_short_lag) - ret);
      const double lp = c.lp_gain * double(ret) + c.pole * lp_state_;
      lp_state_ = lp;
      const double dc = (lp - dc_x1_) + c.dc_r * dc_y1_;
      dc_x1_ = lp;
      dc_y1_ = dc;
      const float end = float(c.loss * dc) * damp;
      const float breath = breath_p[i];
      const float mouth = kJetMouth * breath;
      const float drive = valve.jet_drive / (valve.jet_slope * (breath + kJetLipBreath));
      const float diff = valve.jet_bias - drive * end;
      const float curve = math::min(math::max(diff * (diff * diff - 1.0f), -1.0f), 1.0f);
      jet_.push(mouth * (curve + noise));
      const float jd = jet_.read(float(c.jet_delay));
      bore_.push(kJetReflection * end + jd + in[i]);
      p_in = radiate(c, valve.tone, end, breath);
    } else {
      const float ret = bore_.read(float(c.bore_delay));
      const double lp = c.lp_gain * double(ret) + c.pole * lp_state_;
      lp_state_ = lp;
      const double dc = (lp - dc_x1_) + c.dc_r * dc_y1_;
      dc_x1_ = lp;
      dc_y1_ = dc;
      p_in = float(dc) * damp;
      const float mouth = 0.3f * breath_p[i] * (1.0f + noise);
      const double x = kLipLoss * double(p_in);
      const double y = c.lip_a1 * lip_y1_ + c.lip_a2 * lip_y2_ - c.lip_gain * x;
      lip_y2_ = lip_y1_;
      lip_y1_ = y;
      const double opening = y > -kLipRestOpening ? y + kLipRestOpening : 0.0;
      const double area = opening * opening;
      const double a = area / (1.0 + area);
      const double p_out = a * double(mouth) + (1.0 - a) * x + double(in[i]);
      bore_.push(float(p_out));
    }
    out[i] = float(double(p_in) * valve.out_scale * double(level_p[i]));
  };
  if (steady) {
    cur_f0_ = steady_c.f0;
    if (model == 1) cur_bore_delay_ = steady_c.bore_delay;
    for (int i = 0; i < io.frames; ++i) frame(steady_c, i);
  } else {
    BlownCoeffs pair[2];
    int last = 0;
    for (int i = 0; i < io.frames;) {
      if (i + 1 < io.frames) {
        compute_coeffs2(pair[0], pair[1], pitch_p[i], pitch_p[i + 1], tension_p[i],
                        tension_p[i + 1], taper_p[i], taper_p[i + 1], bright_p[i],
                        bright_p[i + 1], model);
        frame(pair[0], i);
        frame(pair[1], i + 1);
        last = 1;
        i += 2;
      } else {
        compute_coeffs(pair[0], pitch_p[i], tension_p[i], taper_p[i], bright_p[i], model);
        frame(pair[0], i);
        last = 0;
        ++i;
      }
    }
    if (io.frames > 0) {
      cur_f0_ = pair[last].f0;
      if (model == 1) cur_bore_delay_ = pair[last].bore_delay;
    }
  }
}

inline void BlownEngine::process(const LaneIo& io) {
  if (reed_a_.clean() && reed_b_.clean()) process_frames<false>(io);
  else process_frames<true>(io);
}

#undef PMO_BLOWN_NOINLINE
#undef PMO_BLOWN_INLINE

struct Blown : BlownInfo {
  static constexpr ModuleInfo info = {"blown", "Blown", inlets, outlets, params, "Physical modeling", "Reed, flute (Jet) or brass (Lip) with a bore."};
  void prepare(const pmo::Setup& setup) { engine_.prepare(setup); }
  void reset() { engine_.reset(); }
  void process(const pmo::LaneIo& io) { engine_.process(io); }
  int max_silent_frames() const { return engine_.max_silent_frames(); }

 private:
  BlownEngine engine_;
};

}
