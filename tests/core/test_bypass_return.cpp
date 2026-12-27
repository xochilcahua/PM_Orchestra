// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/engine.h>
#include <pmo/patch.h>
#include <pmo/registry.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

using pmo::Json;

constexpr double kPi = 3.14159265358979323846;
constexpr double kTolerance = 0.001;
constexpr double kEqualPowerFadeHeadroom = 1.5;
constexpr int kBitCrushModel = 6;
constexpr double kDefaultCrushStep = 1.0 / 128.0;
constexpr int kChunkFrames = 4096;

Json make_drive_patch(int polyphony, int model, double bias, bool bypass) {
  Json patch;
  patch["format"] = 1;
  patch["settings"] = {{"polyphony", polyphony}, {"block_size", 16}, {"safety_limiter", false}};
  patch["modules"] = Json::array();
  patch["modules"].push_back({{"id", 1}, {"type", "audio_in"}});
  patch["modules"].push_back({{"id", 10}, {"type", "note_in"}});
  Json drive = {{"id", 2}, {"type", "drive"}, {"params", {{"model", model}, {"bias", bias}}}};
  if (bypass) drive["bypass"] = true;
  else drive["bypass"] = false;
  patch["modules"].push_back(std::move(drive));
  patch["modules"].push_back({{"id", 3}, {"type", "audio_out"}, {"params", {{"gain", 0.0}}}});
  patch["cables"] = Json::array();
  patch["cables"].push_back({{"from", {{"module", 1}, {"outlet", "left"}}},
                             {"to", {{"module", 2}, {"inlet", "in"}}},
                             {"amount", 1.0}});
  patch["cables"].push_back({{"from", {{"module", 10}, {"outlet", "gate"}}},
                             {"to", {{"module", 2}, {"inlet", "in"}}},
                             {"amount", 0.0}});
  patch["cables"].push_back({{"from", {{"module", 2}, {"outlet", "out"}}},
                             {"to", {{"module", 3}, {"inlet", "left"}}},
                             {"amount", 1.0}});
  patch["cables"].push_back({{"from", {{"module", 10}, {"outlet", "gate"}}},
                             {"to", {{"module", 3}, {"inlet", "right"}}},
                             {"amount", 1.0}});
  return patch;
}

Json make_module_patch(const std::string& type, const Json& params, bool bypass) {
  Json patch;
  patch["format"] = 1;
  patch["settings"] = {{"polyphony", 1}, {"block_size", 16}, {"safety_limiter", false}};
  patch["modules"] = Json::array();
  patch["modules"].push_back({{"id", 1}, {"type", "audio_in"}});
  Json mod = {{"id", 2}, {"type", type}, {"params", params}, {"bypass", bypass}};
  patch["modules"].push_back(std::move(mod));
  patch["modules"].push_back({{"id", 3}, {"type", "audio_out"}, {"params", {{"gain", 0.0}}}});
  patch["cables"] = Json::array();
  auto cable = [&](uint32_t from, const char* out, uint32_t to, const char* in) {
    patch["cables"].push_back({{"from", {{"module", from}, {"outlet", out}}},
                               {"to", {{"module", to}, {"inlet", in}}}});
  };
  if (type == "chorus" || type == "compressor" || type == "delay" || type == "eq" ||
      type == "phaser" || type == "reverb") {
    cable(1, "left", 2, "left");
    cable(1, "right", 2, "right");
    cable(2, "left", 3, "left");
    cable(2, "right", 3, "right");
  } else if (type == "mixer") {
    cable(1, "left", 2, "in1_l");
    cable(1, "right", 2, "in1_r");
    cable(2, "left", 3, "left");
    cable(2, "right", 3, "right");
  } else if (type == "modal") {
    cable(1, "left", 2, "in");
    cable(2, "left", 3, "left");
    cable(2, "right", 3, "right");
  } else if (type == "freq_shifter") {
    cable(1, "left", 2, "in");
    cable(2, "up", 3, "left");
    cable(2, "down", 3, "right");
  } else {
    const pmo::RegistryEntry* entry = pmo::Registry::global().find(type);
    REQUIRE(entry != nullptr);
    if (!entry->info->inlets.empty()) cable(1, "left", 2, entry->info->inlets[0].id);
    if (!entry->info->outlets.empty()) cable(2, entry->info->outlets[0].id, 3, "left");
  }
  return patch;
}

pmo::CompileResult compile_json(const Json& patch_json, double sample_rate, pmo::NodeCache& cache) {
  pmo::Patch patch;
  const pmo::LoadResult loaded =
      pmo::load_patch(patch_json.dump(), pmo::Registry::global(), patch, float(sample_rate));
  REQUIRE_MESSAGE(loaded.ok, loaded.error);
  pmo::CompileResult res = pmo::compile(patch, pmo::Registry::global(), sample_rate, &cache);
  REQUIRE_MESSAGE(res.schedule != nullptr, res.error);
  return res;
}

std::vector<pmo::Event> note_on_events(int polyphony) {
  std::vector<pmo::Event> events;
  events.reserve(size_t(polyphony));
  for (int i = 0; i < polyphony; ++i) {
    pmo::Event ev{};
    ev.kind = pmo::Event::NoteOn;
    ev.frame = 0;
    ev.channel = 0;
    ev.key = i;
    ev.note_id = i + 1;
    ev.velocity = 0.8f;
    events.push_back(ev);
  }
  return events;
}

struct PhaseStats {
  double tail_peak = 0.0;
  double full_peak = 0.0;
  double tail_step = 0.0;
  double full_step = 0.0;
  float last_left = 0.0f;
  float last_right = 0.0f;
  bool all_finite = true;
};

PhaseStats run_phase(pmo::Engine& engine, double sample_rate, int frames, int tail_frames,
                     float sine_amp, int64_t& sample_pos, float& prev_left, bool stereo_peak,
                     std::span<const pmo::Event> first_events) {
  PhaseStats stats;
  std::vector<float> in_l(size_t(kChunkFrames), 0.0f);
  std::vector<float> in_r(size_t(kChunkFrames), 0.0f);
  std::vector<float> out_l(size_t(kChunkFrames), 0.0f);
  std::vector<float> out_r(size_t(kChunkFrames), 0.0f);
  const int tail_start = std::max(0, frames - tail_frames);
  const pmo::Transport transport{};
  int done = 0;
  while (done < frames) {
    const int n = std::min(kChunkFrames, frames - done);
    if (sine_amp != 0.0f) {
      for (int i = 0; i < n; ++i) {
        const float s = sine_amp * float(std::sin(2.0 * kPi * 220.0 * double(sample_pos + i) / sample_rate));
        in_l[size_t(i)] = s;
        in_r[size_t(i)] = s;
      }
    } else {
      std::fill(in_l.begin(), in_l.begin() + n, 0.0f);
      std::fill(in_r.begin(), in_r.begin() + n, 0.0f);
    }
    const float* pin[2] = {in_l.data(), in_r.data()};
    float* pout[2] = {out_l.data(), out_r.data()};
    const std::span<const pmo::Event> ev = done == 0 ? first_events : std::span<const pmo::Event>{};
    engine.process(pin, pout, n, transport, ev);
    for (int i = 0; i < n; ++i) {
      const int idx = done + i;
      const float vl = out_l[size_t(i)];
      const float vr = out_r[size_t(i)];
      if (!std::isfinite(vl) || !std::isfinite(vr)) stats.all_finite = false;
      const double mag = stereo_peak ? std::max(std::abs(double(vl)), std::abs(double(vr)))
                                     : std::abs(double(vl));
      if (mag > stats.full_peak) stats.full_peak = mag;
      if (idx >= tail_start && mag > stats.tail_peak) stats.tail_peak = mag;
      const double step = std::abs(double(vl) - double(prev_left));
      if (step > stats.full_step) stats.full_step = step;
      if (idx > tail_start && step > stats.tail_step) stats.tail_step = step;
      prev_left = vl;
      stats.last_left = vl;
      stats.last_right = vr;
    }
    done += n;
    sample_pos += n;
  }
  while (engine.poll_replaced()) {}
  return stats;
}

struct DriveRunResult {
  double settled_before = 0.0;
  double return_peak = 0.0;
  double steady_step = 0.0;
  double return_step = 0.0;
  bool lanes_active = false;
  bool all_finite = true;
};

DriveRunResult run_drive_case(int model, double bias, double sample_rate, int polyphony, float sine_amp) {
  const int settle_frames = int(std::lround(0.5 * sample_rate));
  const int bypass_frames = int(std::lround(0.25 * sample_rate));
  const int return_frames = int(std::lround(0.25 * sample_rate));
  const int tail_frames = int(std::lround(0.05 * sample_rate));

  pmo::NodeCache cache;
  Json patch_json = make_drive_patch(polyphony, model, bias, false);
  pmo::CompileResult initial = compile_json(patch_json, sample_rate, cache);
  pmo::Engine engine(std::move(initial.schedule));

  const std::vector<pmo::Event> notes = note_on_events(polyphony);
  int64_t sample_pos = 0;
  float prev_left = 0.0f;

  const PhaseStats s_settle =
      run_phase(engine, sample_rate, settle_frames, tail_frames, sine_amp, sample_pos, prev_left, false, notes);

  patch_json["modules"][2]["bypass"] = true;
  pmo::CompileResult bypassed = compile_json(patch_json, sample_rate, cache);
  REQUIRE(engine.post_schedule(std::move(bypassed.schedule)));
  const PhaseStats s_bypass =
      run_phase(engine, sample_rate, bypass_frames, tail_frames, sine_amp, sample_pos, prev_left, false, {});

  patch_json["modules"][2]["bypass"] = false;
  pmo::CompileResult returned = compile_json(patch_json, sample_rate, cache);
  REQUIRE(engine.post_schedule(std::move(returned.schedule)));
  const PhaseStats s_return =
      run_phase(engine, sample_rate, return_frames, tail_frames, sine_amp, sample_pos, prev_left, false, {});

  const double want_lanes = double(polyphony);
  const bool active = std::abs(double(s_settle.last_right) - want_lanes) < 0.05 &&
                      std::abs(double(s_bypass.last_right) - want_lanes) < 0.05 &&
                      std::abs(double(s_return.last_right) - want_lanes) < 0.05;

  return {s_settle.tail_peak,
          s_return.full_peak,
          std::max(s_settle.tail_step, s_bypass.tail_step),
          s_return.full_step,
          active,
          s_settle.all_finite && s_bypass.all_finite && s_return.all_finite};
}

struct AttackStats {
  double first_peak = 0.0;
  double tail_peak = 0.0;
  float last_right = 0.0f;
  bool all_finite = true;
};

AttackStats run_cosine_phase(pmo::Engine& engine, double sample_rate, int frames, int first_frames,
                             int tail_frames, float amp, int64_t& sample_pos,
                             std::span<const pmo::Event> first_events) {
  AttackStats stats;
  std::vector<float> in_l(size_t(kChunkFrames), 0.0f);
  std::vector<float> in_r(size_t(kChunkFrames), 0.0f);
  std::vector<float> out_l(size_t(kChunkFrames), 0.0f);
  std::vector<float> out_r(size_t(kChunkFrames), 0.0f);
  const int tail_start = std::max(0, frames - tail_frames);
  const pmo::Transport transport{};
  int done = 0;
  while (done < frames) {
    const int n = std::min(kChunkFrames, frames - done);
    for (int i = 0; i < n; ++i) {
      const float s = amp * float(std::cos(2.0 * kPi * 220.0 * double(sample_pos + i) / sample_rate));
      in_l[size_t(i)] = s;
      in_r[size_t(i)] = s;
    }
    const float* pin[2] = {in_l.data(), in_r.data()};
    float* pout[2] = {out_l.data(), out_r.data()};
    const std::span<const pmo::Event> ev = done == 0 ? first_events : std::span<const pmo::Event>{};
    engine.process(pin, pout, n, transport, ev);
    for (int i = 0; i < n; ++i) {
      const int idx = done + i;
      const float vl = out_l[size_t(i)];
      const float vr = out_r[size_t(i)];
      if (!std::isfinite(vl) || !std::isfinite(vr)) stats.all_finite = false;
      const double mag = std::abs(double(vl));
      if (idx < first_frames && mag > stats.first_peak) stats.first_peak = mag;
      if (idx >= tail_start && mag > stats.tail_peak) stats.tail_peak = mag;
      stats.last_right = vr;
    }
    done += n;
    sample_pos += n;
  }
  while (engine.poll_replaced()) {}
  return stats;
}

bool is_skipped_for_sweep(std::string_view type) {
  return type == "drive" || type == "blown" || type == "additive" || type == "analog_osc" ||
         type == "envelope" || type == "lfo" || type == "noise" || type == "operator" ||
         type == "particles" || type == "strike" || type == "wavetable";
}

bool is_gate_or_pulse(std::string_view type) {
  return type == "edge" || type == "clock" || type == "logic" || type == "chance" ||
         type == "compare" || type == "rhythm" || type == "divider" || type == "counter" ||
         type == "gate_length" || type == "gate_delay" || type == "timer" ||
         type == "transport" || type == "quantizer" || type == "random";
}

std::vector<double> param_sweep_values(const pmo::ParamInfo& p) {
  const double lo = double(p.min);
  const double hi = double(p.max);
  double p77 = lo + 0.77 * (hi - lo);
  if (p.unit == pmo::Unit::Choice) p77 = std::clamp(std::round(p77), lo, hi);
  std::vector<double> vals = {lo, hi};
  if (p77 != lo && p77 != hi) vals.push_back(p77);
  return vals;
}

}

TEST_CASE("core bypass return: Drive silent input across models, bias, rates and polyphony") {
  const double biases[] = {0.77, -1.0, 1.0};
  const double rates[] = {44100.0, 48000.0, 96000.0};
  const int polyphonies[] = {1, 64};

  for (int model = 0; model <= 7; ++model) {
    for (double bias : biases) {
      for (double rate : rates) {
        for (int poly : polyphonies) {
          CAPTURE(model);
          CAPTURE(bias);
          CAPTURE(rate);
          CAPTURE(poly);
          const DriveRunResult r = run_drive_case(model, bias, rate, poly, 0.0f);
          REQUIRE(r.lanes_active);
          CHECK(r.all_finite);
          CHECK(r.return_peak <= r.settled_before + kTolerance);
        }
      }
    }
  }
}

TEST_CASE("core bypass return: Drive 220 Hz sine across models, bias, rates and polyphony") {
  const double biases[] = {0.77, -1.0, 1.0};
  const double rates[] = {44100.0, 48000.0, 96000.0};
  const int polyphonies[] = {1, 64};

  for (int model = 0; model <= 7; ++model) {
    for (double bias : biases) {
      for (double rate : rates) {
        for (int poly : polyphonies) {
          CAPTURE(model);
          CAPTURE(bias);
          CAPTURE(rate);
          CAPTURE(poly);
          const DriveRunResult r = run_drive_case(model, bias, rate, poly, 0.5f);
          REQUIRE(r.lanes_active);
          CHECK(r.all_finite);
          const double quantisation_step = model == kBitCrushModel ? double(poly) * kDefaultCrushStep : 0.0;
          CHECK(r.return_step <= kEqualPowerFadeHeadroom * r.steady_step + quantisation_step + kTolerance);
        }
      }
    }
  }
}

TEST_CASE("core bypass return: every other audio-input Module with silent input") {
  constexpr double kRate = 48000.0;
  const int settle_frames = int(std::lround(0.5 * kRate));
  const int bypass_frames = int(std::lround(0.25 * kRate));
  const int return_frames = int(std::lround(0.25 * kRate));
  const int tail_frames = int(std::lround(0.05 * kRate));

  for (const pmo::RegistryEntry& entry : pmo::Registry::global().entries()) {
    const std::string type(entry.info->type);
    if (!pmo::can_bypass(type) || is_skipped_for_sweep(type)) continue;

    double worst_excess = -1.0;
    double worst_peak = 0.0;
    double worst_baseline = 0.0;
    std::string worst_param = "(none)";
    double worst_value = 0.0;

    for (const pmo::ParamInfo& p : entry.info->params) {
      for (double val : param_sweep_values(p)) {
        CAPTURE(type);
        CAPTURE(p.id);
        CAPTURE(val);
        pmo::NodeCache cache;
        Json patch_json = make_module_patch(type, Json{{p.id, val}}, false);
        pmo::CompileResult initial = compile_json(patch_json, kRate, cache);
        pmo::Engine engine(std::move(initial.schedule));

        int64_t sample_pos = 0;
        float prev_left = 0.0f;
        const PhaseStats s_settle =
            run_phase(engine, kRate, settle_frames, tail_frames, 0.0f, sample_pos, prev_left, true, {});

        patch_json["modules"][1]["bypass"] = true;
        pmo::CompileResult bypassed = compile_json(patch_json, kRate, cache);
        REQUIRE(engine.post_schedule(std::move(bypassed.schedule)));
        const PhaseStats s_bypass =
            run_phase(engine, kRate, bypass_frames, tail_frames, 0.0f, sample_pos, prev_left, true, {});

        patch_json["modules"][1]["bypass"] = false;
        pmo::CompileResult returned = compile_json(patch_json, kRate, cache);
        REQUIRE(engine.post_schedule(std::move(returned.schedule)));
        const PhaseStats s_return =
            run_phase(engine, kRate, return_frames, tail_frames, 0.0f, sample_pos, prev_left, true, {});

        double baseline = std::max(s_settle.tail_peak, s_bypass.tail_peak);
        bool ref_finite = true;
        if (is_gate_or_pulse(type)) {
          pmo::NodeCache ref_cache;
          Json ref_json = make_module_patch(type, Json{{p.id, val}}, false);
          pmo::CompileResult ref_compiled = compile_json(ref_json, kRate, ref_cache);
          pmo::Engine ref_engine(std::move(ref_compiled.schedule));
          int64_t ref_pos = 0;
          float ref_prev = 0.0f;
          const PhaseStats s_ref = run_phase(ref_engine, kRate,
                                             settle_frames + bypass_frames + return_frames,
                                             tail_frames, 0.0f, ref_pos, ref_prev, true, {});
          baseline = std::max(baseline, s_ref.full_peak);
          ref_finite = s_ref.all_finite;
        }
        const double excess = s_return.full_peak - baseline;
        if (excess > worst_excess) {
          worst_excess = excess;
          worst_peak = s_return.full_peak;
          worst_baseline = baseline;
          worst_param = p.id;
          worst_value = val;
        }
        CHECK((s_settle.all_finite && s_bypass.all_finite && s_return.all_finite && ref_finite));
        CHECK(s_return.full_peak <= baseline + kTolerance);
      }
    }

    MESSAGE("bypass_return module=" << type << " worst_peak=" << worst_peak
            << " baseline=" << worst_baseline << " param=" << worst_param
            << " value=" << worst_value);
  }
}

TEST_CASE("core bypass return: Drive new note with non-zero first cosine sample across models and bias") {
  constexpr double kRate = 48000.0;
  constexpr float kCosAmp = 0.05f;
  constexpr double kAbsoluteHeadroom = 0.01;
  const int settle_frames = int(std::lround(0.5 * kRate));
  const int first_frames = int(std::lround(0.005 * kRate));
  const int tail_frames = int(std::lround(0.05 * kRate));
  const double biases[] = {0.5, 1.0, -1.0};

  for (int model = 0; model <= 7; ++model) {
    for (double bias : biases) {
      CAPTURE(model);
      CAPTURE(bias);
      pmo::NodeCache cache;
      Json patch_json = make_drive_patch(1, model, bias, false);
      pmo::CompileResult initial = compile_json(patch_json, kRate, cache);
      pmo::Engine engine(std::move(initial.schedule));

      const std::vector<pmo::Event> notes = note_on_events(1);
      int64_t sample_pos = 0;
      const AttackStats s =
          run_cosine_phase(engine, kRate, settle_frames, first_frames, tail_frames, kCosAmp, sample_pos, notes);

      REQUIRE(std::abs(double(s.last_right) - 1.0) < 0.05);
      CHECK(s.all_finite);
      const double quantisation_step = model == kBitCrushModel ? kDefaultCrushStep : 0.0;
      CHECK(s.first_peak <= kEqualPowerFadeHeadroom * s.tail_peak + quantisation_step + kAbsoluteHeadroom);
    }
  }
}

TEST_CASE("core bypass return: Drive model change from 0 while cosine sounds across models and bias") {
  constexpr double kRate = 48000.0;
  constexpr float kCosAmp = 0.05f;
  constexpr double kAbsoluteHeadroom = 0.01;
  const int settle_frames = int(std::lround(0.5 * kRate));
  const int first_frames = int(std::lround(0.005 * kRate));
  const int tail_frames = int(std::lround(0.05 * kRate));
  const double biases[] = {0.5, 1.0, -1.0};

  for (int model = 1; model <= 7; ++model) {
    for (double bias : biases) {
      CAPTURE(model);
      CAPTURE(bias);
      pmo::NodeCache cache;
      Json patch_json = make_drive_patch(1, 0, bias, false);
      pmo::CompileResult initial = compile_json(patch_json, kRate, cache);
      pmo::Engine engine(std::move(initial.schedule));

      const std::vector<pmo::Event> notes = note_on_events(1);
      int64_t sample_pos = 0;
      const AttackStats warm =
          run_cosine_phase(engine, kRate, settle_frames, first_frames, tail_frames, kCosAmp, sample_pos, notes);
      REQUIRE(std::abs(double(warm.last_right) - 1.0) < 0.05);
      CHECK(warm.all_finite);

      REQUIRE(engine.post_param(2, 0, float(model)));
      const AttackStats s =
          run_cosine_phase(engine, kRate, settle_frames, first_frames, tail_frames, kCosAmp, sample_pos, {});

      REQUIRE(std::abs(double(s.last_right) - 1.0) < 0.05);
      CHECK(s.all_finite);
      const double quantisation_step = model == kBitCrushModel ? kDefaultCrushStep : 0.0;
      const double settled_peak = std::max(warm.tail_peak, s.tail_peak);
      CHECK(s.first_peak <= kEqualPowerFadeHeadroom * settled_peak + quantisation_step + kAbsoluteHeadroom);
    }
  }
}
