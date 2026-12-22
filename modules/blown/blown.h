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

#include <cstdint>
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
  double s = 0.0, c = 0.0;
  sincos(x, s, c);
  return c;
}

inline double sqrt(double x) {
  if (!(x > 0.0)) return 0.0;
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
    cached_model_ = -1;
  }
  int max_silent_frames() const {
    if (!(f0_ > 0.0)) return 0;
    const double period = double(sample_rate_) / f0_;
    int p = int(period);
    if (double(p) < period) ++p;
    return p + 4;
  }
  void process(const LaneIo& io);

 private:
  template <bool Guarded>
  void process_frames(const LaneIo& io);
  void compute_coeffs(float pitch, float tension, float taper, float brightness, int model);
  Delay bore_;
  Delay jet_;
  pmo::dsp::DelayLine<float> reed_a_;
  pmo::dsp::DelayLine<float> reed_b_;
  float sample_rate_ = 48000.0f;
  int active_model_ = -1;
  int cached_model_ = -1;
  float cached_pitch_ = -1.0f;
  float cached_tension_ = -1.0f;
  float cached_taper_ = -1.0f;
  float cached_brightness_ = -1.0f;
  double lp_state_ = 0.0;
  double dc_x1_ = 0.0;
  double dc_y1_ = 0.0;
  double lip_y1_ = 0.0;
  double lip_y2_ = 0.0;
  double f0_ = 440.0;
  double pM_ = 0.0;
  double s_ = 0.0;
  double out_scale_ = 0.0;
  double pole_ = 0.5;
  double lp_gain_ = 0.5;
  double dc_r_ = 0.999;
  double pd_loss_ = 0.0;
  double pd_dc_ = 0.0;
  double bore_delay_ = 100.0;
  double jet_delay_ = 10.0;
  double reed_delay_a_ = 100.0;
  double reed_delay_b_ = 10.0;
  double lip_a1_ = 0.0;
  double lip_a2_ = 0.0;
  double lip_gain_ = 0.0;
};

inline void BlownEngine::compute_coeffs(float pitch, float tension, float taper, float brightness,
                                        int model) {
  const double sr = double(sample_rate_);
  f0_ = double(math::note_to_freq(pitch));
  const double period = sr / f0_;
  const double fc = math::min(brightness * float(f0_), 0.48f * sample_rate_);
  const double z = 2.0 * kPi * fc / sr;
  const double x = 2.0 - dmath::cos(z);
  double rad = x * x - 1.0;
  if (rad < 0.0) rad = 0.0;
  pole_ = x - dmath::sqrt(rad);
  lp_gain_ = 1.0 - pole_;
  dc_r_ = 1.0 - 2.0 * kPi * (f0_ / 100.0) / sr;
  if (dc_r_ > 0.999999) dc_r_ = 0.999999;
  if (dc_r_ < 0.0) dc_r_ = 0.0;
  const double w = 2.0 * kPi * f0_ / sr;
  double sinw = 0.0, cosw = 0.0;
  dmath::sincos(w, sinw, cosw);
  const double theta_loss = dmath::atan_ratio(pole_ * sinw, 1.0 - pole_ * cosw);
  pd_loss_ = theta_loss / w;
  const double theta_dc = dmath::atan_ratio(dc_r_ * sinw, 1.0 - dc_r_ * cosw);
  const double num_phase = kPi * 0.5 - 0.5 * w;
  pd_dc_ = -(num_phase - theta_dc) / w;
  if (model == 0) {
    s_ = 0.44 - 0.26 * double(tension);
    pM_ = 0.3 / s_;
    const double total = period - pd_loss_ - pd_dc_;
    const double min_seg = total > 4.0 ? 2.0 : 0.5 * total;
    double seg_b = double(taper) * total;
    if (seg_b < min_seg) seg_b = min_seg;
    if (seg_b > total - min_seg) seg_b = total - min_seg;
    reed_delay_a_ = (total - seg_b) - 1.0;
    reed_delay_b_ = seg_b - 1.0;
    if (reed_delay_a_ < 1.0) reed_delay_a_ = 1.0;
    if (reed_delay_b_ < 1.0) reed_delay_b_ = 1.0;
    out_scale_ = kReedRawGain * kTargetRms / (kReedRawRms * pM_);
  } else if (model == 1) {
    const double bore_len = double(kJetBorePeriods) * period;
    bore_delay_ = bore_len - pd_loss_ - pd_dc_ - 1.0;
    if (bore_delay_ < 1.0) bore_delay_ = 1.0;
    const double jet_ratio = double(kJetDelayOfBore) * (0.5 + double(tension));
    jet_delay_ = jet_ratio * bore_len;
    if (jet_delay_ < 0.0) jet_delay_ = 0.0;
    out_scale_ = kJetRawGain * kTargetRms / kJetRawRms;
  } else {
    const double len = kLipBorePeriods * kLipLengthTrim * period;
    bore_delay_ = len - pd_loss_ - pd_dc_ - 1.0;
    if (bore_delay_ < 1.0) bore_delay_ = 1.0;
    const double tension_factor = 0.5 * double(math::exp2(2.0f * tension));
    const double f_res = f0_ * tension_factor * kLipResonance;
    const double u = (f0_ / 440.0) * (44100.0 / sr);
    double r = 1.0 - 0.003 * u;
    if (r < 0.0) r = 0.0;
    if (r > 0.999999) r = 0.999999;
    const double w0 = 2.0 * kPi * f_res / sr;
    lip_a1_ = 2.0 * r * dmath::cos(w0);
    lip_a2_ = -r * r;
    lip_gain_ = 0.012 * u * u;
    out_scale_ = kLipRawGain * kTargetRms / kLipRawRms;
  }
  cached_pitch_ = pitch;
  cached_tension_ = tension;
  cached_taper_ = taper;
  cached_brightness_ = brightness;
  cached_model_ = model;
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
    cached_model_ = -1;
  }
  bool steady = io.steady(BlownInfo::kPitch) && io.steady(BlownInfo::kTension) &&
                io.steady(BlownInfo::kTaper) && io.steady(BlownInfo::kBrightness);
  if (steady) {
    const float pitch = io.value(BlownInfo::kPitch);
    const float tension = io.value(BlownInfo::kTension);
    const float taper = io.value(BlownInfo::kTaper);
    const float brightness = io.value(BlownInfo::kBrightness);
    if (model != cached_model_ || pitch != cached_pitch_ || tension != cached_tension_ ||
        taper != cached_taper_ || brightness != cached_brightness_) {
      compute_coeffs(pitch, tension, taper, brightness, model);
    }
  }
  for (int i = 0; i < io.frames; ++i) {
    if (!steady)
      compute_coeffs(pitch_p[i], tension_p[i], taper_p[i], bright_p[i], model);
    const float noise = noise_p[i] * io.rng().uniform_signed();
    const float closed = math::min(math::max(1.0f - breath_p[i] * 10.0f, 0.0f), 1.0f);
    const float damp = 1.0f - 0.9f * closed;
    float p_in = 0.0f;
    if (model == 0) {
      const float d0 = reed_read<Guarded>(reed_a_, float(reed_delay_a_));
      const float d1 = reed_read<Guarded>(reed_b_, float(reed_delay_b_));
      const double lp = lp_gain_ * double(d0) + pole_ * lp_state_;
      lp_state_ = lp;
      const double dc = (lp - dc_x1_) + dc_r_ * dc_y1_;
      dc_x1_ = lp;
      dc_y1_ = dc;
      const float temp = float(-double(kReedLoss) * dc) * damp;
      const float last = temp - d1 * damp;
      const float mouth = math::min(0.85f * breath_p[i], 1.0f) * float(pM_) * (1.0f + noise);
      const float delta = mouth - last;
      const float rr = math::min(math::max(0.7f + float(s_) * delta, -1.0f), 1.0f);
      reed_b_.push(temp);
      reed_a_.push(mouth - delta * rr - temp + in[i]);
      p_in = last;
    } else if (model == 1) {
      const float ret = bore_.read(float(bore_delay_));
      const double lp = lp_gain_ * double(ret) + pole_ * lp_state_;
      lp_state_ = lp;
      const double dc = (lp - dc_x1_) + dc_r_ * dc_y1_;
      dc_x1_ = lp;
      dc_y1_ = dc;
      p_in = float(double(kJetBell) * dc) * damp;
      const float mouth = math::min(1.1f * breath_p[i], 1.28f) * (1.0f + noise);
      const float diff = mouth - kJetReflection * p_in;
      float jet = diff * (diff * diff - 1.0f);
      jet = math::min(math::max(jet, -1.0f), 1.0f);
      jet_.push(jet);
      const float jd = jet_.read(float(jet_delay_));
      const float bore_in = kJetReflection * p_in + jd + in[i];
      bore_.push(bore_in);
    } else {
      const float ret = bore_.read(float(bore_delay_));
      const double lp = lp_gain_ * double(ret) + pole_ * lp_state_;
      lp_state_ = lp;
      const double dc = (lp - dc_x1_) + dc_r_ * dc_y1_;
      dc_x1_ = lp;
      dc_y1_ = dc;
      p_in = float(dc) * damp;
      const float mouth = 0.3f * breath_p[i] * (1.0f + noise);
      const double x = kLipLoss * double(p_in);
      const double delta = double(mouth) - x;
      const double y = lip_gain_ * delta + lip_a1_ * lip_y1_ + lip_a2_ * lip_y2_;
      lip_y2_ = lip_y1_;
      lip_y1_ = y;
      double a = y * y;
      if (a > 1.0) a = 1.0;
      const double p_out = a * double(mouth) + (1.0 - a) * x + double(in[i]);
      bore_.push(float(p_out));
    }
    out[i] = float(double(p_in) * out_scale_ * double(level_p[i]));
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
