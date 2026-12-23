// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <limits>
#include <vector>

#include <pmo/module_instance.h>

#include "string_modulation.h"
#include "string_solve.h"
#include "support/parallel.h"

using namespace pmot::string_modulation;
using pmot::string_solve::kPi;
using pmot::string_solve::Loop;
using pmot::string_solve::solve;
using pmot::string_solve::Still;

namespace {

double note_of(double hz) { return 69.0 + 12.0 * std::log2(hz / 440.0); }
double cents(double measured, double expected) { return 1200.0 * std::log2(measured / expected); }

Setting plucked(double hz, double decay, double brightness, double position, bool open = false,
                double dispersion = 0.0, double glide = 0.0, double sample_rate = 48000.0) {
  Setting s;
  s.sample_rate = sample_rate;
  s.base = {double(float(note_of(hz))), decay, brightness, position, open ? 1.0 : 0.0,
            dispersion, glide};
  return s;
}

Still still_of(const Setting& s) {
  Still still;
  still.sample_rate = s.sample_rate;
  still.f0 = 440.0 * std::pow(2.0, (s.base[String::kPitch] - 69.0) / 12.0);
  still.decay = double(float(s.base[String::kDecay]));
  still.brightness = double(float(s.base[String::kBrightness]));
  still.position = double(float(s.base[String::kPosition]));
  still.open = s.base[String::kEnds] != 0.0;
  still.dispersion = double(float(s.base[String::kDispersion]));
  return still;
}

std::vector<float> render_with(const Setting& s, int block, const std::vector<float>& input,
                               int param, const std::function<double(int)>& value) {
  using namespace pmo::testing;
  const int frames = int(input.size());
  ModuleRig rig = ModuleRig::of<String>(
      RigConfig{.lanes = 1, .block = block, .sample_rate = float(s.sample_rate), .seed = 35});
  rig.set_inlet(String::kIn, {input});
  for (int p = 0; p < kParams; ++p) {
    std::vector<float> signal = movement(s, p, frames);
    if (p == param)
      for (int i = 0; i < frames; ++i) signal[size_t(i)] = float(value(i));
    rig.set_param(p, {signal});
  }
  return rig.run(frames).outlets[size_t(String::kLeft)][0];
}

std::vector<float> one_impulse(int frames, float level = 1.0f) {
  std::vector<float> x(size_t(frames), 0.0f);
  x[0] = level;
  return x;
}

double peak_between(const std::vector<float>& x, int first, int last) {
  double peak = 0.0;
  for (int i = first; i < last; ++i) peak = std::max(peak, double(std::fabs(x[size_t(i)])));
  return peak;
}

struct Partial {
  double phase = 0.0;
  double level = 0.0;
};

Partial partial_at(const std::vector<float>& x, int start, int length, double turns_per_sample) {
  double re = 0.0, im = 0.0, weight = 0.0;
  for (int i = 0; i < length; ++i) {
    const double w = 0.5 - 0.5 * std::cos(2.0 * kPi * (double(i) + 0.5) / double(length));
    const double angle = 2.0 * kPi * turns_per_sample * double(start + i);
    re += w * double(x[size_t(start + i)]) * std::cos(angle);
    im -= w * double(x[size_t(start + i)]) * std::sin(angle);
    weight += w;
  }
  return {std::atan2(im, re), 2.0 * std::hypot(re, im) / weight};
}

double hz_near(const std::vector<float>& x, double sample_rate, int start, int length, int hop,
               double hz) {
  for (int round = 0; round < 8; ++round) {
    const double f = hz / sample_rate;
    double turn = partial_at(x, start + hop, length, f).phase - partial_at(x, start, length, f).phase;
    turn -= 2.0 * kPi * std::round(turn / (2.0 * kPi));
    hz += turn / (2.0 * kPi) * sample_rate / double(hop);
  }
  return hz;
}

double t60_of(const std::vector<float>& x, double sample_rate, double hz) {
  const int length = int(std::lround(6.0 * sample_rate / hz));
  const int hop = length / 6;
  double st = 0.0, sy = 0.0, stt = 0.0, sty = 0.0, n = 0.0, top = -300.0;
  std::vector<double> levels;
  for (int start = 0; start + length <= int(x.size()); start += hop) {
    levels.push_back(20.0 * std::log10(partial_at(x, start, length, hz / sample_rate).level + 1e-15));
    top = std::max(top, levels.back());
  }
  for (size_t i = 0; i < levels.size(); ++i) {
    if (levels[i] < top - 45.0 || levels[i] > top - 1.0) continue;
    const double t = double(i) * double(hop) / sample_rate;
    st += t;
    sy += levels[i];
    stt += t * t;
    sty += t * levels[i];
    n += 1.0;
  }
  if (n < 3.0) return 0.0;
  return -60.0 / ((n * sty - st * sy) / (n * stt - st * st));
}

Setting moved(Setting s, int param, double depth, double hz, int shape = 0) {
  s.move[size_t(param)] = {shape, hz, depth, 0.0};
  return s;
}

}

TEST_CASE("string energy: the audit's audio-rate modulations die away at blocks 1 and 16") {
  struct Audit {
    const char* name;
    Setting setting;
  };
  const Setting middle = plucked(220.0, 2.0, 8.0, 0.25, false, 0.5);
  const Setting high = plucked(880.0, 2.0, 8.0, 0.25);
  const std::vector<Audit> audits = {
      {"dispersion", moved(middle, String::kDispersion, 0.05, 440.0)},
      {"pitch", moved(middle, String::kPitch, 0.5, 440.0)},
      {"brightness", moved(middle, String::kBrightness, 4.0, 440.0)},
      {"position", moved(high, String::kPosition, 0.1, 1760.0)}};
  std::vector<Verdict> verdicts(audits.size() * 2);
  pmot::parallel_for(int(verdicts.size()), [&](int i) {
    const auto x = render_impulse(audits[size_t(i / 2)].setting, 20 * 48000, i % 2 ? 16 : 1);
    verdicts[size_t(i)] = judge(x, 48000.0);
  });
  for (size_t i = 0; i < verdicts.size(); ++i) {
    const Verdict& v = verdicts[i];
    CAPTURE(audits[i / 2].name);
    CAPTURE(i % 2 ? 16 : 1);
    CAPTURE(v.peak);
    CHECK(v.finite);
    CHECK(v.peak <= 1.5);
    CHECK(v.regrowth_db <= 0.0);
    CHECK(v.final_db <= -60.0);
  }
}

TEST_CASE("string energy: modulating each Parameter at and around the string's Pitch never adds energy") {
  std::vector<Setting> settings;
  int turn = 0;
  for (double hz : {55.0, 220.0, 880.0, 1760.0})
    for (int param : {int(String::kPitch), int(String::kDecay), int(String::kBrightness),
                      int(String::kPosition), int(String::kDispersion), int(String::kTensionGlide)})
      for (double ratio : {0.5, 1.0, 1.003, 2.0, 3.0, 4.0})
        for (double share : {0.5, 0.01}) {
          const std::array<double, 3> rates = {44100.0, 48000.0, 96000.0};
          Setting s = plucked(hz, 60.0, 100.0, 0.3, turn % 2 == 1, turn % 3 ? 0.4 : 0.0, 0.5,
                              rates[size_t(turn % 3)]);
          settings.push_back(moved(s, param, share * (high_of(param) - low_of(param)), ratio * hz,
                                   turn % 5 < 3 ? turn % 5 : 0));
          ++turn;
        }
  std::vector<Verdict> verdicts(settings.size());
  pmot::parallel_for(int(settings.size()), [&](int i) {
    const Setting& s = settings[size_t(i)];
    verdicts[size_t(i)] = judge(render_impulse(s, int(4.0 * s.sample_rate) / 16 * 16), s.sample_rate);
  });
  double worst = -200.0, peak = 0.0;
  for (size_t i = 0; i < verdicts.size(); ++i) {
    const Verdict& v = verdicts[i];
    CAPTURE(describe(settings[i]));
    CAPTURE(v.regrowth_db);
    CHECK(v.finite);
    CHECK(v.peak <= 4.0);
    CHECK(v.regrowth_db <= 1.0);
    worst = std::max(worst, v.regrowth_db);
    peak = std::max(peak, v.peak);
  }
  std::printf("ENERGY_GRID renders=%zu worst_regrowth_db=%.3f peak=%.3f\n", verdicts.size(), worst, peak);
}

TEST_CASE("string energy: random settings with everything moving stay finite and die away") {
  Generator generate(35);
  std::vector<Setting> settings;
  for (int i = 0; i < 600; ++i) settings.push_back(generate.setting());
  std::vector<Verdict> verdicts(settings.size());
  pmot::parallel_for(int(settings.size()), [&](int i) {
    const Setting& s = settings[size_t(i)];
    verdicts[size_t(i)] = judge(render_impulse(s, int(6.0 * s.sample_rate) / 16 * 16), s.sample_rate);
  });
  double loudest = -200.0, peak = 0.0;
  for (size_t i = 0; i < verdicts.size(); ++i) {
    const Verdict& v = verdicts[i];
    CAPTURE(describe(settings[i]));
    CHECK(v.finite);
    CHECK(v.peak <= 4.0);
    CHECK(v.final_db <= -3.0);
    loudest = std::max(loudest, v.final_db);
    peak = std::max(peak, v.peak);
  }
  std::printf("ENERGY_RANDOM renders=%zu loudest_final_db=%.3f peak=%.3f\n", verdicts.size(), loudest, peak);
}

TEST_CASE("string energy: slow vibrato keeps the asked Decay") {
  const Setting still = plucked(220.0, 60.0, 100.0, 0.25);
  const auto level = [&](double depth) {
    const auto x = render_impulse(moved(still, String::kPitch, depth, 5.0), 8 * 48000);
    double power = 0.0;
    for (int i = 7 * 48000; i < 8 * 48000; ++i) power += double(x[size_t(i)]) * double(x[size_t(i)]);
    return 10.0 * std::log10(power);
  };
  const double reference = level(0.0);
  for (double depth : {0.5, 2.0}) {
    CAPTURE(depth);
    CHECK(std::abs(level(depth) - reference) <= 0.25);
  }
}

TEST_CASE("string energy: a glide moves the level with the square root of the frequency") {
  const Setting still = plucked(220.0, 60.0, 100.0, 0.25);
  const auto x = render_with(still, 16, one_impulse(3 * 48000), String::kPitch, [](int i) {
    return 57.0 + 12.0 * std::clamp(double(i - 48000) / 24000.0, 0.0, 1.0);
  });
  const double before = partial_at(x, 38400, 8192, 220.0 / 48000.0).level;
  const double after = partial_at(x, 74400, 8192, 440.0 / 48000.0).level;
  const double db = 20.0 * std::log10(after / before);
  CAPTURE(db);
  CHECK(std::abs(db - (3.01 - 60.0 * 36000.0 / 48000.0 / 60.0)) <= 0.5);
}

TEST_CASE("string energy: Tension Glide never starts more than 100 cents sharp and follows its law") {
  double sharpest = 0.0;
  for (int seed = 0; seed < 8; ++seed) {
    for (float level : {1.0f, 30.0f}) {
      std::mt19937 random{uint32_t(seed)};
      std::uniform_real_distribution<float> uniform(-level, level);
      std::vector<float> input(24000, 0.0f);
      for (int i = 0; i < 960; ++i) input[size_t(i)] = uniform(random);
      const auto x = render(plucked(440.0, 2.0, 8.0, 0.25, false, 0.0, 1.0), 24000, 16, input);
      const double sharp = cents(hz_near(x, 48000.0, 970, 1500, 160, 455.0), 440.0);
      CAPTURE(seed);
      CAPTURE(level);
      CAPTURE(sharp);
      CHECK(sharp >= 0.0);
      CHECK(sharp <= 100.0);
      sharpest = std::max(sharpest, sharp);
    }
  }
  CHECK(sharpest >= 80.0);
  const auto law = [](double level) {
    return level <= 1.0 ? 60.0 * level : 60.0 + 35.0 * (level - 1.0) / (level - 1.0 + 35.0 / 60.0);
  };
  for (float amplitude : {0.3f, 1.0f, 3.0f, 10.0f, 100.0f}) {
    const auto x = render(plucked(110.0, 60.0, 20.0, 0.5, false, 0.0, 1.0), 48000, 16,
                          one_impulse(48000, amplitude));
    const double sharp = cents(hz_near(x, 48000.0, 9600, 4096, 436, 111.0), 110.0);
    const double level = peak_between(x, 9600, 14132);
    CAPTURE(amplitude);
    CAPTURE(level);
    CAPTURE(sharp);
    CAPTURE(law(level));
    CHECK(sharp <= 100.0);
    CHECK(std::abs(sharp - law(level)) <= 0.12 * law(level) + 1.0);
  }
}

TEST_CASE("string energy: Dispersion through 0 replays nothing and ramps up without a click") {
  for (bool open : {false, true}) {
    CAPTURE(open);
    const Setting s = plucked(220.0, 0.3, 8.0, 0.25, open);
    const auto x = render_with(s, 16, one_impulse(4 * 48000), String::kDispersion, [](int i) {
      return i < 4800 || i >= 96000 ? 0.5 : 0.0;
    });
    const double pluck = peak_between(x, 0, 4800);
    const double before = peak_between(x, 90000, 96000);
    const double after = peak_between(x, 96000, 4 * 48000);
    CAPTURE(pluck);
    CAPTURE(before);
    CAPTURE(after);
    CHECK(after <= 1.0e-5 * pluck);

    const Setting ringing = plucked(220.0, 2.0, 8.0, 0.25, open);
    const auto edge = [](const std::vector<float>& y, int first, int last) {
      double most = 0.0;
      for (int i = first; i < last; ++i)
        most = std::max(most, std::abs(double(y[size_t(i)]) - 3.0 * double(y[size_t(i - 1)]) +
                                       3.0 * double(y[size_t(i - 2)]) - double(y[size_t(i - 3)])));
      return most;
    };
    for (double target : {0.005, 0.05, 0.5}) {
      const auto y = render_with(ringing, 16, one_impulse(48000), String::kDispersion, [&](int i) {
        return target * std::clamp(double(i - 12000) / 2400.0, 0.0, 1.0);
      });
      const double click = edge(y, 12000, 15000) / peak_between(y, 9600, 12000);
      CAPTURE(target);
      CAPTURE(click);
      CHECK(click <= 0.05);
    }
  }
}

TEST_CASE("string energy: T60 follows Decay at every Dispersion and both Ends") {
  struct Task {
    Setting setting;
    double hz = 0.0;
    double measured = 0.0;
  };
  std::vector<Task> tasks;
  for (double hz : {55.0, 110.0, 220.0, 440.0, 880.0, 1760.0})
    for (bool open : {false, true})
      for (double dispersion : {0.0, 0.002, 0.01, 0.05, 0.1, 0.25, 0.5, 0.75, 1.0})
        for (double decay : {0.5, 2.0})
          for (double brightness : {30.0, 100.0})
            tasks.push_back({plucked(hz, decay, brightness, 0.3, open, dispersion), hz, 0.0});
  pmot::parallel_for(int(tasks.size()), [&](int i) {
    Task& t = tasks[size_t(i)];
    const int frames = int(t.setting.base[String::kDecay] * 48000.0);
    t.measured = t60_of(render_impulse(t.setting, frames), 48000.0, t.hz);
  });
  double worst_low = 0.0, worst_high = 0.0;
  for (const Task& t : tasks) {
    const double decay = t.setting.base[String::kDecay];
    const double error = std::abs(t.measured / decay - 1.0);
    CAPTURE(describe(t.setting));
    CAPTURE(t.measured);
    CHECK(error <= (t.hz > 880.0 ? 0.10 : 0.05));
    (t.hz > 880.0 ? worst_high : worst_low) = std::max(t.hz > 880.0 ? worst_high : worst_low, error);
  }
  std::printf("T60_DISPERSION worst_to_880=%.4f worst_at_1760=%.4f\n", worst_low, worst_high);
}

TEST_CASE("string energy: a still string matches a direct solve of its loop sample by sample") {
  struct Task {
    Setting setting;
    double error = 0.0;
  };
  std::vector<Task> tasks;
  int turn = 0;
  for (double hz : {41.2, 220.0, 880.0, 3520.0})
    for (bool open : {false, true})
      for (double dispersion : {0.0, 0.003, 0.2, 1.0})
        for (double brightness : {2.0, 8.0, 100.0})
          for (double decay : {0.1, 20.0}) {
            const std::array<double, 3> positions = {0.02, 0.18, 0.5};
            const std::array<double, 3> rates = {44100.0, 48000.0, 96000.0};
            tasks.push_back({plucked(hz, decay, brightness, positions[size_t(turn % 3)], open,
                                     dispersion, 0.0, rates[size_t(turn / 3 % 3)]),
                             0.0});
            ++turn;
          }
  pmot::parallel_for(int(tasks.size()), [&](int i) {
    Task& t = tasks[size_t(i)];
    constexpr int kFrames = 8192;
    const auto x = render_impulse(t.setting, kFrames);
    const auto y = pmot::string_solve::impulse_response(solve(still_of(t.setting)), kFrames);
    double worst = 0.0, peak = 0.0;
    for (size_t k = 0; k < y.size(); ++k) {
      worst = std::max(worst, std::abs(double(x[k]) - y[k]));
      peak = std::max(peak, std::abs(y[k]));
    }
    t.error = worst / peak;
  });
  double worst = 0.0;
  for (const Task& t : tasks) {
    CAPTURE(describe(t.setting));
    CAPTURE(t.error);
    CHECK(t.error <= 1.5e-3);
    worst = std::max(worst, t.error);
  }
  std::printf("STILL_SOLVE strings=%zu worst_error=%.3g\n", tasks.size(), worst);
}

TEST_CASE("string energy: each Parameter moved alone is heard and does not depend on the block size") {
  const Setting base = plucked(220.0, 2.0, 8.0, 0.25, false, 0.4, 0.5);
  constexpr int kFrames = 24000;
  const auto still = render_impulse(base, kFrames, 64);
  const std::array<double, kParams> target = {58.0, 0.5, 30.0, 0.4, 1.0, 0.8, 1.0};
  for (int p = 0; p < kParams; ++p) {
    CAPTURE(String::info.params[size_t(p)].id);
    const auto stepped = [&](int i) {
      return (i / 1024) % 3 == 1 ? target[size_t(p)] : base.base[size_t(p)];
    };
    const auto one = render_with(base, 1, one_impulse(kFrames), p, stepped);
    const auto many = render_with(base, 64, one_impulse(kFrames), p, stepped);
    CHECK(one == many);
    double difference = 0.0;
    for (int i = 1024; i < 4096; ++i)
      difference = std::max(difference, double(std::fabs(one[size_t(i)] - still[size_t(i)])));
    CAPTURE(difference);
    CHECK(difference >= 1.0e-3);
  }
}

TEST_CASE("string energy: high strings keep their Pitch at every Dispersion where the loop still fits") {
  for (bool open : {false, true})
    for (double hz : {2500.0, 3520.0, 4000.0})
      for (double dispersion : {0.0, 0.002, 0.01, 0.1, 0.5, 1.0}) {
        const Setting s = plucked(hz, 2.0, 100.0, 0.5, open, dispersion, 0.0, 44100.0);
        const auto x = render_impulse(s, 24000);
        const double error = cents(hz_near(x, 44100.0, 512, 4096, 40, hz), hz);
        CAPTURE(open);
        CAPTURE(hz);
        CAPTURE(dispersion);
        CAPTURE(error);
        CHECK(std::abs(error) <= 4.0);
      }
}

TEST_CASE("string energy: a moving delay never emits more energy than it took in") {
  using pmo::string::PassiveDelay;
  std::vector<double> excess(240, 0.0);
  std::vector<double> emitted(240, 0.0);
  pmot::parallel_for(240, [&](int i) {
    std::mt19937 random{uint32_t(i)};
    std::uniform_real_distribution<double> uniform(-1.0, 1.0);
    const double centre = 1.0 + 60.0 * std::pow(uniform(random), 2.0);
    const double depth = centre * std::pow(10.0, 1.5 * uniform(random) - 1.0);
    const double turns = 0.5 * std::pow(10.0, 1.7 * uniform(random) - 1.7);
    const double tone = 0.25 * (1.0 + uniform(random));
    PassiveDelay delay;
    delay.prepare(256);
    double in = 0.0, out = 0.0;
    double last = 0.0;
    for (int n = 0; n < 40000; ++n) {
      const double wave = std::sin(2.0 * kPi * turns * double(n));
      const double shape = i % 3 == 0 ? wave : i % 3 == 1 ? (wave > 0.0 ? 1.0 : -1.0) : uniform(random);
      const float target = float(std::clamp(centre + depth * shape, 1.0, 250.0));
      last = double(delay.read(target));
      out += last * last;
      const double feed = i % 4 == 0 ? uniform(random)
                          : i % 4 == 1 ? (n % 97 == 0 ? 1.0 : 0.0)
                          : i % 4 == 2 ? std::sin(2.0 * kPi * tone * double(n))
                                       : last * 0.999 + (n < 50 ? uniform(random) : 0.0);
      delay.push(float(feed));
      in += double(float(feed)) * double(float(feed));
      excess[size_t(i)] = std::max(excess[size_t(i)], (out + delay.stored_energy()) / in - 1.0);
    }
    emitted[size_t(i)] = out / in;
  });
  double most = 0.0;
  for (size_t i = 0; i < excess.size(); ++i) {
    CAPTURE(i);
    CAPTURE(excess[i]);
    CHECK(excess[i] <= 2.0e-5);
    most = std::max(most, emitted[i]);
  }
  CHECK(most >= 0.9);
}

TEST_CASE("string energy: a still or slowly moving delay is a plain power-corrected interpolation") {
  using pmo::string::PassiveDelay;
  for (double hz : {0.0, 0.5, 5.0, 30.0}) {
    for (double centre : {1.4, 2.7, 109.3}) {
      std::mt19937 random{7u};
      std::uniform_real_distribution<double> uniform(-1.0, 1.0);
      PassiveDelay delay;
      delay.prepare(256);
      std::vector<double> fed;
      double worst = 0.0, before = 0.0, low = 0.0;
      for (int n = 0; n < 96000; ++n) {
        const float target =
            float(centre + 0.03 * centre * std::sin(2.0 * kPi * hz * double(n) / 48000.0));
        const double y = double(delay.read(target));
        double expected = 0.0;
        const int order = target < 2.0f ? 4 : 6;
        const int whole = int(target);
        const int first = order == 4 ? whole - 1 : whole - 2;
        for (int j = 0; j < order; ++j) {
          double w = 1.0;
          for (int k = 0; k < order; ++k)
            if (k != j) w *= (double(target) - double(first + k)) / double(j - k);
          const int at = n - 1 - first - j;
          if (at >= 0) expected += w * fed[size_t(at)];
        }
        if (n > 0) expected *= std::sqrt(1.0 - (double(target) - before));
        before = double(target);
        worst = std::max(worst, std::abs(y - expected));
        low += 0.2 * (uniform(random) - low);
        delay.push(float(low));
        fed.push_back(double(float(low)));
      }
      CAPTURE(hz);
      CAPTURE(centre);
      CAPTURE(worst);
      CHECK(worst <= 2.0e-6);
    }
  }
}

TEST_CASE("string energy: what the loop stores never rises once the input is over") {
  constexpr int kSettings = 240;
  Generator generate(135);
  std::vector<Setting> settings;
  for (int i = 0; i < kSettings; ++i) settings.push_back(generate.setting());
  std::vector<double> rises(settings.size(), 0.0);
  std::vector<double> left(settings.size(), 0.0);
  pmot::parallel_for(kSettings, [&](int index) {
    const Setting& s = settings[size_t(index)];
    constexpr int kBlock = 16;
    const int frames = int(3.0 * s.sample_rate) / kBlock * kBlock;
    std::array<std::vector<float>, kParams> signals;
    for (int p = 0; p < kParams; ++p) signals[size_t(p)] = movement(s, p, frames);
    String string;
    string.prepare(pmo::Setup{float(s.sample_rate), kBlock});
    pmo::GroupSignals group;
    group.frames = kBlock;
    std::array<float, kBlock> in = {};
    std::array<float, 2 * kBlock> out;
    std::array<float, kParams * kBlock> params;
    double before = -1.0, first = 0.0;
    in[0] = 1.0f;
    for (int start = 0; start < frames; start += kBlock) {
      for (int p = 0; p < kParams; ++p)
        std::copy_n(signals[size_t(p)].begin() + start, kBlock, params.begin() + p * kBlock);
      string.process(pmo::LaneIo(group, 0, true, in.data(), params.data(), out.data(), kBlock));
      in[0] = 0.0f;
      const double energy = string.stored_energy();
      if (before > 1.0e-14) rises[size_t(index)] = std::max(rises[size_t(index)], energy / before - 1.0);
      if (double(start) >= 0.5 * s.sample_rate) before = energy;
      if (start == 0) first = energy;
    }
    left[size_t(index)] = before / first;
  });
  double worst = 0.0;
  for (size_t i = 0; i < settings.size(); ++i) {
    CAPTURE(describe(settings[i]));
    CAPTURE(rises[i]);
    CAPTURE(left[i]);
    CHECK(rises[i] <= 1.0e-6);
    CHECK(left[i] <= 0.9);
    worst = std::max(worst, rises[i]);
  }
  std::printf("STORED_ENERGY settings=%d worst_rise_per_block=%.3g\n", kSettings, worst);
}

TEST_CASE("string energy: a Pitch step lands on target from every frame of a block") {
  struct Step {
    double from = 57.0;
    double to = 64.0;
  };
  for (const Step step : {Step{57.0, 64.0}, Step{69.0, 45.0}, Step{45.0, 81.0}}) {
    for (int frame = 0; frame < 16; ++frame) {
      const auto x = render_with(plucked(220.0, 20.0, 30.0, 0.25), 16, one_impulse(24000),
                                 String::kPitch,
                                 [&](int i) { return i < 4800 + frame ? step.from : step.to; });
      const double wanted = 440.0 * std::pow(2.0, (step.to - 69.0) / 12.0);
      const double error = cents(hz_near(x, 48000.0, 4800 + 2400, 6144, 100, wanted), wanted);
      CAPTURE(step.from);
      CAPTURE(step.to);
      CAPTURE(frame);
      CAPTURE(error);
      CHECK(std::abs(error) <= 1.0);
    }
  }
}

TEST_CASE("string energy: Ends switched while the string rings turns to the other string's Pitch") {
  for (bool open : {false, true}) {
    const auto x = render_with(plucked(220.0, 20.0, 30.0, 0.2, open), 16, one_impulse(48000),
                               String::kEnds, [&](int i) { return (i < 4800) == open ? 1.0 : 0.0; });
    const double error = cents(hz_near(x, 48000.0, 14400, 8192, 200, 220.0), 220.0);
    CAPTURE(open);
    CAPTURE(error);
    CHECK(partial_at(x, 14400, 8192, 220.0 / 48000.0).level >= 1.0e-3);
    CHECK(std::abs(error) <= 1.0);
  }
}

TEST_CASE("string energy: an Open string above its range dies at once") {
  for (double sample_rate : {44100.0, 48000.0}) {
    const auto x = render_impulse(plucked(7000.0, 60.0, 100.0, 0.3, true, 0.0, 0.0, sample_rate), 4800);
    CHECK(peak_between(x, 0, 480) >= 0.1);
    CHECK(peak_between(x, 960, 4800) <= 1.0e-4);
  }
}

TEST_CASE("string energy: a reset string is a new string, even after input that is not a number") {
  using namespace pmo::testing;
  constexpr int kFrames = 9600;
  for (bool broken : {false, true}) {
    for (double hz : {24.0, 220.0, 3000.0, 5500.0}) {
      Setting s = plucked(hz, 5.0, 30.0, 0.02, false, 0.5, 1.0);
      const auto fresh = render_impulse(s, kFrames);
      std::vector<float> loud(size_t(kFrames), 0.0f);
      for (int i = 0; i < kFrames; ++i) loud[size_t(i)] = i % 97 < 40 ? 1.0f : -0.3f;
      if (broken) loud[size_t(kFrames / 3)] = std::numeric_limits<float>::infinity();
      ModuleRig rig = ModuleRig::of<String>(RigConfig{.lanes = 1, .block = 16, .seed = 35});
      Setting other = s;
      other.base[String::kPitch] += 7.0;
      other.base[String::kDispersion] = 0.9;
      for (int p = 0; p < kParams; ++p) rig.set_param(p, {movement(other, p, kFrames)});
      rig.set_inlet(String::kIn, {loud});
      (void)rig.run(kFrames);
      for (int p = 0; p < kParams; ++p) rig.set_param(p, {movement(s, p, kFrames)});
      rig.set_inlet(String::kIn, {one_impulse(kFrames)});
      CAPTURE(hz);
      CAPTURE(broken);
      CHECK(rig.run(kFrames).outlets[size_t(String::kLeft)][0] == fresh);
    }
  }
}

TEST_CASE("string energy: the longest silence covers the period and the delay still in use") {
  using namespace pmo::testing;
  const auto silence = [](double from, double to) {
    constexpr int kFrames = 48000;
    ModuleRig rig = ModuleRig::of<String>(RigConfig{.lanes = 1, .block = 16});
    Setting s = plucked(440.0, 2.0, 10.0, 0.25);
    rig.set_inlet(String::kIn, {one_impulse(kFrames)});
    for (int p = 0; p < kParams; ++p) {
      auto signal = movement(s, p, kFrames);
      if (p == String::kPitch)
        for (int i = 0; i < kFrames; ++i) signal[size_t(i)] = float(i < kFrames - 160 ? from : to);
      rig.set_param(p, {signal});
    }
    (void)rig.run(kFrames);
    return rig.max_silent_frames();
  };
  CHECK(silence(69.0, 69.0) == 110);
  CHECK(silence(33.0, 93.0) >= 700);
  CHECK(silence(93.0, 33.0) >= 872);
}

TEST_CASE("string energy: a reset delay holds no energy, even after input that is not a number") {
  for (float broken : {0.5f, std::numeric_limits<float>::infinity()}) {
    pmo::string::PassiveDelay delay;
    delay.prepare(256);
    for (int n = 0; n < 1000; ++n) {
      (void)delay.read(20.3f + 0.01f * float(n % 7));
      delay.push(n == 500 ? broken : 0.25f);
    }
    delay.reset();
    CAPTURE(broken);
    CHECK(delay.stored_energy() == 0.0);
  }
}
