// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/analyze/measure.h>
#include <pmo/engine.h>
#include <pmo/patch.h>
#include <pmo/registry.h>
#include <pmo/testing/module_rig.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "envelope/envelope.h"
#include "module_checks.h"

using namespace pmot::module_checks;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;
using pmo::envelope::Envelope;
using pmo::envelope::EnvelopeScalar;

namespace {

int round_up(int frames, int block) { return (frames + block - 1) / block * block; }
int samples_of(double seconds, double sample_rate) { return int(std::lround(seconds * sample_rate)); }

struct EnvParams {
  float delay;
  float attack;
  float decay;
  float sustain;
  float release;
  float attack_curve;
  float decay_curve;
  float release_curve;
  float velocity_amount;

  EnvParams(float a, float d, float s, float r, float c, float v, float delay_s = 0.0f)
      : EnvParams(delay_s, a, d, s, r, c, c, c, v) {}
  EnvParams(float delay_s, float a, float d, float s, float r, float ac, float dc, float rc, float v)
      : delay(delay_s),
        attack(a),
        decay(d),
        sustain(s),
        release(r),
        attack_curve(ac),
        decay_curve(dc),
        release_curve(rc),
        velocity_amount(v) {}
};

LaneSignals gate_intervals(int lanes, int frames, const std::vector<std::vector<std::pair<int, int>>>& intervals) {
  LaneSignals gate(size_t(lanes), std::vector<float>(size_t(frames), 0.0f));
  for (int l = 0; l < lanes; ++l)
    for (auto [on, off] : intervals[size_t(l)])
      for (int i = on; i < off && i < frames; ++i) gate[size_t(l)][size_t(i)] = 1.0f;
  return gate;
}

ModuleRig make_rig(int lanes, int block, float sample_rate) {
  return ModuleRig::of<Envelope>(RigConfig{.lanes = lanes, .block = block, .sample_rate = sample_rate});
}

void set_params(ModuleRig& rig, int lanes, int frames, const EnvParams& p) {
  rig.set_param(Envelope::kDelay, const_lanes(lanes, frames, p.delay));
  rig.set_param(Envelope::kAttack, const_lanes(lanes, frames, p.attack));
  rig.set_param(Envelope::kDecay, const_lanes(lanes, frames, p.decay));
  rig.set_param(Envelope::kSustain, const_lanes(lanes, frames, p.sustain));
  rig.set_param(Envelope::kRelease, const_lanes(lanes, frames, p.release));
  rig.set_param(Envelope::kAttackCurve, const_lanes(lanes, frames, p.attack_curve));
  rig.set_param(Envelope::kDecayCurve, const_lanes(lanes, frames, p.decay_curve));
  rig.set_param(Envelope::kReleaseCurve, const_lanes(lanes, frames, p.release_curve));
  rig.set_param(Envelope::kVelocityAmount, const_lanes(lanes, frames, p.velocity_amount));
}

RigResult run_env(int lanes, int block, float sample_rate, const LaneSignals& gate, const EnvParams& p,
                  const std::optional<LaneSignals>& velocity = std::nullopt) {
  const int frames = int(gate[0].size());
  ModuleRig rig = make_rig(lanes, block, sample_rate);
  rig.set_inlet(Envelope::kGate, gate);
  if (velocity) rig.set_inlet(Envelope::kVelocity, *velocity);
  set_params(rig, lanes, frames, p);
  return rig.run(frames);
}

template <class Pred>
int first_at(const std::vector<float>& x, int from, Pred pred) {
  for (int i = from; i < int(x.size()); ++i)
    if (pred(x[size_t(i)])) return i;
  return -1;
}

uint64_t output_hash(const RigResult& r) {
  uint64_t h = 1469598103934665603ull;
  for (const LaneSignals& outlet : r.outlets)
    for (const std::vector<float>& lane : outlet)
      for (float x : lane) {
        const uint32_t w = pmot::bits(x);
        for (int b = 0; b < 4; ++b) {
          h ^= uint64_t((w >> (8 * b)) & 0xFFu);
          h *= 1099511628211ull;
        }
      }
  return h;
}

}

TEST_CASE("envelope: Parameter and port ranges follow the ticket") {
  REQUIRE(Envelope::info.params.size() == 9);
  CHECK(std::string(Envelope::info.params[size_t(Envelope::kDelay)].id) == "delay");
  CHECK(std::string(Envelope::info.params[size_t(Envelope::kDelay)].label) == "Delay");
  CHECK(Envelope::info.params[size_t(Envelope::kDelay)].min == 0.0f);
  CHECK(Envelope::info.params[size_t(Envelope::kDelay)].max == 30.0f);
  CHECK(Envelope::info.params[size_t(Envelope::kDelay)].def == 0.0f);
  CHECK(Envelope::info.params[size_t(Envelope::kDelay)].unit == pmo::Unit::Seconds);
  CHECK(Envelope::info.params[size_t(Envelope::kAttack)].min == 0.0f);
  CHECK(Envelope::info.params[size_t(Envelope::kAttack)].max == 30.0f);
  CHECK(Envelope::info.params[size_t(Envelope::kAttack)].unit == pmo::Unit::Seconds);
  CHECK(Envelope::info.params[size_t(Envelope::kDecay)].max == 30.0f);
  CHECK(Envelope::info.params[size_t(Envelope::kDecay)].unit == pmo::Unit::Seconds);
  CHECK(Envelope::info.params[size_t(Envelope::kSustain)].min == 0.0f);
  CHECK(Envelope::info.params[size_t(Envelope::kSustain)].max == 1.0f);
  CHECK(Envelope::info.params[size_t(Envelope::kRelease)].max == 30.0f);
  CHECK(Envelope::info.params[size_t(Envelope::kRelease)].unit == pmo::Unit::Seconds);
  for (int p : {int(Envelope::kAttackCurve), int(Envelope::kDecayCurve), int(Envelope::kReleaseCurve)}) {
    CHECK(Envelope::info.params[size_t(p)].min == -1.0f);
    CHECK(Envelope::info.params[size_t(p)].max == 1.0f);
    CHECK(Envelope::info.params[size_t(p)].def == 0.0f);
    CHECK(Envelope::info.params[size_t(p)].unit == pmo::Unit::Plain);
  }
  CHECK(std::string(Envelope::info.params[size_t(Envelope::kAttackCurve)].id) == "attack_curve");
  CHECK(std::string(Envelope::info.params[size_t(Envelope::kDecayCurve)].id) == "decay_curve");
  CHECK(std::string(Envelope::info.params[size_t(Envelope::kReleaseCurve)].id) == "release_curve");
  CHECK(std::string(Envelope::info.params[size_t(Envelope::kAttackCurve)].label) == "Attack Curve");
  CHECK(std::string(Envelope::info.params[size_t(Envelope::kDecayCurve)].label) == "Decay Curve");
  CHECK(std::string(Envelope::info.params[size_t(Envelope::kReleaseCurve)].label) == "Release Curve");
  CHECK(Envelope::info.params[size_t(Envelope::kVelocityAmount)].min == 0.0f);
  CHECK(Envelope::info.params[size_t(Envelope::kVelocityAmount)].max == 1.0f);
  CHECK(Envelope::info.params[size_t(Envelope::kVelocityAmount)].def == 1.0f);
  CHECK(Envelope::info.params[size_t(Envelope::kAttack)].curve == pmo::Curve::middle(0.3f));
  CHECK(Envelope::info.params[size_t(Envelope::kDecay)].curve == pmo::Curve::middle(0.3f));
  CHECK(Envelope::info.params[size_t(Envelope::kRelease)].curve == pmo::Curve::middle(0.3f));
  REQUIRE(Envelope::info.inlets.size() == 2);
  CHECK(std::string(Envelope::info.inlets[size_t(Envelope::kGate)].label) == "Gate");
  CHECK(std::string(Envelope::info.inlets[size_t(Envelope::kVelocity)].label) == "Velocity");
  REQUIRE(Envelope::info.outlets.size() == 1);
  CHECK(std::string(Envelope::info.outlets[size_t(Envelope::kOut)].label) == "Out");
  ModuleRig rig = make_rig(1, 16, 48000.0f);
  CHECK(rig.max_silent_frames() == 0);
}

TEST_CASE("envelope: stage times are within 1 sample at 44.1, 48 and 96 kHz, block 1, 16 and 64, Curve -1, 0 and 1") {
  for (float sr : {44100.0f, 48000.0f, 96000.0f}) {
    for (int block : {1, 16, 64}) {
      for (float curve : {-1.0f, 0.0f, 1.0f}) {
        const int na = samples_of(0.010, sr);
        const int nd = samples_of(0.050, sr);
        const int nr = samples_of(0.200, sr);
        const int edge = 37;
        const int fall = edge + na + nd + samples_of(0.050, sr);
        const int frames = round_up(fall + nr + samples_of(0.020, sr), block);
        const LaneSignals gate = gate_intervals(1, frames, {{{edge, fall}}});
        const RigResult r = run_env(1, block, sr, gate, EnvParams{0.010f, 0.050f, 0.5f, 0.200f, curve, 1.0f});
        const std::vector<float>& x = r.outlets[Envelope::kOut][0];
        CAPTURE(sr);
        CAPTURE(block);
        CAPTURE(curve);
        require_clean(x);
        CHECK(pmo::analyze::measure_levels(x).peak == 1.0);
        CHECK(x[size_t(edge - 1)] == 0.0f);
        const int hit_peak = first_at(x, edge, [](float v) { return v >= 1.0f - 1e-6f; });
        const int hit_sustain = first_at(x, hit_peak < 0 ? edge : hit_peak,
                                         [](float v) { return v <= 0.5f + 1e-6f; });
        const int hit_zero = first_at(x, fall, [](float v) { return v <= 1e-6f; });
        CAPTURE(hit_peak);
        CAPTURE(hit_sustain);
        CAPTURE(hit_zero);
        CHECK(hit_peak >= 0);
        CHECK(std::abs(hit_peak - (edge + na)) <= 1);
        CHECK(hit_sustain >= 0);
        CHECK(std::abs(hit_sustain - (edge + na + nd)) <= 1);
        CHECK(hit_zero >= 0);
        CHECK(std::abs(hit_zero - (fall + nr)) <= 1);
      }
    }
  }
}

TEST_CASE("envelope: Attack 0 jumps to the peak in the edge sample") {
  for (int block : {1, 16, 64}) {
    for (float curve : {-1.0f, 0.0f, 1.0f}) {
      const int edge = 53;
      const int frames = round_up(4096, block);
      const LaneSignals gate = gate_intervals(1, frames, {{{edge, 3000}}});
      const RigResult r = run_env(1, block, 48000.0f, gate, EnvParams{0.0f, 0.050f, 0.5f, 0.200f, curve, 1.0f});
      const std::vector<float>& x = r.outlets[Envelope::kOut][0];
      CAPTURE(block);
      CAPTURE(curve);
      CHECK(x[size_t(edge - 1)] == 0.0f);
      CHECK(x[size_t(edge)] == 1.0f);
    }
  }
}

TEST_CASE("envelope: Curve bulges the drawn level up for +1 and sags it down for -1 in every stage") {
  const int edge = 16;
  const int na = 480;
  const int nd = 2400;
  const int nr = 9600;
  const int fall = 5000;
  const int retrigger = 11000;
  const int frames = 16384;
  const LaneSignals gate = gate_intervals(1, frames, {{{edge, fall}, {retrigger, 15000}}});
  const int attack_mid = edge + na / 2 - 1;
  const int decay_mid = edge + na + nd / 2 - 1;
  const int release_mid = fall + nr / 2 - 1;
  const int retrigger_mid = retrigger + na / 2 - 1;
  for (float curve : {-1.0f, 0.0f, 1.0f}) {
    const RigResult r = run_env(1, 16, 48000.0f, gate, EnvParams{0.010f, 0.050f, 0.5f, 0.200f, curve, 1.0f});
    const std::vector<float>& x = r.outlets[Envelope::kOut][0];
    const double attack_level = x[size_t(attack_mid)];
    const double decay_level = x[size_t(decay_mid)];
    const double release_level = x[size_t(release_mid)];
    const double retrigger_start = x[size_t(retrigger - 1)];
    const double retrigger_level = x[size_t(retrigger_mid)];
    const double retrigger_straight = 0.5 * (retrigger_start + 1.0);
    CAPTURE(curve);
    CAPTURE(attack_level);
    CAPTURE(decay_level);
    CAPTURE(release_level);
    CAPTURE(retrigger_start);
    CAPTURE(retrigger_level);
    CHECK(retrigger_start > 0.0);
    if (curve > 0.0f) {
      CHECK(attack_level > 0.5);
      CHECK(decay_level > 0.75);
      CHECK(release_level > 0.25);
      CHECK(retrigger_level > retrigger_straight);
    } else if (curve < 0.0f) {
      CHECK(attack_level < 0.5);
      CHECK(decay_level < 0.75);
      CHECK(release_level < 0.25);
      CHECK(retrigger_level < retrigger_straight);
    } else {
      CHECK(std::fabs(attack_level - 0.5) <= 1e-5);
      CHECK(std::fabs(decay_level - 0.75) <= 1e-5);
      CHECK(std::fabs(release_level - 0.25) <= 1e-5);
      CHECK(std::fabs(retrigger_level - retrigger_straight) <= 1e-5);
    }
  }
}

TEST_CASE("envelope: Delay holds the start level for Delay seconds, then Attack") {
  for (float sr : {44100.0f, 48000.0f, 96000.0f}) {
    for (int block : {1, 16, 64}) {
      for (float delay_s : {0.0f, 0.010f, 0.050f}) {
        const int delay = samples_of(delay_s, sr);
        const int attack = samples_of(0.010, sr);
        const int edge = 37;
        const int fall = edge + delay + attack + samples_of(0.100, sr);
        const int frames = round_up(fall + samples_of(0.250, sr), block);
        const LaneSignals gate = gate_intervals(1, frames, {{{edge, fall}}});
        const RigResult r = run_env(1, block, sr, gate,
                                    EnvParams{delay_s, 0.010f, 0.050f, 0.5f, 0.200f, 0.0f, 0.0f, 0.0f, 1.0f});
        const std::vector<float>& x = r.outlets[Envelope::kOut][0];
        CAPTURE(sr);
        CAPTURE(block);
        CAPTURE(delay_s);
        require_clean(x);
        for (int i = edge; i < edge + delay; ++i) REQUIRE(x[size_t(i)] == 0.0f);
        CHECK(x[size_t(edge + delay)] > 0.0f);
        const int hit_peak = first_at(x, edge + delay, [](float v) { return v >= 1.0f - 1e-6f; });
        REQUIRE(hit_peak >= 0);
        CHECK(std::abs(hit_peak - (edge + delay + attack)) <= 1);
      }
    }
  }
}

TEST_CASE("envelope: each Curve shapes only its own segment") {
  const int edge = 16;
  const int attack = 480;
  const int decay = 2400;
  const int release = 9600;
  const int fall = 10000;
  const int frames = 24576;
  const LaneSignals gate = gate_intervals(1, frames, {{{edge, fall}}});
  auto run = [&](float ac, float dc, float rc) {
    return run_env(1, 16, 48000.0f, gate, EnvParams{0.0f, 0.010f, 0.050f, 0.5f, 0.200f, ac, dc, rc, 1.0f})
        .outlets[Envelope::kOut][0];
  };
  const std::vector<float> base = run(0.0f, 0.0f, 0.0f);
  const int attack_sample = edge + attack / 2 - 1;
  const int decay_sample = edge + attack + decay / 2 - 1;
  const int release_sample = fall + release / 2 - 1;
  const float base_a = base[size_t(attack_sample)];
  const float base_d = base[size_t(decay_sample)];
  const float base_r = base[size_t(release_sample)];
  CHECK(std::fabs(base_a - 0.5) <= 1e-5);
  CHECK(std::fabs(base_d - 0.75) <= 1e-5);
  CHECK(std::fabs(base_r - 0.25) <= 1e-5);

  const std::vector<float> bulge_attack = run(1.0f, 0.0f, 0.0f);
  CHECK(bulge_attack[size_t(attack_sample)] > base_a);
  CHECK(bulge_attack[size_t(decay_sample)] == base_d);
  CHECK(bulge_attack[size_t(release_sample)] == base_r);
  const std::vector<float> sag_attack = run(-1.0f, 0.0f, 0.0f);
  CHECK(sag_attack[size_t(attack_sample)] < base_a);
  CHECK(sag_attack[size_t(decay_sample)] == base_d);
  CHECK(sag_attack[size_t(release_sample)] == base_r);

  const std::vector<float> bulge_decay = run(0.0f, 1.0f, 0.0f);
  CHECK(bulge_decay[size_t(attack_sample)] == base_a);
  CHECK(bulge_decay[size_t(decay_sample)] > base_d);
  CHECK(bulge_decay[size_t(release_sample)] == base_r);
  const std::vector<float> sag_decay = run(0.0f, -1.0f, 0.0f);
  CHECK(sag_decay[size_t(attack_sample)] == base_a);
  CHECK(sag_decay[size_t(decay_sample)] < base_d);
  CHECK(sag_decay[size_t(release_sample)] == base_r);

  const std::vector<float> bulge_release = run(0.0f, 0.0f, 1.0f);
  CHECK(bulge_release[size_t(attack_sample)] == base_a);
  CHECK(bulge_release[size_t(decay_sample)] == base_d);
  CHECK(bulge_release[size_t(release_sample)] > base_r);
  const std::vector<float> sag_release = run(0.0f, 0.0f, -1.0f);
  CHECK(sag_release[size_t(attack_sample)] == base_a);
  CHECK(sag_release[size_t(decay_sample)] == base_d);
  CHECK(sag_release[size_t(release_sample)] < base_r);
}

TEST_CASE("envelope: retrigger and release during Delay stay click-free and follow the stage rules") {
  constexpr float sr = 48000.0f;
  constexpr int frames = 16384;
  const int delay = samples_of(0.010, sr);
  const int attack = samples_of(0.010, sr);
  const int release = samples_of(0.200, sr);
  const EnvParams params{0.010f, 0.010f, 0.050f, 0.5f, 0.200f, 0.0f, 0.0f, 0.0f, 1.0f};
  SUBCASE("a rise during Release enters a new Delay from the present level") {
    const int rise = 4100;
    const LaneSignals gate = gate_intervals(1, frames, {{{20, 4000}, {rise, 8000}}});
    const RigResult r = run_env(1, 16, sr, gate, params);
    const std::vector<float>& x = r.outlets[Envelope::kOut][0];
    require_clean(x);
    const float held = x[size_t(rise - 1)];
    REQUIRE(held > 0.4f);
    for (int i = rise; i < rise + delay; ++i) REQUIRE(x[size_t(i)] == held);
    CHECK(x[size_t(rise + delay)] > held);
    const int hit = first_at(x, rise + delay, [](float v) { return v >= 1.0f - 1e-6f; });
    REQUIRE(hit >= 0);
    CHECK(std::abs(hit - (rise + delay + attack)) <= 1);
    for (int i = rise; i < rise + delay + attack; ++i)
      REQUIRE(std::abs(x[size_t(i)] - x[size_t(i - 1)]) <= (1.0 - held) / double(attack) + 1e-6);
  }
  SUBCASE("one-sample-low retrigger during Delay restarts Delay from the present level") {
    const int rise = 4100;
    const int low = rise + 100;
    const int rise_again = low + 1;
    const LaneSignals gate = gate_intervals(1, frames, {{{20, 4000}, {rise, low}, {rise_again, 8000}}});
    const RigResult r = run_env(1, 16, sr, gate, params);
    const std::vector<float>& x = r.outlets[Envelope::kOut][0];
    require_clean(x);
    const float held = x[size_t(rise - 1)];
    const float after_low = x[size_t(low)];
    CHECK(after_low < held);
    CHECK(held - after_low <= held / double(release) + 1e-6);
    CHECK(x[size_t(rise_again)] == after_low);
    for (int i = rise_again; i < rise_again + delay; ++i) REQUIRE(x[size_t(i)] == after_low);
    CHECK(x[size_t(rise_again + delay)] > after_low);
    const int hit = first_at(x, rise_again + delay, [](float v) { return v >= 1.0f - 1e-6f; });
    REQUIRE(hit >= 0);
    CHECK(std::abs(hit - (rise_again + delay + attack)) <= 1);
  }
  SUBCASE("a falling edge during Delay starts Release from the held start level") {
    const int rise = 4100;
    const int fall = rise + delay / 2;
    const LaneSignals gate = gate_intervals(1, frames, {{{20, 4000}, {rise, fall}}});
    const RigResult r = run_env(1, 16, sr, gate, params);
    const std::vector<float>& x = r.outlets[Envelope::kOut][0];
    require_clean(x);
    const float held = x[size_t(rise - 1)];
    for (int i = rise; i < fall; ++i) REQUIRE(x[size_t(i)] == held);
    CHECK(x[size_t(fall)] < held);
    CHECK(held - x[size_t(fall)] <= held / double(release) + 1e-6);
    const int hit = first_at(x, fall, [](float v) { return v <= 1e-6f; });
    REQUIRE(hit >= 0);
    CHECK(std::abs(hit - (fall + release)) <= 1);
    for (int i = fall + 1; i < fall + release; ++i) {
      REQUIRE(x[size_t(i)] <= x[size_t(i - 1)]);
      REQUIRE(x[size_t(i - 1)] - x[size_t(i)] <= held / double(release) + 1e-5);
    }
  }
}

namespace {

std::vector<float> render_legato(bool second_note) {
  pmo::Patch patch;
  const pmo::LoadResult loaded = pmo::load_patch(R"({
    "format": 1,
    "settings": {"polyphony": 1, "mono": true, "legato": true, "block_size": 16, "safety_limiter": false},
    "modules": [
      {"id": 1, "type": "note_in"},
      {"id": 2, "type": "envelope", "params": {"delay": 0.05, "attack": 0.01, "decay": 0.05,
        "sustain": 0.5, "release": 0.2, "velocity_amount": 1}},
      {"id": 3, "type": "audio_out"}
    ],
    "cables": [
      {"from": {"module": 1, "outlet": "gate"}, "to": {"module": 2, "inlet": "gate"}},
      {"from": {"module": 2, "outlet": "out"}, "to": {"module": 3, "inlet": "left"}}
    ]
  })", pmo::Registry::global(), patch);
  REQUIRE_MESSAGE(loaded.ok, loaded.error);
  pmo::CompileResult compiled = pmo::compile(patch, pmo::Registry::global(), 48000.0);
  REQUIRE_MESSAGE(compiled.schedule != nullptr, compiled.error);
  pmo::Engine engine(std::move(compiled.schedule));
  pmo::Event first;
  first.kind = pmo::Event::NoteOn;
  first.frame = 0;
  first.key = 60;
  first.velocity = 0.8f;
  first.note_id = 1;
  std::vector<pmo::Event> events = {first};
  if (second_note) {
    pmo::Event second = first;
    second.frame = 1000;
    second.key = 64;
    second.note_id = 2;
    events.push_back(second);
  }
  constexpr int kFrames = 8192;
  std::vector<float> l(size_t(kFrames), 0.0f), r(size_t(kFrames), 0.0f), zero(size_t(kFrames), 0.0f);
  const float* in[2] = {zero.data(), zero.data()};
  float* out[2] = {l.data(), r.data()};
  pmo::Transport transport{};
  engine.process(in, out, kFrames, transport, events);
  return l;
}

}

TEST_CASE("envelope: legato note changes during Delay do not retrigger it") {
  const std::vector<float> single = render_legato(false);
  const std::vector<float> legato = render_legato(true);
  REQUIRE(single.size() == legato.size());
  for (size_t i = 0; i < single.size(); ++i) REQUIRE(single[i] == legato[i]);
  const int onset = first_at(single, 0, [](float v) { return v > 0.0f; });
  REQUIRE(onset >= 0);
  CHECK(std::abs(onset - (16 + 2400)) <= 1);
  const int hit = first_at(single, onset, [](float v) { return v >= 1.0f - 1e-6f; });
  REQUIRE(hit >= 0);
  CHECK(std::abs(hit - (16 + 2400 + 480)) <= 1);
}

TEST_CASE("envelope: a Patch with the old curve Parameter loads all three curves from it") {
  pmo::Patch patch;
  const pmo::LoadResult loaded = pmo::load_patch(R"({
    "format": 1,
    "modules": [{"id": 1, "type": "envelope", "params": {"curve": 0.35}}]
  })", pmo::Registry::global(), patch);
  REQUIRE_MESSAGE(loaded.ok, loaded.error);
  REQUIRE(patch.modules.size() == 1);
  CHECK(patch.modules[0].params.at("delay") == 0.0);
  CHECK(patch.modules[0].params.at("attack_curve") == doctest::Approx(0.35));
  CHECK(patch.modules[0].params.at("decay_curve") == doctest::Approx(0.35));
  CHECK(patch.modules[0].params.at("release_curve") == doctest::Approx(0.35));
  CHECK(patch.modules[0].params.count("curve") == 0);
  CHECK(patch.modules[0].unknown_params.count("curve") == 0);
  const pmo::Json saved = pmo::Json::parse(pmo::save_patch(patch));
  CHECK_FALSE(saved["modules"][0]["params"].contains("curve"));
  CHECK(saved["modules"][0]["params"]["attack_curve"] == doctest::Approx(0.35));

  const pmo::LoadResult mixed = pmo::load_patch(R"({
    "format": 1,
    "modules": [{"id": 1, "type": "envelope", "params": {"curve": -0.5, "decay_curve": 0.25}}]
  })", pmo::Registry::global(), patch);
  REQUIRE_MESSAGE(mixed.ok, mixed.error);
  CHECK(patch.modules[0].params.at("attack_curve") == doctest::Approx(-0.5));
  CHECK(patch.modules[0].params.at("decay_curve") == doctest::Approx(0.25));
  CHECK(patch.modules[0].params.at("release_curve") == doctest::Approx(-0.5));
}

TEST_CASE("envelope: Gate edges are found to the sample in every Lane at different positions") {
  constexpr float sr = 48000.0f;
  constexpr int block = 64;
  constexpr int lanes = 8;
  constexpr int frames = 8192;
  const int offsets[lanes] = {63, 0, 17, 32, 5, 48, 1, 31};
  std::vector<std::vector<std::pair<int, int>>> intervals{size_t(lanes)};
  for (int l = 0; l < lanes; ++l) intervals[size_t(l)] = {{128 + offsets[l], 128 + offsets[l] + 2000}};
  const LaneSignals gate = gate_intervals(lanes, frames, intervals);
  const RigResult r = run_env(lanes, block, sr, gate, EnvParams{0.010f, 0.050f, 0.5f, 0.200f, 0.0f, 1.0f});
  for (int l = 0; l < lanes; ++l) {
    const int edge = 128 + offsets[l];
    const std::vector<float>& x = r.outlets[Envelope::kOut][size_t(l)];
    CAPTURE(l);
    CHECK(x[size_t(edge - 1)] == 0.0f);
    CHECK(x[size_t(edge)] > 0.0f);
    const int hit = first_at(x, edge, [](float v) { return v >= 1.0f - 1e-6f; });
    CHECK(hit >= 0);
    CHECK(std::abs(hit - (edge + 480)) <= 1);
  }
  std::vector<std::vector<std::pair<int, int>>> fall_intervals{size_t(lanes)};
  for (int l = 0; l < lanes; ++l) fall_intervals[size_t(l)] = {{0, 1024 + 7 * l}};
  const LaneSignals gate2 = gate_intervals(lanes, frames, fall_intervals);
  const RigResult r2 = run_env(lanes, block, sr, gate2, EnvParams{0.002f, 0.002f, 1.0f, 0.010f, 0.0f, 1.0f});
  for (int l = 0; l < lanes; ++l) {
    const int fall = 1024 + 7 * l;
    const std::vector<float>& x = r2.outlets[Envelope::kOut][size_t(l)];
    CAPTURE(l);
    const int hit = first_at(x, fall, [](float v) { return v <= 1e-6f; });
    CHECK(hit >= 0);
    CHECK(std::abs(hit - (fall + 480)) <= 1);
  }
}

namespace {

void check_retrigger(const std::vector<std::pair<int, int>>& intervals, int retrigger, float min_level) {
  constexpr int frames = 16384;
  const int na = 480;
  const LaneSignals gate = gate_intervals(1, frames, {intervals});
  const RigResult r = run_env(1, 16, 48000.0f, gate, EnvParams{0.010f, 0.050f, 0.5f, 0.200f, 0.0f, 1.0f});
  const std::vector<float>& x = r.outlets[Envelope::kOut][0];
  const float before = x[size_t(retrigger - 1)];
  const float at = x[size_t(retrigger)];
  CAPTURE(retrigger);
  CAPTURE(before);
  CAPTURE(at);
  CHECK(at > min_level);
  CHECK(std::fabs(double(at) - double(before)) <= (1.0 - double(before)) / double(na) + 1e-6);
  const int hit = first_at(x, retrigger, [](float v) { return v >= 1.0f - 1e-6f; });
  CHECK(hit >= 0);
  CHECK(std::abs(hit - (retrigger + na)) <= 1);
}

}

TEST_CASE("envelope: retrigger during Decay, Sustain and Release restarts Attack from the present level") {
  SUBCASE("during Decay") { check_retrigger({{20, 1000}, {1010, 4000}}, 1010, 0.8f); }
  SUBCASE("during Sustain") { check_retrigger({{20, 4000}, {4200, 7000}}, 4200, 0.4f); }
  SUBCASE("during Release") { check_retrigger({{20, 4000}, {6400, 9000}}, 6400, 0.3f); }
  SUBCASE("one-sample-low retrigger counts as a new edge") {
    check_retrigger({{20, 4000}, {4001, 7000}}, 4001, 0.45f);
    constexpr int frames = 16384;
    const LaneSignals gate = gate_intervals(1, frames, {{{20, 4000}, {4001, 7000}}});
    const RigResult r = run_env(1, 16, 48000.0f, gate, EnvParams{0.010f, 0.050f, 0.5f, 0.200f, 0.0f, 1.0f});
    const std::vector<float>& x = r.outlets[Envelope::kOut][0];
    CHECK(x[size_t(4002)] > x[size_t(4001)]);
    CHECK(x[size_t(4001)] > 0.5f);
  }
}

TEST_CASE("envelope: a falling edge during Attack starts Release from the present level in that sample") {
  constexpr int frames = 16384;
  const int fall = 120;
  const LaneSignals gate = gate_intervals(1, frames, {{{20, fall}}});
  const RigResult r = run_env(1, 16, 48000.0f, gate, EnvParams{0.010f, 0.050f, 0.5f, 0.200f, 0.0f, 1.0f});
  const std::vector<float>& x = r.outlets[Envelope::kOut][0];
  const float before = x[size_t(fall - 1)];
  const float at = x[size_t(fall)];
  CHECK(before > 0.15f);
  CHECK(before < 0.25f);
  CHECK(at < before);
  CHECK(double(before) - double(at) <= double(before) / 9600.0 + 1e-6);
  const int hit = first_at(x, fall, [](float v) { return v <= 1e-6f; });
  CHECK(hit >= 0);
  CHECK(std::abs(hit - (fall + 9600)) <= 1);
}

TEST_CASE("envelope: peak level equals 1 - Velocity Amount + Velocity Amount x Velocity") {
  const int edge = 37;
  const int frames = 4096;
  const LaneSignals gate = gate_intervals(1, frames, {{{edge, 3000}}});
  for (float amount : {0.0f, 0.5f, 1.0f}) {
    for (float vel : {0.0f, 0.5f, 1.0f}) {
      const LaneSignals velocity = const_lanes(1, frames, vel);
      const RigResult r = run_env(1, 16, 48000.0f, gate, EnvParams{0.0f, 0.100f, 0.5f, 0.200f, 0.0f, amount}, velocity);
      const std::vector<float>& x = r.outlets[Envelope::kOut][0];
      const double expected = 1.0 - double(amount) + double(amount) * double(vel);
      CAPTURE(amount);
      CAPTURE(vel);
      CHECK(std::fabs(double(x[size_t(edge)]) - expected) <= 1e-6);
      CHECK(std::fabs(pmo::analyze::measure_levels(std::span<const float>(&x[size_t(edge)], 1)).peak - expected) <= 1e-6);
    }
    const RigResult r = run_env(1, 16, 48000.0f, gate, EnvParams{0.0f, 0.100f, 0.5f, 0.200f, 0.0f, amount});
    CHECK(std::fabs(double(r.outlets[Envelope::kOut][0][size_t(edge)]) - 1.0) <= 1e-6);
  }
}

TEST_CASE("envelope: 60 s stability with times at extremes, Curve at both ends, random Gate and audio-rate Parameters") {
  constexpr int kFrames = 60 * 48000;
  auto random_gate = [&] {
    LaneSignals gate(1, std::vector<float>(size_t(kFrames)));
    pmot::XorShift rng(4242);
    for (int i = 0; i < kFrames; ++i) gate[0][size_t(i)] = (rng.next() & 1u) ? 1.0f : 0.0f;
    return gate;
  };
  auto random_velocity = [&] {
    LaneSignals vel(1, std::vector<float>(size_t(kFrames)));
    pmot::XorShift rng(777);
    for (int i = 0; i < kFrames; ++i) vel[0][size_t(i)] = 0.5f * (rng.signed_unit() + 1.0f);
    return vel;
  };
  const LaneSignals gate = random_gate();
  const LaneSignals velocity = random_velocity();
  auto run_stable = [&](const LaneSignals& delay, const LaneSignals& attack, const LaneSignals& decay,
                        const LaneSignals& sustain, const LaneSignals& release, const LaneSignals& attack_curve,
                        const LaneSignals& decay_curve, const LaneSignals& release_curve,
                        const LaneSignals& amount) {
    ModuleRig rig = make_rig(1, 16, 48000.0f);
    rig.set_inlet(Envelope::kGate, gate);
    rig.set_inlet(Envelope::kVelocity, velocity);
    rig.set_param(Envelope::kDelay, delay);
    rig.set_param(Envelope::kAttack, attack);
    rig.set_param(Envelope::kDecay, decay);
    rig.set_param(Envelope::kSustain, sustain);
    rig.set_param(Envelope::kRelease, release);
    rig.set_param(Envelope::kAttackCurve, attack_curve);
    rig.set_param(Envelope::kDecayCurve, decay_curve);
    rig.set_param(Envelope::kReleaseCurve, release_curve);
    rig.set_param(Envelope::kVelocityAmount, amount);
    const RigResult r = rig.run(kFrames);
    require_stable(r, 1.0);
    for (float v : r.outlets[Envelope::kOut][0]) CHECK(v >= 0.0f);
  };
  const LaneSignals zero = const_lanes(1, kFrames, 0.0f);
  const LaneSignals max30 = const_lanes(1, kFrames, 30.0f);
  const LaneSignals sweep30 = sweep_lanes(1, kFrames, 0.0f, 30.0f);
  const LaneSignals sweep01 = sweep_lanes(1, kFrames, 0.0f, 1.0f);
  const LaneSignals sweep_m11 = sweep_lanes(1, kFrames, -1.0f, 1.0f);
  SUBCASE("every time at its minimum, curves -1") {
    run_stable(zero, zero, zero, sweep01, zero, const_lanes(1, kFrames, -1.0f), const_lanes(1, kFrames, -1.0f),
               const_lanes(1, kFrames, -1.0f), sweep01);
  }
  SUBCASE("every time at its minimum, curves 1") {
    run_stable(zero, zero, zero, sweep01, zero, const_lanes(1, kFrames, 1.0f), const_lanes(1, kFrames, 1.0f),
               const_lanes(1, kFrames, 1.0f), sweep01);
  }
  SUBCASE("every time at its maximum, curves -1") {
    run_stable(max30, max30, max30, sweep01, max30, const_lanes(1, kFrames, -1.0f), const_lanes(1, kFrames, -1.0f),
               const_lanes(1, kFrames, -1.0f), sweep01);
  }
  SUBCASE("every time at its maximum, curves 1") {
    run_stable(max30, max30, max30, sweep01, max30, const_lanes(1, kFrames, 1.0f), const_lanes(1, kFrames, 1.0f),
               const_lanes(1, kFrames, 1.0f), sweep01);
  }
  SUBCASE("every Parameter modulated at audio rate") {
    run_stable(sweep30, sweep30, sweep30, sweep01, sweep30, sweep_m11, sweep_m11, sweep_m11, sweep01);
  }
}

TEST_CASE("envelope: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes with different Gate patterns per Lane") {
  constexpr int kFrames = 8192;
  for (int lanes : {1, 4, 5, 16}) {
    LaneSignals gate{size_t(lanes), std::vector<float>(size_t(kFrames))};
    LaneSignals velocity{size_t(lanes), std::vector<float>(size_t(kFrames))};
    for (int l = 0; l < lanes; ++l) {
      pmot::XorShift rng(6000 + uint64_t(l));
      float value = 0.0f;
      int hold = 0;
      for (int i = 0; i < kFrames; ++i) {
        if (hold-- <= 0) {
          value = (rng.next() & 1u) ? 1.0f : 0.0f;
          hold = 50 + int(rng.next() % 400u);
        }
        gate[size_t(l)][size_t(i)] = value;
        velocity[size_t(l)][size_t(i)] = 0.5f * (rng.signed_unit() + 1.0f);
      }
    }
    auto random_param = [&](float lo, float hi, uint64_t seed) {
      LaneSignals s{size_t(lanes), std::vector<float>(size_t(kFrames))};
      for (int l = 0; l < lanes; ++l) {
        pmot::XorShift rng(seed + uint64_t(l));
        for (int i = 0; i < kFrames; ++i) s[size_t(l)][size_t(i)] = lo + (hi - lo) * 0.5f * (rng.signed_unit() + 1.0f);
      }
      return s;
    };
    const LaneSignals delay = random_param(0.0f, 0.020f, 7000);
    const LaneSignals attack = random_param(0.0f, 0.020f, 10000);
    const LaneSignals decay = random_param(0.0f, 0.080f, 20000);
    const LaneSignals sustain = random_param(0.0f, 1.0f, 30000);
    const LaneSignals release = random_param(0.0f, 0.300f, 40000);
    const LaneSignals attack_curve = random_param(-1.0f, 1.0f, 50000);
    const LaneSignals decay_curve = random_param(-1.0f, 1.0f, 55000);
    const LaneSignals release_curve = random_param(-1.0f, 1.0f, 65000);
    const LaneSignals amount = random_param(0.0f, 1.0f, 60000);
    auto rig_of = [&](auto tag) {
      using M = decltype(tag);
      ModuleRig rig = ModuleRig::of<M>(RigConfig{.lanes = lanes, .block = 16, .sample_rate = 48000.0f});
      rig.set_inlet(Envelope::kGate, gate);
      rig.set_inlet(Envelope::kVelocity, velocity);
      rig.set_param(Envelope::kDelay, delay);
      rig.set_param(Envelope::kAttack, attack);
      rig.set_param(Envelope::kDecay, decay);
      rig.set_param(Envelope::kSustain, sustain);
      rig.set_param(Envelope::kRelease, release);
      rig.set_param(Envelope::kAttackCurve, attack_curve);
      rig.set_param(Envelope::kDecayCurve, decay_curve);
      rig.set_param(Envelope::kReleaseCurve, release_curve);
      rig.set_param(Envelope::kVelocityAmount, amount);
      return rig;
    };
    ModuleRig rs = rig_of(EnvelopeScalar{});
    ModuleRig rv = rig_of(Envelope{});
    CAPTURE(lanes);
    require_bit_exact(rs.run(kFrames).outlets[Envelope::kOut], rv.run(kFrames).outlets[Envelope::kOut]);
  }
}

TEST_CASE("envelope: steady and moving renders match frozen golden hashes") {
  constexpr int kLanes = 4;
  constexpr int kSteadyFrames = 4800;
  std::vector<std::vector<std::pair<int, int>>> intervals = {
      {{37, 1500}, {1700, 3000}},
      {{0, 600}, {800, 2400}},
      {{200, 2000}, {2200, 4600}},
      {{128, 1000}, {2500, 4000}}};
  const LaneSignals steady_gate = gate_intervals(kLanes, kSteadyFrames, intervals);
  LaneSignals steady_velocity{size_t(kLanes), std::vector<float>(size_t(kSteadyFrames))};
  for (int l = 0; l < kLanes; ++l)
    for (int i = 0; i < kSteadyFrames; ++i)
      steady_velocity[size_t(l)][size_t(i)] =
          float(0.5 + 0.4 * std::sin(2.0 * 3.141592653589793 * double(i + 97 * l) / 733.0));
  ModuleRig steady_rig = make_rig(kLanes, 16, 48000.0f);
  steady_rig.set_inlet(Envelope::kGate, steady_gate);
  steady_rig.set_inlet(Envelope::kVelocity, steady_velocity);
  steady_rig.set_param(Envelope::kAttack, const_per_lane({0.0f, 0.005f, 0.02f, 0.01f}, kSteadyFrames));
  steady_rig.set_param(Envelope::kDecay, const_per_lane({0.01f, 0.05f, 0.1f, 0.02f}, kSteadyFrames));
  steady_rig.set_param(Envelope::kSustain, const_per_lane({0.5f, 0.25f, 0.75f, 1.0f}, kSteadyFrames));
  steady_rig.set_param(Envelope::kRelease, const_per_lane({0.05f, 0.2f, 0.3f, 0.1f}, kSteadyFrames));
  steady_rig.set_param(Envelope::kDelay, const_lanes(kLanes, kSteadyFrames, 0.0f));
  steady_rig.set_param(Envelope::kAttackCurve, const_per_lane({-1.0f, -0.05f, 0.0f, 1.0f}, kSteadyFrames));
  steady_rig.set_param(Envelope::kDecayCurve, const_per_lane({-1.0f, -0.05f, 0.0f, 1.0f}, kSteadyFrames));
  steady_rig.set_param(Envelope::kReleaseCurve, const_per_lane({-1.0f, -0.05f, 0.0f, 1.0f}, kSteadyFrames));
  steady_rig.set_param(Envelope::kVelocityAmount, const_per_lane({0.0f, 0.5f, 1.0f, 0.75f}, kSteadyFrames));
  const uint64_t steady_hash = output_hash(steady_rig.run(kSteadyFrames));

  constexpr int kMovingFrames = 4096;
  LaneSignals moving_gate{size_t(kLanes), std::vector<float>(size_t(kMovingFrames))};
  LaneSignals moving_velocity{size_t(kLanes), std::vector<float>(size_t(kMovingFrames))};
  for (int l = 0; l < kLanes; ++l) {
    pmot::XorShift rng(6000 + uint64_t(l));
    float value = 0.0f;
    int hold = 0;
    for (int i = 0; i < kMovingFrames; ++i) {
      if (hold-- <= 0) {
        value = (rng.next() & 1u) ? 1.0f : 0.0f;
        hold = 50 + int(rng.next() % 400u);
      }
      moving_gate[size_t(l)][size_t(i)] = value;
      moving_velocity[size_t(l)][size_t(i)] = 0.5f * (rng.signed_unit() + 1.0f);
    }
  }
  auto random_param = [&](float lo, float hi, uint64_t seed) {
    LaneSignals s{size_t(kLanes), std::vector<float>(size_t(kMovingFrames))};
    for (int l = 0; l < kLanes; ++l) {
      pmot::XorShift rng(seed + uint64_t(l));
      for (int i = 0; i < kMovingFrames; ++i)
        s[size_t(l)][size_t(i)] = lo + (hi - lo) * 0.5f * (rng.signed_unit() + 1.0f);
    }
    return s;
  };
  ModuleRig moving_rig = make_rig(kLanes, 16, 48000.0f);
  moving_rig.set_inlet(Envelope::kGate, moving_gate);
  moving_rig.set_inlet(Envelope::kVelocity, moving_velocity);
  moving_rig.set_param(Envelope::kAttack, random_param(0.0f, 0.020f, 10000));
  moving_rig.set_param(Envelope::kDecay, random_param(0.0f, 0.080f, 20000));
  moving_rig.set_param(Envelope::kSustain, random_param(0.0f, 1.0f, 30000));
  moving_rig.set_param(Envelope::kRelease, random_param(0.0f, 0.300f, 40000));
  const LaneSignals moving_curve = random_param(-1.0f, 1.0f, 50000);
  moving_rig.set_param(Envelope::kDelay, const_lanes(kLanes, kMovingFrames, 0.0f));
  moving_rig.set_param(Envelope::kAttackCurve, moving_curve);
  moving_rig.set_param(Envelope::kDecayCurve, moving_curve);
  moving_rig.set_param(Envelope::kReleaseCurve, moving_curve);
  moving_rig.set_param(Envelope::kVelocityAmount, random_param(0.0f, 1.0f, 60000));
  const uint64_t moving_hash = output_hash(moving_rig.run(kMovingFrames));
  MESSAGE("envelope golden steady=" << steady_hash << " moving=" << moving_hash);
  CHECK(steady_hash == 0x6c2dde9b7a887a65ull);
  CHECK(moving_hash == 0xc3c7aef29068e1a8ull);
}

TEST_CASE("envelope: CPU bench at 48 kHz, block 16, Release, 16 Lanes is within 0.1 percent of one core per Voice") {
  constexpr int kFrames = 48000;
  ModuleRig rig = ModuleRig::of<Envelope>(RigConfig{.lanes = 16, .block = 16, .sample_rate = 48000.0f});
  LaneSignals gate = const_lanes(16, kFrames, 0.0f);
  for (int l = 0; l < 16; ++l) gate[size_t(l)][0] = 1.0f;
  rig.set_inlet(Envelope::kGate, gate);
  set_params(rig, 16, kFrames, EnvParams{0.0f, 0.0f, 1.0f, 30.0f, 1.0f, 1.0f});
  check_bench_budget(rig, 1.0, "envelope");
}

TEST_CASE("envelope: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical") {
  check_reset_one_lane_leaves_others_bit_identical<Envelope>();
}
