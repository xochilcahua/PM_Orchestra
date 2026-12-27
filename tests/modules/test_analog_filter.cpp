// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/analyze/measure.h>
#include <pmo/testing/module_rig.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "engine/t13.h"
#include "knob_steps.h"
#include "module_checks.h"
#include "analog_filter/analog_filter.h"

using namespace pmot::module_checks;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;
using pmo::analog_filter::AnalogFilter;
using pmo::analog_filter::AnalogFilterScalar;

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kPeakBound = 4.0;

double note_from_hz(double hz) { return 69.0 + 12.0 * std::log2(hz / 440.0); }
double hz_from_note(double note) { return 440.0 * std::pow(2.0, (note - 69.0) / 12.0); }

enum ModelId { kTransistor = 0, kDiode = 1, kSallenKey = 2 };

LaneSignals noise_lanes(int lanes, int frames, uint64_t seed) {
  LaneSignals s(lanes, std::vector<float>(size_t(frames)));
  for (int l = 0; l < lanes; ++l) {
    pmot::XorShift rng(seed + 7919ull * uint64_t(l + 1));
    for (int i = 0; i < frames; ++i)
      s[l][size_t(i)] = float(int(rng.next() % 2000001u) - 1000000) * 1.0e-6f;
  }
  return s;
}

LaneSignals saw_lanes(int lanes, int frames, double fs, double freq) {
  LaneSignals s(lanes, std::vector<float>(size_t(frames)));
  for (int l = 0; l < lanes; ++l) {
    double phase = 0.13 * l;
    for (int i = 0; i < frames; ++i) {
      phase += freq / fs;
      if (phase >= 1.0) phase -= 1.0;
      s[l][size_t(i)] = float(2.0 * phase - 1.0);
    }
  }
  return s;
}

LaneSignals sine_lanes_amp(int lanes, int frames, double fs, double freq, double amp) {
  LaneSignals s(lanes, std::vector<float>(size_t(frames)));
  for (int l = 0; l < lanes; ++l)
    for (int i = 0; i < frames; ++i)
      s[l][size_t(i)] = float(amp * std::sin(2.0 * kPi * freq * double(i) / fs));
  return s;
}

LaneSignals modulated(int lanes, int frames, double fs, double lo, double hi, double rate,
                      double phase0) {
  LaneSignals s(lanes, std::vector<float>(size_t(frames)));
  const double mid = 0.5 * (lo + hi), half = 0.5 * (hi - lo);
  for (int l = 0; l < lanes; ++l)
    for (int i = 0; i < frames; ++i)
      s[l][size_t(i)] =
          float(mid + half * std::sin(2.0 * kPi * rate * double(i) / fs + phase0 + 0.8 * l));
  return s;
}

template <class M>
RigResult run_af(int model, int lanes, int frames, float fs, int block, const LaneSignals& cutoff,
                 float resonance, float drive, const LaneSignals& input) {
  ModuleRig rig = ModuleRig::of<M>(
      RigConfig{.lanes = lanes, .block = block, .sample_rate = fs, .seed = 37});
  rig.set_inlet(AnalogFilter::kIn, input);
  rig.set_param(AnalogFilter::kModel, const_lanes(lanes, frames, float(model)));
  rig.set_param(AnalogFilter::kCutoff, cutoff);
  rig.set_param(AnalogFilter::kResonance, const_lanes(lanes, frames, resonance));
  rig.set_param(AnalogFilter::kDrive, const_lanes(lanes, frames, drive));
  return rig.run(frames);
}

double rms_of(const std::vector<float>& x, size_t begin) {
  double acc = 0.0;
  size_t n = 0;
  for (size_t i = begin; i < x.size(); ++i) {
    acc += double(x[i]) * double(x[i]);
    ++n;
  }
  return n ? std::sqrt(acc / double(n)) : 0.0;
}

double self_osc_cents(int model, double fc_hz, float fs, float drive, double& rms_out,
                      double max_seconds = 3.0) {
  double seconds = 320.0 / fc_hz;
  seconds = std::min(std::max(seconds, 0.6), max_seconds);
  int frames = int(seconds * fs);
  frames = (frames / 16 + 1) * 16;
  LaneSignals in(1, std::vector<float>(size_t(frames), 0.0f));
  in[0][0] = 1.0f;
  const RigResult r = run_af<AnalogFilter>(model, 1, frames, fs, 16,
                                           const_lanes(1, frames, float(note_from_hz(fc_hz))), 1.0f,
                                           drive, in);
  const std::vector<float>& x = r.outlets[size_t(AnalogFilter::kOut)][0];
  const size_t begin = x.size() / 2;
  rms_out = rms_of(x, begin);
  const std::span<const float> tail(x.data() + begin, x.size() - begin);
  const pmo::analyze::F0Result f0 = pmo::analyze::estimate_f0(tail, double(fs));
  if (!f0.valid || rms_out < 0.02) return 1.0e9;
  return 1200.0 * std::log2(f0.hz / fc_hz);
}

double sine_gain_db(int model, double fc_hz, double probe_hz, float fs, float drive = 0.0f,
                    double amp = 0.05, double resonance = 0.0) {
  const int frames = (int(0.5 * fs) / 16) * 16;
  const LaneSignals in = sine_lanes_amp(1, frames, fs, probe_hz, amp);
  const RigResult r = run_af<AnalogFilter>(
      model, 1, frames, fs, 16, const_lanes(1, frames, float(note_from_hz(fc_hz))),
      float(resonance), drive, in);
  const std::vector<float>& x = r.outlets[size_t(AnalogFilter::kOut)][0];
  const double out_rms = rms_of(x, x.size() / 2);
  const double in_rms = amp / std::sqrt(2.0);
  return 20.0 * std::log10(std::max(out_rms / in_rms, 1.0e-12));
}

double inharmonic_db(int model, float cutoff_note, float resonance, float fs, double f0) {
  const int count = int(fs);
  const int frames = (2 * count + 15) / 16 * 16;
  const RigResult r = run_af<AnalogFilter>(model, 1, frames, fs, 16, const_lanes(1, frames, cutoff_note), resonance, 1.0f,
                                           sine_lanes_amp(1, frames, fs, f0, 0.8));
  const std::vector<float>& out = r.outlets[size_t(AnalogFilter::kOut)][0];
  double total = 0.0;
  for (int i = frames - count; i < frames; ++i) total += double(out[size_t(i)]) * double(out[size_t(i)]);
  double harmonic = 0.0;
  for (int h = 1; h * f0 < 0.5 * double(fs); ++h) {
    double re = 0.0, im = 0.0;
    for (int i = frames - count; i < frames; ++i) {
      const double angle = 2.0 * kPi * double(h) * f0 * double(i) / double(fs);
      re += double(out[size_t(i)]) * std::cos(angle);
      im += double(out[size_t(i)]) * std::sin(angle);
    }
    harmonic += 2.0 * (re * re + im * im) / double(count);
  }
  return 10.0 * std::log10(std::max(total - harmonic, 1e-12) / harmonic);
}

float base_diode_coeff_raw(float fc, float fs) {
  const float scaled = 3.14159265358979f * fc / fs;
  const float u = scaled / (scaled + 1.0f);
  return pmo::math::tan_pi(u * 0.31830988618f);
}

double base_diode_gain_db(double fc_hz, double resonance, double probe_hz, float fs, double amp) {
  const float cutoff_note = float(note_from_hz(fc_hz));
  const float fc = pmo::math::note_to_freq(cutoff_note);
  const float l = pmo::math::log2(fc * 0.00227272727f);
  const float r = fc / fs;
  float kmult = 1.2519478f + 0.1862166f * l - 0.0220798f * l * l + 1.0820054f * r +
                0.7981774f * (440.0f / (440.0f + fc));
  kmult = std::min(std::max(kmult, 1.2f), 2.2f);
  float c = base_diode_coeff_raw(fc, fs) * kmult;
  c = std::min(c, 0.9f);
  const float resmax = 17.0f + 3.0f * (440.0f / (440.0f + fc));
  const float rp = float(resonance) * float(resonance) * float(resonance);
  pmo::analog_filter::DiodeState<float> d;
  d.reset_all();
  d.coeff = c;
  d.hp_coeff = base_diode_coeff_raw(20.0f, fs);
  d.resonance = 0.7f + (resmax - 0.7f) * rp;
  d.drive = d.resonance * 0.5f + 1.0f;
  d.post_multiply = 1.0f + 0.65f * (440.0f / (440.0f + fc));
  const int frames = (int(0.5 * double(fs)) / 16) * 16;
  double acc = 0.0;
  for (int n = 0; n < frames; ++n) {
    const float x = float(amp * std::sin(2.0 * kPi * probe_hz * double(n) / double(fs)));
    const float y = d.step(x);
    if (n >= frames / 2) acc += double(y) * double(y);
  }
  const double out_rms = std::sqrt(acc / double(frames / 2));
  return 20.0 * std::log10(std::max(out_rms / (amp / std::sqrt(2.0)), 1.0e-12));
}

float ref_fast_tanh(float x) {
  const float x2 = x * x;
  const float r = x * (27.0f + x2) / (27.0f + 9.0f * x2);
  if (x > 3.0f) return 1.0f;
  if (x < -3.0f) return -1.0f;
  return r;
}

double daisy_transistor_gain_db(double fc_hz, double resonance, float fs, double probe_hz,
                                double amp) {
  const float cutoff_note = float(note_from_hz(fc_hz));
  const float res = float(std::min(std::max(resonance, 0.0), 1.0));
  float fc = pmo::math::note_to_freq(cutoff_note);
  const float corr_cents = 20.0f * pmo::math::exp2(fc * -0.0007213475f);
  const float tune = pmo::math::exp2(corr_cents * 0.0008333333f);
  const float one_minus_res = 1.0f - res;
  const float res_scale = 1.0f + 0.29f * one_minus_res * one_minus_res;
  fc = fc * tune * res_scale;
  fc = std::min(std::max(fc, 5.0f), fs * 0.425f);
  const float wc = fc * 1.57079632679f / fs;
  const float wc2 = wc * wc;
  const float alpha =
      0.9892f * wc - 0.4324f * wc2 + 0.1381f * wc * wc2 - 0.0202f * wc2 * wc2;
  const float qadjust = 1.006f + 0.0536f * wc - 0.095f * wc2 - 0.05f * wc2 * wc2;
  const float k = 4.0f * std::min(std::max(1.8f * res, 0.0f), 1.8f);
  const float drive_scaled = 1.0f;
  float z0[4] = {};
  float z1[4] = {};
  float oldinput = 0.0f;
  auto lpf = [&](float s, int i) {
    float ft = s * 0.76923077f + 0.23076923f * z0[i] - z1[i];
    ft = ft * alpha + z1[i];
    z1[i] = ft;
    z0[i] = s;
    return ft;
  };
  const int frames = (int(0.5 * double(fs)) / 16) * 16;
  std::vector<float> out(static_cast<size_t>(frames), 0.0f);
  for (int n = 0; n < frames; ++n) {
    const float x = float(amp * std::sin(2.0 * kPi * probe_hz * double(n) / double(fs)));
    const float input = x * drive_scaled;
    float total = 0.0f;
    float interp = 0.0f;
    for (int os = 0; os < 4; ++os) {
      const float in_interp = interp * oldinput + (1.0f - interp) * input;
      float u = in_interp - (z1[3] - 0.5f * in_interp) * k * qadjust;
      u = ref_fast_tanh(u);
      const float s1 = lpf(u, 0);
      const float s2 = lpf(s1, 1);
      const float s3 = lpf(s2, 2);
      const float s4 = lpf(s3, 3);
      total += s4 * 0.25f;
      interp += 0.25f;
    }
    oldinput = input;
    out[size_t(n)] = total;
  }
  const double out_rms = rms_of(out, out.size() / 2);
  const double in_rms = amp / std::sqrt(2.0);
  return 20.0 * std::log10(std::max(out_rms / in_rms, 1.0e-12));
}

struct Lane2SourceInfo {
  static constexpr pmo::PortInfo inlets[] = {{"in", "In"}};
  static constexpr pmo::PortInfo outlets[] = {{"out", "Out"}};
  static constexpr pmo::ModuleInfo info = {"test_lane2_source", "Lane 2 Source", inlets, outlets, {}};
};

struct Lane2Source : Lane2SourceInfo {
  void prepare(const pmo::Setup&) {}
  void reset(pmo::m4) {}
  void process(const pmo::GroupIo& io) {
    const pmo::f4* in = io.in(0);
    pmo::f4* out = io.out(0);
    for (int i = 0; i < io.frames; ++i) out[i] = pmo::f4(0.0f, 0.0f, in[i][2], 0.0f);
  }
};

struct Lane2ProbeInfo {
  static constexpr pmo::PortInfo inlets[] = {{"in", "In"}};
  static constexpr pmo::PortInfo outlets[] = {{"out", "Out"}};
  static constexpr pmo::ModuleInfo info = {"test_lane2_probe", "Lane 2 Probe", inlets, outlets, {}};
};

struct Lane2Probe : Lane2ProbeInfo {
  void prepare(const pmo::Setup&) {}
  void reset(pmo::m4) {}
  void process(const pmo::GroupIo& io) {
    const pmo::f4* in = io.in(0);
    pmo::f4* out = io.out(0);
    for (int i = 0; i < io.frames; ++i) out[i] = pmo::f4(in[i][2], 0.0f, 0.0f, 0.0f);
  }
};

PMO_MODULE(Lane2Source);
PMO_MODULE(Lane2Probe);

template <class M>
std::vector<LaneSignals> run_group_frames(const std::vector<LaneSignals>& inlets,
                                          const std::vector<LaneSignals>& params,
                                          const std::vector<bool>& connected, int frames, int block,
                                          float fs, int start_frame, int reset_frame,
                                          int reset_mask) {
  const auto entry = pmo::entry_of<M>();
  const pmo::ModuleInfo& info = *entry.info;
  constexpr int kLanes = 4;
  const int n_in = int(info.inlets.size());
  const int n_p = int(info.params.size());
  const int n_out = int(info.outlets.size());
  const int total = frames - start_frame;
  std::unique_ptr<pmo::ModuleInstance> inst = entry.make(kLanes);
  inst->prepare(pmo::Setup{fs, block});
  inst->reset(0, pmo::kAllLanes);
  std::vector<LaneSignals> out(size_t(n_out),
                               LaneSignals(kLanes, std::vector<float>(size_t(total), 0.0f)));
  std::vector<std::vector<pmo::f4>> in_buf(size_t(n_in),
                                          std::vector<pmo::f4>(size_t(block), pmo::f4(0.0f)));
  std::vector<std::vector<pmo::f4>> param_buf(size_t(n_p),
                                             std::vector<pmo::f4>(size_t(block), pmo::f4(0.0f)));
  std::vector<std::vector<pmo::f4>> out_buf(size_t(n_out),
                                           std::vector<pmo::f4>(size_t(block), pmo::f4(0.0f)));
  std::vector<const pmo::f4*> in_ptrs(static_cast<size_t>(n_in), nullptr);
  std::vector<const pmo::f4*> param_ptrs(static_cast<size_t>(n_p), nullptr);
  std::vector<pmo::f4*> out_ptrs(static_cast<size_t>(n_out), nullptr);
  std::unique_ptr<bool[]> conn(new bool[size_t(n_in)]);
  for (int i = 0; i < n_in; ++i)
    conn[size_t(i)] = size_t(i) < connected.size() ? connected[size_t(i)] : true;
  std::vector<pmo::LaneBits> steady(size_t(n_p), 0);
  pmo::Rng rngs[kLanes];
  for (int l = 0; l < kLanes; ++l) rngs[l].seed(17, 0, uint32_t(l));
  pmo::Transport transport{120.0, 0.0, true};
  pmo::GroupSignals signals;
  signals.frames = block;
  signals.inlets = in_ptrs.data();
  signals.connected = conn.get();
  signals.params = param_ptrs.data();
  signals.steady = steady.data();
  signals.outlets = out_ptrs.data();
  signals.rngs = rngs;
  signals.transport = &transport;
  signals.data = nullptr;
  pmo::LaneBits fresh = pmo::kAllLanes;
  for (int frame = start_frame; frame < frames; frame += block) {
    if (frame == reset_frame) {
      inst->reset(0, pmo::LaneBits(reset_mask));
      fresh = pmo::LaneBits(fresh | reset_mask);
    }
    for (int p = 0; p < n_p; ++p) {
      pmo::LaneBits st = 0;
      for (int l = 0; l < kLanes; ++l) {
        bool ok = ((fresh >> l) & 1) == 0 && frame > start_frame;
        if (ok) {
          const float ref = params[size_t(p)][size_t(l)][size_t(frame - 1)];
          for (int f = 0; f < block; ++f)
            if (params[size_t(p)][size_t(l)][size_t(frame + f)] != ref) {
              ok = false;
              break;
            }
        }
        if (ok) st = pmo::LaneBits(st | (1u << l));
      }
      steady[size_t(p)] = st;
      for (int f = 0; f < block; ++f) {
        float v[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        for (int l = 0; l < kLanes; ++l) v[l] = params[size_t(p)][size_t(l)][size_t(frame + f)];
        param_buf[size_t(p)][size_t(f)] = pmo::f4(v[0], v[1], v[2], v[3]);
      }
      param_ptrs[size_t(p)] = param_buf[size_t(p)].data();
    }
    for (int k = 0; k < n_in; ++k) {
      for (int f = 0; f < block; ++f) {
        float v[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        for (int l = 0; l < kLanes; ++l) v[l] = inlets[size_t(k)][size_t(l)][size_t(frame + f)];
        in_buf[size_t(k)][size_t(f)] = pmo::f4(v[0], v[1], v[2], v[3]);
      }
      in_ptrs[size_t(k)] = in_buf[size_t(k)].data();
    }
    for (int o = 0; o < n_out; ++o) {
      for (int f = 0; f < block; ++f) out_buf[size_t(o)][size_t(f)] = pmo::f4(0.0f);
      out_ptrs[size_t(o)] = out_buf[size_t(o)].data();
    }
    transport.beat = double(frame) * transport.tempo / (60.0 * double(fs));
    signals.frames = block;
    inst->process(0, pmo::kAllLanes, signals);
    for (int o = 0; o < n_out; ++o)
      for (int f = 0; f < block; ++f)
        for (int l = 0; l < kLanes; ++l)
          out[size_t(o)][size_t(l)][size_t(frame - start_frame + f)] =
              out_buf[size_t(o)][size_t(f)][l];
    fresh = 0;
  }
  return out;
}

void require_same_range(const std::vector<float>& a, int a0, const std::vector<float>& b, int b0,
                        int count) {
  REQUIRE(a.size() >= size_t(a0 + count));
  REQUIRE(b.size() >= size_t(b0 + count));
  for (int i = 0; i < count; ++i) {
    CAPTURE(a0);
    CAPTURE(b0);
    CAPTURE(i);
    REQUIRE(pmot::same(a[size_t(a0 + i)], b[size_t(b0 + i)]));
  }
}

template <class M>
void check_group_reset_all_masks(const std::vector<LaneSignals>& inlets,
                                const std::vector<LaneSignals>& params,
                                const std::vector<bool>& connected, int frames, int block,
                                int reset_frame, float fs) {
  const int masks[] = {1, 2, 4, 8, 3, 5, 9, 6, 10, 12};
  const auto plain =
      run_group_frames<M>(inlets, params, connected, frames, block, fs, 0, -1, 0);
  const auto fresh =
      run_group_frames<M>(inlets, params, connected, frames, block, fs, reset_frame, -1, 0);
  for (int mask : masks) {
    CAPTURE(mask);
    const auto reset =
        run_group_frames<M>(inlets, params, connected, frames, block, fs, 0, reset_frame, mask);
    for (size_t o = 0; o < reset.size(); ++o) {
      CAPTURE(o);
      for (int l = 0; l < 4; ++l) {
        CAPTURE(l);
        if ((mask >> l) & 1)
          require_same_range(reset[o][size_t(l)], reset_frame, fresh[o][size_t(l)], 0,
                             frames - reset_frame);
        else
          require_same_range(reset[o][size_t(l)], 0, plain[o][size_t(l)], 0, frames);
      }
    }
  }
}

}

namespace pmo::analog_filter {
PMO_MODULE(AnalogFilter);
}

TEST_CASE("analog_filter: ports and Parameters match the ticket") {
  REQUIRE(AnalogFilter::info.inlets.size() == 1);
  CHECK(std::string(AnalogFilter::info.inlets[0].id) == "in");
  REQUIRE(AnalogFilter::info.outlets.size() == 1);
  CHECK(std::string(AnalogFilter::info.outlets[0].id) == "out");
  const auto& params = AnalogFilter::info.params;
  const auto& model = params[size_t(AnalogFilter::kModel)];
  CHECK(std::string(model.id) == "model");
  CHECK(std::string(model.label) == "Model");
  CHECK(model.unit == pmo::Unit::Choice);
  CHECK(model.max == 2.0f);
  REQUIRE(model.options.size() == 3);
  CHECK(std::string(model.options[0]) == "Transistor");
  CHECK(std::string(model.options[1]) == "Diode");
  CHECK(std::string(model.options[2]) == "Sallen-Key");
  const auto& cutoff = params[size_t(AnalogFilter::kCutoff)];
  CHECK(cutoff.unit == pmo::Unit::Semitones);
  CHECK(cutoff.curve == pmo::Curve::linear());
  CHECK(cutoff.min == 0.0f);
  CHECK(cutoff.max == 135.0f);
  const auto& res = params[size_t(AnalogFilter::kResonance)];
  CHECK(res.min == 0.0f);
  CHECK(res.max == 1.0f);
  const auto& drive = params[size_t(AnalogFilter::kDrive)];
  CHECK(drive.min == 0.0f);
  CHECK(drive.max == 1.0f);
}

TEST_CASE("analog_filter: self-oscillation pitch within 10 cents at maximum Resonance") {
  for (int model = 0; model < 3; ++model) {
    for (float fs : {48000.0f, 96000.0f}) {
      for (double fc : {110.0, 440.0, 1000.0, 3000.0}) {
        double rms = 0.0;
        const double cents = self_osc_cents(model, fc, fs, 0.0f, rms);
        CAPTURE(model);
        CAPTURE(fs);
        CAPTURE(fc);
        CAPTURE(rms);
        CAPTURE(cents);
        CHECK(rms >= 0.02);
        CHECK_MESSAGE(std::fabs(cents) <= 10.0,
                      "model=" << model << " fs=" << fs << " fc=" << fc << " cents=" << cents);
      }
    }
  }
}

TEST_CASE("analog_filter: self-oscillation pitch tracks Cutoff across the range at 44.1, 48 and 96 kHz") {
  for (int model = 0; model < 3; ++model) {
    for (float fs : {44100.0f, 48000.0f, 96000.0f}) {
      for (double note : {41.0, 48.0, 57.0, 69.0, 81.0, 93.0, 102.0, 108.0}) {
        double rms = 0.0;
        const double cents = self_osc_cents(model, hz_from_note(note), fs, 0.0f, rms);
        CAPTURE(model);
        CAPTURE(fs);
        CAPTURE(note);
        CAPTURE(rms);
        CAPTURE(cents);
        CHECK(rms >= 0.02);
        CHECK(std::fabs(cents) <= 10.0);
      }
    }
  }
}

double resonant_gain_db(int model, float resonance) {
  double top = -1e9;
  for (double ratio : {0.8, 0.9, 1.0, 1.1})
    top = std::max(top, sine_gain_db(model, 1000.0, 1000.0 * ratio, 48000.0f, 0.0f, 0.0001, double(resonance)));
  return top;
}

double ringing_db(int model, double note, float resonance, float fs, double& cents) {
  const int frames = int(fs) * 2 / 64 * 64;
  LaneSignals in(1, std::vector<float>(size_t(frames), 0.0f));
  in[0][0] = 1.0f;
  const RigResult r =
      run_af<AnalogFilter>(model, 1, frames, fs, 16, const_lanes(1, frames, float(note)), resonance, 0.0f, in);
  const std::vector<float>& x = r.outlets[size_t(AnalogFilter::kOut)][0];
  const size_t begin = x.size() / 2;
  const pmo::analyze::F0Result f0 =
      pmo::analyze::estimate_f0(std::span<const float>(x.data() + begin, x.size() - begin), double(fs));
  cents = f0.valid ? 1200.0 * std::log2(f0.hz / hz_from_note(note)) : 1e9;
  return 20.0 * std::log10(rms_of(x, begin) + 1e-12);
}

TEST_CASE("analog_filter: Transistor and Sallen-Key Resonance rises over the whole knob") {
  for (int model : {0, 2}) {
    CAPTURE(model);
    double before = resonant_gain_db(model, 0.0f);
    const int ringing_from = model == 0 ? 7 : 9;
    for (int step = 1; step < ringing_from; ++step) {
      const double now = resonant_gain_db(model, float(step) / 10.0f);
      CAPTURE(step);
      CHECK(now > before + 0.7);
      before = now;
    }
    CHECK(before > resonant_gain_db(model, 0.0f) + 12.0);
    double cents = 0.0;
    double ringing = -60.0;
    for (int step = model == 0 ? 8 : 9; step <= 10; ++step) {
      const double now = ringing_db(model, 69.0, float(step) / 10.0f, 48000.0f, cents);
      CAPTURE(step);
      CHECK(now > ringing + 0.7);
      ringing = now;
    }
  }
}

TEST_CASE("analog_filter: Transistor is in tune at every Resonance that sounds by itself") {
  for (float fs : {44100.0f, 48000.0f, 96000.0f})
    for (double note : {45.0, 69.0, 93.0, 108.0})
      for (float resonance : {0.72f, 0.8f, 0.9f, 1.0f}) {
        double cents = 0.0;
        const double level = ringing_db(0, note, resonance, fs, cents);
        CAPTURE(fs);
        CAPTURE(note);
        CAPTURE(resonance);
        CHECK(level > -30.0);
        CHECK(std::fabs(cents) <= 10.0);
      }
}

TEST_CASE("analog_filter: every tenth of Diode Drive changes the sound at an even level") {
  constexpr int kFrames = 36000;
  for (double amp : {0.1, 0.4})
    for (float cutoff : {60.0f, 84.0f, 108.0f})
      for (float resonance : {0.0f, 0.5f}) {
        LaneSignals in = saw_lanes(1, kFrames, 48000.0f, 82.4);
        for (float& v : in[0]) v *= float(amp);
        std::vector<double> before;
        double level_before = 0.0;
        for (int step = 0; step <= 10; ++step) {
          const RigResult r = run_af<AnalogFilter>(1, 1, kFrames, 48000.0f, 16, const_lanes(1, kFrames, cutoff),
                                                   resonance, float(step) / 10.0f, in);
          const std::vector<float>& x = r.outlets[size_t(AnalogFilter::kOut)][0];
          const std::vector<double> bands = pmot::knob_steps::band_power(x, 12000, 48000.0);
          const double level = pmot::knob_steps::level_db(x, 12000);
          CAPTURE(amp);
          CAPTURE(cutoff);
          CAPTURE(resonance);
          CAPTURE(step);
          if (step > 0) {
            CHECK(pmot::knob_steps::spectral_change_db(bands, before) > 0.25);
            CHECK(std::fabs(level - level_before) < 1.5);
          }
          before = bands;
          level_before = level;
        }
      }
}

TEST_CASE("analog_filter: Diode low-Resonance response stays within 0.5 dB of base from 20 Hz to 18 kHz") {
  const float fs = 48000.0f;
  const double cutoffs[3] = {hz_from_note(12.0), hz_from_note(24.0), hz_from_note(36.0)};
  const double probes[12] = {20.0, 30.0, 50.0, 80.0, 120.0, 200.0,
                             500.0, 1000.0, 2000.0, 5000.0, 10000.0, 18000.0};
  for (double fc : cutoffs) {
    for (double res : {0.0, 0.25, 0.5}) {
      for (double probe : probes) {
        CAPTURE(fc);
        CAPTURE(res);
        CAPTURE(probe);
        const double measured = sine_gain_db(1, fc, probe, fs, 0.0f, 0.0001, res);
        const double expected = base_diode_gain_db(fc, res, probe, fs, 0.0001);
        CAPTURE(measured);
        CAPTURE(expected);
        CHECK(std::fabs(measured - expected) <= 0.5);
      }
    }
  }
}

TEST_CASE("analog_filter: Diode self-oscillation holds within 10 cents at fractional notes across rates") {
  for (float fs : {44100.0f, 48000.0f, 88200.0f, 96000.0f, 192000.0f}) {
    for (double note : {0.37, 12.4, 24.6, 36.3, 48.4, 57.3, 69.4, 81.6, 93.4,
                        100.5, 105.25, 108.37, 110.5, 111.37, 112.0}) {
      double rms = 0.0;
      const double cents = self_osc_cents(1, hz_from_note(note), fs, 0.0f, rms, 12.0);
      CAPTURE(fs);
      CAPTURE(note);
      CAPTURE(rms);
      CAPTURE(cents);
      CHECK(rms >= 0.02);
      CHECK(std::fabs(cents) <= 10.0);
    }
  }
}

TEST_CASE("analog_filter: Diode calibration stays within 3.5 cents at notes 93 and 100") {
  for (float fs : {44100.0f, 48000.0f, 88200.0f, 96000.0f, 192000.0f}) {
    for (double note : {93.0, 100.0}) {
      double rms = 0.0;
      const double cents = self_osc_cents(1, hz_from_note(note), fs, 0.0f, rms, 12.0);
      CAPTURE(fs);
      CAPTURE(note);
      CAPTURE(rms);
      CAPTURE(cents);
      CHECK(rms >= 0.02);
      CHECK(std::fabs(cents) <= 3.5);
    }
  }
}

TEST_CASE("analog_filter: Diode self-oscillation tracks Cutoff across the musical range") {
  for (float fs : {44100.0f, 48000.0f, 96000.0f}) {
    for (double note : {0.0, 12.0, 24.0, 36.0, 45.0, 48.0, 57.0, 66.0, 69.0, 75.0,
                        81.0, 87.0, 93.0, 99.0, 105.0, 108.0, 111.0, 114.0, 117.0}) {
      double rms = 0.0;
      const double cents = self_osc_cents(1, hz_from_note(note), fs, 0.0f, rms, 12.0);
      CAPTURE(fs);
      CAPTURE(note);
      CAPTURE(rms);
      CAPTURE(cents);
      CHECK(rms >= 0.02);
      CHECK(std::fabs(cents) <= 10.0);
    }
  }
}

TEST_CASE("analog_filter: self-oscillation tracks a Pitch Cable one semitone per semitone over three octaves") {
  for (int model = 0; model < 3; ++model) {
    for (double note : {57.0, 69.0, 81.0, 93.0}) {
      const double fc = hz_from_note(note);
      double rms = 0.0;
      const double cents = self_osc_cents(model, fc, 48000.0f, 0.0f, rms);
      CAPTURE(model);
      CAPTURE(note);
      CAPTURE(rms);
      CAPTURE(cents);
      CHECK(rms >= 0.02);
      CHECK_MESSAGE(std::fabs(cents) <= 10.0,
                    "model=" << model << " note=" << note << " cents=" << cents);
    }
  }
}

TEST_CASE("analog_filter: Pitch Cable at Cable Amount 1 through the Engine tracks self-oscillation over three octaves") {
  const float fs = 48000.0f;
  auto engine_cents = [&](int model, double note, double& rms_out) {
    const double fc = hz_from_note(note);
    double seconds = 320.0 / fc;
    seconds = std::min(std::max(seconds, 0.6), 3.0);
    const int len = (int(seconds * fs) / 16 + 1) * 16;
    const int frames = len + 16;
    t13::Build b(16, false);
    b.mod(1, "audio_in")
        .mod(2, "analog_filter", {{"model", float(model)}, {"cutoff", 0.0},
                                  {"resonance", 1.0}, {"drive", 0.0}})
        .mod(3, "audio_out")
        .mod_cable(1, "left", 2, "cutoff", 1.0)
        .cable(1, "right", 2, "in")
        .cable(2, "out", 3, "left");
    t13::Stereo in;
    in.l.assign(size_t(frames), float(note));
    in.r.assign(size_t(frames), 0.0f);
    in.r[0] = 1.0f;
    const t13::Stereo out = t13::render(b.patch(), size_t(frames), t13::Options{.in = in});
    const size_t begin = size_t(16 + len / 2);
    const size_t count = size_t(len) - size_t(len / 2);
    double acc = 0.0;
    for (size_t i = begin; i < begin + count; ++i) acc += double(out.l[i]) * double(out.l[i]);
    rms_out = std::sqrt(acc / double(count));
    const std::span<const float> tail(out.l.data() + begin, count);
    const pmo::analyze::F0Result f0 = pmo::analyze::estimate_f0(tail, double(fs));
    if (!f0.valid || rms_out < 0.02) return 1.0e9;
    return 1200.0 * std::log2(f0.hz / fc);
  };
  for (int model = 0; model < 3; ++model) {
    for (double note : {57.0, 69.0, 81.0, 93.0}) {
      double rms = 0.0;
      const double cents = engine_cents(model, note, rms);
      CAPTURE(model);
      CAPTURE(note);
      CAPTURE(rms);
      CAPTURE(cents);
      CHECK(rms >= 0.02);
      CHECK(std::fabs(cents) <= 10.0);
    }
  }
}

TEST_CASE("analog_filter: Model is read from Lane 0 correctly through the Engine with a Voice only in Lane 2") {
  constexpr int kBlock = 16;
  constexpr int kLen = 4096;
  const float fs = 48000.0f;
  const float cutoff_note = float(note_from_hz(1000.0));
  const int host_frames = kLen + 64;
  LaneSignals host_input(4, std::vector<float>(size_t(host_frames), 0.0f));
  for (int i = 0; i < host_frames; ++i)
    host_input[2][size_t(i)] =
        float(0.2 * std::sin(2.0 * kPi * 440.0 * double(i) / double(fs)));
  t13::Build b(kBlock, false);
  b.mod(1, "audio_in")
      .mod(2, "test_lane2_source")
      .mod(3, "analog_filter", {{"model", 2.0}, {"cutoff", cutoff_note},
                                {"resonance", 0.6}, {"drive", 0.8}})
      .mod(4, "test_lane2_probe")
      .mod(5, "audio_out")
      .cable(1, "left", 2, "in")
      .cable(2, "out", 3, "in")
      .cable(3, "out", 4, "in")
      .cable(4, "out", 5, "left");
  t13::Stereo in;
  in.l.assign(size_t(host_frames), 0.0f);
  in.r.assign(size_t(host_frames), 0.0f);
  for (int i = 0; i < host_frames; ++i) in.l[size_t(i)] = host_input[2][size_t(i)];
  const t13::Stereo out =
      t13::render(b.patch(), size_t(host_frames), t13::Options{.in = in, .sizes = t13::fixed(256)});
  ModuleRig rig = ModuleRig::of<AnalogFilter>(
      RigConfig{.lanes = 4, .block = kBlock, .sample_rate = fs, .seed = 41});
  LaneSignals direct_input(4, std::vector<float>(size_t(kLen), 0.0f));
  for (int i = 0; i < kLen; ++i) direct_input[2][size_t(i)] = host_input[2][size_t(i)];
  rig.set_inlet(AnalogFilter::kIn, direct_input);
  rig.set_param(AnalogFilter::kModel, const_lanes(4, kLen, 2.0f));
  rig.set_param(AnalogFilter::kCutoff, const_lanes(4, kLen, cutoff_note));
  rig.set_param(AnalogFilter::kResonance, const_lanes(4, kLen, 0.6f));
  rig.set_param(AnalogFilter::kDrive, const_lanes(4, kLen, 0.8f));
  const RigResult direct = rig.run(kLen);
  for (int i = 0; i < kLen; ++i) {
    CAPTURE(i);
    REQUIRE(pmot::same(out.l[size_t(16 + i)], direct.outlets[size_t(AnalogFilter::kOut)][2][size_t(i)]));
  }
}

TEST_CASE("analog_filter: bounded output at maximum Drive and Resonance for 60 s") {
  constexpr int kFrames = 60 * 48000;
  const float fs = 48000.0f;
  const LaneSignals noise = noise_lanes(1, kFrames, 60606);
  const LaneSignals saw = saw_lanes(1, kFrames, fs, 100.0);
  for (int model = 0; model < 3; ++model) {
    CAPTURE(model);
    const LaneSignals cutoff = const_lanes(1, kFrames, 69.0f);
    const RigResult rn =
        run_af<AnalogFilter>(model, 1, kFrames, fs, 16, cutoff, 1.0f, 1.0f, noise);
    CAPTURE(peak_abs(rn.outlets[size_t(AnalogFilter::kOut)]));
    CHECK(require_stable(rn, kPeakBound) <= kPeakBound);
    const RigResult rs = run_af<AnalogFilter>(model, 1, kFrames, fs, 16, cutoff, 1.0f, 1.0f, saw);
    CAPTURE(peak_abs(rs.outlets[size_t(AnalogFilter::kOut)]));
    CHECK(require_stable(rs, kPeakBound) <= kPeakBound);
  }
}

TEST_CASE("analog_filter: low-level low-pass response at minimum Drive and Resonance 0") {
  for (int model = 0; model < 3; ++model) {
    CAPTURE(model);
    const double at_quarter = sine_gain_db(model, 1000.0, 250.0, 48000.0f);
    const double at_four = sine_gain_db(model, 1000.0, 4000.0, 48000.0f);
    CAPTURE(at_quarter);
    CAPTURE(at_four);
    CHECK_MESSAGE(std::fabs(at_quarter) <= 1.0,
                  "model=" << model << " at 0.25fc=" << at_quarter << " dB");
    CHECK_MESSAGE(at_four <= -18.0, "model=" << model << " at 4fc=" << at_four << " dB");
  }
}

TEST_CASE("analog_filter: Transistor pass-band gain at 100 Hz matches the DaisySP ladder at Resonance 0.5 and 1.0") {
  const float fs = 48000.0f;
  for (double resonance : {0.5, 1.0}) {
    CAPTURE(resonance);
    const double measured = sine_gain_db(0, 5000.0, 100.0, fs, 0.0f, 0.05, resonance);
    const double expected = daisy_transistor_gain_db(5000.0, 0.8 * resonance, fs, 100.0, 0.05);
    CAPTURE(measured);
    CAPTURE(expected);
    CHECK(std::fabs(measured - expected) <= 0.05);
  }
}

TEST_CASE("analog_filter: transistor oversampling interpolates from the previous input") {
  pmo::analog_filter::TransistorState<float> a;
  pmo::analog_filter::TransistorState<float> b;
  a.alpha = b.alpha = 1.0f;
  a.qadjust = b.qadjust = 1.0f;
  a.k = b.k = 0.0f;
  a.drive_scaled = b.drive_scaled = 1.0f;
  a.oldinput = 0.0f;
  b.oldinput = 0.01f;
  const float ya = a.step(0.01f);
  const float yb = b.step(0.01f);
  CAPTURE(ya);
  CAPTURE(yb);
  CHECK(yb > ya + 1.0e-5f);
}

TEST_CASE("analog_filter: transistor saturation helpers clamp and stay odd") {
  using pmo::analog_filter::fast_tanh_t;
  CHECK(fast_tanh_t<float>(4.0f) == 1.0f);
  CHECK(fast_tanh_t<float>(-4.0f) == -1.0f);
  const float x = -2.8f;
  const float rational = x * (27.0f + x * x) / (27.0f + 9.0f * x * x);
  CHECK(std::abs(fast_tanh_t<float>(x) - rational) <= 1.0e-6f);
  pmo::analog_filter::OnePole<float> pole;
  const float sat = pole.tick(100.0f, 0.1f, 2);
  CHECK(std::fabs(sat) <= 1.0f);
  CHECK(std::fabs(pole.sat_state) <= 1.0f);
  CHECK(sat >= 0.0f);
}

TEST_CASE("analog_filter: Drive changes low-level gain by the model's theoretical factor") {
  const float fs = 48000.0f;
  const double expected[3] = {20.0 * std::log10(2.5), 20.0 * std::log10(std::exp2(1.6)),
                              20.0 * std::log10(9.0)};
  for (int model = 0; model < 3; ++model) {
    CAPTURE(model);
    const double low = sine_gain_db(model, 1000.0, 250.0, fs, 0.0f, 0.0001);
    const double high = sine_gain_db(model, 1000.0, 250.0, fs, 1.0f, 0.0001);
    CAPTURE(low);
    CAPTURE(high);
    CHECK(std::abs((high - low) - expected[model]) <= 0.04);
  }
}

TEST_CASE("analog_filter: Diode output stays within stage-four clamp times post gain at maximum Drive and Resonance") {
  constexpr int kFrames = 48000;
  const float fs = 48000.0f;
  const LaneSignals noise = noise_lanes(1, kFrames, 919191);
  const LaneSignals cutoff = const_lanes(1, kFrames, float(note_from_hz(1000.0)));
  const RigResult r = run_af<AnalogFilter>(1, 1, kFrames, fs, 16, cutoff, 1.0f, 1.0f, noise);
  const double post = (1.0 + 0.65 * 440.0 / (440.0 + 1000.0)) * std::exp2(-1.4);
  CHECK(peak_abs(r.outlets[size_t(AnalogFilter::kOut)]) <= post * 1.0001);
}

TEST_CASE("analog_filter: scalar reset clears all sounding state") {
  constexpr int kFrames = 512;
  constexpr int kBlock = 16;
  constexpr int kResetFrame = 256;
  const LaneSignals in = noise_lanes(4, kFrames, 7171);
  std::vector<bool> connected(AnalogFilter::info.inlets.size(), true);
  for (int model = 0; model < 3; ++model) {
    CAPTURE(model);
    std::vector<LaneSignals> params(AnalogFilter::info.params.size());
    params[size_t(AnalogFilter::kModel)] = const_lanes(4, kFrames, float(model));
    params[size_t(AnalogFilter::kCutoff)] = const_per_lane({45.0f, 57.0f, 69.0f, 81.0f}, kFrames);
    params[size_t(AnalogFilter::kResonance)] = const_per_lane({0.1f, 0.35f, 0.6f, 0.85f}, kFrames);
    params[size_t(AnalogFilter::kDrive)] = const_per_lane({0.05f, 0.3f, 0.6f, 0.9f}, kFrames);
    check_group_reset_all_masks<AnalogFilterScalar>({in}, params, connected, kFrames, kBlock,
                                                    kResetFrame, 48000.0f);
  }
}

TEST_CASE("analog_filter: 60 s stability with every Parameter modulated at audio rate, Cutoff at the top at 44.1 kHz") {
  const float fs = 44100.0f;
  constexpr int kFrames = 60 * 44100;
  const LaneSignals noise = noise_lanes(1, kFrames, 70707);
  const LaneSignals cutoff = modulated(1, kFrames, fs, 0.0, 135.0, 991.0, 0.0);
  for (int model = 0; model < 3; ++model) {
    CAPTURE(model);
    ModuleRig rig = ModuleRig::of<AnalogFilter>(
        RigConfig{.lanes = 1, .block = 16, .sample_rate = fs, .seed = 41});
    rig.set_inlet(AnalogFilter::kIn, noise);
    rig.set_param(AnalogFilter::kModel, const_lanes(1, kFrames, float(model)));
    rig.set_param(AnalogFilter::kCutoff, cutoff);
    rig.set_param(AnalogFilter::kResonance, modulated(1, kFrames, fs, 0.0, 1.0, 131.0, 0.7));
    rig.set_param(AnalogFilter::kDrive, modulated(1, kFrames, fs, 0.0, 1.0, 197.0, 1.9));
    const RigResult r = rig.run(kFrames);
    CHECK(require_stable(r, kPeakBound) <= kPeakBound);
  }
}

TEST_CASE("analog_filter: Cutoff at and around its top stays bounded at full Resonance and Drive at every rate") {
  const double top = double(AnalogFilter::info.params[size_t(AnalogFilter::kCutoff)].max);
  for (const float fs : {44100.0f, 48000.0f, 96000.0f}) {
    const int frames = int(5.0f * fs) / 16 * 16;
    const LaneSignals noise = noise_lanes(1, frames, 80808);
    for (int model = 0; model < 3; ++model) {
      CAPTURE(fs);
      CAPTURE(model);
      for (const LaneSignals& cutoff : {const_lanes(1, frames, float(top)), modulated(1, frames, fs, 100.0, top, 2903.0, 0.0),
                                        modulated(1, frames, fs, 0.0, top, 7919.0, 0.0)})
        CHECK(require_stable(run_af<AnalogFilter>(model, 1, frames, fs, 16, cutoff, 1.0f, 1.0f, noise), kPeakBound) <=
              kPeakBound);
    }
  }
}

TEST_CASE("analog_filter: Cutoff at the top aliases no more than at 127 when Resonance is high") {
  for (const float fs : {44100.0f, 48000.0f})
    for (int model = 0; model < 3; ++model)
      for (const float resonance : {0.0f, 0.5f, 0.6f, 0.75f, 1.0f})
        for (const double f0 : {1100.0, 4900.0}) {
          CAPTURE(fs);
          CAPTURE(model);
          CAPTURE(resonance);
          CAPTURE(f0);
          const double at_old_top = inharmonic_db(model, 127.0f, resonance, fs, f0);
          const double at_top = inharmonic_db(model, 135.0f, resonance, fs, f0);
          CHECK(at_top <= std::max(at_old_top + 2.5, -45.0));
        }
}

TEST_CASE("analog_filter: fast Cutoff sweep has no click-like sample steps and is bit-identical at block 1 and 16") {
  constexpr int kFrames = 48000;
  const float fs = 48000.0f;
  const LaneSignals cutoff = modulated(1, kFrames, fs, 40.0, 100.0, 200.0, 0.0);
  LaneSignals input(1, std::vector<float>(size_t(kFrames)));
  for (int i = 0; i < kFrames; ++i)
    input[0][size_t(i)] = float(0.2 * std::sin(2.0 * kPi * 110.0 * double(i) / double(fs)));
  for (int model = 0; model < 3; ++model) {
    CAPTURE(model);
    auto run_at = [&](int block) {
      ModuleRig rig = ModuleRig::of<AnalogFilter>(
          RigConfig{.lanes = 1, .block = block, .sample_rate = fs, .seed = 79});
      rig.set_inlet(AnalogFilter::kIn, input);
      rig.set_param(AnalogFilter::kModel, const_lanes(1, kFrames, float(model)));
      rig.set_param(AnalogFilter::kCutoff, cutoff);
      rig.set_param(AnalogFilter::kResonance, const_lanes(1, kFrames, 0.0f));
      rig.set_param(AnalogFilter::kDrive, const_lanes(1, kFrames, 0.0f));
      return rig.run(kFrames);
    };
    const RigResult ref = run_at(16);
    require_bit_exact(ref.outlets[size_t(AnalogFilter::kOut)],
                      run_at(1).outlets[size_t(AnalogFilter::kOut)]);
    const std::vector<float>& y = ref.outlets[size_t(AnalogFilter::kOut)][0];
    double max_step = 0.0;
    for (int i = 1024; i < kFrames; ++i)
      max_step = std::max(max_step, std::fabs(double(y[size_t(i)]) - double(y[size_t(i - 1)])));
    MESSAGE("model " << model << " fast sweep max sample step " << max_step);
    CHECK(max_step <= 0.05);
  }
}

TEST_CASE("analog_filter: block sizes 1, 4, 16 and 64 are bit-identical with modulated Parameters") {
  constexpr int kFrames = 8192;
  const float fs = 48000.0f;
  const LaneSignals in = noise_lanes(2, kFrames, 5150);
  const LaneSignals cutoff = modulated(2, kFrames, fs, 45.0, 105.0, 13.0, 0.0);
  const LaneSignals res = modulated(2, kFrames, fs, 0.0, 1.0, 7.0, 0.9);
  const LaneSignals drive = modulated(2, kFrames, fs, 0.0, 1.0, 11.0, 1.7);
  for (int model = 0; model < 3; ++model) {
    CAPTURE(model);
    auto run_at = [&](int block) {
      ModuleRig rig = ModuleRig::of<AnalogFilter>(
          RigConfig{.lanes = 2, .block = block, .sample_rate = fs, .seed = 43});
      rig.set_inlet(AnalogFilter::kIn, in);
      rig.set_param(AnalogFilter::kModel, const_lanes(2, kFrames, float(model)));
      rig.set_param(AnalogFilter::kCutoff, cutoff);
      rig.set_param(AnalogFilter::kResonance, res);
      rig.set_param(AnalogFilter::kDrive, drive);
      return rig.run(kFrames);
    };
    const RigResult ref = run_at(16);
    for (int block : {1, 4, 64}) {
      CAPTURE(block);
      require_bit_exact(ref.outlets[size_t(AnalogFilter::kOut)],
                        run_at(block).outlets[size_t(AnalogFilter::kOut)]);
    }
  }
}

TEST_CASE("analog_filter: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes with different Cutoffs per Lane") {
  constexpr int kFrames = 8192;
  const float fs = 48000.0f;
  const float notes[6] = {45.0f, 57.0f, 69.0f, 81.0f, 93.0f, 105.0f};
  const float ress[6] = {0.0f, 0.3f, 0.6f, 0.9f, 1.0f, 0.15f};
  const float drives[6] = {0.0f, 0.25f, 0.5f, 0.75f, 1.0f, 0.1f};
  for (int model = 0; model < 3; ++model) {
    for (int lanes : {1, 4, 5, 16}) {
      CAPTURE(model);
      CAPTURE(lanes);
      std::vector<float> cutoffs(static_cast<size_t>(lanes));
      std::vector<float> ress_l(static_cast<size_t>(lanes));
      std::vector<float> drives_l(static_cast<size_t>(lanes));
      for (int l = 0; l < lanes; ++l) {
        cutoffs[size_t(l)] = notes[size_t(l % 6)];
        ress_l[size_t(l)] = ress[size_t(l % 6)];
        drives_l[size_t(l)] = drives[size_t(l % 6)];
      }
      const LaneSignals in = sine_lanes(lanes, kFrames, 880.0, fs);
      auto rig_of = [&](auto tag) {
        using M = decltype(tag);
        ModuleRig rig = ModuleRig::of<M>(
            RigConfig{.lanes = lanes, .block = 16, .sample_rate = fs, .seed = 47});
        rig.set_inlet(AnalogFilter::kIn, in);
        rig.set_param(AnalogFilter::kModel, const_lanes(lanes, kFrames, float(model)));
        rig.set_param(AnalogFilter::kCutoff, const_per_lane(cutoffs, kFrames));
        rig.set_param(AnalogFilter::kResonance, const_per_lane(ress_l, kFrames));
        rig.set_param(AnalogFilter::kDrive, const_per_lane(drives_l, kFrames));
        return rig;
      };
      ModuleRig rs = rig_of(AnalogFilterScalar{});
      ModuleRig rv = rig_of(AnalogFilter{});
      require_bit_exact(rs.run(kFrames).outlets[size_t(AnalogFilter::kOut)],
                        rv.run(kFrames).outlets[size_t(AnalogFilter::kOut)]);
    }
  }
}

TEST_CASE("analog_filter: CPU bench per Model at 48 kHz, block 16, 16 Lanes is within 0.5 percent of one core per Voice") {
  constexpr int kFrames = 48000;
  const char* names[3] = {"analog_filter_transistor", "analog_filter_diode",
                          "analog_filter_sallen_key"};
  for (int model = 0; model < 3; ++model) {
    CAPTURE(model);
    ModuleRig rig = ModuleRig::of<AnalogFilter>(
        RigConfig{.lanes = 16, .block = 16, .sample_rate = 48000.0f, .seed = 53});
    rig.set_inlet(AnalogFilter::kIn, sine_lanes(16, kFrames, 1000.0, 48000.0));
    rig.set_param(AnalogFilter::kModel, const_lanes(16, kFrames, float(model)));
    rig.set_param(AnalogFilter::kCutoff, const_lanes(16, kFrames, 83.0f));
    rig.set_param(AnalogFilter::kResonance, const_lanes(16, kFrames, 0.6f));
    rig.set_param(AnalogFilter::kDrive, const_lanes(16, kFrames, 0.5f));
    const double ns = rig.bench(1.0);
    std::printf("BENCH %s ns_per_lane_second=%.1f percent_one_core_per_voice=%.5f\n", names[model],
                ns, percent_of_one_core(ns));
    CHECK(std::isfinite(ns));
    CHECK(ns > 0.0);
#ifndef PMO_MODULE_CHECKS_SANITIZED
    CHECK(ns <= 5.0e6);
#endif
  }
}

TEST_CASE("analog_filter: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical (shared)") {
  check_reset_one_lane_leaves_others_bit_identical<AnalogFilter>();
}

TEST_CASE("analog_filter: resetting any Lane or pair leaves other Lanes and a fresh Module bit-identical") {
  constexpr int kFrames = 512;
  constexpr int kBlock = 16;
  constexpr int kResetFrame = 256;
  const LaneSignals in = noise_lanes(4, kFrames, 5150);
  std::vector<bool> connected(AnalogFilter::info.inlets.size(), true);
  for (int model = 0; model < 3; ++model) {
    for (bool moving : {false, true}) {
      CAPTURE(model);
      CAPTURE(moving);
      std::vector<LaneSignals> params(AnalogFilter::info.params.size());
      params[size_t(AnalogFilter::kModel)] = const_lanes(4, kFrames, float(model));
      if (moving) {
        params[size_t(AnalogFilter::kCutoff)] = modulated(4, kFrames, 48000.0, 20.0, 110.0, 300.0, 0.0);
        params[size_t(AnalogFilter::kResonance)] = modulated(4, kFrames, 48000.0, 0.0, 1.0, 500.0, 0.7);
        params[size_t(AnalogFilter::kDrive)] = modulated(4, kFrames, 48000.0, 0.0, 1.0, 700.0, 1.3);
      } else {
        params[size_t(AnalogFilter::kCutoff)] = const_per_lane({45.0f, 57.0f, 69.0f, 81.0f}, kFrames);
        params[size_t(AnalogFilter::kResonance)] = const_per_lane({0.1f, 0.35f, 0.6f, 0.85f}, kFrames);
        params[size_t(AnalogFilter::kDrive)] = const_per_lane({0.05f, 0.3f, 0.6f, 0.9f}, kFrames);
      }
      check_group_reset_all_masks<AnalogFilter>({in}, params, connected, kFrames, kBlock,
                                                kResetFrame, 48000.0f);
    }
  }
}
