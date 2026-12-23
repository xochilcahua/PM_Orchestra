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

inline void atan_ratio_pair(double y0, double x0, double y1, double x1, double& out0, double& out1) {
  const bool nonpos0 = x0 <= 0.0;
  const bool nonpos1 = x1 <= 0.0;
  const simde__m128d ones = simde_mm_set1_pd(1.0);
  const simde__m128d av =
      simde_mm_div_pd(simde_mm_set_pd(y1, y0),
                      simde_mm_set_pd(nonpos1 ? 1.0 : x1, nonpos0 ? 1.0 : x0));
  const simde__m128d inv_mask = simde_mm_cmpgt_pd(av, ones);
  const simde__m128d inv_av = simde_mm_div_pd(ones, av);
  const simde__m128d u = simde_mm_or_pd(simde_mm_and_pd(inv_mask, inv_av),
                                        simde_mm_andnot_pd(inv_mask, av));
  const simde__m128d sq = simde_mm_add_pd(ones, simde_mm_mul_pd(u, u));
  const simde__m128d sy = simde_mm_sqrt_pd(sq);
  const simde__m128d qv = simde_mm_div_pd(sq, sy);
  double sqa[2], sya[2], qa[2], sra[2];
  simde_mm_storeu_pd(sqa, sq);
  simde_mm_storeu_pd(sya, sy);
  simde_mm_storeu_pd(qa, qv);
  for (int l = 0; l < 2; ++l) {
    uint64_t yb = 0, qb = 0;
    std::memcpy(&yb, &sya[l], sizeof(yb));
    std::memcpy(&qb, &qa[l], sizeof(qb));
    const uint64_t mask = uint64_t(0) - (yb & 1u);
    const uint64_t ob = (yb & ~mask) | (qb & mask);
    std::memcpy(&sra[l], &ob, sizeof(sra[l]));
  }
  const simde__m128d sv = simde_mm_loadu_pd(sra);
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
  p = simde_mm_add_pd(simde_mm_mul_pd(p, z2), simde_mm_set1_pd(1.0));
  const simde__m128d r = simde_mm_mul_pd(simde_mm_mul_pd(simde_mm_set1_pd(2.0), z), p);
  alignas(16) double rv[2], aval[2];
  simde_mm_storeu_pd(rv, r);
  simde_mm_storeu_pd(aval, av);
  const bool inv0 = aval[0] > 1.0;
  const bool inv1 = aval[1] > 1.0;
  out0 = nonpos0 ? kPi * 0.5 : (inv0 ? kPi * 0.5 - rv[0] : rv[0]);
  out1 = nonpos1 ? kPi * 0.5 : (inv1 ? kPi * 0.5 - rv[1] : rv[1]);
}

}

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
  float read(float delay) const {
    if (!(delay >= 0.0f)) return 0.0f;
    if (delay < 1.0f) {
      const float a = tap(0);
      const float b = tap(1);
      return a + (b - a) * delay;
    }
    const float fl = math::floor(delay);
    const float f = delay - fl;
    const float fm1 = f - 1.0f;
    const float fm2 = f - 2.0f;
    const float fp1 = f + 1.0f;
    const float w0 = -(f * fm1 * fm2) * (1.0f / 6.0f);
    const float w1 = (fp1 * fm1 * fm2) * 0.5f;
    const float w2 = -(fp1 * f * fm2) * 0.5f;
    const float w3 = (fp1 * f * fm1) * (1.0f / 6.0f);
    const int64_t fi = int64_t(int(fl));
    return ((tap(fi - 1) * w0 + tap(fi) * w1) + tap(fi + 1) * w2) + tap(fi + 2) * w3;
  }

 private:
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
inline constexpr float kReedLoss = 0.95f;
inline constexpr float kJetBell = -0.95f;
inline constexpr float kJetReflection = 0.5f;
inline constexpr float kJetDelayOfBore = 0.32f;
inline constexpr float kJetBorePeriods = 1.5f + 0.0122f;
inline constexpr double kLipBorePeriods = 2.0 + 0.03;
inline constexpr double kLipLengthTrim = 1.004;
inline constexpr double kLipResonance = 0.875;
inline constexpr double kLipLoss = 0.85;
inline constexpr double kReedRawRms = 0.65;
inline constexpr double kJetRawRms = 1.28;
inline constexpr double kLipRawRms = 0.16;
inline constexpr double kReedRawGain = 0.8760;
inline constexpr double kJetRawGain = 1.09666;
inline constexpr double kLipRawGain = 0.95550;

struct BlownInfo {
  enum In { kIn };
  enum Param { kModel, kPitch, kBreath, kBreathNoise, kTension, kTaper, kBrightness, kLevel };
  enum Out { kOut };
  static constexpr PortInfo inlets[] = {{"in", "In"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr const char* model_options[] = {"Reed", "Jet", "Lip"};
  static constexpr ParamInfo params[] = {
      {"model", "Model", 0.0f, 2.0f, 0.0f, Unit::Choice, model_options},
      {"pitch", "Pitch", 0.0f, 127.0f, 69.0f, Unit::Semitones, {}, Taper::Fine},
      {"breath", "Breath", 0.0f, 1.2f, 0.8f},
      {"breath_noise", "Breath Noise", 0.0f, 1.0f, 0.02f},
      {"tension", "Tension", 0.0f, 1.0f, 0.5f},
      {"taper", "Taper", 0.0f, 0.5f, 0.35f},
      {"brightness", "Brightness", 1.0f, 100.0f, 10.0f},
      {"level", "Level", 0.0f, 2.0f, 1.0f}};
};

struct BlownCoeffs {
  double f0 = 440.0;
  double pM = 0.0;
  double s = 0.0;
  double out_scale = 0.0;
  double pole = 0.5;
  double lp_gain = 0.5;
  double dc_r = 0.999;
  double pd_loss = 0.0;
  double pd_dc = 0.0;
  double bore_delay = 100.0;
  double jet_delay = 10.0;
  double reed_delay_a = 100.0;
  double reed_delay_b = 10.0;
  double lip_a1 = 0.0;
  double lip_a2 = 0.0;
  double lip_gain = 0.0;
};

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

inline v2 sin_poly_v(v2 x) {
  const v2 x2 = v2_mul(x, x);
  v2 p = v2_set(1.0 / 6227020800.0, 1.0 / 6227020800.0);
  p = v2_add(v2_mul(p, x2), v2_set(-1.0 / 39916800.0, -1.0 / 39916800.0));
  p = v2_add(v2_mul(p, x2), v2_set(1.0 / 362880.0, 1.0 / 362880.0));
  p = v2_add(v2_mul(p, x2), v2_set(-1.0 / 5040.0, -1.0 / 5040.0));
  p = v2_add(v2_mul(p, x2), v2_set(1.0 / 120.0, 1.0 / 120.0));
  p = v2_add(v2_mul(p, x2), v2_set(-1.0 / 6.0, -1.0 / 6.0));
  p = v2_add(v2_mul(p, x2), v2_set(1.0, 1.0));
  return v2_mul(p, x);
}

inline v2 cos_poly_v(v2 x) {
  const v2 x2 = v2_mul(x, x);
  v2 p = v2_set(1.0 / 479001600.0, 1.0 / 479001600.0);
  p = v2_add(v2_mul(p, x2), v2_set(-1.0 / 3628800.0, -1.0 / 3628800.0));
  p = v2_add(v2_mul(p, x2), v2_set(1.0 / 40320.0, 1.0 / 40320.0));
  p = v2_add(v2_mul(p, x2), v2_set(-1.0 / 720.0, -1.0 / 720.0));
  p = v2_add(v2_mul(p, x2), v2_set(1.0 / 24.0, 1.0 / 24.0));
  p = v2_add(v2_mul(p, x2), v2_set(-0.5, -0.5));
  return v2_add(v2_mul(p, x2), v2_set(1.0, 1.0));
}

inline void range_reduce2(v2 x, double* y, int* m) {
  double xv[2];
  v2_store(x, xv);
  for (int l = 0; l < 2; ++l) {
    const long long turns =
        static_cast<long long>(xv[l] * (1.0 / dmath::kTwoPi) + (xv[l] >= 0.0 ? 0.5 : -0.5));
    const double r = xv[l] - double(turns) * dmath::kTwoPi;
    const long long q = static_cast<long long>(r * (2.0 / dmath::kPi) + (r >= 0.0 ? 0.5 : -0.5));
    y[l] = r - double(q) * (dmath::kPi * 0.5);
    m[l] = int((q % 4 + 4) % 4);
  }
}

inline v2 cos_pair(v2 x) {
  double y[2];
  int m[2];
  range_reduce2(x, y, m);
  const v2 yv = v2_load(y);
  if (m[0] == m[1]) {
    const int q = m[0];
    const v2 p = (q == 0 || q == 2) ? cos_poly_v(yv) : sin_poly_v(yv);
    return (q == 1 || q == 2) ? v2_sub(v2_set(0.0, 0.0), p) : p;
  }
  double sp[2], cp[2], out[2];
  v2_store(sin_poly_v(yv), sp);
  v2_store(cos_poly_v(yv), cp);
  for (int l = 0; l < 2; ++l) {
    if (m[l] == 0) out[l] = cp[l];
    else if (m[l] == 1) out[l] = -sp[l];
    else if (m[l] == 2) out[l] = -cp[l];
    else out[l] = sp[l];
  }
  return v2_load(out);
}

inline void sincos_pair(v2 x, v2& sout, v2& cout) {
  double y[2];
  int m[2];
  range_reduce2(x, y, m);
  const v2 yv = v2_load(y);
  double sp[2], cp[2], sv[2], cv[2];
  v2_store(sin_poly_v(yv), sp);
  v2_store(cos_poly_v(yv), cp);
  for (int l = 0; l < 2; ++l) {
    if (m[l] == 0) { sv[l] = sp[l]; cv[l] = cp[l]; }
    else if (m[l] == 1) { sv[l] = cp[l]; cv[l] = -sp[l]; }
    else if (m[l] == 2) { sv[l] = -sp[l]; cv[l] = -cp[l]; }
    else { sv[l] = -cp[l]; cv[l] = sp[l]; }
  }
  sout = v2_load(sv);
  cout = v2_load(cv);
}

inline v2 sqrt_pair_exact(v2 x) {
  double xa[2];
  v2_store(x, xa);
  if (!(xa[0] >= 1.0e-11 && xa[1] >= 1.0e-11))
    return v2_set(dmath::sqrt(xa[0]), dmath::sqrt(xa[1]));
  const v2 y = simde_mm_sqrt_pd(x);
  const v2 q = v2_div(x, y);
  double ya[2], qa[2], ra[2];
  v2_store(y, ya);
  v2_store(q, qa);
  for (int l = 0; l < 2; ++l) {
    uint64_t yb = 0, qb = 0;
    std::memcpy(&yb, &ya[l], sizeof(yb));
    std::memcpy(&qb, &qa[l], sizeof(qb));
    const uint64_t mask = uint64_t(0) - (yb & 1u);
    const uint64_t outbits = (yb & ~mask) | (qb & mask);
    std::memcpy(&ra[l], &outbits, sizeof(ra[l]));
  }
  return v2_load(ra);
}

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
    active_model_ = -1;
    cache_model_ = -1;
    cache_tension_ = -1.0f;
    cur_ = BlownCoeffs{};
  }
  int max_silent_frames() const {
    const double f0 = cur_.f0;
    if (!(f0 > 0.0)) return 0;
    const double period = double(sample_rate_) / f0;
    int p = int(period);
    if (double(p) < period) ++p;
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
  Delay bore_;
  Delay jet_;
  pmo::dsp::DelayLine<float> reed_a_;
  pmo::dsp::DelayLine<float> reed_b_;
  float sample_rate_ = 48000.0f;
  int active_model_ = -1;
  int cache_model_ = -1;
  float cache_tension_ = -1.0f;
  double cache_s_ = 0.0;
  double cache_pM_ = 0.0;
  double cache_out_ = 0.0;
  double cache_jr_ = 0.0;
  double cache_tf_ = 0.0;
  BlownCoeffs cur_;
  double lp_state_ = 0.0;
  double dc_x1_ = 0.0;
  double dc_y1_ = 0.0;
  double lip_y1_ = 0.0;
  double lip_y2_ = 0.0;
};

inline void BlownEngine::compute_coeffs(BlownCoeffs& c, float pitch, float tension, float taper,
                                        float brightness, int model) {
  const double sr = double(sample_rate_);
  c.f0 = double(math::note_to_freq(pitch));
  const double f0 = c.f0;
  const double period = sr / f0;
  const double fc = math::min(brightness * float(f0), 0.48f * sample_rate_);
  const double z = 2.0 * kPi * fc / sr;
  const double x = 2.0 - dmath::cos(z);
  double rad = x * x - 1.0;
  if (rad < 0.0) rad = 0.0;
  c.pole = x - dmath::sqrt(rad);
  c.lp_gain = 1.0 - c.pole;
  c.dc_r = 1.0 - 2.0 * kPi * (f0 / 100.0) / sr;
  if (c.dc_r > 0.999999) c.dc_r = 0.999999;
  if (c.dc_r < 0.0) c.dc_r = 0.0;
  const double w = 2.0 * kPi * f0 / sr;
  double sinw = 0.0, cosw = 0.0;
  dmath::sincos(w, sinw, cosw);
  double theta_loss = 0.0, theta_dc = 0.0;
  dmath::atan_ratio_pair(c.pole * sinw, 1.0 - c.pole * cosw, c.dc_r * sinw,
                         1.0 - c.dc_r * cosw, theta_loss, theta_dc);
  c.pd_loss = theta_loss / w;
  const double num_phase = kPi * 0.5 - 0.5 * w;
  c.pd_dc = -(num_phase - theta_dc) / w;
  if (model == 0) {
    c.s = 0.44 - 0.26 * double(tension);
    c.pM = 0.3 / c.s;
    c.out_scale = kReedRawGain * kTargetRms / (kReedRawRms * c.pM);
    const double total = period - c.pd_loss - c.pd_dc;
    const double min_seg = total > 4.0 ? 2.0 : 0.5 * total;
    double seg_b = double(taper) * total;
    if (seg_b < min_seg) seg_b = min_seg;
    if (seg_b > total - min_seg) seg_b = total - min_seg;
    c.reed_delay_a = (total - seg_b) - 1.0;
    c.reed_delay_b = seg_b - 1.0;
    if (c.reed_delay_a < 1.0) c.reed_delay_a = 1.0;
    if (c.reed_delay_b < 1.0) c.reed_delay_b = 1.0;
  } else if (model == 1) {
    const double bore_len = double(kJetBorePeriods) * period;
    c.bore_delay = bore_len - c.pd_loss - c.pd_dc - 1.0;
    if (c.bore_delay < 1.0) c.bore_delay = 1.0;
    const double jet_ratio = double(kJetDelayOfBore) * (0.5 + double(tension));
    c.jet_delay = jet_ratio * bore_len;
    if (c.jet_delay < 0.0) c.jet_delay = 0.0;
    c.out_scale = kJetRawGain * kTargetRms / kJetRawRms;
  } else {
    const double len = kLipBorePeriods * kLipLengthTrim * period;
    c.bore_delay = len - c.pd_loss - c.pd_dc - 1.0;
    if (c.bore_delay < 1.0) c.bore_delay = 1.0;
    const double tension_factor = 0.5 * double(math::exp2(2.0f * tension));
    const double f_res = f0 * tension_factor * kLipResonance;
    const double u = (f0 / 440.0) * (44100.0 / sr);
    double r = 1.0 - 0.003 * u;
    if (r < 0.0) r = 0.0;
    if (r > 0.999999) r = 0.999999;
    const double w0 = 2.0 * kPi * f_res / sr;
    c.lip_a1 = 2.0 * r * dmath::cos(w0);
    c.lip_a2 = -r * r;
    c.lip_gain = 0.012 * u * u;
    c.out_scale = kLipRawGain * kTargetRms / kLipRawRms;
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
  const float bra[2] = {brightness0, brightness1};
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
  const v2 dc_r_raw = v2_sub(v2_set(1.0, 1.0),
                             v2_div(v2_mul(two_pi, v2_div(f0, v2_set(100.0, 100.0))), srv));
  const v2 dc_r =
      v2_min(v2_max(dc_r_raw, v2_set(0.0, 0.0)), v2_set(0.999999, 0.999999));
  const v2 w = v2_div(v2_mul(two_pi, f0), srv);
  v2 sinw, cosw;
  sincos_pair(w, sinw, cosw);
  double polea[2], dcra[2], sinwa[2], coswa[2], wa[2], pdla[2], pdca[2];
  v2_store(pole, polea);
  v2_store(dc_r, dcra);
  v2_store(sinw, sinwa);
  v2_store(cosw, coswa);
  v2_store(w, wa);
  for (int l = 0; l < 2; ++l) {
    double tl = 0.0, td = 0.0;
    dmath::atan_ratio_pair(polea[l] * sinwa[l], 1.0 - polea[l] * coswa[l],
                           dcra[l] * sinwa[l], 1.0 - dcra[l] * coswa[l], tl, td);
    pdla[l] = tl / wa[l];
    const double np = kPi * 0.5 - 0.5 * wa[l];
    pdca[l] = -(np - td) / wa[l];
  }
  const v2 pd_loss = v2_load(pdla);
  const v2 pd_dc = v2_load(pdca);
  auto set = [&](double BlownCoeffs::*member, v2 v) {
    double t[2];
    v2_store(v, t);
    c0.*member = t[0];
    c1.*member = t[1];
  };
  set(&BlownCoeffs::pole, pole);
  set(&BlownCoeffs::lp_gain, lp_gain);
  set(&BlownCoeffs::dc_r, dc_r);
  set(&BlownCoeffs::pd_loss, pd_loss);
  set(&BlownCoeffs::pd_dc, pd_dc);
  const double ta[2] = {double(tension0), double(tension1)};
  const double tpa[2] = {double(taper0), double(taper1)};
  const v2 tens = v2_load(ta);
  const v2 tap = v2_load(tpa);
  const v2 ones = v2_set(1.0, 1.0);
  const v2 zeros = v2_set(0.0, 0.0);
  const bool cache_ok = tension0 == tension1;
  if (cache_ok && (cache_model_ != model || tension0 != cache_tension_)) {
    const double t = double(tension0);
    if (model == 0) {
      cache_s_ = 0.44 - 0.26 * t;
      cache_pM_ = 0.3 / cache_s_;
      cache_out_ = kReedRawGain * kTargetRms / (kReedRawRms * cache_pM_);
    } else if (model == 1) {
      cache_jr_ = double(kJetDelayOfBore) * (0.5 + t);
    } else {
      cache_tf_ = 0.5 * double(math::exp2(2.0f * tension0));
    }
    cache_model_ = model;
    cache_tension_ = tension0;
  }
  if (model == 0) {
    v2 s, pM, oscale;
    if (cache_ok) {
      s = v2_set(cache_s_, cache_s_);
      pM = v2_set(cache_pM_, cache_pM_);
      oscale = v2_set(cache_out_, cache_out_);
    } else {
      s = v2_sub(v2_set(0.44, 0.44), v2_mul(v2_set(0.26, 0.26), tens));
      pM = v2_div(v2_set(0.3, 0.3), s);
      oscale = v2_div(v2_set(kReedRawGain * kTargetRms, kReedRawGain * kTargetRms),
                      v2_mul(v2_set(kReedRawRms, kReedRawRms), pM));
    }
    const v2 total = v2_sub(v2_sub(period, pd_loss), pd_dc);
    const v2 min_seg =
        v2_select(simde_mm_cmpgt_pd(total, v2_set(4.0, 4.0)), v2_set(2.0, 2.0),
                  v2_mul(v2_set(0.5, 0.5), total));
    v2 seg_b = v2_mul(tap, total);
    seg_b = v2_max(seg_b, min_seg);
    seg_b = v2_min(seg_b, v2_sub(total, min_seg));
    v2 da = v2_max(v2_sub(v2_sub(total, seg_b), ones), ones);
    v2 db = v2_max(v2_sub(seg_b, ones), ones);
    set(&BlownCoeffs::s, s);
    set(&BlownCoeffs::pM, pM);
    set(&BlownCoeffs::out_scale, oscale);
    set(&BlownCoeffs::reed_delay_a, da);
    set(&BlownCoeffs::reed_delay_b, db);
  } else if (model == 1) {
    const v2 bore_len = v2_mul(v2_set(double(kJetBorePeriods), double(kJetBorePeriods)), period);
    const v2 bd = v2_max(v2_sub(v2_sub(v2_sub(bore_len, pd_loss), pd_dc), ones), ones);
    const v2 jr = cache_ok ? v2_set(cache_jr_, cache_jr_)
                           : v2_mul(v2_set(double(kJetDelayOfBore), double(kJetDelayOfBore)),
                                    v2_add(v2_set(0.5, 0.5), tens));
    const v2 jd = v2_max(v2_mul(jr, bore_len), zeros);
    c0.out_scale = kJetRawGain * kTargetRms / kJetRawRms;
    c1.out_scale = c0.out_scale;
    set(&BlownCoeffs::bore_delay, bd);
    set(&BlownCoeffs::jet_delay, jd);
  } else {
    const v2 len = v2_mul(v2_mul(v2_set(kLipBorePeriods, kLipBorePeriods),
                                 v2_set(kLipLengthTrim, kLipLengthTrim)),
                          period);
    const v2 bd = v2_max(v2_sub(v2_sub(v2_sub(len, pd_loss), pd_dc), ones), ones);
    double tf[2];
    if (cache_ok) {
      tf[0] = cache_tf_;
      tf[1] = cache_tf_;
    } else {
      for (int l = 0; l < 2; ++l) tf[l] = 0.5 * double(math::exp2(2.0f * float(ta[l])));
    }
    const v2 tfv = v2_load(tf);
    const v2 fres = v2_mul(v2_mul(f0, tfv), v2_set(kLipResonance, kLipResonance));
    const v2 u = v2_mul(v2_div(f0, v2_set(440.0, 440.0)),
                        v2_set(44100.0 / sr, 44100.0 / sr));
    const v2 r = v2_min(v2_max(v2_sub(ones, v2_mul(v2_set(0.003, 0.003), u)), zeros),
                        v2_set(0.999999, 0.999999));
    const v2 w0 = v2_div(v2_mul(two_pi, fres), srv);
    const v2 a1 = v2_mul(v2_mul(v2_set(2.0, 2.0), r), cos_pair(w0));
    const v2 a2 = v2_sub(zeros, v2_mul(r, r));
    const v2 lg = v2_mul(v2_mul(v2_set(0.012, 0.012), u), u);
    c0.out_scale = kLipRawGain * kTargetRms / kLipRawRms;
    c1.out_scale = c0.out_scale;
    set(&BlownCoeffs::bore_delay, bd);
    set(&BlownCoeffs::lip_a1, a1);
    set(&BlownCoeffs::lip_a2, a2);
    set(&BlownCoeffs::lip_gain, lg);
  }
}

template <bool Guarded>
inline float reed_read(pmo::dsp::DelayLine<float>& line, float delay) {
  if constexpr (Guarded) return line.read_lagrange3_guarded(delay);
  else return line.read_lagrange3_clean(delay);
}

#if defined(_MSC_VER)
#define PMO_BLOWN_NOINLINE __declspec(noinline)
#else
#define PMO_BLOWN_NOINLINE __attribute__((noinline))
#endif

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
    }
    active_model_ = model;
  }
  const bool steady = io.steady(BlownInfo::kPitch) && io.steady(BlownInfo::kTension) &&
                      io.steady(BlownInfo::kTaper) && io.steady(BlownInfo::kBrightness);
  BlownCoeffs steady_c;
  if (steady)
    compute_coeffs(steady_c, io.value(BlownInfo::kPitch), io.value(BlownInfo::kTension),
                   io.value(BlownInfo::kTaper), io.value(BlownInfo::kBrightness), model);
  auto frame = [&](const BlownCoeffs& c, int i) {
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
      const float temp = float(-double(kReedLoss) * dc) * damp;
      const float last = temp - d1 * damp;
      const float mouth = math::min(0.85f * breath_p[i], 1.0f) * float(c.pM) * (1.0f + noise);
      const float delta = mouth - last;
      const float rr = math::min(math::max(0.7f + float(c.s) * delta, -1.0f), 1.0f);
      reed_b_.push(temp);
      reed_a_.push(mouth - delta * rr - temp + in[i]);
      p_in = last;
    } else if (model == 1) {
      const float ret = bore_.read(float(c.bore_delay));
      const double lp = c.lp_gain * double(ret) + c.pole * lp_state_;
      lp_state_ = lp;
      const double dc = (lp - dc_x1_) + c.dc_r * dc_y1_;
      dc_x1_ = lp;
      dc_y1_ = dc;
      p_in = float(double(kJetBell) * dc) * damp;
      const float mouth = math::min(1.1f * breath_p[i], 1.28f) * (1.0f + noise);
      const float diff = mouth - kJetReflection * p_in;
      float jet = diff * (diff * diff - 1.0f);
      jet = math::min(math::max(jet, -1.0f), 1.0f);
      jet_.push(jet);
      const float jd = jet_.read(float(c.jet_delay));
      const float bore_in = kJetReflection * p_in + jd + in[i];
      bore_.push(bore_in);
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
      const double delta = double(mouth) - x;
      const double y = c.lip_gain * delta + c.lip_a1 * lip_y1_ + c.lip_a2 * lip_y2_;
      lip_y2_ = lip_y1_;
      lip_y1_ = y;
      double a = y * y;
      if (a > 1.0) a = 1.0;
      const double p_out = a * double(mouth) + (1.0 - a) * x + double(in[i]);
      bore_.push(float(p_out));
    }
    out[i] = float(double(p_in) * c.out_scale * double(level_p[i]));
  };
  if (steady) {
    cur_ = steady_c;
    for (int i = 0; i < io.frames; ++i) frame(steady_c, i);
  } else {
    for (int i = 0; i < io.frames;) {
      BlownCoeffs pair[2];
      if (i + 1 < io.frames) {
        compute_coeffs2(pair[0], pair[1], pitch_p[i], pitch_p[i + 1], tension_p[i],
                        tension_p[i + 1], taper_p[i], taper_p[i + 1], bright_p[i],
                        bright_p[i + 1], model);
        frame(pair[0], i);
        frame(pair[1], i + 1);
        cur_ = pair[1];
        i += 2;
      } else {
        compute_coeffs(pair[0], pitch_p[i], tension_p[i], taper_p[i], bright_p[i], model);
        frame(pair[0], i);
        cur_ = pair[0];
        ++i;
      }
    }
  }
}

inline void BlownEngine::process(const LaneIo& io) {
  if (reed_a_.clean() && reed_b_.clean()) process_frames<false>(io);
  else process_frames<true>(io);
}

#undef PMO_BLOWN_NOINLINE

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
