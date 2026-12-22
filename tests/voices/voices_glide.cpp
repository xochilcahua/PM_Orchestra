// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "helpers.h"

#include <pmo/engine.h>
#include <pmo/module.h>

#include <cstring>

using namespace voices_test;

namespace {

using namespace pmo;
std::vector<float> g_pitch_capture;

struct PitchProbe {
  enum In { kPitch };
  enum Out { kOut };
  static constexpr PortInfo inlets[] = {{"pitch", "Pitch"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr ModuleInfo info = {"glide_probe", "Glide Probe", inlets, outlets, {}};
  void prepare(const Setup&) {}
  void reset() {}
  void process(const LaneIo& io) {
    const float* pitch = io.in(kPitch);
    float* out = io.out(kOut);
    for (int i = 0; i < io.frames; ++i) {
      g_pitch_capture.push_back(pitch[i]);
      out[i] = 0.0f;
    }
  }
};
PMO_MODULE(PitchProbe);

struct Render {
  std::vector<float> l, r, pitch;
};

pmo::Event note_event(pmo::Event::Kind kind, int frame, int key, float value, int channel = 0,
                      int id = -1, float retune = 0.0f) {
  pmo::Event e;
  e.kind = kind;
  e.frame = frame;
  e.port = 0;
  e.channel = channel;
  e.key = key;
  e.note_id = id;
  e.velocity = kind == pmo::Event::NoteOn ? value : 0.0f;
  e.release_velocity = kind == pmo::Event::NoteOff ? value : 0.0f;
  e.retune = retune;
  return e;
}

pmo::Event choke_event(int frame, int key, int id) {
  pmo::Event e;
  e.kind = pmo::Event::NoteChoke;
  e.frame = frame;
  e.port = 0;
  e.channel = 0;
  e.key = key;
  e.note_id = id;
  return e;
}

pmo::Event expr_event(int frame, int key, int which, float value, int channel = 0) {
  pmo::Event e;
  e.kind = pmo::Event::NoteExpression;
  e.frame = frame;
  e.port = 0;
  e.channel = channel;
  e.key = key;
  e.note_id = -1;
  e.index = which;
  e.value = value;
  return e;
}

pmo::Patch glide_patch(bool legato, double glide, int block = 16, int polyphony = 4,
                       const char* rate_class = "normal", bool probe = true) {
  Build b(block, false);
  b.set("polyphony", polyphony)
      .set("mono", true)
      .set("legato", legato)
      .set("glide_time", glide)
      .set("note_priority", "last")
      .set("rate_class", rate_class);
  if (probe) {
    b.mod(1, "note_in")
        .mod(2, "glide_probe")
        .mod(3, "audio_out")
        .cable(1, "pitch", 2, "pitch")
        .cable(2, "out", 3, "left")
        .cable(1, "gate", 3, "right");
  } else {
    b.mod(1, "note_in")
        .mod(2, "audio_out")
        .cable(1, "pitch", 2, "left")
        .cable(1, "gate", 2, "right");
  }
  return b.patch();
}

Render render(pmo::Engine& engine, int frames, std::vector<pmo::Event> events, int chunk,
              double rate) {
  static_cast<void>(rate);
  std::stable_sort(events.begin(), events.end(),
                   [](const pmo::Event& a, const pmo::Event& b) { return a.frame < b.frame; });
  g_pitch_capture.clear();
  std::vector<float> in_l(size_t(frames), 0.0f), in_r(size_t(frames), 0.0f);
  Render out{std::vector<float>(size_t(frames), 99.0f), std::vector<float>(size_t(frames), 99.0f),
             {}};
  size_t next = 0;
  int at = 0;
  while (at < frames) {
    const int n = std::min(chunk, frames - at);
    std::vector<pmo::Event> now;
    while (next < events.size() && events[next].frame < at + n) {
      pmo::Event e = events[next++];
      e.frame = std::max(e.frame - at, 0);
      now.push_back(e);
    }
    const float* in[2] = {in_l.data() + at, in_r.data() + at};
    float* to[2] = {out.l.data() + at, out.r.data() + at};
    pmo::Transport transport{};
    engine.process(in, to, n, transport, now);
    at += n;
  }
  while (!g_pitch_capture.empty() && g_pitch_capture.size() < size_t(frames)) {
    std::vector<float> zero(64, 0.0f), flush_l(64, 0.0f), flush_r(64, 0.0f);
    const float* in[2] = {zero.data(), zero.data()};
    float* to[2] = {flush_l.data(), flush_r.data()};
    pmo::Transport transport{};
    engine.process(in, to, 64, transport, {});
  }
  out.pitch = g_pitch_capture;
  out.pitch.resize(size_t(frames));
  return out;
}

double expected_ramp(int sample, int from_sample, int duration, double from, double to) {
  if (sample <= from_sample) return from;
  if (sample >= from_sample + duration) return to;
  return from + (to - from) * double(sample - from_sample) / double(duration);
}

bool same_bits(const std::vector<float>& a, const std::vector<float>& b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i)
    if (std::memcmp(&a[i], &b[i], sizeof(float)) != 0) return false;
  return true;
}

}

TEST_CASE("glide: mono and legato ramp linearly in semitones at 44.1, 48 and 96 kHz") {
  const double rates[] = {44100.0, 48000.0, 96000.0};
  const double times[] = {0.01, 0.5};
  for (bool legato : {false, true}) {
    for (double glide : times) {
      for (double rate : rates) {
        CAPTURE(legato);
        CAPTURE(glide);
        CAPTURE(rate);
        const char* rate_class = rate >= 96000.0 ? "high" : "normal";
        pmo::Patch patch = glide_patch(legato, glide, 16, 4, rate_class);
        auto engine = t13::make_engine(patch, rate);
        const int duration = int(std::llround(glide * engine->internal_rate()));
        const int start = 137;
        const int total = start + duration + 201;
        std::vector<pmo::Event> events{
            note_event(pmo::Event::NoteOn, 0, 60, 0.8f, 0, 1),
            note_event(pmo::Event::NoteOn, start, 64, 0.8f, 0, 2),
        };
        const Render out = render(*engine, total, events, 512, rate);
        REQUIRE(out.pitch.size() == size_t(total));
        for (int s = 0; s < total; ++s) {
          const double want = expected_ramp(s, start, duration, 60.0, 64.0);
          const double got = double(out.pitch[size_t(s)]);
          if (std::abs(got - want) > 2e-4) {
            CAPTURE(s);
            CAPTURE(want);
            CAPTURE(got);
            FAIL_CHECK("pitch is not on the glide line");
          }
        }
        CHECK(out.pitch[size_t(start)] == 60.0f);
        CHECK(out.pitch[size_t(start + duration)] == 64.0f);
      }
    }
  }
}

TEST_CASE("glide: host block sizes 1, 16, 64 and 512 give bit-identical output") {
  const int chunks[] = {1, 16, 64, 512};
  for (bool legato : {false, true}) {
    for (const char* mode : {"normal", "high"}) {
      CAPTURE(legato);
      CAPTURE(mode);
      const double rate = std::string(mode) == "high" ? 96000.0 : 48000.0;
      pmo::Patch patch = glide_patch(legato, 0.02, 16, 4, mode);
      const int total = 3000;
      std::vector<pmo::Event> events{
          note_event(pmo::Event::NoteOn, 0, 60, 0.8f, 0, 1),
          note_event(pmo::Event::NoteOn, 503, 67, 0.8f, 0, 2),
          note_event(pmo::Event::NoteOn, 1300, 72, 0.8f, 0, 3),
      };
      std::vector<Render> outs;
      for (int chunk : chunks) {
        auto engine = t13::make_engine(patch, rate);
        outs.push_back(render(*engine, total, events, chunk, rate));
      }
      for (size_t i = 1; i < outs.size(); ++i) {
        CAPTURE(chunks[i]);
        CHECK(same_bits(outs[0].l, outs[i].l));
        CHECK(same_bits(outs[0].r, outs[i].r));
        CHECK(same_bits(outs[0].pitch, outs[i].pitch));
      }
    }
  }
  for (int block : {1, 16, 64}) {
    CAPTURE(block);
    pmo::Patch patch = glide_patch(false, 0.01, block, 4, "normal");
    pmo::Patch reference = glide_patch(false, 0.01, 16, 4, "normal");
    auto engine = t13::make_engine(patch, 48000.0);
    auto ref = t13::make_engine(reference, 48000.0);
    std::vector<pmo::Event> events{
        note_event(pmo::Event::NoteOn, 0, 60, 0.8f, 0, 1),
        note_event(pmo::Event::NoteOn, 257, 64, 0.8f, 0, 2),
    };
    const int total = 1600;
    Render a = render(*engine, total, events, 512, 48000.0);
    Render b = render(*ref, total, events, 512, 48000.0);
    REQUIRE(a.pitch.size() == size_t(total));
    REQUIRE(b.pitch.size() == size_t(total));
    for (int s = 0; s < total; ++s) {
      CAPTURE(s);
      if (std::memcmp(&a.pitch[size_t(s)], &b.pitch[size_t(s)], sizeof(float)) != 0)
        FAIL_CHECK("internal block size changed output");
    }
  }
}

TEST_CASE("glide: a new note during a glide starts from the pitch reached so far") {
  for (bool legato : {false, true}) {
    CAPTURE(legato);
    pmo::Patch patch = glide_patch(legato, 0.1, 16, 4, "normal");
    auto engine = t13::make_engine(patch, 48000.0);
    const int duration = int(std::llround(0.1 * engine->internal_rate()));
    const int first = 101;
    const int second = first + duration / 3;
    const int total = second + duration + 200;
    std::vector<pmo::Event> events{
        note_event(pmo::Event::NoteOn, 0, 60, 0.8f, 0, 1),
        note_event(pmo::Event::NoteOn, first, 64, 0.8f, 0, 2),
        note_event(pmo::Event::NoteOn, second, 72, 0.8f, 0, 3),
    };
    const Render out = render(*engine, total, events, 64, 48000.0);
    REQUIRE(out.pitch.size() == size_t(total));
    const double reached = expected_ramp(second, first, duration, 60.0, 64.0);
    for (int s = second; s < total && s < second + duration + 20; ++s) {
      const double want = expected_ramp(s, second, duration, reached, 72.0);
      const double got = double(out.pitch[size_t(s)]);
      if (std::abs(got - want) > 2e-4) {
        CAPTURE(s);
        CAPTURE(reached);
        CAPTURE(want);
        CAPTURE(got);
        FAIL_CHECK("glide did not start from the reached pitch");
      }
    }
  }
}

TEST_CASE("glide: a note after all keys are up starts at its own pitch without gliding") {
  for (bool legato : {false, true}) {
    CAPTURE(legato);
    pmo::Patch patch = glide_patch(legato, 0.2, 16, 1, "normal");
    auto engine = t13::make_engine(patch, 48000.0);
    const int start = 400;
    const int total = 1200;
    std::vector<pmo::Event> events{
        note_event(pmo::Event::NoteOn, 0, 60, 0.8f, 0, 1),
        note_event(pmo::Event::NoteOff, 100, 60, 0.5f, 0, 1),
        note_event(pmo::Event::NoteOn, start, 72, 0.8f, 0, 2),
    };
    const Render out = render(*engine, total, events, 128, 48000.0);
    REQUIRE(out.pitch.size() == size_t(total));
    for (int s = start; s < total; ++s) {
      CAPTURE(s);
      REQUIRE(out.pitch[size_t(s)] == 72.0f);
    }
  }
}

TEST_CASE("glide: Poly never glides") {
  Build b(16, false);
  b.set("polyphony", 4)
      .set("mono", false)
      .set("legato", false)
      .set("glide_time", 0.1)
      .set("note_priority", "last")
      .mod(1, "note_in")
      .mod(2, "audio_out")
      .cable(1, "pitch", 2, "left")
      .cable(1, "gate", 2, "right");
  auto engine = t13::make_engine(b.patch(), 48000.0);
  const int latency = engine->latency();
  const int start = 100;
  const int total = 800;
  std::vector<pmo::Event> events{
      note_event(pmo::Event::NoteOn, 0, 60, 0.8f, 0, 1),
      note_event(pmo::Event::NoteOn, start, 64, 0.8f, 0, 2),
  };
  const Render out = render(*engine, total, events, 128, 48000.0);
  CHECK(out.l[size_t(latency + 50)] == 60.0f);
  for (int s = start; s + latency < total; ++s) {
    CAPTURE(s);
    REQUIRE(out.l[size_t(s + latency)] == 124.0f);
  }
}

TEST_CASE("glide: tuning is added on top of the glided key unchanged") {
  for (bool legato : {false, true}) {
    CAPTURE(legato);
    pmo::Patch patch = glide_patch(legato, 0.01, 16, 4, "normal");
    auto engine = t13::make_engine(patch, 48000.0);
    const int duration = int(std::llround(0.01 * engine->internal_rate()));
    const int start = 64;
    const int tune = start + duration / 2;
    const int total = start + duration + 200;
    std::vector<pmo::Event> events{
        note_event(pmo::Event::NoteOn, 0, 60, 0.8f, 0, 1),
        note_event(pmo::Event::NoteOn, start, 64, 0.8f, 0, 2),
        expr_event(tune, 64, 1, 3.0f),
    };
    const Render out = render(*engine, total, events, 32, 48000.0);
    REQUIRE(out.pitch.size() == size_t(total));
    for (int s = tune; s < total && s < start + duration + 20; ++s) {
      const double key = expected_ramp(s, start, duration, 60.0, 64.0);
      const double want = key + 3.0;
      const double got = double(out.pitch[size_t(s)]);
      if (std::abs(got - want) > 2e-4) {
        CAPTURE(s);
        CAPTURE(want);
        CAPTURE(got);
        FAIL_CHECK("tuning was not added on top of the glide");
      }
    }
    CHECK(out.pitch[size_t(start + duration + 50)] == 67.0f);
  }
}

TEST_CASE("glide: zero glide time jumps at the event frame and a live change applies next note") {
  pmo::Patch zero_patch = glide_patch(true, 0.0, 16, 4, "normal");
  auto zero_engine = t13::make_engine(zero_patch, 48000.0);
  std::vector<pmo::Event> zero_events{
      note_event(pmo::Event::NoteOn, 0, 60, 0.8f, 0, 1),
      note_event(pmo::Event::NoteOn, 100, 64, 0.8f, 0, 2),
  };
  Render zero = render(*zero_engine, 400, zero_events, 64, 48000.0);
  REQUIRE(zero.pitch.size() == 400);
  CHECK(zero.pitch[99] == 60.0f);
  CHECK(zero.pitch[100] == 64.0f);

  pmo::Patch live = glide_patch(true, 0.1, 16, 4, "normal", false);
  pmo::PatchEditor live_editor(live, pmo::Registry::global(), 48000.0);
  pmo::CompileResult initial = live_editor.build();
  REQUIRE_MESSAGE(initial.schedule != nullptr, initial.error);
  auto live_engine = std::make_unique<pmo::Engine>(std::move(initial.schedule));
  const int duration = int(std::llround(0.1 * live_engine->internal_rate()));
  const int new_duration = int(std::llround(0.02 * live_engine->internal_rate()));
  const int block = 16;
  const int latency_live = live_engine->latency();
  const int total = 8192;
  std::vector<float> in_l(total, 0.0f), in_r(total, 0.0f);
  std::vector<float> out_l(total, 0.0f), out_r(total, 0.0f);
  const int start = 112;
  const int edit_at = start + duration / 2;
  const int third = start + duration + 400;
  bool edited = false;
  for (int at = 0; at < total; at += block) {
    if (at == edit_at) {
      pmo::PatchSettings s = live_editor.patch().settings;
      s.glide_time = 0.02;
      REQUIRE(live_editor.set_settings(s));
      REQUIRE(live_editor.flush(*live_engine));
      edited = true;
    }
    std::vector<pmo::Event> now;
    if (at == 0) now.push_back(note_event(pmo::Event::NoteOn, 0, 60, 0.8f, 0, 1));
    if (at <= start && start < at + block)
      now.push_back(note_event(pmo::Event::NoteOn, start - at, 64, 0.8f, 0, 2));
    if (at <= third && third < at + block)
      now.push_back(note_event(pmo::Event::NoteOn, third - at, 67, 0.8f, 0, 3));
    const float* in[2] = {in_l.data() + at, in_r.data() + at};
    float* to[2] = {out_l.data() + at, out_r.data() + at};
    pmo::Transport transport{};
    live_engine->process(in, to, block, transport, now);
    live_editor.idle(*live_engine);
  }
  REQUIRE(edited);
  for (int s = 0; s + latency_live < total; ++s) {
    double want = 60.0;
    if (s >= start) want = expected_ramp(s, start, duration, 60.0, 64.0);
    if (s >= third) want = expected_ramp(s, third, new_duration, 64.0, 67.0);
    const double got = double(out_l[size_t(s + latency_live)]);
    if (std::abs(got - want) > 2e-4) {
      CAPTURE(s);
      CAPTURE(want);
      CAPTURE(got);
      FAIL_CHECK("live glide time changed an existing or wrong glide");
    }
  }
}

TEST_CASE("glide: choke resets the glide state and the next note starts at its own pitch") {
  pmo::Patch patch = glide_patch(false, 0.05, 16, 4, "normal");
  auto engine = t13::make_engine(patch, 48000.0);
  const int total = 700;
  std::vector<pmo::Event> events{
      note_event(pmo::Event::NoteOn, 0, 60, 0.8f, 0, 1),
      note_event(pmo::Event::NoteOn, 100, 64, 0.8f, 0, 2),
      note_event(pmo::Event::NoteOff, 400, 60, 0.5f, 0, 1),
      choke_event(404, 64, 2),
      note_event(pmo::Event::NoteOn, 408, 72, 0.8f, 0, 3),
  };
  const Render out = render(*engine, total, events, 64, 48000.0);
  REQUIRE(out.pitch.size() == size_t(total));
  for (int s = 400; s < total; ++s) {
    CAPTURE(s);
    REQUIRE(out.pitch[size_t(s)] == 72.0f);
  }
}

TEST_CASE("glide: mono and legato retriggers and fallbacks glide") {
  for (bool legato : {false, true}) {
    CAPTURE(legato);
    pmo::Patch patch = glide_patch(legato, 0.05, 16, 4, "normal");
    auto engine = t13::make_engine(patch, 48000.0);
    const int duration = int(std::llround(0.05 * engine->internal_rate()));
    const int fallback = 100 + duration + 100;
    const int total = fallback + duration + 200;
    std::vector<pmo::Event> events{
        note_event(pmo::Event::NoteOn, 0, 60, 0.8f, 0, 1),
        note_event(pmo::Event::NoteOn, 100, 64, 0.8f, 0, 2),
        note_event(pmo::Event::NoteOff, fallback, 64, 0.5f, 0, 2),
    };
    const Render out = render(*engine, total, events, 128, 48000.0);
    REQUIRE(out.pitch.size() == size_t(total));
    for (int s = fallback; s < total && s < fallback + duration + 40; ++s) {
      const double want = expected_ramp(s, fallback, duration, 64.0, 60.0);
      const double got = double(out.pitch[size_t(s)]);
      if (std::abs(got - want) > 2e-4) {
        CAPTURE(s);
        CAPTURE(want);
        CAPTURE(got);
        FAIL_CHECK("fallback did not glide");
      }
    }
  }
}

TEST_CASE("glide: start excludes old Tuning and the target keeps its own Tuning") {
  for (bool legato : {false, true}) {
    CAPTURE(legato);
    {
      pmo::Patch patch = glide_patch(legato, 0.02, 16, 4, "normal");
      auto engine = t13::make_engine(patch, 48000.0);
      const int duration = int(std::llround(0.02 * engine->internal_rate()));
      const int start = 100;
      const int total = start + duration + 100;
      std::vector<pmo::Event> events{
          note_event(pmo::Event::NoteOn, 0, 60, 0.8f, 0, 1),
          expr_event(50, 60, 1, 3.0f),
          note_event(pmo::Event::NoteOn, start, 64, 0.8f, 0, 2),
      };
      const Render out = render(*engine, total, events, 64, 48000.0);
      for (int s = start; s < total && s < start + duration + 20; ++s) {
        const double want = expected_ramp(s, start, duration, 60.0, 64.0);
        const double got = double(out.pitch[size_t(s)]);
        if (std::abs(got - want) > 2e-4) {
          CAPTURE(s);
          CAPTURE(want);
          CAPTURE(got);
          FAIL_CHECK("old Tuning was included in the glide start");
        }
      }
    }
    {
      pmo::Patch patch = glide_patch(legato, 0.02, 16, 4, "normal");
      auto engine = t13::make_engine(patch, 48000.0);
      const int duration = int(std::llround(0.02 * engine->internal_rate()));
      const int press_second = 100;
      const int tune_at = press_second + duration + 50;
      const int fallback = tune_at + 100;
      const int total = fallback + duration + 100;
      std::vector<pmo::Event> events{
          note_event(pmo::Event::NoteOn, 0, 60, 0.8f, 0, 1),
          note_event(pmo::Event::NoteOn, press_second, 64, 0.8f, 0, 2),
          expr_event(tune_at, -1, 1, 3.0f),
          note_event(pmo::Event::NoteOff, fallback, 64, 0.5f, 0, 2),
      };
      const Render out = render(*engine, total, events, 64, 48000.0);
      for (int s = fallback; s < total && s < fallback + duration + 20; ++s) {
        const double want = expected_ramp(s, fallback, duration, 64.0, 60.0) + 3.0;
        const double got = double(out.pitch[size_t(s)]);
        if (std::abs(got - want) > 2e-4) {
          CAPTURE(s);
          CAPTURE(want);
          CAPTURE(got);
          FAIL_CHECK("old Tuning was added again at the glide start");
        }
      }
    }
  }
}

TEST_CASE("glide: retune is part of the glide target") {
  for (bool legato : {false, true}) {
    CAPTURE(legato);
    pmo::Patch patch = glide_patch(legato, 0.02, 16, 4, "normal");
    auto engine = t13::make_engine(patch, 48000.0);
    const int duration = int(std::llround(0.02 * engine->internal_rate()));
    const int start = 100;
    const int total = start + duration + 100;
    std::vector<pmo::Event> events{
        note_event(pmo::Event::NoteOn, 0, 60, 0.8f, 0, 1),
        note_event(pmo::Event::NoteOn, start, 64, 0.8f, 0, 2, 2.0f),
    };
    const Render out = render(*engine, total, events, 64, 48000.0);
    for (int s = start; s < total && s < start + duration + 20; ++s) {
      const double want = expected_ramp(s, start, duration, 60.0, 66.0);
      const double got = double(out.pitch[size_t(s)]);
      if (std::abs(got - want) > 2e-4) {
        CAPTURE(s);
        CAPTURE(want);
        CAPTURE(got);
        FAIL_CHECK("retune was dropped from the glide target");
      }
    }
    CHECK(out.pitch[size_t(start + duration + 20)] == 66.0f);
  }
}
