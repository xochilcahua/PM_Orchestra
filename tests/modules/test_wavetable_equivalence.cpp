// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <nlohmann/json.hpp>
#include <pmo/testing/module_rig.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "module_checks.h"
#include "support/wavetable_reference.h"
#include "wavetable/wavetable.h"

namespace {

using Cur = pmo::wavetable::Wavetable;
using Ref = pmo::wavetable_reference::Wavetable;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;
using pmot::module_checks::const_lanes;
using pmot::module_checks::const_per_lane;

constexpr float kSr = 48000.0f;
constexpr int kBlock = 16;
constexpr double kPi = 3.14159265358979323846;

double note_of_hz(double hz) { return 69.0 + 12.0 * std::log2(hz / 440.0); }

std::vector<float> harmonic_frame(int size, const std::vector<std::pair<int, double>>& parts) {
  std::vector<float> f(size_t(size), 0.0f);
  for (int i = 0; i < size; ++i) {
    const double p = double(i) / double(size);
    double v = 0.0;
    for (const auto& [k, a] : parts) v += a * std::sin(2.0 * kPi * double(k) * p);
    f[size_t(i)] = float(v);
  }
  return f;
}

std::vector<float> sine_frame() { return harmonic_frame(2048, {{1, 1.0}}); }

std::vector<float> saw_frame() {
  std::vector<std::pair<int, double>> parts;
  for (int k = 1; k <= 512; ++k) parts.push_back({k, -(2.0 / kPi) / double(k)});
  return harmonic_frame(2048, parts);
}

std::vector<float> square_frame() {
  std::vector<std::pair<int, double>> parts;
  for (int k = 1; k <= 511; k += 2) parts.push_back({k, (4.0 / kPi) / double(k)});
  return harmonic_frame(2048, parts);
}

std::vector<float> triangle_frame() {
  std::vector<std::pair<int, double>> parts;
  for (int k = 1; k <= 255; k += 2) {
    const int m = (k - 1) / 2;
    const double sgn = (m % 2 == 0) ? 1.0 : -1.0;
    parts.push_back({k, sgn * (8.0 / (kPi * kPi)) / double(k * k)});
  }
  return harmonic_frame(2048, parts);
}

std::string frames_json(const std::vector<std::vector<float>>& frames) {
  std::ostringstream out;
  out.precision(9);
  out << "{\"frames\":[";
  for (size_t fi = 0; fi < frames.size(); ++fi) {
    if (fi) out << ',';
    out << '[';
    for (size_t i = 0; i < frames[fi].size(); ++i) {
      if (i) out << ',';
      out << double(frames[fi][i]);
    }
    out << ']';
  }
  out << "]}";
  return out.str();
}

const std::string& two_frame_json() {
  static const std::string s = frames_json({sine_frame(), saw_frame()});
  return s;
}

const std::string& four_frame_json() {
  static const std::string s =
      frames_json({sine_frame(), saw_frame(), square_frame(), triangle_frame()});
  return s;
}

const std::string& group_frame_json() {
  static const std::string s = [] {
    std::vector<std::vector<float>> frames{sine_frame(), saw_frame()};
    float peak = 0.0f;
    for (const auto& f : frames)
      for (float v : f) peak = std::max(peak, std::fabs(v));
    for (auto& f : frames)
      for (float& v : f) v = peak > 0.0f ? v / peak : v;
    return frames_json(frames);
  }();
  return s;
}

constexpr double kFourLaneInc = 0.06;

double hz_of_note(double note) { return 440.0 * std::pow(2.0, (note - 69.0) / 12.0); }

bool all_below_four_lane(float sample_rate, const std::vector<float>& notes) {
  for (float n : notes)
    if (!(hz_of_note(double(n)) < kFourLaneInc * double(sample_rate))) return false;
  return true;
}

std::vector<float> group_pitches(int lanes) {
  static constexpr double kBaseHz[4] = {110.0, 440.0, 990.0, 1760.0};
  std::vector<float> out(static_cast<size_t>(lanes));
  for (int l = 0; l < lanes; ++l) {
    const double shift = 1.0 + 0.07 * double((l / 4) % 5);
    out[size_t(l)] = float(note_of_hz(kBaseHz[l % 4] * shift));
  }
  return out;
}

std::vector<float> equal_group_pitches(int lanes, float note) {
  return std::vector<float>(static_cast<size_t>(lanes), note);
}

std::vector<float> high_group_pitches(int lanes) {
  static constexpr double kBaseHz[4] = {7000.0, 8000.0, 9000.0, 10000.0};
  std::vector<float> out(static_cast<size_t>(lanes));
  for (int l = 0; l < lanes; ++l)
    out[size_t(l)] = float(note_of_hz(kBaseHz[l % 4]));
  return out;
}

std::vector<float> group_unisons(int lanes) {
  static constexpr float kUni[4] = {1.0f, 3.0f, 5.0f, 7.0f};
  std::vector<float> out(static_cast<size_t>(lanes));
  for (int l = 0; l < lanes; ++l) {
    const int offset = (l / 4) % 7;
    out[size_t(l)] = float(1 + (int(kUni[l % 4]) - 1 + offset) % 7);
  }
  return out;
}

LaneSignals sine_sig(int lanes, int frames, double freq, double amp, double sr) {
  LaneSignals s(static_cast<size_t>(lanes), std::vector<float>(static_cast<size_t>(frames)));
  for (int l = 0; l < lanes; ++l)
    for (int i = 0; i < frames; ++i)
      s[size_t(l)][size_t(i)] =
          float(amp * std::sin(2.0 * kPi * freq * double(i) / sr + 0.37 * double(l)));
  return s;
}

LaneSignals ramp_sig(int lanes, int frames, float lo, float hi) {
  LaneSignals s(static_cast<size_t>(lanes), std::vector<float>(static_cast<size_t>(frames)));
  const double denom = frames > 1 ? double(frames - 1) : 1.0;
  for (int l = 0; l < lanes; ++l) {
    const double phase_off = double(l) / double(std::max(lanes, 1));
    for (int i = 0; i < frames; ++i) {
      double t = double(i) / denom + phase_off * 0.25;
      t -= std::floor(t);
      s[size_t(l)][size_t(i)] = lo + (hi - lo) * float(t);
    }
  }
  return s;
}

LaneSignals phase_ramp_sig(int lanes, int frames) {
  LaneSignals s(static_cast<size_t>(lanes), std::vector<float>(static_cast<size_t>(frames)));
  for (int l = 0; l < lanes; ++l) {
    const double step = 0.013 + 0.031 * double(l % 4);
    for (int i = 0; i < frames; ++i) {
      const double ph = 0.11 * double(l) + step * double(i);
      s[size_t(l)][size_t(i)] = float(ph - std::floor(ph));
    }
  }
  return s;
}

struct WtRun {
  int lanes = 1;
  int frames = 1024;
  int block = kBlock;
  float sample_rate = kSr;
  float frame = 0.0f;
  float warp_model = 0.0f;
  float warp_amount = 0.0f;
  float quality = 0.0f;
  float coarse = 69.0f;
  float fine = 0.0f;
  float unison = 1.0f;
  float detune = 0.0f;
  uint64_t seed = 7;
  std::optional<LaneSignals> frame_sig;
  std::optional<LaneSignals> warp_amount_sig;
  std::optional<LaneSignals> coarse_sig;
  std::optional<LaneSignals> fine_sig;
  std::optional<LaneSignals> unison_sig;
  std::optional<LaneSignals> detune_sig;
  std::optional<LaneSignals> pitch;
  std::optional<LaneSignals> fm;
  std::optional<LaneSignals> pm;
  std::optional<LaneSignals> phase_in;
  std::optional<LaneSignals> reset_in;
};

template <class M>
RigResult run_wt(const WtRun& c, const std::string& data_json) {
  ModuleRig rig = ModuleRig::of<M>(
      RigConfig{.lanes = c.lanes, .block = c.block, .sample_rate = c.sample_rate, .seed = c.seed});
  rig.set_data(data_json);
  auto setp = [&](int p, float v, const std::optional<LaneSignals>& sig) {
    if (sig)
      rig.set_param(p, *sig);
    else
      rig.set_param(p, const_lanes(c.lanes, c.frames, v));
  };
  setp(M::kFrame, c.frame, c.frame_sig);
  setp(M::kWarpModel, c.warp_model, std::nullopt);
  setp(M::kWarpAmount, c.warp_amount, c.warp_amount_sig);
  setp(M::kQuality, c.quality, std::nullopt);
  setp(M::kCoarse, c.coarse, c.coarse_sig);
  setp(M::kFine, c.fine, c.fine_sig);
  setp(M::kUnison, c.unison, c.unison_sig);
  setp(M::kDetune, c.detune, c.detune_sig);
  if (c.pitch) rig.set_inlet(M::kPitch, *c.pitch);
  if (c.fm) rig.set_inlet(M::kFm, *c.fm);
  if (c.pm) rig.set_inlet(M::kPm, *c.pm);
  if (c.phase_in) rig.set_inlet(M::kPhaseIn, *c.phase_in);
  if (c.reset_in) rig.set_inlet(M::kReset, *c.reset_in);
  return rig.run(c.frames);
}

constexpr double kPeakLimit = 1e-5;
constexpr double kRmsLimit = 1e-6;

struct DiffStats {
  size_t comparisons = 0;
  double max_diff = 0.0;
  double sum_squares = 0.0;

  double rms() const { return comparisons == 0 ? 0.0 : std::sqrt(sum_squares / double(comparisons)); }
  bool within_limits() const { return comparisons > 0 && max_diff < kPeakLimit && rms() < kRmsLimit; }
};

double diff_db(double d) {
  if (!(d > 0.0)) return -std::numeric_limits<double>::infinity();
  return 20.0 * std::log10(d);
}

DiffStats compare_outlets(const std::vector<LaneSignals>& a, const std::vector<LaneSignals>& b) {
  DiffStats stats;
  if (a.size() != b.size()) {
    stats.max_diff = std::numeric_limits<double>::infinity();
    return stats;
  }
  for (size_t o = 0; o < a.size(); ++o) {
    if (a[o].size() != b[o].size()) {
      stats.max_diff = std::numeric_limits<double>::infinity();
      return stats;
    }
    for (size_t l = 0; l < a[o].size(); ++l) {
      if (a[o][l].size() != b[o][l].size()) {
        stats.max_diff = std::numeric_limits<double>::infinity();
        return stats;
      }
      for (size_t i = 0; i < a[o][l].size(); ++i) {
        const float va = a[o][l][i];
        const float vb = b[o][l][i];
        ++stats.comparisons;
        if (!std::isfinite(va) || !std::isfinite(vb)) {
          stats.max_diff = std::numeric_limits<double>::infinity();
        } else {
          const double diff = std::fabs(double(va) - double(vb));
          stats.max_diff = std::max(stats.max_diff, diff);
          stats.sum_squares += diff * diff;
        }
      }
    }
  }
  return stats;
}

double ratio_db(double a, double b) {
  if (!std::isfinite(a) || !std::isfinite(b) || !(b > 0.0))
    return std::numeric_limits<double>::infinity();
  if (a == 0.0) return -std::numeric_limits<double>::infinity();
  return 20.0 * std::log10(a / b);
}

struct RelDiff {
  size_t compared = 0;
  double ref_peak = 0.0;
  double ref_sum_sq = 0.0;
  double max_diff = 0.0;
  double sum_sq = 0.0;

  double rms() const { return compared ? std::sqrt(sum_sq / double(compared)) : 0.0; }
  double ref_rms() const { return compared ? std::sqrt(ref_sum_sq / double(compared)) : 0.0; }
  double peak_db() const { return ratio_db(max_diff, ref_peak); }
  double rms_db() const { return ratio_db(rms(), ref_rms()); }
};

RelDiff compare_audio_relative(const std::vector<LaneSignals>& a,
                               const std::vector<LaneSignals>& b) {
  RelDiff s;
  if (a.empty() || b.empty() || a[0].size() != b[0].size()) {
    s.max_diff = std::numeric_limits<double>::infinity();
    return s;
  }
  for (size_t l = 0; l < a[0].size(); ++l) {
    if (a[0][l].size() != b[0][l].size()) {
      s.max_diff = std::numeric_limits<double>::infinity();
      return s;
    }
    for (size_t i = 0; i < a[0][l].size(); ++i) {
      const float va = a[0][l][i];
      const float vb = b[0][l][i];
      if (!std::isfinite(va) || !std::isfinite(vb)) {
        s.max_diff = std::numeric_limits<double>::infinity();
        continue;
      }
      ++s.compared;
      s.ref_peak = std::max(s.ref_peak, std::fabs(double(va)));
      s.ref_sum_sq += double(va) * double(va);
      const double diff = std::fabs(double(va) - double(vb));
      s.max_diff = std::max(s.max_diff, diff);
      s.sum_sq += diff * diff;
    }
  }
  return s;
}

void check_case(const std::string& name, const WtRun& c, const std::string& data_json) {
  const RigResult ref = run_wt<Ref>(c, data_json);
  const RigResult cur = run_wt<Cur>(c, data_json);
  const DiffStats stats = compare_outlets(ref.outlets, cur.outlets);
  std::printf("EQ %s comparisons=%zu worst_diff=%.3e worst_db=%.2f dB rms_db=%.2f\n", name.c_str(),
              stats.comparisons, stats.max_diff, diff_db(stats.max_diff), diff_db(stats.rms()));
  CAPTURE(name);
  CAPTURE(stats.comparisons);
  CAPTURE(stats.max_diff);
  const bool ok = stats.within_limits();
  CHECK(ok);
}

template <class M>
std::vector<LaneSignals> run_reset_method_group(const std::string& data_json) {
  constexpr int kBlocks = 64;
  constexpr int kResetBlock = 32;
  const int total_frames = kBlocks * kBlock;
  const auto loaded = M::load(pmo::Json::parse(data_json), pmo::Setup{kSr, kBlock});
  const auto entry = pmo::entry_of<M>();
  std::unique_ptr<pmo::ModuleInstance> inst = entry.make(4);
  inst->prepare(pmo::Setup{kSr, kBlock});
  inst->reset(0, pmo::kAllLanes);
  std::vector<std::vector<pmo::f4>> in_bufs(5, std::vector<pmo::f4>(size_t(kBlock)));
  std::vector<std::vector<pmo::f4>> param_bufs(8, std::vector<pmo::f4>(size_t(kBlock)));
  std::vector<std::vector<pmo::f4>> out_bufs(2, std::vector<pmo::f4>(size_t(kBlock)));
  const std::vector<float> pitches = group_pitches(4);
  const std::vector<float> unisons = group_unisons(4);
  const auto fill_p = [&](int p, const pmo::f4& v) {
    for (int i = 0; i < kBlock; ++i) param_bufs[size_t(p)][size_t(i)] = v;
  };
  fill_p(M::kFrame, pmo::f4(0.4f));
  fill_p(M::kWarpModel, pmo::f4(2.0f));
  fill_p(M::kWarpAmount, pmo::f4(0.85f));
  fill_p(M::kQuality, pmo::f4(0.0f));
  fill_p(M::kCoarse, pmo::f4(pitches[0], pitches[1], pitches[2], pitches[3]));
  fill_p(M::kFine, pmo::f4(0.0f));
  fill_p(M::kUnison, pmo::f4(unisons[0], unisons[1], unisons[2], unisons[3]));
  fill_p(M::kDetune, pmo::f4(32.0f));
  std::vector<const pmo::f4*> in_ptrs(5);
  std::vector<const pmo::f4*> param_ptrs(8);
  std::vector<pmo::f4*> out_ptrs(2);
  for (size_t k = 0; k < 5; ++k) in_ptrs[k] = in_bufs[k].data();
  for (size_t k = 0; k < 8; ++k) param_ptrs[k] = param_bufs[k].data();
  for (size_t k = 0; k < 2; ++k) out_ptrs[k] = out_bufs[k].data();
  bool connected[5] = {false, false, false, false, false};
  pmo::LaneBits steady[8] = {};
  pmo::Rng rngs[4];
  for (int l = 0; l < 4; ++l) rngs[l].seed(19, 0, uint32_t(l));
  pmo::Transport transport;
  pmo::GroupSignals signals;
  signals.frames = kBlock;
  signals.inlets = in_ptrs.data();
  signals.connected = connected;
  signals.params = param_ptrs.data();
  signals.steady = steady;
  signals.outlets = out_ptrs.data();
  signals.rngs = rngs;
  signals.transport = &transport;
  signals.data = loaded.get();
  std::vector<LaneSignals> result(2, LaneSignals(4, std::vector<float>(size_t(total_frames))));
  for (int blk = 0; blk < kBlocks; ++blk) {
    if (blk == kResetBlock) inst->reset(0, pmo::LaneBits(0b0010));
    inst->process(0, pmo::kAllLanes, signals);
    for (size_t o = 0; o < 2; ++o)
      for (int i = 0; i < kBlock; ++i)
        for (int l = 0; l < 4; ++l)
          result[o][size_t(l)][size_t(blk * kBlock + i)] = out_bufs[o][size_t(i)][l];
  }
  return result;
}

}

TEST_CASE("wavetable equivalence: warp models, amounts, and qualities") {
  const std::string& data = two_frame_json();
  const float amounts[3] = {0.0f, 0.5f, 1.0f};
  for (int q = 0; q <= 1; ++q) {
    for (int model = 0; model <= 5; ++model) {
      for (float amount : amounts) {
        WtRun c;
        c.lanes = 4;
        c.frames = 1024;
        c.frame = 0.5f;
        c.warp_model = float(model);
        c.warp_amount = amount;
        c.quality = float(q);
        c.coarse_sig = const_per_lane(group_pitches(4), c.frames);
        c.unison = 1.0f;
        std::ostringstream name;
        name << "q=" << (q ? "raw" : "clean") << "_m=" << model << "_a=" << amount;
        check_case(name.str(), c, data);
      }
    }
  }
}

TEST_CASE("wavetable equivalence: unison 1 to 7") {
  const std::string& data = two_frame_json();
  for (int uni = 1; uni <= 7; ++uni) {
    WtRun clean_none;
    clean_none.lanes = 4;
    clean_none.frames = 1024;
    clean_none.frame = 0.35f;
    clean_none.quality = 0.0f;
    clean_none.warp_model = 0.0f;
    clean_none.warp_amount = 0.0f;
    clean_none.coarse_sig = const_per_lane(group_pitches(4), clean_none.frames);
    clean_none.unison = float(uni);
    clean_none.detune = 37.5f;
    check_case("clean_none_uni=" + std::to_string(uni), clean_none, data);

    WtRun clean_sq = clean_none;
    clean_sq.warp_model = 2.0f;
    clean_sq.warp_amount = 0.8f;
    check_case("clean_squeeze_uni=" + std::to_string(uni), clean_sq, data);

    WtRun raw_bend = clean_none;
    raw_bend.quality = 1.0f;
    raw_bend.warp_model = 1.0f;
    raw_bend.warp_amount = 0.6f;
    check_case("raw_bend_uni=" + std::to_string(uni), raw_bend, data);
  }
  WtRun sq7_steady;
  sq7_steady.lanes = 4;
  sq7_steady.frames = 1024;
  sq7_steady.frame = 0.0f;
  sq7_steady.quality = 0.0f;
  sq7_steady.warp_model = 2.0f;
  sq7_steady.warp_amount = 1.0f;
  sq7_steady.coarse = float(note_of_hz(440.0));
  sq7_steady.unison = 7.0f;
  sq7_steady.detune = 50.0f;
  check_case("clean_squeeze7_steady", sq7_steady, data);
}

TEST_CASE("wavetable equivalence: sample rates 44.1, 48, and 96 kHz") {
  const std::string& data = two_frame_json();
  const float rates[3] = {44100.0f, 48000.0f, 96000.0f};
  for (float sr : rates) {
    const std::string sr_tag = "sr=" + std::to_string(int(sr));
    WtRun a;
    a.lanes = 4;
    a.frames = 1024;
    a.sample_rate = sr;
    a.frame = 0.25f;
    a.coarse_sig = const_per_lane(group_pitches(4), a.frames);
    check_case(sr_tag + "_clean_none_u1", a, data);

    WtRun b = a;
    b.warp_model = 2.0f;
    b.warp_amount = 1.0f;
    b.unison = 7.0f;
    b.detune = 45.0f;
    check_case(sr_tag + "_clean_sq_u7", b, data);

    WtRun c = a;
    c.warp_model = 1.0f;
    c.warp_amount = 0.5f;
    c.unison = 4.0f;
    c.detune = 25.0f;
    check_case(sr_tag + "_clean_bend_u4", c, data);

    WtRun d = a;
    d.quality = 1.0f;
    d.warp_model = 4.0f;
    d.warp_amount = 0.7f;
    d.unison = 3.0f;
    d.detune = 30.0f;
    check_case(sr_tag + "_raw_sync_u3", d, data);
  }
}

TEST_CASE("wavetable equivalence: lane counts 1, 4, 5, 16, and 128") {
  const std::string& data = two_frame_json();
  const int counts[5] = {1, 4, 5, 16, 128};
  for (int lanes : counts) {
    const int frames = lanes >= 128 ? 512 : 1024;
    const std::string tag = "lanes=" + std::to_string(lanes);
    WtRun mixed;
    mixed.lanes = lanes;
    mixed.frames = frames;
    mixed.frame = 0.4f;
    mixed.warp_model = 2.0f;
    mixed.warp_amount = 0.75f;
    mixed.coarse_sig = const_per_lane(group_pitches(lanes), frames);
    mixed.unison_sig = const_per_lane(group_unisons(lanes), frames);
    mixed.detune = 30.0f;
    check_case(tag + "_mixed_clean_sq", mixed, data);

    WtRun mixed_raw = mixed;
    mixed_raw.quality = 1.0f;
    mixed_raw.warp_model = 3.0f;
    mixed_raw.warp_amount = 0.6f;
    check_case(tag + "_mixed_raw_quant", mixed_raw, data);

    if (lanes == 1 || lanes == 128) {
      WtRun uni1;
      uni1.lanes = lanes;
      uni1.frames = frames;
      uni1.frame = 0.2f;
      uni1.warp_model = 1.0f;
      uni1.warp_amount = 0.5f;
      uni1.coarse_sig = const_per_lane(group_pitches(lanes), frames);
      uni1.unison = 1.0f;
      check_case(tag + "_uni1_bend", uni1, data);
    }
    if (lanes == 4 || lanes == 16) {
      WtRun uni7;
      uni7.lanes = lanes;
      uni7.frames = frames;
      uni7.frame = 0.0f;
      uni7.warp_model = 2.0f;
      uni7.warp_amount = 1.0f;
      uni7.coarse_sig = const_per_lane(group_pitches(lanes), frames);
      uni7.unison = 7.0f;
      uni7.detune = 60.0f;
      check_case(tag + "_uni7_sq", uni7, data);
    }
  }
}

TEST_CASE("wavetable equivalence: constant and moving parameters and inlets") {
  const std::string& data4 = four_frame_json();
  const std::string& data2 = two_frame_json();
  constexpr int kF = 1024;
  constexpr int kLong = 2048;

  WtRun frame_const;
  frame_const.lanes = 4;
  frame_const.frames = kF;
  frame_const.frame = 1.5f;
  frame_const.warp_model = 1.0f;
  frame_const.warp_amount = 0.7f;
  frame_const.coarse_sig = const_per_lane(group_pitches(4), kF);
  check_case("frame_const_clean", frame_const, data4);

  WtRun frame_move = frame_const;
  frame_move.frame_sig = ramp_sig(4, kF, 0.0f, 3.0f);
  check_case("frame_move_clean", frame_move, data4);

  WtRun frame_move_raw = frame_move;
  frame_move_raw.quality = 1.0f;
  check_case("frame_move_raw", frame_move_raw, data4);

  for (int model = 1; model <= 5; ++model) {
    WtRun wa;
    wa.lanes = 4;
    wa.frames = kLong;
    wa.frame = 0.5f;
    wa.warp_model = float(model);
    wa.coarse_sig = const_per_lane(group_pitches(4), kLong);
    wa.unison = 3.0f;
    wa.detune = 25.0f;
    LaneSignals sig(4, std::vector<float>(size_t(kLong)));
    for (int l = 0; l < 4; ++l)
      for (int i = 0; i < kLong; ++i) {
        const int shifted = (i + l * 180) % kLong;
        float v = 0.0f;
        if (shifted >= 256 && shifted < 1024)
          v = float(shifted - 256) / 768.0f;
        else if (shifted >= 1024 && shifted < 1536)
          v = 1.0f - float(shifted - 1024) / 512.0f;
        else if (shifted >= 1792)
          v = 0.8f;
        sig[size_t(l)][size_t(i)] = v;
      }
    wa.warp_amount_sig = std::move(sig);
    check_case("warp_amount_move_m=" + std::to_string(model), wa, data2);
  }

  WtRun pitch_const;
  pitch_const.lanes = 4;
  pitch_const.frames = kF;
  pitch_const.coarse = 0.0f;
  pitch_const.pitch = const_per_lane(group_pitches(4), kF);
  pitch_const.warp_model = 2.0f;
  pitch_const.warp_amount = 0.6f;
  check_case("pitch_in_const", pitch_const, data2);

  WtRun pitch_move = pitch_const;
  pitch_move.pitch = ramp_sig(4, kF, 40.0f, 100.0f);
  check_case("pitch_in_move", pitch_move, data2);

  WtRun coarse_fine_move;
  coarse_fine_move.lanes = 4;
  coarse_fine_move.frames = kF;
  coarse_fine_move.coarse_sig = ramp_sig(4, kF, 48.0f, 96.0f);
  coarse_fine_move.fine_sig = sine_sig(4, kF, 6.0, 0.8, kSr);
  coarse_fine_move.warp_model = 4.0f;
  coarse_fine_move.warp_amount = 0.7f;
  coarse_fine_move.unison = 2.0f;
  coarse_fine_move.detune = 20.0f;
  check_case("coarse_fine_move", coarse_fine_move, data2);

  WtRun det_const;
  det_const.lanes = 4;
  det_const.frames = kF;
  det_const.coarse_sig = const_per_lane(group_pitches(4), kF);
  det_const.unison = 5.0f;
  det_const.detune = 55.0f;
  det_const.warp_model = 2.0f;
  det_const.warp_amount = 0.6f;
  check_case("detune_const", det_const, data2);

  WtRun det_move = det_const;
  det_move.detune_sig = ramp_sig(4, kF, 0.0f, 100.0f);
  check_case("detune_move_clean", det_move, data2);

  WtRun det_move_raw = det_move;
  det_move_raw.quality = 1.0f;
  det_move_raw.warp_model = 0.0f;
  det_move_raw.warp_amount = 0.0f;
  check_case("detune_move_raw", det_move_raw, data2);

  WtRun fm_const;
  fm_const.lanes = 4;
  fm_const.frames = kF;
  fm_const.coarse_sig = const_per_lane(group_pitches(4), kF);
  fm_const.fm = const_lanes(4, kF, 0.35f);
  fm_const.warp_model = 2.0f;
  fm_const.warp_amount = 0.5f;
  check_case("fm_const_clean", fm_const, data2);

  WtRun fm_move = fm_const;
  fm_move.fm = sine_sig(4, kF, 330.0, 1.5, kSr);
  check_case("fm_move_clean", fm_move, data2);

  WtRun fm_move_raw = fm_move;
  fm_move_raw.quality = 1.0f;
  check_case("fm_move_raw", fm_move_raw, data2);

  WtRun pm_const;
  pm_const.lanes = 4;
  pm_const.frames = kF;
  pm_const.coarse_sig = const_per_lane(group_pitches(4), kF);
  pm_const.pm = const_lanes(4, kF, 0.25f);
  pm_const.warp_model = 5.0f;
  pm_const.warp_amount = 0.7f;
  check_case("pm_const", pm_const, data2);

  WtRun pm_move = pm_const;
  pm_move.pm = sine_sig(4, kF, 220.0, 0.45, kSr);
  check_case("pm_move", pm_move, data2);

  WtRun ph_const;
  ph_const.lanes = 4;
  ph_const.frames = kF;
  ph_const.coarse_sig = const_per_lane(group_pitches(4), kF);
  ph_const.phase_in = const_lanes(4, kF, 0.37f);
  ph_const.warp_model = 2.0f;
  ph_const.warp_amount = 0.8f;
  ph_const.unison = 1.0f;
  check_case("phase_in_const_u1", ph_const, data2);

  WtRun ph_move = ph_const;
  ph_move.phase_in = phase_ramp_sig(4, kF);
  check_case("phase_in_move_u1", ph_move, data2);

  WtRun ph_move_u4 = ph_move;
  ph_move_u4.unison = 4.0f;
  ph_move_u4.detune = 35.0f;
  check_case("phase_in_move_u4", ph_move_u4, data2);

  WtRun ph_move_raw = ph_move_u4;
  ph_move_raw.quality = 1.0f;
  ph_move_raw.warp_model = 4.0f;
  ph_move_raw.warp_amount = 0.5f;
  check_case("phase_in_move_raw", ph_move_raw, data2);

  WtRun all_move;
  all_move.lanes = 4;
  all_move.frames = kLong;
  all_move.frame_sig = ramp_sig(4, kLong, 0.0f, 3.0f);
  all_move.warp_model = 2.0f;
  all_move.warp_amount_sig = ramp_sig(4, kLong, 0.0f, 1.0f);
  all_move.pitch = ramp_sig(4, kLong, -12.0f, 12.0f);
  all_move.coarse_sig = const_per_lane(group_pitches(4), kLong);
  all_move.detune_sig = ramp_sig(4, kLong, 0.0f, 80.0f);
  all_move.unison_sig = ramp_sig(4, kLong, 1.0f, 7.0f);
  all_move.fm = sine_sig(4, kLong, 290.0, 0.6, kSr);
  all_move.pm = sine_sig(4, kLong, 180.0, 0.25, kSr);
  check_case("all_moving_clean", all_move, data4);

  WtRun all_move_raw = all_move;
  all_move_raw.quality = 1.0f;
  check_case("all_moving_raw", all_move_raw, data4);
}

TEST_CASE("wavetable equivalence: unison changing while playing") {
  const std::string& data = two_frame_json();
  constexpr int kF = 2048;
  static constexpr float kSteps[8] = {1.0f, 3.0f, 5.0f, 7.0f, 4.0f, 2.0f, 1.0f, 7.0f};
  LaneSignals uni_steps(4, std::vector<float>(size_t(kF)));
  for (int l = 0; l < 4; ++l)
    for (int i = 0; i < kF; ++i)
      uni_steps[size_t(l)][size_t(i)] = kSteps[((i + l * 64) / 256) % 8];

  WtRun clean_none;
  clean_none.lanes = 4;
  clean_none.frames = kF;
  clean_none.frame = 0.5f;
  clean_none.coarse_sig = const_per_lane(group_pitches(4), kF);
  clean_none.unison_sig = uni_steps;
  clean_none.detune = 40.0f;
  check_case("unison_step_clean_none", clean_none, data);

  WtRun clean_sq = clean_none;
  clean_sq.warp_model = 2.0f;
  clean_sq.warp_amount = 0.9f;
  check_case("unison_step_clean_squeeze", clean_sq, data);

  WtRun raw_sync = clean_none;
  raw_sync.quality = 1.0f;
  raw_sync.warp_model = 4.0f;
  raw_sync.warp_amount = 0.6f;
  check_case("unison_step_raw_sync", raw_sync, data);

  WtRun ramp = clean_sq;
  ramp.unison_sig = ramp_sig(4, kF, 1.0f, 7.0f);
  check_case("unison_ramp_clean_squeeze", ramp, data);
}

TEST_CASE("wavetable equivalence: four-lane group across warp models") {
  const std::string& data = group_frame_json();
  constexpr int kFrames = 1024;
  constexpr int kModels = 6;
  constexpr int kAmounts = 3;
  constexpr int kRates = 2;
  constexpr int kUnisons = 7;
  constexpr int kPitchSets = 2;
  constexpr int kIntendedFourLane = kRates * kPitchSets * kUnisons * (kModels - 1) * kAmounts;
  constexpr double kGroupPeakDb[kModels] = {-110.00, -121.76, -97.46, -121.96, -121.22, -120.39};
  constexpr double kGroupRmsDb[kModels] = {-130.00, -130.45, -118.55, -130.65, -130.81, -130.79};
  const float amounts[kAmounts] = {0.1f, 0.5f, 1.0f};
  const float rates[kRates] = {48000.0f, 96000.0f};
  double worst_peak[kModels];
  double worst_rms[kModels];
  for (int m = 0; m < kModels; ++m) {
    worst_peak[m] = -std::numeric_limits<double>::infinity();
    worst_rms[m] = -std::numeric_limits<double>::infinity();
  }
  int group_cases = 0;
  int below_by_pitch = 0;
  int four_lane_cases = 0;
  int compared_cases = 0;
  for (float sr : rates) {
    for (int pitch_set = 0; pitch_set < kPitchSets; ++pitch_set) {
      const std::vector<float> pitches =
          pitch_set == 0 ? equal_group_pitches(4, float(note_of_hz(440.0))) : group_pitches(4);
      for (int uni = 1; uni <= kUnisons; ++uni) {
        for (int model = 0; model < kModels; ++model) {
          for (float amount : amounts) {
            WtRun c;
            c.lanes = 4;
            c.frames = kFrames;
            c.sample_rate = sr;
            c.frame = 0.4f;
            c.warp_model = float(model);
            c.warp_amount = amount;
            c.quality = 0.0f;
            c.unison = float(uni);
            c.detune = 37.5f;
            c.coarse_sig = const_per_lane(pitches, kFrames);
            ++group_cases;
            const bool below = all_below_four_lane(sr, pitches);
            if (below) ++below_by_pitch;
            if (below && model > 0 && amount > 0.0f) ++four_lane_cases;
            const RigResult ref = run_wt<Ref>(c, data);
            const RigResult cur = run_wt<Cur>(c, data);
            const RelDiff d = compare_audio_relative(ref.outlets, cur.outlets);
            if (d.compared == size_t(c.lanes) * size_t(kFrames) && d.ref_peak > 0.0) ++compared_cases;
            worst_peak[model] = std::max(worst_peak[model], d.peak_db());
            worst_rms[model] = std::max(worst_rms[model], d.rms_db());
          }
        }
      }
    }
  }
  for (int m = 0; m < kModels; ++m) {
    std::printf("GROUP model=%d peak=%.2f dB rms=%.2f dB\n", m, worst_peak[m], worst_rms[m]);
    CAPTURE(m);
    CHECK(worst_peak[m] <= kGroupPeakDb[m]);
    CHECK(worst_rms[m] <= kGroupRmsDb[m]);
  }
  std::printf("GROUP cases=%d below_by_pitch=%d four_lane=%d compared=%d\n", group_cases,
              below_by_pitch, four_lane_cases, compared_cases);
  CHECK(compared_cases == 504);
  CHECK(below_by_pitch == group_cases);
  CHECK(four_lane_cases >= kIntendedFourLane);
}

TEST_CASE("wavetable equivalence: group above the four-lane pitch limit") {
  const std::string& data = two_frame_json();
  constexpr int kFrames = 1024;
  const float rates[2] = {48000.0f, 96000.0f};
  for (float sr : rates) {
    const std::vector<float> pitches = high_group_pitches(4);
    CHECK_FALSE(all_below_four_lane(sr, pitches));
    for (int model : {1, 2}) {
      WtRun c;
      c.lanes = 4;
      c.frames = kFrames;
      c.sample_rate = sr;
      c.frame = 0.4f;
      c.warp_model = float(model);
      c.warp_amount = 0.8f;
      c.unison = 1.0f;
      c.coarse_sig = const_per_lane(pitches, kFrames);
      check_case("above_sr=" + std::to_string(int(sr)) + "_m=" + std::to_string(model), c, data);
    }
  }
}

TEST_CASE("wavetable equivalence: unison limiter bounds the sum") {
  constexpr int kFrames = 1024;
  const float amplitudes[4] = {0.3f, 1.0f, 3.0f, 6.0f};
  int bounded_cases = 0;
  int compared_cases = 0;
  for (float amp : amplitudes) {
    const std::string data = frames_json({harmonic_frame(2048, {{1, double(amp)}})});
    for (int uni = 1; uni <= 7; ++uni) {
      WtRun c;
      c.lanes = 4;
      c.frames = kFrames;
      c.frame = 0.0f;
      c.warp_model = 2.0f;
      c.warp_amount = 0.5f;
      c.unison = float(uni);
      c.detune = 40.0f;
      c.coarse_sig = const_per_lane(group_pitches(4), kFrames);
      const RigResult ref = run_wt<Ref>(c, data);
      const RigResult cur = run_wt<Cur>(c, data);
      bool finite = true;
      double worst = 0.0;
      for (size_t o = 0; o < cur.outlets.size(); ++o)
        for (size_t l = 0; l < cur.outlets[o].size(); ++l)
          for (size_t i = 0; i < cur.outlets[o][l].size(); ++i) {
            const float v = cur.outlets[o][l][i];
            finite = finite && std::isfinite(v);
            if (o == 0) worst = std::max(worst, std::fabs(double(v)) * std::sqrt(double(uni)));
          }
      CAPTURE(amp);
      CAPTURE(uni);
      CHECK(finite);
      CHECK(worst <= 1.5 * double(uni) + 1e-3);
      if (amp <= 1.0f) {
        ++compared_cases;
        const RelDiff d = compare_audio_relative(ref.outlets, cur.outlets);
        CHECK(d.compared > 0);
        CHECK(d.max_diff < kPeakLimit);
        CHECK(d.rms() < kRmsLimit);
      } else {
        ++bounded_cases;
      }
    }
  }
  std::printf("LIMITER compared=%d bounded=%d\n", compared_cases, bounded_cases);
  CHECK(compared_cases == 14);
  CHECK(bounded_cases == 14);
}

TEST_CASE("wavetable equivalence: reset of one lane while others sound") {
  const std::string& data = two_frame_json();
  constexpr int kF = 2048;
  auto make_reset_sig = []() {
    LaneSignals r(4, std::vector<float>(size_t(kF), 0.0f));
    for (int i = 1024; i < 1040; ++i) r[1][size_t(i)] = 1.0f;
    return r;
  };

  WtRun r_u3;
  r_u3.lanes = 4;
  r_u3.frames = kF;
  r_u3.frame = 0.4f;
  r_u3.warp_model = 2.0f;
  r_u3.warp_amount = 0.8f;
  r_u3.coarse_sig = const_per_lane(group_pitches(4), kF);
  r_u3.unison = 3.0f;
  r_u3.detune = 35.0f;
  r_u3.reset_in = make_reset_sig();
  check_case("gate_reset_lane1_u3_sq", r_u3, data);

  WtRun r_u7 = r_u3;
  r_u7.unison = 7.0f;
  r_u7.warp_amount = 1.0f;
  check_case("gate_reset_lane1_u7_sq", r_u7, data);

  WtRun r_u1 = r_u3;
  r_u1.unison = 1.0f;
  r_u1.warp_model = 1.0f;
  r_u1.warp_amount = 0.8f;
  check_case("gate_reset_lane1_u1_bend", r_u1, data);

  const std::vector<LaneSignals> ref = run_reset_method_group<Ref>(data);
  const std::vector<LaneSignals> cur = run_reset_method_group<Cur>(data);
  const DiffStats stats = compare_outlets(ref, cur);
  std::printf("EQ method_reset_lane1 comparisons=%zu worst_diff=%.3e worst_db=%.2f dB rms_db=%.2f\n",
              stats.comparisons, stats.max_diff, diff_db(stats.max_diff), diff_db(stats.rms()));
  CAPTURE(stats.comparisons);
  CAPTURE(stats.max_diff);
  const bool ok = stats.within_limits();
  CHECK(ok);
}
