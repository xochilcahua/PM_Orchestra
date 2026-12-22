// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/math.h>
#include <pmo/module.h>

#include <limits>

namespace t37 {
using namespace pmo;

struct Ring {
  enum In { kGate, kPitch };
  enum Param { kT60, kFreq };
  enum Out { kOut };
  static constexpr PortInfo inlets[] = {{"gate", "Gate"}, {"pitch", "Pitch"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr ParamInfo params[] = {{"t60", "T60", 0.01f, 60.0f, 10.0f, Unit::Seconds},
                                         {"freq", "Frequency", 0.0f, 24000.0f, 0.0f}};
  static constexpr ModuleInfo info = {"t37_ring", "Ring", inlets, outlets, params};
  void prepare(const Setup& s) { rate_ = double(s.sample_rate); }
  void reset() {
    gate_.reset();
    active_ = false;
    n_ = 0;
    phase_ = 0.0;
    freq_ = 440.0;
  }
  void process(const LaneIo& io) {
    const float* gate = io.in(kGate);
    const float* pitch = io.in(kPitch);
    float* out = io.out(kOut);
    const float t60 = io.value(kT60);
    const float forced = io.value(kFreq);
    for (int i = 0; i < io.frames; ++i) {
      if (gate_.step(gate[i]) == Edge::Rise) {
        active_ = true;
        n_ = 0;
        phase_ = 0.0;
        freq_ = forced > 0.0f ? double(forced) : double(math::note_to_freq(pitch[i]));
      }
      float y = 0.0f;
      if (active_) {
        const float t = float(double(n_) / rate_);
        const float env = 0.5f * math::exp2(-9.965784284662087f * t / t60);
        y = env * math::sin(float(phase_));
        phase_ += 6.283185307179586476925286766559 * freq_ / rate_;
        if (phase_ >= 6.283185307179586476925286766559)
          phase_ -= 6.283185307179586476925286766559;
        ++n_;
      }
      out[i] = y;
    }
  }

 private:
  GateReader gate_;
  double rate_ = 48000.0;
  bool active_ = false;
  long long n_ = 0;
  double phase_ = 0.0;
  double freq_ = 440.0;
};
PMO_MODULE(Ring);

struct Osc {
  enum In { kPitch };
  enum Param { kLevel };
  enum Out { kOut };
  static constexpr PortInfo inlets[] = {{"pitch", "Pitch"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr ParamInfo params[] = {{"level", "Level", 0.0f, 2.0f, 0.5f}};
  static constexpr ModuleInfo info = {"t37_osc", "Osc", inlets, outlets, params};
  void prepare(const Setup& s) { rate_ = double(s.sample_rate); }
  void reset() { phase_ = 0.0f; }
  void process(const LaneIo& io) {
    const float* pitch = io.in(kPitch);
    const float* level = io.param(kLevel);
    float* out = io.out(kOut);
    for (int i = 0; i < io.frames; ++i) {
      out[i] = level[i] * math::sin(6.283185307179586f * phase_);
      phase_ += math::note_to_freq(pitch[i]) / float(rate_);
      phase_ -= math::floor(phase_);
    }
  }

 private:
  double rate_ = 48000.0;
  float phase_ = 0.0f;
};
PMO_MODULE(Osc);

struct Lfo {
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr ModuleInfo info = {"t37_lfo", "Test LFO", {}, outlets, {}};
  void prepare(const Setup&) { reset(); }
  void reset() { calls_ = 0; }
  void process(const LaneIo& io) {
    ++calls_;
    for (int i = 0; i < io.frames; ++i) io.out(0)[i] = float(calls_);
  }

 private:
  long calls_ = 0;
};
PMO_MODULE(Lfo);

struct Nan {
  enum In { kIn, kPitch };
  enum Param { kKey, kAt };
  enum Out { kOut };
  static constexpr PortInfo inlets[] = {{"in", "In"}, {"pitch", "Pitch"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr ParamInfo params[] = {{"key", "Key", 0.0f, 127.0f, 60.0f, Unit::Semitones},
                                         {"at", "At", 0.0f, 60.0f, 0.1f, Unit::Seconds}};
  static constexpr ModuleInfo info = {"t37_nan", "NaN Injector", inlets, outlets, params};
  void prepare(const Setup& s) { rate_ = double(s.sample_rate); }
  void reset() { n_ = 0; }
  void process(const LaneIo& io) {
    const float* in = io.in(kIn);
    const float* pitch = io.in(kPitch);
    float* out = io.out(kOut);
    const float key = io.value(kKey);
    const long long at = static_cast<long long>(double(io.value(kAt)) * rate_);
    for (int i = 0; i < io.frames; ++i, ++n_) {
      float y = in[i];
      if (pitch[i] == key && n_ >= at) y = std::numeric_limits<float>::quiet_NaN();
      out[i] = y;
    }
  }

 private:
  double rate_ = 48000.0;
  long long n_ = 0;
};
PMO_MODULE(Nan);

struct Echo {
  enum In { kGate };
  enum Out { kOut };
  static constexpr PortInfo inlets[] = {{"gate", "Gate"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr ModuleInfo info = {"t37_echo", "Echo", inlets, outlets, {}};
  void prepare(const Setup& s) {
    rate_ = double(s.sample_rate);
    delay_ = int(0.3 * rate_ + 0.5);
    burst_ = int(0.005 * rate_ + 0.5);
  }
  void reset() {
    gate_.reset();
    triggered_ = false;
    n_ = 0;
  }
  int max_silent_frames() const { return delay_; }
  void process(const LaneIo& io) {
    const float* gate = io.in(kGate);
    float* out = io.out(kOut);
    for (int i = 0; i < io.frames; ++i) {
      if (gate_.step(gate[i]) == Edge::Rise) {
        triggered_ = true;
        n_ = 0;
      }
      float y = 0.0f;
      if (triggered_) {
        const int local = int(n_ % delay_);
        if (local < burst_)
          y = 0.5f * math::sin(6.283185307179586f * 2000.0f * float(local) / float(rate_));
        ++n_;
      }
      out[i] = y;
    }
  }

 private:
  GateReader gate_;
  double rate_ = 48000.0;
  int delay_ = 14400;
  int burst_ = 240;
  bool triggered_ = false;
  long long n_ = 0;
};
PMO_MODULE(Echo);

struct Tag {
  enum In { kGate };
  enum Out { kOut };
  static constexpr PortInfo inlets[] = {{"gate", "Gate"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr ModuleInfo info = {"t37_tag", "Lane Tag", inlets, outlets, {}};
  void prepare(const Setup&) { reset(); }
  void reset() {
    have_ = false;
    value_ = 0.0f;
  }
  void process(const LaneIo& io) {
    if (!have_) {
      value_ = 0.25f + 0.5f * io.rng().uniform();
      have_ = true;
    }
    const float* gate = io.in(kGate);
    float* out = io.out(kOut);
    for (int i = 0; i < io.frames; ++i) out[i] = gate[i] > 0.5f ? value_ : 0.0f;
  }

 private:
  bool have_ = false;
  float value_ = 0.0f;
};
PMO_MODULE(Tag);

struct Pan {
  enum In { kPitch };
  enum Param { kSplit };
  enum Out { kOut };
  static constexpr PortInfo inlets[] = {{"pitch", "Pitch"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr ParamInfo params[] = {{"split", "Split", 0.0f, 127.0f, 62.0f, Unit::Semitones}};
  static constexpr ModuleInfo info = {"t37_pan", "Key Pan", inlets, outlets, params};
  void prepare(const Setup&) {}
  void reset() {}
  void process(const LaneIo& io) {
    const float* pitch = io.in(kPitch);
    float* out = io.out(kOut);
    const float split = io.value(kSplit);
    for (int i = 0; i < io.frames; ++i) out[i] = pitch[i] < split ? -1.0f : 1.0f;
  }
};
PMO_MODULE(Pan);

struct NoteInProbe {
  enum In { kIn };
  enum Out { kOut };
  static constexpr PortInfo inlets[] = {{"in", "In"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr ModuleInfo info = {"t37_note_in_probe", "Note In Probe", inlets, outlets, {}};
  void prepare(const Setup&) {}
  void reset(m4) {}
  void process(const GroupIo& io) {
    const f4* in = io.in(kIn);
    f4* out = io.out(kOut);
    for (int i = 0; i < io.frames; ++i) {
      alignas(16) float v[4];
      in[i].store(v);
      out[i] = f4(v[0] + v[1] + v[2] + v[3]);
    }
  }
};
PMO_MODULE(NoteInProbe);

struct SinPhase {
  enum In { kPhase };
  enum Out { kOut };
  static constexpr PortInfo inlets[] = {{"phase", "Phase"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr ModuleInfo info = {"t37_sin_phase", "Sin Phase", inlets, outlets, {}};
  void prepare(const Setup&) {}
  void reset() {}
  void process(const LaneIo& io) {
    const float* phase = io.in(kPhase);
    float* out = io.out(kOut);
    for (int i = 0; i < io.frames; ++i) out[i] = math::sin(phase[i]);
  }
};
PMO_MODULE(SinPhase);

}
