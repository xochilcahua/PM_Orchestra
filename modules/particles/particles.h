// SPDX-License-Identifier: GPL-3.0-or-later
// Ported from stk include/Shakers.h and src/Shakers.cpp at 6aacd357d76250bb7da2b1ddf675651828784bbc (MIT-style); the STK licence is in STK_LICENSE beside this file. The original Shakers.h header follows.
/***************************************************/
/*! \class Shakers
    \brief PhISEM and PhOLIES class.

    PhISEM (Physically Informed Stochastic Event Modeling) is an
    algorithmic approach for simulating collisions of multiple
    independent sound producing objects.  This class is a meta-model
    that can simulate a Maraca, Sekere, Cabasa, Bamboo Wind Chimes,
    Water Drops, Tambourine, Sleighbells, and a Guiro.

    PhOLIES (Physically-Oriented Library of Imitated Environmental
    Sounds) is a similar approach for the synthesis of environmental
    sounds.  This class implements simulations of breaking sticks,
    crunchy snow (or not), a wrench, sandpaper, and more.

    Control Change Numbers: 
    - Shake Energy = 2
    - System Decay = 4
    - Number Of Objects = 11
    - Resonance Frequency = 1
    - Shake Energy = 128
    - Instrument Selection = 1071
    - Maraca = 0
    - Cabasa = 1
    - Sekere = 2
    - Tambourine = 3
    - Sleigh Bells = 4
    - Bamboo Chimes = 5
    - Sand Paper = 6
    - Coke Can = 7
    - Sticks = 8
    - Crunch = 9
    - Big Rocks = 10
    - Little Rocks = 11
    - Next Mug = 12
    - Penny + Mug = 13
    - Nickle + Mug = 14
    - Dime + Mug = 15
    - Quarter + Mug = 16
    - Franc + Mug = 17
    - Peso + Mug = 18
    - Guiro = 19
    - Wrench = 20
    - Water Drops = 21
    - Tuned Bamboo Chimes = 22

    by Perry R. Cook with updates by Gary Scavone, 1995--2023.
*/
/***************************************************/
#pragma once
#include <pmo/math.h>
#include <pmo/module.h>

#include <cstdint>
#include <cstring>

namespace pmo::particles {

inline constexpr float kLn1000 = 9.965784284662087f;
inline constexpr float kLog2E = 1.4426950408889634f;
inline constexpr float kTwoPi = 6.283185307179586f;

inline float collision_probability(float density, float sample_rate) {
  const float y = density / sample_rate;
  float p = 0.0f;
  if (y < 0.0625f) {
    p = y * (1.0f +
             y * (-0.5f +
                  y * (1.0f / 6.0f +
                       y * (-1.0f / 24.0f +
                            y * (1.0f / 120.0f + y * (-1.0f / 720.0f))))));
  } else {
    p = 1.0f - math::exp2(-y * kLog2E);
  }
  return math::min(math::max(p, 0.0f), 1.0f);
}

inline float particle_sqrt(float x) {
  if (!(x > 0.0f)) return 0.0f;
  uint32_t bits = 0;
  std::memcpy(&bits, &x, sizeof(bits));
  bits = (bits >> 1) + 0x1FC00000u;
  float r = 0.0f;
  std::memcpy(&r, &bits, sizeof(r));
  r = 0.5f * (r + x / r);
  r = 0.5f * (r + x / r);
  r = 0.5f * (r + x / r);
  r = 0.5f * (r + x / r);
  return r;
}

struct ParticlesState {
  float sample_rate = 48000.0f;
  float energy = 0.0f;
  float grain = 0.0f;
  float random = 0.0f;
  float density = 1000.0f;

  void reset() {
    energy = 0.0f;
    grain = 0.0f;
    random = 0.0f;
    density = 1000.0f;
  }
};

struct ParticlesInfo {
  enum In { kShake };
  enum Param { kDensity, kDecay, kGrain, kGrainDecay, kLevel };
  enum Out { kOut, kRandom };
  static constexpr PortInfo inlets[] = {{"shake", "Shake"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}, {"random", "Random"}};
  static constexpr ParamInfo params[] = {
      {"density", "Density", 1.0f, 40000.0f, 1000.0f, Unit::Plain, {}, Curve::middle(300.0f)},
      {"decay", "Decay", 0.01f, 10.0f, 0.2f, Unit::Seconds, {}, Curve::logarithmic()},
      {"grain", "Grain", 0.0f, 1.0f, 0.5f, Unit::Plain},
      {"grain_decay", "Grain Decay", 0.001f, 0.05f, 0.005f, Unit::Seconds, {}, Curve::logarithmic()},
      {"level", "Level", 0.0f, 2.0f, 1.0f, Unit::Plain, {}, Curve::middle(0.5f)}};
};

struct Particles : ParticlesInfo {
  static constexpr ModuleInfo info = {"particles", "Particles", inlets, outlets, params, "Physical modeling", "Shaker-like random collisions (maracas, cabasa, tambourine...)."};

  void prepare(const pmo::Setup& setup) {
    state_.sample_rate = setup.sample_rate;
    state_.reset();
  }

  void reset() { state_.reset(); }

  void process(const pmo::LaneIo& io) {
    const float* shake = io.in(ParticlesInfo::kShake);
    const float* density_p = io.param(ParticlesInfo::kDensity);
    const float* decay_p = io.param(ParticlesInfo::kDecay);
    const float* grain_p = io.param(ParticlesInfo::kGrain);
    const float* grain_decay_p = io.param(ParticlesInfo::kGrainDecay);
    const float* level_p = io.param(ParticlesInfo::kLevel);
    float* out = io.out(ParticlesInfo::kOut);
    float* random_out = io.out(ParticlesInfo::kRandom);
    const float fs = state_.sample_rate;
    pmo::Rng& rng = io.rng();
    float energy = state_.energy;
    float grain_state = state_.grain;
    float random = state_.random;
    float last_density = state_.density;
    for (int i = 0; i < io.frames; ++i) {
      const float density = density_p[i];
      const float decay = math::exp2(-kLn1000 / (decay_p[i] * fs));
      const float grain_decay = math::exp2(-kLn1000 / (grain_decay_p[i] * fs));
      const float probability = collision_probability(density, fs);
      const float grain_mix = math::min(math::max(grain_p[i], 0.0f), 1.0f);
      const float shake_abs = math::abs(shake[i]);
      energy = math::max(energy * decay, shake_abs);
      grain_state = grain_state * grain_decay;
      const float collision_draw = rng.uniform();
      const float random_draw = rng.uniform_signed();
      const float noise_draw = rng.uniform_signed();
      const bool hit = collision_draw < probability;
      float impulse = 0.0f;
      if (hit) {
        random = random_draw;
        grain_state = grain_state + energy * noise_draw;
        impulse = energy;
      }
      const float norm = 1.0f / particle_sqrt(1.0f + density * grain_decay_p[i]);
      const float mixed = (1.0f - grain_mix) * impulse + grain_mix * grain_state;
      out[i] = mixed * level_p[i] * norm;
      random_out[i] = random;
      last_density = density;
    }
    state_.energy = energy;
    state_.grain = grain_state;
    state_.random = random;
    state_.density = last_density;
  }

  int max_silent_frames() const {
    const float p = collision_probability(state_.density, state_.sample_rate);
    if (!(p > 0.0f)) return 0;
    return int(math::floor(5.0f / p + 0.5f));
  }

 private:
  ParticlesState state_;
};

}
