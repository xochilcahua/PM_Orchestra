// SPDX-License-Identifier: GPL-3.0-or-later
// Ported and adapted from eurorack rings/dsp/string.h/.cc and plaits/dsp/physical_modelling/string.h/.cc at f4cfa7697095a28d292bff758beb51deb49b5a86 (MIT). The original header follows.
/* Copyright 2015 Emilie Gillet.
 *
 * Author: Emilie Gillet (emilie.o.gillet@gmail.com)
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 *
 * See http://creativecommons.org/licenses/MIT/ for more information.
 */
#pragma once

#include <pmo/dsp/bow.h>
#include <pmo/math.h>
#include <pmo/module.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>

#include "string/buzz_allpass.h"
#include "string/passive_delay.h"

namespace pmo::string {

inline f4 root(f4 x) { return f4(simde_mm_sqrt_ps(x.v)); }

inline f4 arctangent(f4 x) {
  const f4 a = abs(x);
  const m4 far = a > f4(0.41421356f);
  const f4 t = select(far, (a - f4(1.0f)) / (a + f4(1.0f)), a);
  const f4 z = t * t;
  const f4 series = (((f4(8.05374449538e-2f) * z - f4(1.38776856032e-1f)) * z +
                      f4(1.99777106478e-1f)) * z - f4(3.33329491539e-1f)) * z * t + t;
  const f4 angle = select(far, f4(0.785398163397f) + series, series);
  return select(x < f4(0.0f), -angle, angle);
}

struct StringTuning {
  f4 theta;
  f4 trip;
  f4 p;
  f4 one_minus_p;
  f4 loss_magnitude;
  f4 pd_loss;
  f4 dc_pole;
  f4 dc_radius;
  f4 dc_magnitude;
  f4 pd_dc;
  f4 loop_delay;
};

inline StringTuning tune_string(float sample_rate, f4 f0, f4 brightness, bool open) {
  constexpr float pi = 3.14159265358979323846f;
  StringTuning t;
  const f4 tuned_f0 = min(f0, f4(0.499f * sample_rate));
  t.theta = tuned_f0 * f4(2.0f * pi / sample_rate);
  t.trip = f4(sample_rate * (open ? 0.5f : 1.0f)) / f0;

  const f4 cutoff = brightness * f0;
  const f4 limit = f4(0.48f * sample_rate);
  const f4 u = math::detail::sin_poly(min(cutoff, limit) * f4(pi / sample_rate));
  const f4 wide = f4(2.0f) * u * (root(f4(1.0f) + u * u) - u);
  const f4 over = min(limit / cutoff, f4(1.0f));
  t.p = (f4(1.0f) - wide) * over * over;
  t.one_minus_p = select(cutoff > limit, f4(1.0f) - t.p, wide);

  const f4 half_sine = math::detail::sin_poly(f4(0.5f) * t.theta);
  const f4 half_cosine = root(max(f4(0.0f), f4(1.0f) - half_sine * half_sine));
  const f4 q = t.one_minus_p;
  const f4 lag = f4(2.0f) * t.p * half_sine;
  t.loss_magnitude = q / root(q * q + f4(2.0f) * lag * half_sine);
  t.pd_loss = arctangent(lag * half_cosine / (q + lag * half_sine)) / t.theta;

  const f4 width = t.theta * f4(1.0f / 200.0f);
  t.dc_pole = f4(1.0f) - width;
  t.dc_radius = root(width * (f4(2.0f) - width));
  const f4 lead = width * half_cosine / ((f4(2.0f) - width) * half_sine);
  t.dc_magnitude = f4(1.0f) / root(f4(1.0f) + lead * lead);
  t.pd_dc = lead * (lead * lead * f4(1.0f / 3.0f) - f4(1.0f)) / t.theta;

  t.loop_delay = t.trip - t.pd_loss - t.pd_dc;
  return t;
}

inline f4 loop_gain(const StringTuning& t, float sample_rate, f4 decay, f4 trip) {
  constexpr float kLog2Of1000 = 9.965784284662087f;
  const f4 wanted = math::exp2(f4(-kLog2Of1000 / sample_rate) * trip / decay);
  return min(f4(1.0f), wanted / t.loss_magnitude);
}

struct DispersionTuning {
  f4 coefficient = f4(-1.0f);
  f4 complement = f4(0.0f);
  f4 delay = f4(2.0f);
  f4 phase_delay = f4(0.0f);
  f4 group_delay = f4(0.0f);
};

inline DispersionTuning tune_dispersion(f4 theta, f4 trip, f4 amount, f4 room) {
  const f4 zero(0.0f), one(1.0f), two(2.0f), shortest(2.0f);
  const f4 space = max(room, zero);
  const f4 length = f4(0.475f) * amount * (two - amount) * trip;
  const f4 share = min(length, one) * min(space / shortest, one);
  const m4 full = share >= one;
  const m4 off = share <= zero;

  const f4 c = f4(-0.618f) * amount / (f4(0.15f) + amount);
  const f4 half_turn = f4(3.14159265358979323846f) / theta;
  const f4 delay = max(shortest, min(length + one, min(space, half_turn)));
  const f4 psi = theta * delay;
  const f4 sine = math::sin(psi);
  const f4 cosine = math::cos(psi);
  const f4 bend = c * sine / (one - c * cosine);
  const f4 phase = (delay + two * arctangent(bend) / theta) * share;

  f4 coefficient = c;
  f4 complement = root(one - c * c);
  m4 bad = one < zero;
  if (any(~full)) {
    const f4 delta = f4(0.5f) * theta * (delay - phase);
    const f4 sin_denom = math::sin(psi - delta);
    bad = ~full & (abs(sin_denom) <= f4(1.0e-6f));
    const f4 scale = one / select(bad, one, sin_denom);
    coefficient = select(full | bad, coefficient, -math::sin(delta) * scale);
    complement = select(full | bad, complement, root(max(zero, sine * math::sin(theta * phase))) * scale);
  }
  const m4 wire = off | bad | (complement <= f4(1.0e-6f));
  const f4 denom = one + coefficient * (coefficient - two * cosine);
  const f4 group = select(wire | (denom <= f4(1.0e-12f)), zero,
                          delay * complement * complement / max(denom, f4(1.0e-12f)));
  return {select(wire, -one, coefficient), select(wire, zero, complement), delay,
          select(wire, zero, phase), group};
}

inline float buzz_phase_delay(float theta, float tau0) {
  constexpr float kPi = 3.14159265358979323846f;
  if (!(tau0 > 0.0f) || !(theta > 0.0f)) return 0.0f;
  const float half_tan = math::tan_pi(theta * (0.5f / kPi));
  return 2.0f * math::atan(tau0 * half_tan) / theta;
}

inline double shorten_by_cents(double cents) {
  const double x = cents * (-0.693147180559945 / 1200.0);
  return (((x * (1.0 / 24.0) + 1.0 / 6.0) * x + 0.5) * x + 1.0) * x + 1.0;
}

inline float audible(float input) {
  constexpr float kLoudest = 0x1p20f;
  if (std::fabs(input) <= kLoudest) return input;
  return std::isfinite(input) ? std::copysign(kLoudest, input) : 0.0f;
}

inline float glide_cents(float level) {
  if (level <= 1.0f) return 60.0f * level;
  const float over = level - 1.0f;
  return 60.0f + 35.0f * over / (over + 35.0f / 60.0f);
}

struct SplitDelay {
  double a = 1.0;
  double b = 1.0;
};

inline SplitDelay split_loop_delay(double total, double position, double max_delay) {
  const double whole = std::max(total, 2.0);
  const double a = std::clamp(whole * position, 1.0, whole - 1.0);
  return {std::min(a, max_delay), std::min(whole - a, max_delay)};
}

inline double bow_drive_velocity(double speed) { return 0.2 * speed; }

inline double bow_stiffness(float force, double speed_root, double position) {
  return std::min(dsp::kBowMaxStiffness,
                  0.65 * double(force) * (0.1 + 0.9 * speed_root) * 0.127 / position);
}

struct StringInfo {
  enum In { kIn };
  enum Param { kPitch, kDecay, kBrightness, kPosition, kEnds, kDispersion, kTensionGlide, kBuzz, kBowSpeed, kBowForce };
  enum Out { kLeft, kRight };
  static constexpr PortInfo inlets[] = {{"in", "In"}};
  static constexpr PortInfo outlets[] = {{"left", "Left"}, {"right", "Right"}};
  static constexpr const char* ends_options[] = {"Fixed", "Open"};
  static constexpr ParamInfo params[] = {
      {"pitch", "Pitch", 0.0f, 127.0f, 69.0f, Unit::Semitones, {}},
      {"decay", "Decay", 0.01f, 60.0f, 2.0f, Unit::Seconds, {}, Curve::middle(2.0f)},
      {"brightness", "Brightness", 1.0f, 100.0f, 8.0f, Unit::Plain, {}, Curve::logarithmic()},
      {"position", "Position", 0.02f, 0.5f, 0.25f},
      {"ends", "Ends", 0.0f, 1.0f, 0.0f, Unit::Choice, ends_options},
      {"dispersion", "Dispersion", 0.0f, 1.0f, 0.0f},
      {"tension_glide", "Tension Glide", 0.0f, 1.0f, 0.0f},
      {"buzz", "Buzz", 0.0f, 1.0f, 0.0f, Unit::Plain, {}, Curve::middle(0.25f)},
      {"bow_speed", "Bow Speed", -1.0f, 1.0f, 0.0f, Unit::Plain, {}, Curve::two_sided(0.25f)},
      {"bow_force", "Bow Force", 0.0f, 1.0f, 0.0f, Unit::Plain, {}, Curve::middle(0.25f)}};
};

class String : public StringInfo {
 public:
  static constexpr ModuleInfo info = {"string", "String", inlets, outlets, params, "Physical modeling", "Resonator: scalar string with loss, Dispersion, Buzz, Bow, Contact Position and Tension Glide."};

  void prepare(const Setup& setup) {
    sample_rate_ = setup.sample_rate;
    max_delay_ = std::ceil(sample_rate_ / 20.0f) + 8.0f;
    max_dispersion_ = std::ceil(0.475f * sample_rate_ / 20.0f) + 8.0f;
    segment_a_.prepare(int(max_delay_));
    segment_b_.prepare(int(max_delay_));
    dispersion_.prepare(int(max_dispersion_));
    level_release_ = float(std::exp(-1.0 / (0.05 * sample_rate_)));
    sharp_attack_ = 1.0 - std::exp(-1.0 / (0.005 * double(sample_rate_)));
    gain_step_ = 100.0f / sample_rate_;
    turn_step_ = 200.0f / sample_rate_;
    brighten_ = float(std::exp(-1.0 / (0.001 * sample_rate_)));
    edge_step_ = float(std::exp(-1.0 / (0.02 * sample_rate_)));
    buzz_step_ = 50.0f / sample_rate_;
    buzz_on_step_ = 100.0f / sample_rate_;
    buzz_scale_ = 2.0f * (sample_rate_ / 48000.0f);
    reset();
  }

  void reset() {
    segment_a_.reset();
    segment_b_.reset();
    dispersion_.reset();
    buzz_.reset();
    loss_state_ = 0.0f;
    loss_bank_ = 0.0f;
    dc_state_ = 0.0f;
    in_state_ = 0.0f;
    out_state_ = 0.0f;
    level_ = 0.0f;
    sharp_ = 0.0;
    now_ = Coefficients{};
    dispersion_left_ = 0;
    buzz_on_ = 0.0f;
    buzz_amount_ = 0.0f;
    buzz_depth_ = 0.0f;
    tau0_ = 0.0f;
    pd_buzz_ = 0.0f;
    last_bow_speed_ = 0.0;
    bow_speed_root_ = 0.0;
    settled_ = false;
    fresh_ = true;
  }

  void process(const LaneIo& io) {
    if (io.frames <= 0) return;
    const bool open = int(io.value(kEnds)) != 0;
    const bool tuned = io.steady(kPitch) && io.steady(kDecay) && io.steady(kBrightness) &&
                       io.steady(kDispersion) && io.steady(kEnds) && io.steady(kBuzz);
    const bool plain = tuned && settled_ &&
                       complement_ == 0.0f && coefficient_ == -1.0f && dispersion_left_ <= 0 &&
                       buzz_on_ <= 0.0f && !buzz_.active() &&
                       io.steady(kTensionGlide) && io.value(kTensionGlide) == 0.0f && sharp_ <= 0.0 &&
                       io.steady(kPosition);
    if (plain) [[likely]] {
      const bool bow_steady_off = io.steady(kBowForce) && io.value(kBowForce) <= 0.0f;
      const bool bow_steady_on =
          io.steady(kBowForce) && io.value(kBowForce) > 0.0f && io.steady(kBowSpeed);
      if (open) {
        if (bow_steady_off)
          process_plain<true, BowMode::Off>(io);
        else if (bow_steady_on)
          process_plain<true, BowMode::Steady>(io);
        else
          process_plain<true, BowMode::Dynamic>(io);
      } else {
        if (bow_steady_off)
          process_plain<false, BowMode::Off>(io);
        else if (bow_steady_on)
          process_plain<false, BowMode::Steady>(io);
        else
          process_plain<false, BowMode::Dynamic>(io);
      }
      return;
    }
    process_general(io, open, tuned);
  }

  int max_silent_frames() const {
    const float stored =
        segment_a_.delay() + segment_b_.delay() + std::max(0.0f, dispersion_.delay()) + tau0_;
    return int(std::ceil(std::max(now_.period, stored)));
  }

  double stored_energy() const {
    return segment_a_.stored_energy() + segment_b_.stored_energy() + dispersion_.stored_energy() +
           buzz_.stored_energy() + double(loss_state_) * double(loss_state_) + double(loss_bank_) +
           0.5 * double(dc_state_) * double(dc_state_);
  }

  size_t delay_buffer_bytes() const { return segment_a_.bytes() + segment_b_.bytes(); }
  double min_read_ratio() const {
    return std::min({segment_a_.last_ratio(), segment_b_.last_ratio(), dispersion_.last_ratio()});
  }

 private:
  enum class BowMode { Off, Steady, Dynamic };

  static constexpr float kLargestGain = 1.0f - 0x1p-18f;
  static constexpr float kRingKeep = 1.0f - 0x1p-20f;
  static constexpr float kLargestMemoryStep = 0.04f;
  static constexpr float kBankKeep = 1.0f - 0x1p-20f;

  struct Coefficients {
    float total = 2.0f;
    float ring_delay = 1.0f;
    float ring_keep = kRingKeep;
    float coefficient = -1.0f;
    float complement = 0.0f;
    float memory = 0.0f;
    float memory_lag = 0.0f;
    float dc_pole = 0.0f;
    float dc_radius = 1.0f;
    float gain = 0.0f;
    float edge_width = 1.0f;
    float period = 0.0f;
    float theta = 0.0f;
    float buzz_cap = 0.0f;
    float buzz = 0.0f;
  };
  static constexpr int kCoefficients = int(sizeof(Coefficients) / sizeof(float));

  struct FourCoefficients {
    f4 values[kCoefficients];

    Coefficients at(int frame) const {
      Coefficients c;
      std::array<float, kCoefficients> row;
      const float* first = reinterpret_cast<const float*>(values) + frame;
      for (int i = 0; i < kCoefficients; ++i) row[size_t(i)] = first[4 * i];
      std::memcpy(&c, row.data(), sizeof(c));
      return c;
    }
  };

  static f4 four(const float* x, int count) {
    if (count == 4) return f4::load(x);
    return f4(x[0], x[std::min(1, count - 1)], x[count - 1], x[count - 1]);
  }

  void settle() {
    if (fresh_) {
      memory_ = now_.memory;
      gain_ = now_.gain;
      coefficient_ = now_.coefficient;
      edge_width_ = now_.edge_width;
      const bool buzz_on = now_.buzz > 0.0f && now_.buzz_cap > 0.0f;
      buzz_on_ = buzz_on ? 1.0f : 0.0f;
      buzz_amount_ = buzz_on ? now_.buzz : 0.0f;
      fresh_ = false;
    }
    const float held = loss_state_ * loss_state_;
    const float paid = loss_bank_ > 0.0f ? memory_ * loss_bank_ / (held + loss_bank_) : 0.0f;
    const float memory =
        std::clamp(now_.memory, memory_ * brighten_, memory_ + paid + kLargestMemoryStep);
    float wanted = held;
    if (memory != memory_) {
      wanted = std::min(held * (memory / memory_), held + loss_bank_);
      loss_bank_ = std::max(loss_bank_ + (held - wanted), 0.0f) * kBankKeep;
      memory_ = memory;
    }
    gain_ = std::clamp(now_.gain, gain_ - gain_step_, gain_ + gain_step_);
    edge_width_ =
        std::clamp(now_.edge_width, edge_width_ * edge_step_, edge_width_ / edge_step_);
    coefficient_ =
        std::clamp(now_.coefficient, coefficient_ - turn_step_, coefficient_ + turn_step_);
    complement_ = coefficient_ == now_.coefficient
                      ? now_.complement
                      : std::sqrt((1.0f - coefficient_) * (1.0f + coefficient_));
    const bool buzz_target_on = now_.buzz > 0.0f && now_.buzz_cap > 0.0f;
    if (buzz_target_on) {
      buzz_on_ = std::min(1.0f, buzz_on_ + buzz_on_step_);
      if (buzz_on_ >= 1.0f) {
        buzz_amount_ = std::clamp(now_.buzz, buzz_amount_ - buzz_step_, buzz_amount_ + buzz_step_);
        buzz_depth_ = std::min(buzz_scale_ * buzz_amount_, now_.buzz_cap);
        tau0_ = 1.0f + buzz_depth_;
      } else {
        buzz_amount_ = 0.0f;
        buzz_depth_ = 0.0f;
        tau0_ = buzz_on_ * buzz_on_;
      }
    } else if (now_.buzz_cap > 0.0f && buzz_amount_ > 0.0f) {
      buzz_amount_ = std::max(0.0f, buzz_amount_ - buzz_step_);
      buzz_depth_ = std::min(buzz_scale_ * buzz_amount_, now_.buzz_cap);
      tau0_ = 1.0f + buzz_depth_;
    } else {
      buzz_amount_ = 0.0f;
      buzz_depth_ = 0.0f;
      buzz_on_ = std::max(0.0f, buzz_on_ - buzz_on_step_);
      tau0_ = buzz_on_ * buzz_on_;
    }
    pd_buzz_ = buzz_phase_delay(now_.theta, tau0_);
    const float buzz_on_target = buzz_target_on ? 1.0f : 0.0f;
    const float buzz_amount_target = buzz_target_on ? now_.buzz : 0.0f;
    settled_ = memory_ == now_.memory && gain_ == now_.gain &&
               coefficient_ == now_.coefficient && edge_width_ == now_.edge_width &&
               buzz_on_ == buzz_on_target && buzz_amount_ == buzz_amount_target;

    alignas(16) float roots[4];
    const float share = 1.0f / (1.0f + memory_);
    root(f4(share, memory_ * share, wanted, edge_width_ * (2.0f - edge_width_))).store(roots);
    loss_in_ = roots[0];
    loss_hold_ = roots[1];
    if (wanted != held) loss_state_ = std::copysign(roots[2], loss_state_);
    edge_in_ = roots[3];
    edge_pole_ = 1.0f - edge_width_;
    edge_out_ = edge_in_ / (1.0f + edge_pole_);
  }

  double current_total() const {
    double total = double(now_.total);
    if (memory_ != now_.memory) total += double(now_.memory_lag) * (double(now_.memory) - double(memory_));
    if (pd_buzz_ > 0.0f) total -= double(pd_buzz_);
    return total;
  }

  template <bool Open, BowMode Mode>
  void process_plain(const LaneIo& io) {
    const float pos = io.value(kPosition);
    const double pos_d = double(pos);
    const SplitDelay delay = split_loop_delay(current_total(), pos_d, double(max_delay_));
    [[maybe_unused]] double bow_drive = 0.0;
    [[maybe_unused]] double bow_k = 0.0;
    [[maybe_unused]] double last_bow_speed = last_bow_speed_;
    [[maybe_unused]] double bow_speed_root = bow_speed_root_;
    if constexpr (Mode == BowMode::Steady) {
      const float bf = io.value(kBowForce);
      const float bs = io.value(kBowSpeed);
      if (double(bs) != last_bow_speed) {
        last_bow_speed = double(bs);
        bow_speed_root = std::sqrt(std::fabs(last_bow_speed));
      }
      bow_drive = bow_drive_velocity(last_bow_speed);
      bow_k = bow_stiffness(bf, bow_speed_root, pos_d);
      last_bow_speed_ = last_bow_speed;
      bow_speed_root_ = bow_speed_root;
    }

    const float* in = io.in(kIn);
    [[maybe_unused]] const float* bow_speed = Mode == BowMode::Dynamic ? io.param(kBowSpeed) : nullptr;
    [[maybe_unused]] const float* bow_force = Mode == BowMode::Dynamic ? io.param(kBowForce) : nullptr;
    float* left = io.out(kLeft);
    float* right = io.out(kRight);
    const float loss_in = loss_in_;
    const float loss_hold = loss_hold_;
    const float dc_pole = now_.dc_pole;
    const float dc_radius = now_.dc_radius;
    const float gain = gain_;
    const float edge_in = edge_in_;
    const float edge_pole = edge_pole_;
    const float edge_out = edge_out_;
    const float level_release = level_release_;
    float loss_state = loss_state_;
    float dc_state = dc_state_;
    float in_state = in_state_;
    float out_state = out_state_;
    float level = level_;
    const int frames = io.frames;
    for (int i = 0; i < frames; ++i) {
      const float input = audible(in[i]);
      const float excitation = input - edge_out * in_state;
      in_state = edge_in * input + edge_pole * in_state;
      const auto [a, b] = PassiveDelay::read_pair(segment_a_, delay.a, segment_b_, delay.b);

      const float mixed = loss_in * b + loss_hold * loss_state;
      loss_state = loss_hold * mixed;
      const float loss = loss_in * mixed;

      const float turned = dc_pole * loss - dc_radius * dc_state;
      dc_state = dc_radius * loss + dc_pole * dc_state;
      const float near_end = gain * (loss + turned);

      const float v1 = -near_end;
      const float v2 = Open ? a : -a;
      if constexpr (Mode == BowMode::Steady) {
        const double d = bow_drive - (double(v1) + double(v2));
        const float dv = float(d - dsp::solve_bow_slip(d, bow_k));
        segment_a_.push(excitation + v1 + dv);
        segment_b_.push(excitation + v2 + dv);
      } else if constexpr (Mode == BowMode::Dynamic) {
        const float bf = bow_force[i];
        if (bf > 0.0f) {
          const float bs = bow_speed[i];
          if (double(bs) != last_bow_speed) {
            last_bow_speed = double(bs);
            bow_speed_root = std::sqrt(std::fabs(last_bow_speed));
          }
          const double d = bow_drive_velocity(last_bow_speed) - (double(v1) + double(v2));
          const double k = bow_stiffness(bf, bow_speed_root, pos_d);
          const float dv = float(d - dsp::solve_bow_slip(d, k));
          segment_a_.push(excitation + v1 + dv);
          segment_b_.push(excitation + v2 + dv);
        } else {
          segment_a_.push(excitation + v1);
          segment_b_.push(excitation + v2);
        }
      } else {
        segment_a_.push(excitation + v1);
        segment_b_.push(excitation + v2);
      }

      const float out = -near_end - edge_out * out_state;
      out_state = edge_pole * out_state - edge_in * near_end;
      level = std::max(std::fabs(near_end), level * level_release);
      left[i] = right[i] = out;
    }
    loss_state_ = loss_state;
    dc_state_ = dc_state;
    in_state_ = in_state;
    out_state_ = out_state;
    level_ = level;
    if constexpr (Mode == BowMode::Dynamic) {
      last_bow_speed_ = last_bow_speed;
      bow_speed_root_ = bow_speed_root;
    }
  }

  void process_general(const LaneIo& io, bool open, bool tuned) {
    const float* in = io.in(kIn);
    const float* pitch = io.param(kPitch);
    const float* decay = io.param(kDecay);
    const float* brightness = io.param(kBrightness);
    const float* position = io.param(kPosition);
    const float* dispersion = io.param(kDispersion);
    const float* glide = io.param(kTensionGlide);
    const float* buzz = io.param(kBuzz);
    const float* bow_speed = io.param(kBowSpeed);
    const float* bow_force = io.param(kBowForce);
    float* left = io.out(kLeft);
    float* right = io.out(kRight);
    bool have_delay = false;
    double cached_total = 0.0;
    double cached_pos = 0.0;
    SplitDelay cached_delay{};
    for (int start = 0; start < io.frames; start += 4) {
      const int count = std::min(4, io.frames - start);
      if (!tuned)
        tune(four(pitch + start, count), four(decay + start, count),
             four(brightness + start, count), four(dispersion + start, count),
             four(buzz + start, count), open);
      for (int k = 0; k < count; ++k) {
        if (!tuned) {
          now_ = next_.at(k);
          settled_ = false;
        }
        if (!settled_) settle();
        const int i = start + k;
        double total = current_total();
        const float g = glide[i];
        if (g != 0.0f || sharp_ > 0.0) {
          sharp_ += sharp_attack_ * (double(g) * double(glide_cents(level_)) - sharp_);
          if (sharp_ > 0.0) total *= shorten_by_cents(sharp_);
        }
        const double pos = double(position[i]);
        if (!have_delay || total != cached_total || pos != cached_pos) {
          have_delay = true;
          cached_total = total;
          cached_pos = pos;
          cached_delay = split_loop_delay(total, pos, double(max_delay_));
        }
        left[i] = right[i] = tick(audible(in[i]), cached_delay, open, position[i], bow_speed[i], bow_force[i]);
      }
    }
  }

  float tick(float input, SplitDelay delay, bool open, float position, float bow_speed, float bow_force) {
    const auto [a, b] = PassiveDelay::read_pair(segment_a_, delay.a, segment_b_, delay.b);

    float far_end = a;
    if (complement_ != 0.0f || coefficient_ != -1.0f || dispersion_left_ > 0) {
      const float ring = now_.ring_keep * dispersion_.read(now_.ring_delay);
      const float into = complement_ * a + coefficient_ * ring;
      dispersion_.push(into);
      far_end = complement_ * ring - coefficient_ * a;
      if (complement_ != 0.0f || coefficient_ != -1.0f || into != 0.0f || ring != 0.0f) {
        dispersion_left_ = int(dispersion_.bytes() / sizeof(float));
      } else {
        --dispersion_left_;
      }
    }

    if (buzz_on_ >= 1.0f) {
      far_end = buzz_.tick(far_end, buzz_depth_);
    } else if (buzz_on_ > 0.0f) {
      far_end = buzz_.tick_linear(far_end, buzz_on_);
    } else if (buzz_.active()) {
      buzz_.decay_idle();
    }

    const float mixed = loss_in_ * b + loss_hold_ * loss_state_;
    loss_state_ = loss_hold_ * mixed;
    const float loss = loss_in_ * mixed;

    const float turned = now_.dc_pole * loss - now_.dc_radius * dc_state_;
    dc_state_ = now_.dc_radius * loss + now_.dc_pole * dc_state_;
    const float near_end = gain_ * (loss + turned);

    const float excitation = input - edge_out_ * in_state_;
    in_state_ = edge_in_ * input + edge_pole_ * in_state_;
    const float v1 = -near_end;
    const float v2 = open ? far_end : -far_end;
    if (bow_force > 0.0f) {
      if (double(bow_speed) != last_bow_speed_) {
        last_bow_speed_ = double(bow_speed);
        bow_speed_root_ = std::sqrt(std::fabs(last_bow_speed_));
      }
      const double d = bow_drive_velocity(last_bow_speed_) - (double(v1) + double(v2));
      const double k = bow_stiffness(bow_force, bow_speed_root_, double(position));
      const float dv = float(d - dsp::solve_bow_slip(d, k));
      segment_a_.push(excitation + v1 + dv);
      segment_b_.push(excitation + v2 + dv);
    } else {
      segment_a_.push(excitation + v1);
      segment_b_.push(excitation + v2);
    }

    const float out = -near_end - edge_out_ * out_state_;
    out_state_ = edge_pole_ * out_state_ - edge_in_ * near_end;
    level_ = std::max(std::fabs(near_end), level_ * level_release_);
    return out;
  }

  void tune(f4 pitch, f4 decay, f4 brightness, f4 dispersion, f4 buzz, bool open) {
    constexpr float pi = 3.14159265358979323846f;
    const f4 zero(0.0f), one(1.0f), two(2.0f);
    const f4 f0 = math::note_to_freq(pitch);
    const StringTuning loop = tune_string(sample_rate_, f0, brightness, open);
    const f4 room = loop.loop_delay - two;
    DispersionTuning ring;
    if (any(dispersion > zero))
      ring = tune_dispersion(loop.theta, min(loop.trip, f4(sample_rate_ / 20.0f)), dispersion,
                             room - two);
    const f4 closing = max(zero, one - f4(5.0f) * ring.complement * ring.complement);
    const f4 buzz_space = max(zero, room - ring.phase_delay - one);
    const f4 buzz_cap = min(min(f4(0.25f) * buzz_space, f4(0.12f) * loop.trip),
                            max(zero, buzz_space - two));

    f4 gain = loop_gain(loop, sample_rate_, decay,
                        loop.trip + ring.group_delay - ring.phase_delay);
    if (open) gain = select(room < two, min(gain, f4(0.45f)), gain);

    const f4 memory = loop.p / loop.one_minus_p;
    const f4 edge_width = min(one, f0 * f4(2.0f * pi * (open ? 1.0f : 0.5f) / sample_rate_));

    next_ = {{room - ring.phase_delay, ring.delay - one,
              f4(kRingKeep) - f4(0.002f) * closing * closing, ring.coefficient, ring.complement,
              memory, loop.pd_loss / memory, loop.dc_pole, loop.dc_radius,
              f4(0.5f) * min(gain / loop.dc_magnitude, f4(kLargestGain)),
              edge_width, f4(sample_rate_) / f0, loop.theta, buzz_cap, buzz}};
  }

  PassiveDelay segment_a_;
  PassiveDelay segment_b_;
  PassiveDelay dispersion_;
  BuzzAllPass buzz_;
  float sample_rate_ = 48000.0f;
  float max_delay_ = 0.0f;
  float max_dispersion_ = 0.0f;
  float level_release_ = 0.0f;
  double sharp_attack_ = 0.0;
  float turn_step_ = 0.0f;
  float gain_step_ = 0.0f;
  float brighten_ = 0.0f;
  float edge_step_ = 0.0f;
  float buzz_step_ = 0.0f;
  float buzz_on_step_ = 0.0f;
  float buzz_scale_ = 2.0f;

  Coefficients now_;
  FourCoefficients next_;

  float loss_state_ = 0.0f;
  float loss_bank_ = 0.0f;
  float dc_state_ = 0.0f;
  float in_state_ = 0.0f;
  float out_state_ = 0.0f;
  float level_ = 0.0f;
  double sharp_ = 0.0;

  float memory_ = 0.0f;
  float gain_ = 0.0f;
  float coefficient_ = -1.0f;
  float complement_ = 0.0f;
  float edge_width_ = 1.0f;
  float loss_in_ = 1.0f;
  float loss_hold_ = 0.0f;
  float edge_in_ = 1.0f;
  float edge_pole_ = 0.0f;
  float edge_out_ = 1.0f;
  float buzz_on_ = 0.0f;
  float buzz_amount_ = 0.0f;
  float buzz_depth_ = 0.0f;
  float tau0_ = 0.0f;
  float pd_buzz_ = 0.0f;
  double last_bow_speed_ = 0.0;
  double bow_speed_root_ = 0.0;
  int dispersion_left_ = 0;
  bool settled_ = false;
  bool fresh_ = true;
};

}
