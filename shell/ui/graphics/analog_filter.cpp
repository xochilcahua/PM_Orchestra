// SPDX-License-Identifier: GPL-3.0-or-later
#include <analog_filter/analog_filter.h>
#include <graphics/builders.h>
#include <graphics/response.h>

#include <cmath>
#include <complex>
#include <numbers>

namespace pmo::ui {

namespace {

using State = analog_filter::AnalogState<float>;
using Complex = std::complex<double>;
constexpr float kQuiet = 1e-3f;
constexpr int kDoublings = 14;
constexpr double kGrown = 100.0;
constexpr int kLevelSteps = 16;
constexpr double kSmallestPivot = 1e-30;
constexpr double kSilence = 1e-6;

std::vector<float*> memory_of(State& s, int model) {
  if (model == 0) {
    std::vector<float*> cells{&s.transistor.oldinput};
    for (int i = 0; i < 4; ++i) {
      cells.push_back(&s.transistor.z0[i]);
      cells.push_back(&s.transistor.z1[i]);
    }
    return cells;
  }
  if (model == 1) {
    std::vector<float*> cells;
    for (auto* pole : {&s.diode.hp1, &s.diode.hp2, &s.diode.hpfb, &s.diode.stage1, &s.diode.stage2, &s.diode.stage3,
                       &s.diode.stage4}) {
      cells.push_back(&pole->filter_state);
      cells.push_back(&pole->sat_state);
    }
    return cells;
  }
  return {&s.k35.lz, &s.k35.hz, &s.k35.z2};
}

struct QuietModel {
  size_t size = 0;
  std::vector<double> feedback;
  std::vector<double> from_input;
  std::vector<double> to_output;
  double direct = 0.0;

  QuietModel(State& state, int model) {
    const std::vector<float*> memory = memory_of(state, model);
    size = memory.size();
    feedback.resize(size * size);
    from_input.resize(size);
    to_output.resize(size);
    const auto step = [&](float x) {
      if (model == 0) return state.transistor.step(x);
      return model == 1 ? state.diode.step(x) : state.k35.step(x);
    };
    for (size_t column = 0; column <= size; ++column) {
      state.reset_all();
      if (column < size) *memory[column] = kQuiet;
      const double out = double(step(column == size ? kQuiet : 0.0f)) / double(kQuiet);
      (column < size ? to_output[column] : direct) = out;
      for (size_t row = 0; row < size; ++row)
        (column < size ? feedback[row * size + column] : from_input[row]) = double(*memory[row]) / double(kQuiet);
    }
  }

  bool settles() const {
    std::vector<double> power = feedback;
    std::vector<double> next(power.size());
    for (int i = 0; i < kDoublings; ++i) {
      double largest = 0.0;
      for (size_t r = 0; r < size; ++r)
        for (size_t c = 0; c < size; ++c) {
          double sum = 0.0;
          for (size_t m = 0; m < size; ++m) sum += power[r * size + m] * power[m * size + c];
          if (!std::isfinite(sum)) return false;
          next[r * size + c] = sum;
          largest = std::max(largest, std::abs(sum));
        }
      power.swap(next);
      if (i > kDoublings / 2 && largest > kGrown) return false;
    }
    return true;
  }

  float db_at(double cycles_per_sample) const {
    const Complex z = std::polar(1.0, 2.0 * std::numbers::pi * cycles_per_sample);
    std::vector<Complex> a(size * size);
    std::vector<Complex> x(from_input.begin(), from_input.end());
    for (size_t r = 0; r < size; ++r)
      for (size_t c = 0; c < size; ++c) a[r * size + c] = (r == c ? z : Complex(0.0)) - feedback[r * size + c];
    for (size_t p = 0; p < size; ++p) {
      size_t best = p;
      for (size_t r = p + 1; r < size; ++r)
        if (std::norm(a[r * size + p]) > std::norm(a[best * size + p])) best = r;
      if (std::norm(a[best * size + p]) < kSmallestPivot) continue;
      if (best != p) {
        for (size_t c = p; c < size; ++c) std::swap(a[p * size + c], a[best * size + c]);
        std::swap(x[p], x[best]);
      }
      for (size_t r = p + 1; r < size; ++r) {
        const Complex f = a[r * size + p] / a[p * size + p];
        if (f == Complex(0.0)) continue;
        for (size_t c = p; c < size; ++c) a[r * size + c] -= f * a[p * size + c];
        x[r] -= f * x[p];
      }
    }
    Complex out = direct;
    for (size_t r = size; r-- > 0;) {
      for (size_t c = r + 1; c < size; ++c) x[r] -= a[r * size + c] * x[c];
      x[r] = std::norm(a[r * size + r]) < kSmallestPivot ? Complex(0.0) : x[r] / a[r * size + r];
      out += to_output[r] * x[r];
    }
    const double size_out = std::abs(out);
    return float(20.0 * std::log10(std::isfinite(size_out) ? std::max(size_out, kSilence) : kSilence));
  }
};

State saturated(State state, int model, float level) {
  if (model == 0) {
    const float k = state.transistor.k * state.transistor.qadjust;
    state.transistor.drive_scaled *= level * (1.0f + 0.5f * k) / (1.0f + 0.5f * level * k);
    state.transistor.k *= level;
  } else if (model == 1) {
    state.diode.drive *= level;
    state.diode.resonance *= level;
  } else {
    state.k35.saturation *= level;
  }
  return state;
}

QuietModel steady_model(State state, int model) {
  const QuietModel quiet(state, model);
  if (quiet.settles()) return quiet;
  float settles_at = 0.0f, grows_at = 1.0f;
  for (int i = 0; i < kLevelSteps; ++i) {
    const float level = 0.5f * (settles_at + grows_at);
    State trial = saturated(state, model, level);
    (QuietModel(trial, model).settles() ? settles_at : grows_at) = level;
  }
  State held = saturated(state, model, settles_at);
  return QuietModel(held, model);
}

}

ModuleGraphic analog_filter_graphic(const GraphicSource& s) {
  State state;
  state.prepare_state(kGraphicSampleRate);
  const int model = s.choice("model");
  const float cutoff = s.value("cutoff");
  state.set_model(model, cutoff, s.value("resonance"), s.value("drive"));
  const QuietModel steady = steady_model(state, model);
  const auto db_at = [&](float note) {
    return steady.db_at(std::min(double(math::note_to_freq(note)) / kGraphicSampleRate, 0.499));
  };
  ModuleGraphic g;
  g.columns = response_columns();
  g.axis = kFilterRange.height(0.0f);
  g.fill_to = 0.0f;
  g.lines.push_back(response_line(kFilterRange, {cutoff}, db_at));
  g.handles.push_back(
      {"cutoff", "resonance", {cutoff / kHighestNote, kFilterRange.height(db_at(cutoff))}, kHighestNote, 1.0f});
  return g;
}

}
