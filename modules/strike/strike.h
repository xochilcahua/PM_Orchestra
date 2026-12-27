// SPDX-License-Identifier: GPL-3.0-or-later
// Ported from eurorack elements/dsp/exciter.h, elements/dsp/exciter.cc and rings/dsp/plucker.h at f4cfa7697095a28d292bff758beb51deb49b5a86 (MIT), with Gate and Velocity Inlets, a Length Parameter for the Pluck gap and Burst, a critically damped two-pole low-pass through pmo::dsp::OnePole, and per-Lane randomness from io.rng(); the original headers follow.
/*
 * Copyright 2014 Emilie Gillet.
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
/*
 * Copyright 2015 Emilie Gillet.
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
#include <pmo/dsp/one_pole.h>
#include <pmo/math.h>
#include <pmo/module.h>

namespace pmo::strike {

inline constexpr float kHardnessMin = 31.3499577f;
inline constexpr float kHardnessMax = 133.252195f;
inline constexpr float kLengthMin = 0.0001f;
inline constexpr float kLengthMax = 0.1f;
inline constexpr float kPlectrumNegative = 0.05f;
inline constexpr float kVelocityFloor = 0.05f;
inline constexpr float kSampleRateRef = 48000.0f;
inline constexpr float kMalletGain = 4.0f;
inline constexpr float kPluckGain = 4.0f;
inline constexpr float kBurstGain = 1.75f;

struct StrikeInfo {
  enum In { kGate, kVelocity };
  enum Model { kMallet, kPluck, kBurst };
  enum Param { kModel, kHardness, kVelocityToHardness, kLength, kLevel };
  enum Out { kOut };
  static constexpr PortInfo inlets[] = {{"gate", "Gate"}, {"velocity", "Velocity", -1, true}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr const char* model_options[] = {"Mallet", "Pluck", "Burst"};
  static constexpr ParamInfo params[] = {
      {"model", "Model", 0.0f, 2.0f, 0.0f, Unit::Choice, model_options},
      {"hardness", "Hardness", kHardnessMin, kHardnessMax, 69.0f, Unit::Semitones, {}},
      {"velocity_to_hardness", "Velocity to Hardness", 0.0f, 4.0f, 0.0f, Unit::Plain},
      {"length", "Length", kLengthMin, kLengthMax, 0.01f, Unit::Seconds, {}, Curve::middle(0.005f)},
      {"level", "Level", 0.0f, 2.0f, 1.0f, Unit::Plain, {}, Curve::middle(0.5f)}};
};

struct StrikeState {
  pmo::GateReader gate;
  pmo::dsp::OnePole<float> lp1;
  pmo::dsp::OnePole<float> lp2;
  float sample_rate = kSampleRateRef;
  float last_note = 0.0f;
  float hit_velocity = 0.0f;
  bool have_coeff = false;
  int pluck_countdown = 0;
  int burst_remaining = 0;
  int max_gap = 0;

  void prepare(float sr) {
    sample_rate = sr > 0.0f ? sr : kSampleRateRef;
    lp1.prepare(sample_rate);
    lp2.prepare(sample_rate);
    reset();
  }

  void reset() {
    gate.reset();
    lp1.reset();
    lp2.reset();
    last_note = 0.0f;
    hit_velocity = 0.0f;
    have_coeff = false;
    pluck_countdown = 0;
    burst_remaining = 0;
    max_gap = 0;
  }
};

struct Strike : StrikeInfo {
  static constexpr ModuleInfo info = {"strike", "Strike", inlets, outlets, params, "Physical modeling", "Exciter: Mallet, Pluck or Burst."};

  void prepare(const pmo::Setup& setup) { state_.prepare(setup.sample_rate); }
  void reset() { state_.reset(); }
  int max_silent_frames() const { return state_.max_gap; }

  void process(const pmo::LaneIo& io) {
    const float fs = state_.sample_rate;
    const float rate_scale = fs / kSampleRateRef;
    const int model = int(io.value(kModel));
    const float model_gain =
        model == kMallet ? kMalletGain : model == kPluck ? kPluckGain : kBurstGain;
    const bool velocity_connected = io.connected(kVelocity);
    const float* gate_in = io.in(kGate);
    const float* velocity_in = io.in(kVelocity);
    const float* hardness_p = io.param(kHardness);
    const float* vth_p = io.param(kVelocityToHardness);
    const float* length_p = io.param(kLength);
    const float* level_p = io.param(kLevel);
    float* out = io.out(kOut);
    for (int i = 0; i < io.frames; ++i) {
      const float vel_in = velocity_connected ? velocity_in[i] : 1.0f;
      const float vel = math::min(math::max(vel_in, 0.0f), 1.0f);
      const float length_s = length_p[i];
      if (model == kPluck) {
        const int gap = int(length_s * fs) + 1;
        if (gap > state_.max_gap) state_.max_gap = gap;
      }
      if (model != kPluck) state_.pluck_countdown = 0;
      if (model != kBurst) state_.burst_remaining = 0;
      const pmo::Edge edge = state_.gate.step(gate_in[i]);
      float excitation = 0.0f;
      if (edge == pmo::Edge::Rise) {
        state_.hit_velocity = vel;
        const float amp = kVelocityFloor + (1.0f - kVelocityFloor) * vel;
        state_.pluck_countdown = 0;
        state_.burst_remaining = 0;
        if (model == kMallet) {
          excitation = amp * rate_scale;
        } else if (model == kPluck) {
          excitation = -amp * kPlectrumNegative * rate_scale;
          const int len = int(length_s * fs + 0.5f);
          state_.pluck_countdown = len > 0 ? len : 1;
        } else {
          const int len = int(length_s * fs + 0.5f);
          state_.burst_remaining = len > 0 ? len : 1;
        }
      } else if (model == kPluck && state_.pluck_countdown > 0) {
        --state_.pluck_countdown;
        if (state_.pluck_countdown == 0) {
          const float hit_amp = kVelocityFloor + (1.0f - kVelocityFloor) * state_.hit_velocity;
          excitation = hit_amp * rate_scale;
        }
      }
      if (model == kBurst && state_.burst_remaining > 0) {
        const float hit_amp = kVelocityFloor + (1.0f - kVelocityFloor) * state_.hit_velocity;
        excitation += io.rng().uniform_signed() * hit_amp;
        --state_.burst_remaining;
      }
      const float note = hardness_p[i] + vel * vth_p[i] * 12.0f;
      if (!state_.have_coeff || note != state_.last_note) {
        const float fc = math::note_to_freq(note);
        state_.lp1.set(pmo::dsp::OnePoleMode::Lowpass, fc);
        state_.lp2.set(pmo::dsp::OnePoleMode::Lowpass, fc);
        state_.last_note = note;
        state_.have_coeff = true;
      }
      float y = state_.lp1.process(excitation);
      y = state_.lp2.process(y);
      out[i] = y * level_p[i] * model_gain;
    }
  }

 private:
  StrikeState state_;
};

}
