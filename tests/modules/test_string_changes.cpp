// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/denormals.h>
#include <pmo/module_instance.h>
#include <pmo/testing/module_rig.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <memory>
#include <new>
#include <string>
#include <vector>

#include "module_checks.h"
#include "string/string.h"
#include "support/parallel.h"

using namespace pmot::module_checks;
using pmo::f4;
using pmo::string::String;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;

namespace {

constexpr double kPi = 3.14159265358979323846264338327950288;
constexpr double kFs = 48000.0;
constexpr int kRate = 48000;
constexpr int kBlock = 16;
constexpr int kParamCount = int(String::info.params.size());

std::atomic<long> g_news{0};
std::atomic<long> g_frees{0};
std::atomic<bool> g_count_allocations{false};

void* counted_allocate(std::size_t n, std::size_t align) {
  if (g_count_allocations.load(std::memory_order_relaxed))
    g_news.fetch_add(1, std::memory_order_relaxed);
  if (n == 0) n = 1;
  void* p = nullptr;
  if (align <= alignof(std::max_align_t)) {
    p = std::malloc(n);
  } else {
    const std::size_t rounded = ((n + align - 1) / align) * align;
    p = std::aligned_alloc(align, rounded);
  }
  if (!p) throw std::bad_alloc();
  return p;
}

void counted_release(void* p) noexcept {
  if (g_count_allocations.load(std::memory_order_relaxed))
    g_frees.fetch_add(1, std::memory_order_relaxed);
  std::free(p);
}

struct Spec {
  double f0 = 440.0;
  float decay = 2.0f;
  float brightness = 8.0f;
  float position = 0.25f;
  int ends = 0;
  float dispersion = 0.0f;
  float glide = 0.0f;
};

double note_for_hz(double hz) { return 69.0 + 12.0 * std::log2(hz / 440.0); }
double cents_offset(double measured, double expected) {
  return 1200.0 * std::log2(measured / expected);
}

LaneSignals constant_lanes(int lanes, int frames, float value) {
  return LaneSignals(size_t(lanes), std::vector<float>(size_t(frames), value));
}

LaneSignals impulse_lanes(int lanes, int frames, float amplitude = 1.0f, int period = 0) {
  LaneSignals signal(size_t(lanes), std::vector<float>(size_t(frames), 0.0f));
  for (int l = 0; l < lanes; ++l) {
    if (period == 0) {
      signal[size_t(l)][0] = amplitude;
    } else {
      for (int i = 0; i < frames; i += period)
        signal[size_t(l)][size_t(i)] = ((i / period) & 1) ? -amplitude : amplitude;
    }
  }
  return signal;
}

Spec default_spec(double f0) {
  Spec s;
  s.f0 = f0;
  return s;
}

RigResult render_constant(const Spec& spec, int frames, const LaneSignals& input, int block = kBlock,
                          float sample_rate = 48000.0f) {
  const int lanes = int(input.size());
  ModuleRig rig = ModuleRig::of<String>(
      RigConfig{.lanes = lanes, .block = block, .sample_rate = sample_rate, .seed = 35});
  rig.set_inlet(String::kIn, input);
  rig.set_param(String::kPitch, constant_lanes(lanes, frames, float(note_for_hz(spec.f0))));
  rig.set_param(String::kDecay, constant_lanes(lanes, frames, spec.decay));
  rig.set_param(String::kBrightness, constant_lanes(lanes, frames, spec.brightness));
  rig.set_param(String::kPosition, constant_lanes(lanes, frames, spec.position));
  rig.set_param(String::kEnds, constant_lanes(lanes, frames, float(spec.ends)));
  rig.set_param(String::kDispersion, constant_lanes(lanes, frames, spec.dispersion));
  rig.set_param(String::kTensionGlide, constant_lanes(lanes, frames, spec.glide));
  return rig.run(frames);
}

double projected_f0(const std::vector<float>& x, double sample_rate, double expected) {
  const int window = std::min(4096, int(x.size()));
  const auto search = [&](double low, double high, double step) {
    double best = 0.0;
    double best_f = low;
    for (double f = low; f <= high; f += step) {
      double re = 0.0;
      double im = 0.0;
      for (int i = 0; i < window; ++i) {
        const double phase = 2.0 * kPi * f * double(i) / sample_rate;
        re += double(x[size_t(i)]) * std::cos(phase);
        im -= double(x[size_t(i)]) * std::sin(phase);
      }
      const double power = re * re + im * im;
      if (power > best) {
        best = power;
        best_f = f;
      }
    }
    return best_f;
  };
  const double coarse = search(expected * 0.90, expected * 1.10, expected * 0.002);
  return search(coarse - expected * 0.003, coarse + expected * 0.003, expected * 0.00002);
}

struct DirectString {
  String module;
  pmo::Rng rngs[pmo::kLanes];
  pmo::Transport transport{};
  bool connected[1] = {true};
  pmo::LaneBits steady[kParamCount] = {};
  float in[pmo::kMaxFrames] = {};
  float param[kParamCount][pmo::kMaxFrames] = {};
  float out[2][pmo::kMaxFrames] = {};

  void prepare(float sample_rate = 48000.0f) {
    module.prepare(pmo::Setup{sample_rate, pmo::kMaxFrames});
  }

  void reset() { module.reset(); }

  void process(int frames) {
    pmo::GroupSignals signals{};
    signals.frames = frames;
    signals.connected = connected;
    signals.steady = steady;
    signals.rngs = rngs;
    signals.transport = &transport;
    pmo::LaneIo io(signals, 0, true, in, &param[0][0], &out[0][0], pmo::kMaxFrames);
    module.process(io);
  }
};

void set_row(DirectString& d, int frame, const std::array<float, kParamCount>& values, float input) {
  d.in[frame] = input;
  for (int p = 0; p < kParamCount; ++p) d.param[p][frame] = values[size_t(p)];
}

std::array<float, kParamCount> base_values(const Spec& spec) {
  return {float(note_for_hz(spec.f0)),
          spec.decay,
          spec.brightness,
          spec.position,
          float(spec.ends),
          spec.dispersion,
          spec.glide};
}

struct StepTask {
  int param = 0;
  bool up = true;
  double f0 = 0.0;
  float from = 0.0f;
  float to = 0.0f;
  double jump_ratio = 0.0;
  double peak_ratio = 0.0;
  double before_jump = 0.0;
  double after_jump = 0.0;
  double peak_before = 0.0;
  double peak_after = 0.0;
};

void check_glide_polynomials() {
  for (double level : {0.0, 0.25, 0.5, 1.0, 1.5, 2.0, 10.0, 100.0, 1000000.0}) {
    const double expected = level <= 1.0 ? 60.0 * level
                                         : 60.0 + 35.0 * (level - 1.0) /
                                                      ((level - 1.0) + 35.0 / 60.0);
    const double actual = double(pmo::string::glide_cents(float(level)));
    CAPTURE(level);
    CHECK(std::abs(actual - expected) <= 1.0e-5 * std::max(1.0, expected));
  }
  for (double cents : {0.0, 1.0, 10.0, 30.0, 60.0, 90.0, 95.0, 100.0}) {
    const double expected = std::exp2(-cents / 1200.0);
    const double actual = double(pmo::string::shorten_by_cents(float(cents)));
    CAPTURE(cents);
    CHECK(std::abs(actual - expected) <= 1.0e-6 * expected);
  }
}

}

void* operator new(std::size_t n) { return counted_allocate(n, 1); }
void* operator new[](std::size_t n) { return counted_allocate(n, 1); }
void* operator new(std::size_t n, std::align_val_t a) {
  return counted_allocate(n, std::size_t(a));
}
void* operator new[](std::size_t n, std::align_val_t a) {
  return counted_allocate(n, std::size_t(a));
}
void operator delete(void* p) noexcept { counted_release(p); }
void operator delete[](void* p) noexcept { counted_release(p); }
void operator delete(void* p, std::size_t) noexcept { counted_release(p); }
void operator delete[](void* p, std::size_t) noexcept { counted_release(p); }
void operator delete(void* p, std::align_val_t) noexcept { counted_release(p); }
void operator delete[](void* p, std::align_val_t) noexcept { counted_release(p); }
void operator delete(void* p, std::size_t, std::align_val_t) noexcept { counted_release(p); }
void operator delete[](void* p, std::size_t, std::align_val_t) noexcept { counted_release(p); }

TEST_CASE("string changes: one-sample Parameter steps stay smooth while ringing") {
  constexpr int kStepFrame = 24000;
  constexpr int kFrames = kStepFrame + 960;
  std::vector<StepTask> tasks;
  for (int param : {int(String::kPitch), int(String::kDecay), int(String::kBrightness),
                    int(String::kPosition), int(String::kDispersion), int(String::kTensionGlide)}) {
    for (int up : {0, 1}) {
      for (double f0 : {41.0, 110.0, 440.0}) {
        StepTask task;
        task.param = param;
        task.up = up != 0;
        task.f0 = f0;
        Spec base = default_spec(f0);
        if (param == String::kPitch) {
          task.from = float(note_for_hz(f0));
          task.to = float(note_for_hz(f0) + (task.up ? 12.0 : -12.0));
        } else if (param == String::kDecay) {
          task.from = base.decay;
          task.to = task.up ? 60.0f : 0.01f;
        } else if (param == String::kBrightness) {
          task.from = base.brightness;
          task.to = task.up ? 100.0f : 1.0f;
        } else if (param == String::kPosition) {
          task.from = base.position;
          task.to = task.up ? 0.5f : 0.02f;
        } else if (param == String::kDispersion) {
          task.from = 0.5f;
          task.to = task.up ? 1.0f : 0.0f;
        } else {
          task.from = 0.5f;
          task.to = task.up ? 1.0f : 0.0f;
        }
        tasks.push_back(task);
      }
    }
  }
  pmot::parallel_for(int(tasks.size()), [&](int index) {
    StepTask& task = tasks[size_t(index)];
    Spec spec = default_spec(task.f0);
    LaneSignals input = impulse_lanes(1, kFrames);
    std::array<float, kParamCount> values = base_values(spec);
    values[size_t(task.param)] = task.from;
    LaneSignals pitch(1, std::vector<float>(size_t(kFrames), values[String::kPitch]));
    LaneSignals decay(1, std::vector<float>(size_t(kFrames), values[String::kDecay]));
    LaneSignals brightness(1, std::vector<float>(size_t(kFrames), values[String::kBrightness]));
    LaneSignals position(1, std::vector<float>(size_t(kFrames), values[String::kPosition]));
    LaneSignals ends(1, std::vector<float>(size_t(kFrames), values[String::kEnds]));
    LaneSignals dispersion(1, std::vector<float>(size_t(kFrames), values[String::kDispersion]));
    LaneSignals glide(1, std::vector<float>(size_t(kFrames), values[String::kTensionGlide]));
    for (int i = kStepFrame; i < kFrames; ++i) {
      if (task.param == String::kPitch) pitch[0][size_t(i)] = task.to;
      if (task.param == String::kDecay) decay[0][size_t(i)] = task.to;
      if (task.param == String::kBrightness) brightness[0][size_t(i)] = task.to;
      if (task.param == String::kPosition) position[0][size_t(i)] = task.to;
      if (task.param == String::kDispersion) dispersion[0][size_t(i)] = task.to;
      if (task.param == String::kTensionGlide) glide[0][size_t(i)] = task.to;
    }
    ModuleRig rig = ModuleRig::of<String>(
        RigConfig{.lanes = 1, .block = kBlock, .sample_rate = 48000.0f, .seed = 35});
    rig.set_inlet(String::kIn, input);
    rig.set_param(String::kPitch, pitch);
    rig.set_param(String::kDecay, decay);
    rig.set_param(String::kBrightness, brightness);
    rig.set_param(String::kPosition, position);
    rig.set_param(String::kEnds, ends);
    rig.set_param(String::kDispersion, dispersion);
    rig.set_param(String::kTensionGlide, glide);
    const std::vector<float> x = rig.run(kFrames).outlets[size_t(String::kLeft)][0];
    double jump_before = 0.0;
    double peak_before = 0.0;
    double jump_after = 0.0;
    double peak_after = 0.0;
    for (int i = kStepFrame - 2400; i < kStepFrame; ++i) {
      jump_before = std::max(jump_before, std::abs(double(x[size_t(i)]) - double(x[size_t(i - 1)])));
      peak_before = std::max(peak_before, std::abs(double(x[size_t(i)])));
    }
    for (int i = kStepFrame; i < kStepFrame + 960; ++i) {
      jump_after = std::max(jump_after, std::abs(double(x[size_t(i)]) - double(x[size_t(i - 1)])));
      peak_after = std::max(peak_after, std::abs(double(x[size_t(i)])));
    }
    task.before_jump = jump_before;
    task.after_jump = jump_after;
    task.peak_before = peak_before;
    task.peak_after = peak_after;
    task.jump_ratio = jump_before > 0.0 ? jump_after / jump_before : 0.0;
    task.peak_ratio = peak_before > 0.0 ? peak_after / peak_before : 0.0;
  });
  double worst_jump = 0.0;
  double worst_peak = 0.0;
  double worst_jump_raw = 0.0;
  for (const StepTask& task : tasks) {
    const double jump_limit = (task.param == String::kPitch || task.param == String::kPosition)
                                  ? 3.7
                                  : 2.0;
    CAPTURE(task.param);
    CAPTURE(task.up);
    CAPTURE(task.f0);
    CAPTURE(task.from);
    CAPTURE(task.to);
    CAPTURE(task.before_jump);
    CAPTURE(task.after_jump);
    CAPTURE(task.jump_ratio);
    CAPTURE(task.peak_ratio);
    CHECK(task.after_jump <= jump_limit * task.before_jump);
    CHECK(task.peak_after <= 1.3 * task.peak_before);
    worst_jump = std::max(worst_jump, task.jump_ratio / jump_limit);
    worst_jump_raw = std::max(worst_jump_raw, task.jump_ratio);
    worst_peak = std::max(worst_peak, task.peak_ratio);
  }
  std::printf("CHANGES_STEPS worst_jump=%.6f worst_jump_to_limit=%.6f worst_peak_ratio=%.6f\n",
              worst_jump_raw, worst_jump, worst_peak);
}

TEST_CASE("string changes: full-range sine modulation is finite, energy-nonincreasing and silent") {
  struct Task {
    int param = 0;
    double rate = 0.0;
    double f0 = 0.0;
    double longest_t60 = 0.0;
    int frames = 0;
    bool finite = true;
    double worst_rise = 0.0;
    int rise_frame = -1;
    double rise_previous = 0.0;
    double rise_energy = 0.0;
    int last_audible = -1;
    double final_ratio = 0.0;
    double peak = 0.0;
  };
  const double rates[] = {1.0, 30.0, 440.0, 5000.0};
  std::vector<Task> tasks;
  for (int param : {int(String::kPitch), int(String::kDecay), int(String::kBrightness),
                    int(String::kPosition), int(String::kDispersion), int(String::kTensionGlide)}) {
    for (double rate : rates) {
      for (double f0 : {41.0, 110.0, 440.0}) {
        Task task;
        task.param = param;
        task.rate = rate;
        task.f0 = f0;
        task.longest_t60 = param == String::kDecay ? std::min(60.0, 884.0 / f0)
                                                   : std::min(2.0, 884.0 / f0);
        task.frames = int(std::ceil(3.0 * task.longest_t60 * kFs));
        task.last_audible = task.frames - 1;
        tasks.push_back(task);
      }
    }
  }
  std::stable_sort(tasks.begin(), tasks.end(), [](const Task& a, const Task& b) {
    return a.frames > b.frames;
  });
  pmot::parallel_for(int(tasks.size()), [&](int index) {
    Task& task = tasks[size_t(index)];
    const pmo::DenormalGuard guard;
    DirectString direct;
    direct.prepare();
    Spec spec = default_spec(task.f0);
    const std::array<float, kParamCount> base = base_values(spec);
    const pmo::ParamInfo& info = String::info.params[size_t(task.param)];
    double previous = 0.0;
    double tail_peak = 0.0;
    int last_audible = -1;
    for (int i = 0; i < task.frames; ++i) {
      const double w = 0.5 - 0.5 * std::cos(2.0 * kPi * task.rate * double(i) / kFs);
      const float value = float(double(info.min) + double(info.max - info.min) * w);
      std::array<float, kParamCount> values = base;
      values[size_t(task.param)] = value;
      set_row(direct, 0, values, i == 0 ? 1.0f : 0.0f);
      direct.process(1);
      const float left = direct.out[size_t(String::kLeft)][0];
      const float right = direct.out[size_t(String::kRight)][0];
      if (!std::isfinite(left) || !std::isfinite(right)) {
        task.finite = false;
        break;
      }
      const double magnitude = std::max(std::abs(double(left)), std::abs(double(right)));
      task.peak = std::max(task.peak, magnitude);
      if (magnitude > 1.0e-4) last_audible = i;
      if (i >= task.frames - 48) tail_peak = std::max(tail_peak, magnitude);
      const double energy = direct.module.stored_energy();
      if (i >= 24000 && previous > 1.0e-14 && std::isfinite(energy) &&
          std::isfinite(previous)) {
        const double rise = energy / previous - 1.0;
        if (rise > task.worst_rise) {
          task.worst_rise = rise;
          task.rise_frame = i;
          task.rise_previous = previous;
          task.rise_energy = energy;
        }
      }
      previous = energy;
    }
    task.last_audible = last_audible;
    task.final_ratio = tail_peak;
  });
  double worst_rise = -1.0;
  double worst_tail = 0.0;
  double worst_late = 0.0;
  for (const Task& task : tasks) {
    CAPTURE(task.param);
    CAPTURE(task.rate);
    CAPTURE(task.f0);
    CAPTURE(task.longest_t60);
    CAPTURE(task.frames);
    CAPTURE(task.worst_rise);
    CAPTURE(task.rise_frame);
    CAPTURE(task.rise_previous);
    CAPTURE(task.rise_energy);
    CAPTURE(task.last_audible);
    CAPTURE(task.final_ratio);
    CHECK(task.finite);
    CHECK(task.worst_rise <= 1.0e-6);
    CHECK(task.last_audible < task.frames - 1);
    CHECK(task.final_ratio <= 1.0e-4);
    worst_rise = std::max(worst_rise, task.worst_rise);
    worst_tail = std::max(worst_tail, task.final_ratio);
    if (task.last_audible >= 0)
      worst_late = std::max(worst_late, double(task.last_audible) / kFs / (3.0 * task.longest_t60));
  }
  std::printf("CHANGES_SINES tasks=%zu worst_rise=%.6g worst_tail=%.6g worst_late_fraction=%.6f\n",
              tasks.size(), worst_rise, worst_tail, worst_late);
}

TEST_CASE("string changes: absurd input stays finite and recovers to a fresh String within 5 s") {
  struct Task {
    float value = 0.0f;
    bool one_block = false;
    bool finite = true;
    double final_db = 0.0;
    double final_ratio = 1.0;
    double matched_time = 5.0;
    bool matched = false;
  };
  std::vector<Task> tasks;
  const std::array<float, 5> values = {1.0e10f, 1.0e19f, 3.0e38f,
                                       std::numeric_limits<float>::infinity(),
                                       std::numeric_limits<float>::quiet_NaN()};
  for (float value : values) {
    for (bool one_block : {false, true}) {
      Task task;
      task.value = value;
      task.one_block = one_block;
      tasks.push_back(task);
    }
  }
  constexpr int kWarmup = 12000;
  constexpr int kRecovery = 5 * kRate;
  const int start = kWarmup;
  const int anomaly_length = 16;
  const int after = start + anomaly_length;
  const std::array<float, kParamCount> values_base = base_values(default_spec(440.0));
  pmot::parallel_for(int(tasks.size()), [&](int index) {
    Task& task = tasks[size_t(index)];
    const pmo::DenormalGuard guard;
    DirectString corrupted;
    corrupted.prepare();
    DirectString fresh;
    fresh.prepare();
    std::vector<float> corrupted_out(size_t(kRecovery), 0.0f);
    std::vector<float> fresh_out(size_t(kRecovery), 0.0f);
    auto normal_input = [&](int global_frame) {
      return float(0.25 * std::sin(2.0 * kPi * 440.0 * double(global_frame) / kFs));
    };
    const int total = after + kRecovery;
    for (int block_start = 0; block_start < total; block_start += kBlock) {
      const int count = std::min(kBlock, total - block_start);
      for (int j = 0; j < count; ++j) {
        const int frame = block_start + j;
        float input = normal_input(frame);
        if (frame >= start && frame < start + anomaly_length) {
          const bool hit = task.one_block ? true : frame == start;
          if (hit) input = task.value;
        }
        set_row(corrupted, j, values_base, input);
      }
      corrupted.process(count);
      for (int j = 0; j < count; ++j) {
        const int frame = block_start + j;
        if (frame >= after && frame < total) {
          const float left = corrupted.out[size_t(String::kLeft)][j];
          const float right = corrupted.out[size_t(String::kRight)][j];
          if (!std::isfinite(left) || !std::isfinite(right)) task.finite = false;
          corrupted_out[size_t(frame - after)] = left;
        }
      }
    }
    for (int block_start = 0; block_start < kRecovery; block_start += kBlock) {
      const int count = std::min(kBlock, kRecovery - block_start);
      for (int j = 0; j < count; ++j) {
        const int global_frame = after + block_start + j;
        set_row(fresh, j, values_base, normal_input(global_frame));
      }
      fresh.process(count);
      for (int j = 0; j < count; ++j) {
        const float left = fresh.out[size_t(String::kLeft)][j];
        const float right = fresh.out[size_t(String::kRight)][j];
        if (!std::isfinite(left) || !std::isfinite(right)) task.finite = false;
        fresh_out[size_t(block_start + j)] = left;
      }
    }
    constexpr int kWindow = 2400;
    const int windows = kRecovery / kWindow;
    std::vector<double> ratios(size_t(windows), 0.0);
    for (int w = 0; w < windows; ++w) {
      double diff = 0.0;
      double reference = 0.0;
      for (int j = 0; j < kWindow; ++j) {
        const double d = double(corrupted_out[size_t(w * kWindow + j)]) -
                         double(fresh_out[size_t(w * kWindow + j)]);
        const double r = double(fresh_out[size_t(w * kWindow + j)]);
        diff += d * d;
        reference += r * r;
      }
      ratios[size_t(w)] = reference > 0.0 ? std::sqrt(diff / reference) : 0.0;
    }
    int last_bad = -1;
    for (int w = 0; w < windows; ++w)
      if (ratios[size_t(w)] > 1.0e-3) last_bad = w;
    task.final_ratio = ratios.back();
    task.final_db = 20.0 * std::log10(std::max(task.final_ratio, 1.0e-30));
    task.matched = last_bad < windows - 1;
    task.matched_time = double(last_bad + 1) * double(kWindow) / kFs;
  });
  double worst_db = -1.0e9;
  double worst_time = 0.0;
  for (const Task& task : tasks) {
    CAPTURE(task.value);
    CAPTURE(task.one_block);
    CAPTURE(task.finite);
    CAPTURE(task.final_db);
    CAPTURE(task.final_ratio);
    CAPTURE(task.matched_time);
    CHECK(task.finite);
    CHECK(task.matched);
    CHECK(task.final_db <= -60.0);
    CHECK(task.matched_time <= 5.0);
    worst_db = std::max(worst_db, task.final_db);
    worst_time = std::max(worst_time, task.matched_time);
  }
  std::printf("CHANGES_ABSURD cases=%zu worst_final_db=%.3f worst_match_s=%.3f\n", tasks.size(),
              worst_db, worst_time);
}

TEST_CASE("string changes: reset gives a bit-identical new String after use, absurd input and glide") {
  Spec spec = default_spec(220.0);
  spec.decay = 3.0f;
  spec.brightness = 40.0f;
  spec.position = 0.33f;
  spec.dispersion = 0.4f;
  spec.glide = 0.8f;
  const std::array<float, kParamCount> test_values = base_values(spec);
  constexpr int kTestFrames = 8192;
  const auto test_render = [&](DirectString& direct) {
    std::array<std::vector<float>, 2> out = {
        std::vector<float>(size_t(kTestFrames), 0.0f),
        std::vector<float>(size_t(kTestFrames), 0.0f)};
    for (int block_start = 0; block_start < kTestFrames; block_start += kBlock) {
      for (int j = 0; j < kBlock; ++j) {
        const int frame = block_start + j;
        float input = frame == 0 || frame == 4096 ? 0.75f : 0.0f;
        set_row(direct, j, test_values, input);
      }
      direct.process(kBlock);
      for (int j = 0; j < kBlock; ++j) {
        const int frame = block_start + j;
        out[0][size_t(frame)] = direct.out[size_t(String::kLeft)][j];
        out[1][size_t(frame)] = direct.out[size_t(String::kRight)][j];
      }
    }
    return out;
  };
  DirectString fresh;
  fresh.prepare();
  const auto expected = test_render(fresh);
  const auto check_same = [&](DirectString& reused, const char* label) {
    CAPTURE(label);
    reused.reset();
    const auto actual = test_render(reused);
    require_bit_exact(LaneSignals{actual[0]}, LaneSignals{expected[0]});
    require_bit_exact(LaneSignals{actual[1]}, LaneSignals{expected[1]});
  };
  {
    DirectString reused;
    reused.prepare();
    Spec other = default_spec(110.0);
    other.decay = 20.0f;
    other.brightness = 100.0f;
    other.position = 0.5f;
    other.dispersion = 1.0f;
    other.glide = 1.0f;
    const std::array<float, kParamCount> other_values = base_values(other);
    for (int block_start = 0; block_start < 24000; block_start += kBlock) {
      for (int j = 0; j < kBlock; ++j) {
        const int frame = block_start + j;
        set_row(reused, j, other_values,
                float(0.5 * std::sin(2.0 * kPi * 110.0 * double(frame) / kFs)));
      }
      reused.process(kBlock);
    }
    check_same(reused, "ordinary");
  }
  const std::array<float, 5> broken = {1.0e10f, 1.0e19f, 3.0e38f,
                                       std::numeric_limits<float>::infinity(),
                                       std::numeric_limits<float>::quiet_NaN()};
  for (float value : broken) {
    for (bool one_block : {false, true}) {
      DirectString reused;
      reused.prepare();
      const std::array<float, kParamCount> values = base_values(spec);
      constexpr int kWarmup = 12000;
      constexpr int kRecovery = 5 * kRate;
      const int total = kWarmup + 16 + kRecovery;
      for (int block_start = 0; block_start < total; block_start += kBlock) {
        for (int j = 0; j < kBlock; ++j) {
          const int frame = block_start + j;
          float input = float(0.25 * std::sin(2.0 * kPi * 220.0 * double(frame) / kFs));
          if (frame >= kWarmup && frame < kWarmup + 16 && (one_block || frame == kWarmup))
            input = value;
          set_row(reused, j, values, input);
        }
        reused.process(kBlock);
      }
      CAPTURE(value);
      CAPTURE(one_block);
      check_same(reused, "after absurd");
    }
  }
  {
    DirectString reused;
    reused.prepare();
    Spec ringing = default_spec(110.0);
    ringing.decay = 60.0f;
    ringing.brightness = 100.0f;
    ringing.position = 0.25f;
    ringing.glide = 1.0f;
    const std::array<float, kParamCount> values = base_values(ringing);
    for (int block_start = 0; block_start < 2400; block_start += kBlock) {
      for (int j = 0; j < kBlock; ++j) {
        const int frame = block_start + j;
        set_row(reused, j, values, frame == 0 ? 100.0f : 0.0f);
      }
      reused.process(kBlock);
    }
    check_same(reused, "mid glide");
  }
  {
    DirectString reused;
    reused.prepare();
    const std::array<float, kParamCount> values = base_values(spec);
    for (int block_start = 0; block_start < 240; block_start += kBlock) {
      for (int j = 0; j < kBlock; ++j) {
        const int frame = block_start + j;
        auto stepped = values;
        stepped[String::kPitch] = float(note_for_hz(110.0));
        set_row(reused, j, frame < 120 ? values : stepped, frame == 0 ? 1.0f : 0.0f);
      }
      reused.process(kBlock);
    }
    check_same(reused, "mid pitch slew");
  }
}

TEST_CASE("string changes: four Lanes equal the same Voice alone bit for bit with absurd input") {
  constexpr int kFrames = 9600;
  std::array<Spec, 4> specs = {
      Spec{55.0, 3.0f, 20.0f, 0.2f, 0, 0.1f, 0.2f},
      Spec{110.0, 0.5f, 100.0f, 0.5f, 1, 0.5f, 0.0f},
      Spec{220.0, 10.0f, 8.0f, 0.33f, 0, 0.8f, 0.8f},
      Spec{440.0, 1.0f, 40.0f, 0.025f, 1, 1.0f, 0.4f}};
  LaneSignals input(4, std::vector<float>(size_t(kFrames), 0.0f));
  for (int l = 0; l < 4; ++l) {
    input[size_t(l)][0] = 1.0f;
    for (int i = 600; i < kFrames; i += 600) input[size_t(l)][size_t(i)] = 0.5f;
  }
  input[2][100] = std::numeric_limits<float>::quiet_NaN();
  for (int i = 200; i < 216; ++i) input[2][size_t(i)] = 3.0e38f;
  input[2][300] = std::numeric_limits<float>::infinity();
  input[2][400] = 1.0e10f;
  LaneSignals pitch(4, std::vector<float>(size_t(kFrames)));
  LaneSignals decay(4, std::vector<float>(size_t(kFrames)));
  LaneSignals brightness(4, std::vector<float>(size_t(kFrames)));
  LaneSignals position(4, std::vector<float>(size_t(kFrames)));
  LaneSignals ends(4, std::vector<float>(size_t(kFrames)));
  LaneSignals dispersion(4, std::vector<float>(size_t(kFrames)));
  LaneSignals glide(4, std::vector<float>(size_t(kFrames)));
  for (int l = 0; l < 4; ++l) {
    std::fill(pitch[l].begin(), pitch[l].end(), float(note_for_hz(specs[size_t(l)].f0)));
    std::fill(decay[l].begin(), decay[l].end(), specs[size_t(l)].decay);
    std::fill(brightness[l].begin(), brightness[l].end(), specs[size_t(l)].brightness);
    std::fill(position[l].begin(), position[l].end(), specs[size_t(l)].position);
    std::fill(ends[l].begin(), ends[l].end(), float(specs[size_t(l)].ends));
    std::fill(dispersion[l].begin(), dispersion[l].end(), specs[size_t(l)].dispersion);
    std::fill(glide[l].begin(), glide[l].end(), specs[size_t(l)].glide);
  }
  ModuleRig group = ModuleRig::of<String>(
      RigConfig{.lanes = 4, .block = kBlock, .sample_rate = 48000.0f, .seed = 35});
  group.set_inlet(String::kIn, input);
  group.set_param(String::kPitch, pitch);
  group.set_param(String::kDecay, decay);
  group.set_param(String::kBrightness, brightness);
  group.set_param(String::kPosition, position);
  group.set_param(String::kEnds, ends);
  group.set_param(String::kDispersion, dispersion);
  group.set_param(String::kTensionGlide, glide);
  std::vector<RigResult> results;
  results.push_back(group.run(kFrames));
  for (int l = 0; l < 4; ++l) {
    ModuleRig single = ModuleRig::of<String>(
        RigConfig{.lanes = 1, .block = kBlock, .sample_rate = 48000.0f, .seed = 35});
    single.set_inlet(String::kIn, LaneSignals{input[size_t(l)]});
    single.set_param(String::kPitch, LaneSignals{pitch[size_t(l)]});
    single.set_param(String::kDecay, LaneSignals{decay[size_t(l)]});
    single.set_param(String::kBrightness, LaneSignals{brightness[size_t(l)]});
    single.set_param(String::kPosition, LaneSignals{position[size_t(l)]});
    single.set_param(String::kEnds, LaneSignals{ends[size_t(l)]});
    single.set_param(String::kDispersion, LaneSignals{dispersion[size_t(l)]});
    single.set_param(String::kTensionGlide, LaneSignals{glide[size_t(l)]});
    results.push_back(single.run(kFrames));
  }
  for (int l = 0; l < 4; ++l) {
    CAPTURE(l);
    for (int outlet : {int(String::kLeft), int(String::kRight)}) {
      CAPTURE(outlet);
      require_bit_exact(LaneSignals{results[0].outlets[size_t(outlet)][size_t(l)]},
                        LaneSignals{results[size_t(l + 1)].outlets[size_t(outlet)][0]});
      const auto& x = results[0].outlets[size_t(outlet)][size_t(l)];
      const auto scan = pmo::analyze::scan_non_finite(x);
      CHECK(scan.nan_count == 0);
      CHECK(scan.pos_inf_count == 0);
      CHECK(scan.neg_inf_count == 0);
    }
  }
}

TEST_CASE("string changes: process allocates and frees nothing") {
  const pmo::RegistryEntry entry = pmo::entry_of<String>();
  for (int lanes : {1, 4, 5}) {
    for (int block : {1, 16, 64}) {
      std::unique_ptr<pmo::ModuleInstance> instance = entry.make(lanes);
      instance->prepare(pmo::Setup{48000.0f, block});
      const int groups = pmo::groups_for(lanes);
      const int n_in = 1;
      const int n_param = kParamCount;
      const int n_out = 2;
      std::vector<std::vector<f4>> in{std::vector<f4>(size_t(block), f4(0.1f))};
      std::vector<std::vector<f4>> params(static_cast<size_t>(n_param),
                                          std::vector<f4>(static_cast<size_t>(block)));
      for (int p = 0; p < n_param; ++p) {
        const float value = p == String::kEnds ? 0.0f
                                              : p == String::kPitch ? 57.0f
                                              : p == String::kDecay ? 2.0f
                                              : p == String::kBrightness ? 10.0f
                                              : p == String::kPosition ? 0.25f : 0.5f;
        std::fill(params[size_t(p)].begin(), params[size_t(p)].end(), f4(value));
      }
      std::vector<std::vector<f4>> out(static_cast<size_t>(n_out),
                                       std::vector<f4>(static_cast<size_t>(block)));
      std::vector<const f4*> in_ptrs(size_t(n_in), nullptr);
      std::vector<const f4*> param_ptrs(size_t(n_param), nullptr);
      std::vector<f4*> out_ptrs(size_t(n_out), nullptr);
      for (int i = 0; i < n_in; ++i) in_ptrs[size_t(i)] = in[size_t(i)].data();
      for (int p = 0; p < n_param; ++p) param_ptrs[size_t(p)] = params[size_t(p)].data();
      for (int o = 0; o < n_out; ++o) out_ptrs[size_t(o)] = out[size_t(o)].data();
      std::unique_ptr<bool[]> connected(new bool[size_t(n_in)]);
      connected[0] = true;
      std::vector<pmo::LaneBits> steady(size_t(n_param), 0);
      pmo::Rng rngs[pmo::kLanes];
      pmo::Transport transport;
      pmo::GroupSignals signals{};
      signals.frames = block;
      signals.inlets = in_ptrs.data();
      signals.connected = connected.get();
      signals.params = param_ptrs.data();
      signals.steady = steady.data();
      signals.outlets = out_ptrs.data();
      signals.rngs = rngs;
      signals.transport = &transport;
      g_news.store(0, std::memory_order_relaxed);
      g_frees.store(0, std::memory_order_relaxed);
      g_count_allocations.store(true, std::memory_order_relaxed);
      for (int round = 0; round < 8; ++round) {
        for (int g = 0; g < groups; ++g) {
          const int existing = std::min(pmo::kLanes, lanes - g * pmo::kLanes);
          const pmo::LaneBits active = pmo::LaneBits((1u << existing) - 1u);
          instance->process(g, active, signals);
        }
      }
      g_count_allocations.store(false, std::memory_order_relaxed);
      CAPTURE(lanes);
      CAPTURE(block);
      CHECK(g_news.load(std::memory_order_relaxed) == 0);
      CHECK(g_frees.load(std::memory_order_relaxed) == 0);
    }
  }
}

TEST_CASE("string changes: slew, glide release, glide law and Open floor limits") {
  check_glide_polynomials();
  double glide_samples = 0.0;
  double glide_ratio = 0.0;
  double glide_tau = 0.0;
  {
    pmo::string::PassiveDelay delay;
    delay.prepare(300);
    (void)delay.read(100.0f);
    int samples = 0;
    while (samples < 2000 && delay.delay() != 250.0f) {
      (void)delay.read(250.0f);
      ++samples;
    }
    glide_samples = double(samples);
    CAPTURE(samples);
    CAPTURE(delay.delay());
    CHECK(delay.delay() == 250.0f);
    CHECK(samples <= 400);
  }
  {
    Spec spec = default_spec(440.0);
    spec.decay = 0.2f;
    spec.brightness = 100.0f;
    spec.position = 0.25f;
    spec.glide = 1.0f;
    constexpr int kFrames = 12000;
    const RigResult result = render_constant(spec, kFrames, impulse_lanes(1, kFrames));
    const auto& x = result.outlets[size_t(String::kLeft)][0];
    const auto hz_at = [&](int start, int length) {
      const std::vector<float> window(x.begin() + start, x.begin() + start + length);
      return projected_f0(window, kFs, 440.0);
    };
    const double first = std::abs(cents_offset(hz_at(2880, 2048), 440.0));
    const double second = std::abs(cents_offset(hz_at(7680, 2048), 440.0));
    const double ratio = first > 0.0 ? second / first : 0.0;
    const double tau_ms = ratio > 0.0 && ratio < 1.0 ? 100.0 / (-std::log(ratio)) : 0.0;
    glide_ratio = ratio;
    glide_tau = tau_ms;
    CAPTURE(first);
    CAPTURE(second);
    CAPTURE(ratio);
    CAPTURE(tau_ms);
    CHECK(ratio >= std::exp(-100.0 / 55.0) * 0.7);
    CHECK(ratio <= std::exp(-100.0 / 50.0) * 1.4);
    CHECK(tau_ms >= 40.0);
    CHECK(tau_ms <= 62.0);
  }
  {
    Spec spec = default_spec(7000.0);
    spec.decay = 60.0f;
    spec.brightness = 100.0f;
    spec.position = 0.3f;
    spec.ends = 1;
    constexpr int kFrames = 4800;
    const RigResult result = render_constant(spec, kFrames, impulse_lanes(1, kFrames));
    const auto& x = result.outlets[size_t(String::kLeft)][0];
    double early = 0.0;
    double late = 0.0;
    for (int i = 0; i < 24; ++i) early = std::max(early, std::abs(double(x[size_t(i)])));
    for (int i = 144; i < 4800; ++i) late = std::max(late, std::abs(double(x[size_t(i)])));
    CAPTURE(early);
    CAPTURE(late);
    CHECK(early >= 0.1);
    CHECK(late <= 1.0e-4);
    std::printf("CHANGES_LIMITS slew_samples=%.0f glide_ratio=%.6f glide_tau_ms=%.3f open_early=%.6g "
                "open_late=%.6g\n",
                glide_samples, glide_ratio, glide_tau, early, late);
  }
}
