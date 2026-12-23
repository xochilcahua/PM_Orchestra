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

#include <pmo/math.h>
#include <pmo/module.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>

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
  t.theta = f0 * f4(2.0f * pi / sample_rate);
  t.trip = f4(sample_rate * (open ? 0.5f : 1.0f)) / f0;

  const f4 cutoff = brightness * f0;
  const f4 limit = f4(0.48f * sample_rate);
  const f4 u = math::detail::sin_poly(min(cutoff, limit) * f4(pi / sample_rate));
  const f4 wide = f4(2.0f) * u * (root(f4(1.0f) + u * u) - u);
  const f4 over = min(limit / cutoff, f4(1.0f));
  t.p = (f4(1.0f) - wide) * over * over;
  t.one_minus_p = select(cutoff > limit, f4(1.0f) - t.p, wide);

  const f4 half_sine = math::detail::sin_poly(f4(0.5f) * t.theta);
  const f4 half_cosine = root(f4(1.0f) - half_sine * half_sine);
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
  if (any(~full)) {
    const f4 delta = f4(0.5f) * theta * (delay - phase);
    const f4 scale = one / math::sin(psi - delta);
    coefficient = select(full, coefficient, -math::sin(delta) * scale);
    complement = select(full, complement, root(max(zero, sine * math::sin(theta * phase))) * scale);
  }
  const f4 group = delay * complement * complement /
                   (one + coefficient * (coefficient - two * cosine));
  return {select(off, -one, coefficient), select(off, zero, complement), delay,
          select(off, zero, phase), select(off, zero, group)};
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

struct StringInfo {
  enum In { kIn };
  enum Param { kPitch, kDecay, kBrightness, kPosition, kEnds, kDispersion, kTensionGlide };
  enum Out { kLeft, kRight };
  static constexpr PortInfo inlets[] = {{"in", "In"}};
  static constexpr PortInfo outlets[] = {{"left", "Left"}, {"right", "Right"}};
  static constexpr const char* ends_options[] = {"Fixed", "Open"};
  static constexpr ParamInfo params[] = {
      {"pitch", "Pitch", 0.0f, 127.0f, 69.0f, Unit::Semitones, {}, Taper::Fine},
      {"decay", "Decay", 0.01f, 60.0f, 2.0f, Unit::Seconds, {}, Taper::Fine},
      {"brightness", "Brightness", 1.0f, 100.0f, 8.0f},
      {"position", "Position", 0.02f, 0.5f, 0.25f},
      {"ends", "Ends", 0.0f, 1.0f, 0.0f, Unit::Choice, ends_options},
      {"dispersion", "Dispersion", 0.0f, 1.0f, 0.0f},
      {"tension_glide", "Tension Glide", 0.0f, 1.0f, 0.0f}};
};

class String : public StringInfo {
 public:
  static constexpr ModuleInfo info = {"string", "String", inlets, outlets, params, "Physical modeling", "Resonator: scalar string with loss, Dispersion, Contact Position and Tension Glide."};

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
    reset();
  }

  void reset() {
    segment_a_.reset();
    segment_b_.reset();
    dispersion_.reset();
    loss_state_ = 0.0f;
    loss_bank_ = 0.0f;
    dc_state_ = 0.0f;
    in_state_ = 0.0f;
    out_state_ = 0.0f;
    level_ = 0.0f;
    sharp_ = 0.0f;
    settled_ = false;
    fresh_ = true;
  }

  void process(const LaneIo& io) {
    const bool open = int(io.value(kEnds)) != 0;
    const bool tuned = io.steady(kPitch) && io.steady(kDecay) && io.steady(kBrightness) &&
                       io.steady(kDispersion) && io.steady(kEnds);
    const float* in = io.in(kIn);
    const float* pitch = io.param(kPitch);
    const float* decay = io.param(kDecay);
    const float* brightness = io.param(kBrightness);
    const float* position = io.param(kPosition);
    const float* dispersion = io.param(kDispersion);
    const float* glide = io.param(kTensionGlide);
    float* left = io.out(kLeft);
    float* right = io.out(kRight);
    for (int start = 0; start < io.frames; start += 4) {
      const int count = std::min(4, io.frames - start);
      if (!tuned)
        tune(four(pitch + start, count), four(decay + start, count),
             four(brightness + start, count), four(dispersion + start, count), open);
      for (int k = 0; k < count; ++k) {
        if (!tuned) {
          now_ = next_.at(k);
          settled_ = false;
        }
        if (!settled_) settle();
        const int i = start + k;
        double total = double(now_.total);
        if (memory_ != now_.memory) total += double(now_.memory_lag) * (double(now_.memory) - double(memory_));
        sharp_ += sharp_attack_ * (double(glide[i]) * double(glide_cents(level_)) - sharp_);
        if (sharp_ > 0.0) total *= shorten_by_cents(sharp_);
        left[i] = right[i] = tick(audible(in[i]), split_loop_delay(total, double(position[i]), double(max_delay_)), open);
      }
    }
  }

  int max_silent_frames() const {
    const float stored = segment_a_.delay() + segment_b_.delay() + dispersion_.delay();
    return int(std::ceil(std::max(now_.period, stored)));
  }

  double stored_energy() const {
    return segment_a_.stored_energy() + segment_b_.stored_energy() + dispersion_.stored_energy() +
           double(loss_state_) * double(loss_state_) + double(loss_bank_) + 0.5 * double(dc_state_) * double(dc_state_);
  }

  size_t delay_buffer_bytes() const { return segment_a_.bytes() + segment_b_.bytes(); }

 private:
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
    settled_ = memory_ == now_.memory && gain_ == now_.gain &&
               coefficient_ == now_.coefficient && edge_width_ == now_.edge_width;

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

  float tick(float input, SplitDelay delay, bool open) {
    const float a = segment_a_.read(delay.a);
    const float b = segment_b_.read(delay.b);

    const float ring = now_.ring_keep * dispersion_.read(now_.ring_delay);
    dispersion_.push(complement_ * a + coefficient_ * ring);
    const float far_end = complement_ * ring - coefficient_ * a;

    const float mixed = loss_in_ * b + loss_hold_ * loss_state_;
    loss_state_ = loss_hold_ * mixed;
    const float loss = loss_in_ * mixed;

    const float turned = now_.dc_pole * loss - now_.dc_radius * dc_state_;
    dc_state_ = now_.dc_radius * loss + now_.dc_pole * dc_state_;
    const float near_end = gain_ * (loss + turned);

    const float excitation = input - edge_out_ * in_state_;
    in_state_ = edge_in_ * input + edge_pole_ * in_state_;
    segment_a_.push(excitation - near_end);
    segment_b_.push(excitation + (open ? far_end : -far_end));

    const float out = -near_end - edge_out_ * out_state_;
    out_state_ = edge_pole_ * out_state_ - edge_in_ * near_end;
    level_ = std::max(std::fabs(near_end), level_ * level_release_);
    return out;
  }

  void tune(f4 pitch, f4 decay, f4 brightness, f4 dispersion, bool open) {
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

    f4 gain = loop_gain(loop, sample_rate_, decay,
                        loop.trip + ring.group_delay - ring.phase_delay);
    if (open) gain = select(room < two, min(gain, f4(0.45f)), gain);

    const f4 memory = loop.p / loop.one_minus_p;
    const f4 edge_width = min(one, f0 * f4(2.0f * pi * (open ? 1.0f : 0.5f) / sample_rate_));

    next_ = {{room - ring.phase_delay, ring.delay - one,
              f4(kRingKeep) - f4(0.002f) * closing * closing, ring.coefficient, ring.complement,
              memory, loop.pd_loss / memory, loop.dc_pole, loop.dc_radius,
              f4(0.5f) * min(gain / loop.dc_magnitude, f4(kLargestGain)),
              edge_width, f4(sample_rate_) / f0}};
  }

  PassiveDelay segment_a_;
  PassiveDelay segment_b_;
  PassiveDelay dispersion_;
  float sample_rate_ = 48000.0f;
  float max_delay_ = 0.0f;
  float max_dispersion_ = 0.0f;
  float level_release_ = 0.0f;
  double sharp_attack_ = 0.0;
  float turn_step_ = 0.0f;
  float gain_step_ = 0.0f;
  float brighten_ = 0.0f;
  float edge_step_ = 0.0f;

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
  bool settled_ = false;
  bool fresh_ = true;
};

}
