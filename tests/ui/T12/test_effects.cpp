// SPDX-License-Identifier: GPL-3.0-or-later
#include "../T11/graphics_rig.h"
#include "../T11/spectrum.h"

using namespace graphictest;

namespace {

std::vector<float> sine(double hz, double amplitude, int frames, double rate = 48000.0) {
  std::vector<float> out;
  for (int i = 0; i < frames; ++i) out.push_back(float(amplitude * std::sin(2.0 * 3.14159265358979 * hz * i / rate)));
  return out;
}

double rms(const std::vector<float>& x, size_t from, size_t to) {
  double sum = 0.0;
  for (size_t i = from; i < to; ++i) sum += double(x[i]) * double(x[i]);
  return std::sqrt(sum / double(to - from));
}

double energy(const std::vector<float>& x, size_t from, size_t to) {
  double sum = 0.0;
  for (size_t i = from; i < to && i < x.size(); ++i) sum += double(x[i]) * double(x[i]);
  return sum;
}

}

TEST_CASE("EQ graphic: the curve is the level the Module gives a click at each frequency") {
  const pmo::PatchModule m = module_with("eq", {{"low_gain", 9.0}, {"bell1_freq", 70.0}, {"bell1_gain", -8.0},
                                                {"bell1_q", 3.0}, {"bell2_gain", 5.0}, {"high_gain", -6.0}});
  const ModuleGraphic g = graphic_of(m);
  std::vector<float> click(48000, 0.0f);
  click[0] = 1.0f;
  RealModule real(m);
  real.inlet("left", click);
  const std::vector<float> out = real.outlet("left", 48000);
  for (int note = 24; note <= 126; note += 3) {
    INFO("note ", note);
    CHECK(double(drawn_at(g.lines.at(0), float(note) / 135.0f)) * 30.0 - 15.0 ==
          doctest::Approx(magnitude_db(out, note_hz(note), 48000.0)).epsilon(0.0).scale(1.0).epsilon(0.1));
  }
  REQUIRE(g.handles.size() == 4);
  CHECK(double(g.handles[1].at.x) * 135.0 == doctest::Approx(70.0));
  CHECK(double(g.handles[1].at.y) * 30.0 - 15.0 == doctest::Approx(-8.0));
}

TEST_CASE("Drive graphic: a quick, smooth move to each input level lands on the curve") {
  constexpr double kRate = 6144000.0;
  constexpr int kLead = 400, kMove = 200, kSettled = 60;
  constexpr double kLevel = 0.9;
  for (int model = 0; model < 7; ++model)
    for (double bias : {0.0, 0.3})
      for (double drive : {0.0, 9.0}) {
        const pmo::PatchModule m = module_with(
            "drive", {{"model", model}, {"bias", bias}, {"drive", drive}, {"crush", 3.0}, {"level", kLevel}});
        const GraphicLine line = graphic_of(m).lines.at(0);
        const auto drawn = [&](double in) { return 2.0 * double(drawn_at(line, float(in * 0.5 + 0.5))) - 1.0; };
        const bool blocked = bias != 0.0 || model == 2 || model == 5;
        for (double in : {-0.95, -0.6, -0.33, 0.12, 0.45, 0.71, 0.97}) {
          INFO("model ", model, ", bias ", bias, ", drive ", drive, ", in ", in);
          std::vector<float> move(kLead + kMove + kSettled, float(in));
          for (int i = 0; i < kLead + kMove; ++i) {
            const double share = std::clamp(double(i - kLead) / kMove, 0.0, 1.0);
            move[size_t(i)] = float(in * (0.5 - 0.5 * std::cos(3.14159265358979 * share)));
          }
          RealModule real(m, float(kRate));
          real.inlet("in", move);
          const double out = double(real.outlet("out", int(move.size()))[move.size() - 1]);
          const double most = (model >= 3 && model <= 5 ? 2.0 : 1.0) * kLevel;
          const double expected = std::clamp(drawn(in) - (blocked ? drawn(0.0) : 0.0), -most, most);
          CHECK(std::abs(out - expected) < 0.03);
        }
      }
}

TEST_CASE("Drive graphic: Rate Crush holds every step as long as the Module does") {
  const pmo::PatchModule m = module_with("drive", {{"model", 7}, {"crush", 7.0}});
  const GraphicLine line = graphic_of(m).lines.at(0);
  std::vector<float> ramp;
  for (int i = 0; i < 64; ++i) ramp.push_back(float(i) / 32.0f - 1.0f);
  RealModule real(m);
  real.inlet("in", ramp);
  const std::vector<float> out = real.outlet("out", 64);
  int changes = 0;
  for (int i = 1; i < 64; ++i) changes += out[size_t(i)] != out[size_t(i - 1)];
  int steps = 0;
  for (size_t i = 1; i < line.points.size(); ++i) steps += line.points[i].y != line.points[i - 1].y;
  CHECK(std::abs(steps - changes) <= 1);
  CHECK(line.points[1].x == doctest::Approx(7.0f / 64.0f));
}

TEST_CASE("Compressor graphic: each band's curve is the settled level of a sine in that band") {
  struct Case {
    Params params;
    double hz;
    size_t line;
  };
  const Params three = {{"bands", 1},          {"low_upper_ratio", 8.0}, {"low_gain", 4.0},
                        {"mid_lower_ratio", 1.5}, {"high_upper_threshold", -30.0}, {"attack", 0.05}, {"release", 0.3}};
  const Case cases[] = {{{{"mid_upper_ratio", 6.0}, {"mix", 0.5}, {"output_gain", 6.0}, {"input_gain", -3.0},
                          {"attack", 0.05}, {"release", 0.3}}, 1000.0, 1},
                        {three, 30.0, 1},
                        {three, 15000.0, 2},
                        {three, 550.0, 3}};
  for (const Case& c : cases) {
    const pmo::PatchModule m = module_with("compressor", c.params);
    const GraphicLine line = graphic_of(m).lines.at(c.line);
    for (double in_db : {-50.0, -42.0, -28.0, -15.0, -4.0}) {
      INFO(c.hz, " Hz at ", in_db, " dB");
      const std::vector<float> tone = sine(c.hz, std::sqrt(2.0) * std::pow(10.0, in_db / 20.0), 192000);
      RealModule real(m);
      real.inlet("left", tone);
      real.inlet("right", tone);
      const std::vector<float> out = real.outlet("left", 192000);
      const double real_db = 20.0 * std::log10(rms(out, 144000, 192000));
      CHECK(std::abs(double(drawn_at(line, float((in_db + 60.0) / 72.0))) * 72.0 - 60.0 - real_db) < 0.6);
    }
  }
}

TEST_CASE("Delay graphic: the repeats of a click, where and as loud as the Module plays them") {
  const Params cases[] = {{{"feedback", 0.7}},
                          {{"time", 0.1}, {"feedback", 0.8}, {"high_cut", 100.0}, {"low_cut", 50.0}, {"mix", 0.3}},
                          {{"time", 0.3}, {"feedback", 1.05}, {"drive", 1.0}},
                          {{"model", 1}, {"time", 0.2}, {"feedback", 0.6}},
                          {{"sync", 1}, {"division", 7}, {"feedback", 0.5}}};
  for (const Params& params : cases) {
    const pmo::PatchModule m = module_with("delay", params);
    const ModuleGraphic g = graphic_of(m);
    const bool ping_pong = m.params.at("model") == 1.0, tempo = m.params.at("sync") == 1.0;
    std::vector<float> click(96000, 0.0f);
    click[0] = 1.0f;
    RealModule real(m);
    real.inlet("left", click);
    if (!ping_pong) real.inlet("right", click);
    else real.inlet("right", std::vector<float>(96000, 0.0f));
    const auto out = real.run(96000);
    REQUIRE(g.bars.size() >= 5);
    const double time = tempo ? 0.25 : m.params.at("time");
    const double up = ping_pong ? 0.5 : 1.0;
    const auto level = [&](size_t n) {
      const size_t from = n == 0 ? 0 : size_t(double(n) * time * 48000.0) - 4;
      const size_t side = ping_pong && n % 2 == 1 ? 1 : 0;
      return std::sqrt(energy(out[side], from, from + 1000));
    };
    double loudest = 1.0;
    for (size_t n = 0; n < g.bars.size(); ++n) loudest = std::max(loudest, level(n));
    for (size_t n = 0; n < g.bars.size() && double(n) * time < 1.95; ++n) {
      INFO("repeat ", n);
      CHECK(std::abs(double(g.bars[n].to - g.bars[n].from)) / up == doctest::Approx(level(n) / loudest).epsilon(0.02));
      CHECK((double(g.bars[n].x) - 0.04) / 0.96 * 2.0 == doctest::Approx(double(n) * time).epsilon(0.001));
      if (n > 0 && ping_pong) CHECK((g.bars[n].to < g.bars[n].from) == (n % 2 == 1));
    }
  }
}

TEST_CASE("Reverb graphic: the level of the tail after a click, slice by slice") {
  for (const Params& params : {Params{}, Params{{"model", 1}, {"decay", 5.0}, {"mix", 0.8}},
                               Params{{"predelay", 0.3}, {"decay", 0.5}, {"modulation", 0.0}}}) {
    const pmo::PatchModule m = module_with("reverb", params);
    const ModuleGraphic g = graphic_of(m);
    const int frames = 48000;
    std::vector<float> click(size_t(frames), 0.0f);
    click[0] = 1.0f;
    RealModule real(m);
    real.inlet("left", click);
    real.inlet("right", click);
    const auto out = real.run(frames);
    const auto& points = g.lines.at(0).points;
    REQUIRE(points.size() >= 100);
    for (size_t n = 0; n < 100; ++n) {
      const size_t from = std::max<size_t>(1, n * 480), to = (n + 1) * 480;
      const double level = 5.0 * std::log10(1e-24) +
                           10.0 * std::log10(1.0 + 0.5 * (energy(out[0], from, to) + energy(out[1], from, to)) / 1e-12);
      INFO("slice ", n);
      CHECK(double(points[n].y) == doctest::Approx(std::clamp(1.0 + level / 72.0, 0.0, 1.0)).epsilon(0.02));
    }
  }
}
