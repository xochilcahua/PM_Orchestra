// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/math.h>
#include <pmo/module.h>

#include <nlohmann/json.hpp>

#include <cmath>
#include <limits>
#include <memory>
#include <stdexcept>

namespace t13 {
using namespace pmo;
constexpr std::span<const PortInfo> kNoPorts{};
constexpr std::span<const ParamInfo> kNoParams{};
constexpr PortInfo kIn[] = {{"in", "In"}};
constexpr PortInfo kOut[] = {{"out", "Out"}};

struct Const {
  static constexpr ParamInfo params[] = {{"value", "Value", -1000.0f, 1000.0f, 0.0f}};
  static constexpr ModuleInfo info = {"t13_const", "Const", kNoPorts, kOut, params};
  void prepare(const Setup&) {}
  void reset() {}
  void process(const LaneIo& io) {
    for (int i = 0; i < io.frames; ++i) io.out(0)[i] = io.param(0)[i];
  }
};
PMO_MODULE(Const);

struct Gain {
  static constexpr ParamInfo params[] = {{"gain", "Gain", -1000.0f, 1000.0f, 1.0f}};
  static constexpr ModuleInfo info = {"t13_gain", "Gain", kIn, kOut, params};
  void prepare(const Setup&) {}
  void reset() {}
  void process(const LaneIo& io) {
    for (int i = 0; i < io.frames; ++i) io.out(0)[i] = io.in(0)[i] * io.param(0)[i];
  }
};
PMO_MODULE(Gain);

struct SimdSum {
  static constexpr PortInfo inlets[] = {{"a", "A"}, {"b", "B"}};
  static constexpr ParamInfo params[] = {{"k", "K", -10.0f, 10.0f, 1.0f}};
  static constexpr ModuleInfo info = {"t13_simd_sum", "SIMD Sum", inlets, kOut, params};
  void prepare(const Setup&) {}
  void reset(m4) {}
  void process(const GroupIo& io) {
    f4* volatile out = io.out(0);
    for (int i = 0; i < io.frames; ++i) out[i] = f4(0.0f);
    for (int i = 0; i < io.frames; ++i) out[i] = io.in(0)[i] + io.param(0)[i] * io.in(1)[i];
  }
};
PMO_MODULE(SimdSum);

struct Sine {
  static constexpr ParamInfo params[] = {{"note", "Note", 0.0f, 150.0f, 69.0f, Unit::Semitones},
                                         {"amp", "Amp", 0.0f, 100.0f, 0.5f}};
  static constexpr ModuleInfo info = {"t13_sine", "Sine", kNoPorts, kOut, params};
  void prepare(const Setup& s) { rate_ = double(s.sample_rate); }
  void reset() { phase_ = 0.0; }
  void process(const LaneIo& io) {
    for (int i = 0; i < io.frames; ++i) {
      io.out(0)[i] = float(double(io.param(1)[i]) * std::sin(6.283185307179586 * phase_));
      phase_ += 440.0 * std::exp2((double(io.param(0)[i]) - 69.0) / 12.0) / rate_;
      phase_ -= std::floor(phase_);
    }
  }
  double rate_ = 48000.0, phase_ = 0.0;
};
PMO_MODULE(Sine);

struct Impulse {
  static constexpr ParamInfo params[] = {{"at", "At", 0.0f, 1e6f, 0.0f}, {"level", "Level", -1000.0f, 1000.0f, 1.0f}};
  static constexpr ModuleInfo info = {"t13_impulse", "Impulse", kNoPorts, kOut, params};
  void prepare(const Setup&) {}
  void reset() { n_ = 0; }
  void process(const LaneIo& io) {
    for (int i = 0; i < io.frames; ++i, ++n_) io.out(0)[i] = n_ == long(io.param(0)[i]) ? io.param(1)[i] : 0.0f;
  }
  long n_ = 0;
};
PMO_MODULE(Impulse);

struct Pulse {
  static constexpr ParamInfo params[] = {{"center", "Center", 0.0f, 1e6f, 1000.0f}};
  static constexpr ModuleInfo info = {"t13_pulse", "Pulse", kNoPorts, kOut, params};
  void prepare(const Setup& s) { rate_ = double(s.sample_rate); }
  void reset() { n_ = 0; }
  void process(const LaneIo& io) {
    for (int i = 0; i < io.frames; ++i, ++n_) {
      const double t = (double(n_) - double(io.param(0)[i])) / (rate_ * 0.0005);
      io.out(0)[i] = float(0.5 * std::exp(-0.5 * t * t));
    }
  }
  double rate_ = 48000.0;
  long n_ = 0;
};
PMO_MODULE(Pulse);

struct Noise {
  static constexpr ParamInfo params[] = {{"level", "Level", 0.0f, 1000.0f, 1.0f}};
  static constexpr ModuleInfo info = {"t13_noise", "Noise", kNoPorts, kOut, params};
  void prepare(const Setup&) {}
  void reset() {}
  void process(const LaneIo& io) {
    for (int i = 0; i < io.frames; ++i) io.out(0)[i] = io.param(0)[i] * (2.0f * io.rng().uniform() - 1.0f);
  }
};
PMO_MODULE(Noise);

struct OnePole {
  static constexpr ParamInfo params[] = {{"coef", "Coefficient", 0.0f, 1.0f, 0.1f}};
  static constexpr ModuleInfo info = {"t13_onepole", "One Pole", kIn, kOut, params};
  void prepare(const Setup&) {}
  void reset() { y_ = 0.0f; }
  void process(const LaneIo& io) {
    for (int i = 0; i < io.frames; ++i) io.out(0)[i] = y_ += io.param(0)[i] * (io.in(0)[i] - y_);
  }
  float y_ = 0.0f;
};
PMO_MODULE(OnePole);

struct Ring {
  static constexpr ParamInfo params[] = {{"note", "Note", 0.0f, 150.0f, 69.0f, Unit::Semitones},
                                         {"t60", "T60", 0.01f, 20.0f, 1.0f, Unit::Seconds}};
  static constexpr ModuleInfo info = {"t13_ring", "Ring", kIn, kOut, params};
  void prepare(const Setup& s) { rate_ = double(s.sample_rate); }
  void reset() { re_ = im_ = 0.0; }
  void process(const LaneIo& io) {
    const double w = 6.283185307179586 * 440.0 * std::exp2((double(io.value(0)) - 69.0) / 12.0) / rate_;
    const double r = std::exp(-6.907755278982137 / (double(io.value(1)) * rate_));
    const double c = r * std::cos(w), s = r * std::sin(w);
    for (int i = 0; i < io.frames; ++i) {
      const double re = c * re_ - s * im_ + double(io.in(0)[i]);
      im_ = s * re_ + c * im_;
      re_ = re;
      io.out(0)[i] = float(im_);
    }
  }
  double rate_ = 48000.0, re_ = 0.0, im_ = 0.0;
};
PMO_MODULE(Ring);

struct Probe {
  enum Param { kValue, kNote, kModel };
  static constexpr const char* options[] = {"A", "B", "C", "D"};
  static constexpr PortInfo inlets[] = {{"left", "Left"}, {"right", "Right", 0}};
  static constexpr PortInfo outlets[] = {{"value", "Value"},       {"value_steady", "Value steady"},
                                         {"note", "Note"},         {"note_steady", "Note steady"},
                                         {"model", "Model"},       {"model_steady", "Model steady"},
                                         {"left", "Left"},         {"right", "Right"},
                                         {"left_on", "Left on"},   {"right_on", "Right on"}};
  static constexpr ParamInfo params[] = {{"value", "Value", -1.0f, 1.0f, 0.25f},
                                         {"note", "Note", 24.0f, 108.0f, 69.0f, Unit::Semitones},
                                         {"model", "Model", 0.0f, 3.0f, 0.0f, Unit::Choice, options}};
  static constexpr ModuleInfo info = {"t13_probe", "Probe", inlets, outlets, params};
  void prepare(const Setup&) {}
  void reset() {}
  void process(const LaneIo& io) {
    for (int i = 0; i < io.frames; ++i) {
      for (int p = 0; p < 3; ++p) {
        io.out(2 * p)[i] = io.param(p)[i];
        io.out(2 * p + 1)[i] = io.steady(p) ? 1.0f : 0.0f;
      }
      for (int n = 0; n < 2; ++n) {
        io.out(6 + n)[i] = io.in(n)[i];
        io.out(8 + n)[i] = io.connected(n) ? 1.0f : 0.0f;
      }
    }
  }
};
PMO_MODULE(Probe);

struct Inject {
  static constexpr const char* options[] = {"NaN", "Inf", "-Inf"};
  static constexpr ParamInfo params[] = {{"at", "At", 0.0f, 1e6f, 0.0f},
                                         {"count", "Count", 0.0f, 1e6f, 1.0f},
                                         {"kind", "Kind", 0.0f, 2.0f, 0.0f, Unit::Choice, options}};
  static constexpr ModuleInfo info = {"t13_inject", "Inject", kIn, kOut, params};
  void prepare(const Setup&) {}
  void reset() { n_ = 0; }
  void process(const LaneIo& io) {
    constexpr float inf = std::numeric_limits<float>::infinity();
    const float bad[] = {std::numeric_limits<float>::quiet_NaN(), inf, -inf};
    const long at = long(io.value(0)), end = at + long(io.value(1));
    for (int i = 0; i < io.frames; ++i, ++n_)
      io.out(0)[i] = n_ >= at && n_ < end ? bad[int(io.value(2))] : io.in(0)[i];
  }
  long n_ = 0;
};
PMO_MODULE(Inject);

struct NonFinite {
  static constexpr ModuleInfo info = {"t13_nonfinite", "Non-finite", kIn, kOut, kNoParams};
  void prepare(const Setup&) {}
  void reset() {}
  void process(const LaneIo& io) {
    for (int i = 0; i < io.frames; ++i) io.out(0)[i] = std::isfinite(io.in(0)[i]) ? 0.0f : 1.0f;
  }
};
PMO_MODULE(NonFinite);

struct Beat {
  static constexpr PortInfo outlets[] = {{"beat", "Beat"}, {"tempo", "Tempo"}};
  static constexpr ModuleInfo info = {"t13_beat", "Beat", kNoPorts, outlets, kNoParams};
  void prepare(const Setup&) {}
  void reset() {}
  void process(const LaneIo& io) {
    for (int i = 0; i < io.frames; ++i) {
      io.out(0)[i] = float(io.transport().beat);
      io.out(1)[i] = float(io.transport().tempo);
    }
  }
};
PMO_MODULE(Beat);

struct Loaded {
  struct Data { float value, rate; };
  static constexpr PortInfo outlets[] = {{"value", "Value"}, {"load_rate", "Load rate"}, {"rate", "Rate"}, {"frames", "Frames"}};
  static constexpr ModuleInfo info = {"t13_loaded", "Loaded", kNoPorts, outlets, kNoParams};
  static std::shared_ptr<const Data> load(const Json& j, const Setup& s) {
    if (!j.is_number()) throw std::runtime_error("a number is needed");
    return std::make_shared<const Data>(Data{j.get<float>(), s.sample_rate});
  }
  void prepare(const Setup& s) { setup_ = s; }
  void reset() {}
  void process(const LaneIo& io) {
    const Data* d = io.data<Data>();
    for (int i = 0; i < io.frames; ++i) {
      io.out(0)[i] = d ? d->value : -1.0f;
      io.out(1)[i] = d ? d->rate : -1.0f;
      io.out(2)[i] = setup_.sample_rate;
      io.out(3)[i] = float(setup_.max_frames);
    }
  }
  Setup setup_{};
};
PMO_MODULE(Loaded);

struct Flushes {
  static constexpr ModuleInfo info = {"t13_flushes", "Flushes", kNoPorts, kOut, kNoParams};
  void prepare(const Setup&) {}
  void reset() {}
  void process(const LaneIo& io) {
    volatile float small = 1e-30f;
    volatile float product = small * 1e-10f;
    for (int i = 0; i < io.frames; ++i) io.out(0)[i] = product == 0.0f ? 1.0f : 0.0f;
  }
};
PMO_MODULE(Flushes);
}
