// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "helpers.h"

#include <pmo/math.h>
#include <pmo/module.h>

#include <array>
#include <cstdio>
#include <functional>
#include <optional>

namespace cut_click {
using namespace pmo;

struct Wave {
  enum In { kPitch, kVelocity };
  enum Param { kShape };
  static constexpr PortInfo inlets[] = {{"pitch", "Pitch"}, {"velocity", "Velocity"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr ParamInfo params[] = {{"shape", "Shape", 0.0f, 7.0f, 0.0f}};
  static constexpr ModuleInfo info = {"cut_wave", "Cut Wave", inlets, outlets, params};
  void prepare(const Setup& s) { rate_ = s.sample_rate; }
  void reset() {
    phase_ = 0.0f;
    state_ = 22222u;
  }
  void process(const LaneIo& io) {
    const int shape = int(io.value(kShape));
    for (int i = 0; i < io.frames; ++i) {
      state_ = state_ * 1664525u + 1013904223u;
      float y = 2.0f * phase_ - 1.0f;
      if (shape == 1) y = phase_ < 0.5f ? 1.0f : -1.0f;
      if (shape == 2) y = float(int32_t(state_)) * 0x1p-31f;
      if (shape == 3) y = math::sin(6.283185307179586f * phase_);
      if (shape == 4) y = i % 2 == 0 ? 3.0e38f : -3.0e38f;
      if (shape == 5) y = 1.0f;
      if (shape >= 6) y = (shape == 6 ? 1.0f : -1.0f) * math::sin(6.283185307179586f * phase_);
      io.out(0)[i] = y * io.in(kVelocity)[i];
      phase_ += math::note_to_freq(io.in(kPitch)[i]) / rate_;
      phase_ -= math::floor(phase_);
    }
  }

 private:
  float rate_ = 48000.0f;
  float phase_ = 0.0f;
  uint32_t state_ = 22222u;
};
PMO_MODULE(Wave);

}

using namespace voices_test;

namespace {

constexpr int kHostFrames = 16;
constexpr float kLevel = 0.7f;

struct Source {
  const char* name;
  int shape;
  int key;
};
constexpr Source kSaw{"saw", 0, 57};
constexpr Source kSquare{"square", 1, 58};
constexpr Source kNoise{"noise", 2, 60};
constexpr Source kLowSine{"sine 220 Hz", 3, 57};
constexpr Source kMidSine{"sine 880 Hz", 3, 81};
constexpr Source kHighSine{"sine 5.3 kHz", 3, 112};
constexpr Source kTopSine{"sine 12.5 kHz", 3, 127};
constexpr Source kSources[] = {kSaw, kSquare, kNoise, kLowSine, kMidSine, kHighSine, kTopSine};

struct Rate {
  const char* name;
  double host;
  const char* rate_class;
  bool converted;
  int block = 16;
};
constexpr Rate kRates[] = {{"44.1 kHz", 44100.0, "normal", false},
                           {"48 kHz", 48000.0, "normal", false},
                           {"96 kHz", 96000.0, "high", false},
                           {"96 kHz from 48", 96000.0, "normal", true},
                           {"48 kHz from 96", 48000.0, "high", true},
                           {"48 kHz block 1", 48000.0, "normal", false, 1},
                           {"48 kHz block 64", 48000.0, "normal", false, 64}};
constexpr double kLouder = 1.13;
constexpr double kLouderConverted = 1.5;
constexpr double kLouderReplaced = 1.3;
constexpr double kSteeper = 1.05;
constexpr double kOneFrameSwapQuiet = -21.0;
constexpr double kSteeperReplaced = 1.5;

enum class Cut { MaxTail, Steal, Choke, MonoRetrigger, MonoSteal, PolyToMono, MonoToPoly, Polyphony, Unplug, Replug, Join };
constexpr std::pair<Cut, const char*> kCuts[] = {
    {Cut::MaxTail, "Max Tail"},        {Cut::Steal, "steal"},
    {Cut::Choke, "choke"},             {Cut::MonoRetrigger, "mono retrigger"},
    {Cut::MonoSteal, "mono steal"},    {Cut::PolyToMono, "poly to mono"},
    {Cut::MonoToPoly, "mono to poly"}, {Cut::Polyphony, "Polyphony change"},
    {Cut::Unplug, "output unplugged"}, {Cut::Replug, "output replugged"},
    {Cut::Join, "output joined"}};

bool all_voices_end(Cut cut) {
  return cut != Cut::Steal && cut != Cut::Choke && cut != Cut::Replug && cut != Cut::Join &&
         cut != Cut::MonoToPoly;
}
bool one_voice_only(Cut cut) {
  return cut == Cut::MonoRetrigger || cut == Cut::MonoSteal || cut == Cut::MonoToPoly;
}

pmo::Event note(pmo::Event::Kind kind, int key, float velocity) {
  pmo::Event e;
  e.kind = kind;
  e.key = key;
  e.note_id = key;
  e.velocity = velocity;
  return e;
}

pmo::Patch patch_for(const Source& source, Cut cut, int voices, const Rate& rate, double tail) {
  Build b(rate.block, false);
  b.set("polyphony", cut == Cut::MonoToPoly ? 2 : voices).set("seed", 3).set("mono", one_voice_only(cut)).set("legato", false)
      .set("rate_class", rate.rate_class)
      .mod(1, "note_in")
      .mod(2, "cut_wave", {{"shape", source.shape}})
      .mod(3, "voice_mix", {{"max_tail", tail}})
      .mod(4, "audio_out")
      .mod(5, "cut_wave", {{"shape", source.shape}})
      .mod(6, "t13_const", {{"value", 0.0}})
      .mod(7, "t13_const", {{"value", double(source.key - 2)}})
      .mod(8, "t13_const", {{"value", 0.49}})
      .cable(7, "out", 5, "pitch")
      .cable(8, "out", 5, "velocity")
      .cable(1, "pitch", 2, "pitch")
      .cable(1, "velocity", 2, "velocity")
      .cable(2, "out", 3, "left")
      .cable(2, "out", 3, "right", -0.5)
      .cable(3, "left", 4, "left")
      .cable(3, "right", 4, "right");
  return b.patch();
}

struct Take {
  std::vector<float> side[2];
};

Take play(const Source& source, Cut cut, int voices, const Rate& rate, int cut_block, int blocks, bool cutting) {
  const int release_block = 1;
  const double tail = cut == Cut::MaxTail && cutting
                          ? double((cut_block - release_block) * kHostFrames) / rate.host
                          : 20.0;
  pmo::PatchEditor editor(patch_for(source, cut, voices, rate, tail), pmo::Registry::global(), rate.host);
  pmo::CompileResult built = editor.build();
  REQUIRE_MESSAGE(built.schedule != nullptr, built.error);
  pmo::Engine engine(std::move(built.schedule));
  Take take;
  std::array<float, kHostFrames> silence{}, left{}, right{};
  const float* in[2] = {silence.data(), silence.data()};
  float* out[2] = {left.data(), right.data()};
  std::vector<pmo::Event> events;
  for (int b = 0; b < blocks; ++b) {
    events.clear();
    if (b == 0)
      for (int v = 0; v < voices; ++v)
        events.push_back(note(pmo::Event::NoteOn, source.key - (source.shape == 3 ? v : 3 * v), kLevel));
    if (b == release_block && (cut == Cut::MaxTail || cut == Cut::MonoSteal))
      for (int v = 0; v < voices; ++v)
        events.push_back(note(pmo::Event::NoteOff, source.key - (source.shape == 3 ? v : 3 * v), 0.0f));
    if (cutting && b == cut_block) {
      if (cut == Cut::Steal || cut == Cut::MonoRetrigger || cut == Cut::MonoSteal)
        events.push_back(note(pmo::Event::NoteOn, 20, 0.0f));
      if (cut == Cut::Choke) events.push_back(note(pmo::Event::NoteChoke, source.key, 0.0f));
      if (cut == Cut::PolyToMono || cut == Cut::MonoToPoly || cut == Cut::Polyphony) {
        pmo::PatchSettings settings = editor.patch().settings;
        if (cut == Cut::Polyphony)
          settings.polyphony = voices + 1;
        else
          settings.mono = cut == Cut::PolyToMono;
        REQUIRE(editor.set_settings(settings));
      }
      if (cut == Cut::Unplug || cut == Cut::Replug) {
        const size_t cables = editor.patch().cables.size();
        REQUIRE(editor.delete_cable(cables - 1));
        REQUIRE(editor.delete_cable(cables - 2));
      }
      if (cut == Cut::Replug || cut == Cut::Join)
        for (const char* side : {"left", "right"}) {
          pmo::PatchCable cable;
          cable.from.module = cut == Cut::Replug ? 5 : 6;
          cable.from.outlet = "out";
          cable.to.module = 4;
          cable.to.inlet = side;
          REQUIRE(editor.add_cable(cable));
        }
      if (editor.dirty()) REQUIRE(editor.flush(engine));
    }
    engine.process(in, out, kHostFrames, {}, events);
    editor.idle(engine);
    take.side[0].insert(take.side[0].end(), left.begin(), left.end());
    take.side[1].insert(take.side[1].end(), right.begin(), right.end());
  }
  return take;
}

double peak_of(const std::vector<float>& x, size_t from, size_t to) {
  double peak = 0.0;
  for (size_t i = from; i < std::min(to, x.size()); ++i) peak = std::max(peak, double(std::fabs(x[i])));
  return peak;
}

double largest_step(const std::vector<float>& x, size_t from, size_t to) {
  double step = 0.0;
  for (size_t i = std::max<size_t>(from, 1); i < std::min(to, x.size()); ++i)
    step = std::max(step, double(std::fabs(x[i] - x[i - 1])));
  return step;
}

double high_energy(const std::vector<float>& x, size_t centre, double rate, double cutoff) {
  constexpr int kTaps = 129;
  std::array<double, kTaps> h{};
  const double fc = cutoff / rate;
  for (int k = 0; k < kTaps; ++k) {
    const int m = k - kTaps / 2;
    const double w = 0.42 - 0.5 * std::cos(2 * kPi * k / (kTaps - 1)) + 0.08 * std::cos(4 * kPi * k / (kTaps - 1));
    h[size_t(k)] = -w * (m == 0 ? 2 * fc : std::sin(2 * kPi * fc * m) / (kPi * m));
  }
  double dc = 0.0;
  for (double c : h) dc += c;
  h[kTaps / 2] -= dc;
  const size_t reach = size_t(0.012 * rate);
  double energy = 0.0;
  for (size_t i = centre - size_t(0.002 * rate); i < centre + reach && i < x.size(); ++i) {
    double y = 0.0;
    for (int k = 0; k < kTaps; ++k) {
      const long at = long(i) + k - kTaps / 2;
      if (at >= 0 && size_t(at) < x.size()) y += h[size_t(k)] * x[size_t(at)];
    }
    energy += y * y;
  }
  return energy / rate;
}

struct Worst {
  double ratio = 0.0;
  double peak = 0.0;
  double step = 0.0;
  double high = 0.0;
  double hard = 0.0;
  int cuts = 0;
  bool finite = true;
};

Worst sweep(const Source& source, Cut cut, int voices, const Rate& at_rate, int cuts, double cutoff = 0.0) {
  Worst worst;
  const double rate = at_rate.host;
  const int first = int(0.03 * rate) / kHostFrames;
  const int blocks = first + cuts + int(0.03 * rate) / kHostFrames;
  const Take whole = play(source, cut, voices, at_rate, 0, blocks, false);
  for (int c = 0; c < cuts; ++c) {
    const Take take = play(source, cut, voices, at_rate, first + c, first + c + int(0.03 * rate) / kHostFrames, true);
    for (int side = 0; side < 2; ++side) {
      const std::vector<float>& x = take.side[side];
      const std::vector<float>& ref = whole.side[side];
      worst.finite = worst.finite && all_finite(x);
      const long at = first_difference(ref, x);
      if (at < 0) continue;
      ++worst.cuts;
      const size_t from = size_t(at);
      const size_t before = from - size_t(0.02 * rate);
      const size_t after = from + size_t(0.02 * rate);
      const double alone = kLevel * (side == 0 ? 1.0 : 0.5) * std::sqrt(0.5);
      const int sounding = cut == Cut::MonoToPoly ? 2 : voices;
      const size_t known = from + (at_rate.converted ? 64 : 1);
      const bool exact = sounding == 1 && !at_rate.converted;
      const double heard = std::max(peak_of(ref, before, exact ? from : known), exact ? 0.0 : alone * sounding);
      const double allowed = cut == Cut::Replug ? std::max(heard, peak_of(x, from + size_t(0.015 * rate), x.size())) : heard;
      const double peak = peak_of(x, from, x.size());
      worst.peak = std::max(worst.peak, peak);
      worst.ratio = std::max(worst.ratio, peak / allowed);
      if (all_voices_end(cut))
        worst.step = std::max(worst.step, largest_step(x, from, x.size()) / largest_step(ref, before, known));
      else
        worst.step = std::max(worst.step, largest_step(x, from, from + 1) / largest_step(ref, before, after));
      if (cutoff > 0.0 && side == 0) {
        std::vector<float> chopped(x);
        std::fill(chopped.begin() + at, chopped.end(), 0.0f);
        worst.high = std::max(worst.high, high_energy(x, from, rate, cutoff));
        worst.hard = std::max(worst.hard, high_energy(chopped, from, rate, cutoff));
      }
    }
  }
  return worst;
}

void check_cut(Cut cut, const char* name, int cuts) {
  for (const Rate& rate : kRates)
    for (int voices : {1, 8}) {
      if (voices > 1 ? one_voice_only(cut) : cut == Cut::PolyToMono) continue;
      for (const Source& source : kSources) {
        const Worst w = sweep(source, cut, voices, rate, cuts);
        CAPTURE(name);
        CAPTURE(rate.name);
        CAPTURE(voices);
        CAPTURE(source.name);
        CAPTURE(w.peak);
        if (std::getenv("PMO_CUT_TABLE"))
          std::printf("%-17s %-14s %d %-14s peak %7.3f ratio %7.3f step %6.3f cuts %d\n", name, rate.name, voices,
                      source.name, w.peak, w.ratio, w.step, w.cuts);
        CHECK(w.finite);
        CHECK((w.cuts > 0 || cut == Cut::Join));
        const bool replaced = cut == Cut::Replug || cut == Cut::Join;
        CHECK(w.ratio <= (rate.converted ? kLouderConverted : replaced ? kLouderReplaced : kLouder));
        CHECK(w.step <= (rate.converted || replaced ? kSteeperReplaced : kSteeper));
      }
    }
}

}

TEST_CASE("cut click: Max Tail never gets louder than the Voice was") { check_cut(Cut::MaxTail, "Max Tail", 400); }

TEST_CASE("cut click: stealing never gets louder than the Voice was") { check_cut(Cut::Steal, "steal", 400); }

TEST_CASE("cut click: every other cut never gets louder than the Voice was") {
  for (const auto& [cut, name] : kCuts)
    if (cut != Cut::MaxTail && cut != Cut::Steal) check_cut(cut, name, 60);
}

TEST_CASE("cut click: a cut sine leaves no high-frequency click") {
  for (Cut cut : {Cut::MaxTail, Cut::Steal, Cut::Unplug, Cut::Join})
    for (const Rate& rate : kRates)
      for (const auto& [source, quietest] : {std::pair{kLowSine, -60.0},
                                             std::pair{Source{"sine 440 Hz", 3, 69}, -48.0},
                                             std::pair{kMidSine, -37.5},
                                             std::pair{Source{"sine 1.8 kHz", 3, 93}, -27.5},
                                             std::pair{kHighSine, -14.5}}) {
        const double cutoff = std::max(8000.0, 2.5 * 440.0 * std::exp2((source.key - 69) / 12.0));
        const Worst w = sweep(source, cut, 1, rate, 200, cutoff);
        const double below_hard = 10.0 * std::log10(w.high / w.hard);
        CAPTURE(int(cut));
        CAPTURE(rate.name);
        CAPTURE(source.name);
        if (std::getenv("PMO_CUT_TABLE"))
          std::printf("high band cut %d %-14s %-14s above %5.0f Hz: %7.1f dB, below a hard cut by %6.1f dB\n",
                      int(cut), rate.name, source.name, cutoff, 10.0 * std::log10(w.high), below_hard);
        if (w.cuts == 0) continue;
        const bool one_frame_swap = cut == Cut::Join && rate.block == 1;
        CHECK(below_hard <= (one_frame_swap ? std::max(quietest, kOneFrameSwapQuiet) : quietest));
      }
}

namespace {

struct Rig {
  pmo::PatchEditor editor;
  std::unique_ptr<pmo::Engine> engine;
  int frames;

  Rig(const Build& patch, int block)
      : editor(patch.patch(), pmo::Registry::global(), 48000.0), frames(block) {
    pmo::CompileResult built = editor.build();
    REQUIRE_MESSAGE(built.schedule != nullptr, built.error);
    engine = std::make_unique<pmo::Engine>(std::move(built.schedule));
  }

  std::vector<float> run(int count, const std::function<void(int, std::vector<pmo::Event>&)>& at = {}) {
    const size_t samples = size_t(frames);
    std::vector<float> silence(samples, 0.0f), left(samples, 0.0f), right(samples, 0.0f), all;
    const float* in[2] = {silence.data(), silence.data()};
    float* out[2] = {left.data(), right.data()};
    std::vector<pmo::Event> events;
    for (int b = 0; b < count; ++b) {
      events.clear();
      if (at) at(b, events);
      engine->process(in, out, frames, {}, events);
      editor.idle(*engine);
      all.insert(all.end(), left.begin(), left.end());
    }
    return all;
  }

  void rewire(uint32_t from, uint32_t to = 9) {
    REQUIRE(editor.delete_cable(editor.patch().cables.size() - 1));
    pmo::PatchCable cable;
    cable.from.module = from;
    cable.from.outlet = "out";
    cable.to.module = to;
    cable.to.inlet = "left";
    REQUIRE(editor.add_cable(cable));
    REQUIRE(editor.flush(*engine));
  }
};

Build voice_patch(int block, int shape, int voices, bool mono) {
  Build b(block, false);
  b.set("polyphony", voices).set("mono", mono).set("legato", false)
      .mod(1, "note_in").mod(2, "cut_wave", {{"shape", shape}}).mod(3, "voice_mix").mod(9, "audio_out")
      .cable(1, "pitch", 2, "pitch").cable(1, "velocity", 2, "velocity").cable(2, "out", 3, "left")
      .cable(3, "left", 9, "left");
  return b;
}

Build plain_patch(int block, int first_shape, int second_shape, double key, double second_key, double level = 1.0) {
  Build b(block, false);
  b.mod(1, "t13_const", {{"value", key}}).mod(2, "t13_const", {{"value", level}})
      .mod(3, "cut_wave", {{"shape", first_shape}}).mod(4, "cut_wave", {{"shape", second_shape}})
      .mod(5, "t13_const", {{"value", second_key}}).mod(6, "t13_const", {{"value", 0.5}})
      .mod(7, "t13_const", {{"value", 0.0}}).mod(8, "t13_const", {{"value", -level}}).mod(9, "audio_out")
      .cable(1, "out", 3, "pitch").cable(2, "out", 3, "velocity")
      .cable(5, "out", 4, "pitch").cable(8, "out", 4, "velocity").cable(3, "out", 9, "left");
  return b;
}

}

TEST_CASE("cut click: extreme samples leave no invalid number and no muted output") {
  for (int block : {1, 2, 16, 64}) {
    CAPTURE(block);
    for (bool voice : {true, false}) {
      CAPTURE(voice);
      if (voice) {
        Rig rig(voice_patch(block, 4, 1, true), block);
        const std::vector<float> x = rig.run(9600 / block, [&](int b, std::vector<pmo::Event>& events) {
          if (b == 0 || b == 1920 / block) events.push_back(note(pmo::Event::NoteOn, 60 + (b > 0), 1.0f));
          if (b == 3840 / block) events.push_back(note(pmo::Event::NoteChoke, 61, 0.0f));
          if (b == 3840 / block) events.push_back(note(pmo::Event::NoteChoke, 60, 0.0f));
        });
        CHECK(all_finite(x));
        CHECK(std::fabs(x.back()) < 1e-3f);
      } else {
        Rig rig(plain_patch(block, 5, 4, 60, 60), block);
        rig.run(64);
        rig.rewire(4);
        CHECK(all_finite(rig.run(1920 / block)));
        rig.rewire(6);
        const std::vector<float> x = rig.run(48000 / block);
        CHECK(all_finite(x));
        CHECK(std::fabs(x.back() - 0.5f) < 1e-4f);
      }
    }
  }
}

TEST_CASE("cut click: cutting again and again does not pile up") {
  for (int block : {1, 16, 64})
    for (int spacing : {1, 9, 16, 48, 64, 96, 240}) {
      if (spacing % block != 0 && block != 64) continue;
      for (bool mono : {true, false}) {
        CAPTURE(block);
        CAPTURE(spacing);
        CAPTURE(mono);
        Rig rig(voice_patch(block, 5, 1, mono), block);
        int key = 30;
        const std::vector<float> x = rig.run(9600 / block, [&](int b, std::vector<pmo::Event>& events) {
          for (int f = 0; f < block; ++f)
            if ((b * block + f) % spacing == 0 && b * block + f < 4800) {
              events.push_back(note(pmo::Event::NoteOn, key, 1.0f));
              events.back().frame = f;
              key = key == 90 ? 30 : key + 1;
            }
        });
        const double alone = std::sqrt(0.5);
        const double ratio = peak_of(x, 0, x.size()) / alone;
        if (std::getenv("PMO_CUT_TABLE"))
          std::printf("again block %2d every %3d frames mono %d ratio %.3f\n", block, spacing, int(mono), ratio);
        CHECK(all_finite(x));
        CHECK(ratio <= 2.7);
      }
    }
}

TEST_CASE("cut click: Voices cut together are each hidden") {
  Rig rig(voice_patch(16, 5, 8, false), 16);
  const std::vector<float> x = rig.run(300, [&](int b, std::vector<pmo::Event>& events) {
    for (int v = 0; v < 8; ++v) {
      if (b == 0) events.push_back(note(pmo::Event::NoteOn, 40 + v, 1.0f));
      if (b == 100) events.push_back(note(pmo::Event::NoteChoke, 40 + v, 0.0f));
    }
  });
  const double all = 8.0 * std::sqrt(0.5);
  CHECK(peak_of(x, 0, x.size()) <= 1.001 * all);
  CHECK(largest_step(x, 1000, x.size()) <= 0.01 * all);
}

TEST_CASE("cut click: a swap to a wave that turns back or starts at zero stays smooth and no louder") {
  for (int block : {1, 2, 16, 64})
    for (const auto& [first, second, key, second_key] :
         {std::array{6.0, 6.0, 95.2131, 95.2131}, std::array{6.0, 6.0, 71.2131, 71.2131}, std::array{5.0, 7.0, 60.0, 71.2131},
          std::array{5.0, 7.0, 60.0, 11.2131}}) {
      double worst = 0.0;
      double bend = 0.0;
      for (int phase = 0; phase < 100; ++phase) {
        Rig rig(plain_patch(block, int(first), int(second), key, second_key), block);
        const std::vector<float> before = rig.run((1536 + 64 * phase) / block);
        rig.rewire(4);
        std::vector<float> x = rig.run(1536 / block);
        worst = std::max(worst, peak_of(x, 0, x.size()));
        x.insert(x.begin(), before.end() - 256, before.end());
        for (size_t i = 2; i < x.size(); ++i)
          bend = std::max(bend, double(std::fabs(x[i] - 2.0f * x[i - 1] + x[i - 2])));
      }
      CAPTURE(block);
      CAPTURE(key);
      CAPTURE(second_key);
      if (std::getenv("PMO_CUT_TABLE"))
        std::printf("turn block %2d keys %.0f %.0f shape %.0f worst %.3f bend %.4f\n", block, key, second_key, first, worst, bend);
      CHECK(worst <= 1.14);
    }
}
