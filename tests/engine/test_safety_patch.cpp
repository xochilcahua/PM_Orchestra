// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "engine/t13.h"
using namespace t13;

namespace {
bool finite(const std::vector<float>& x) { return std::all_of(x.begin(), x.end(), [](float v) { return std::isfinite(v); }); }
double peak(const std::vector<float>& x) {
  double p = 0;
  for (float v : x) p = std::max(p, std::abs(double(v)));
  return p;
}
pmo::Patch fixture(const char* name, bool limiter, pmo::RateClass rate_class = pmo::RateClass::Normal) {
  pmo::Patch p;
  const pmo::LoadResult r = pmo::load_patch(slurp(std::string(PMO_T13_FIXTURES) + "/" + name), pmo::Registry::global(), p);
  REQUIRE_MESSAGE(r.ok, r.error);
  CHECK(p.settings.safety_limiter);
  p.settings.safety_limiter = limiter;
  p.settings.rate_class = rate_class;
  return p;
}
constexpr size_t kMinute = 48000 * 60;
constexpr pmo::RateClass kClasses[] = {pmo::RateClass::Eco, pmo::RateClass::Normal, pmo::RateClass::High};
}

TEST_CASE("safety: a loop of gain 2 never exceeds the ceiling in 60 s") {
  auto off = make_engine(fixture("blow_up.json", false));
  const Stereo raw = run(*off, 480000);
  CHECK(peak(raw.l) > 1e36);
  CHECK(finite(raw.l));
  CHECK(off->scrub_events() > 0);

  for (pmo::RateClass rate_class : kClasses) {
    CAPTURE(int(rate_class));
    auto e = make_engine(fixture("blow_up.json", true, rate_class));
    const Stereo out = run(*e, kMinute);
    CHECK(finite(out.l));
    CHECK(finite(out.r));
    CHECK(peak(out.l) <= 1.0);
    CHECK(peak(out.r) <= 1.0);
    CHECK(peak(out.l) > 0.5);
    CHECK(e->scrub_events() > 0);
  }
}

TEST_CASE("safety: full-scale noise at +40 dB never exceeds the ceiling in 60 s") {
  for (pmo::RateClass rate_class : kClasses) {
    CAPTURE(int(rate_class));
    CHECK(peak(render(fixture("loud_noise.json", false, rate_class), 48000).l) > 90.0);
    const Stereo out = render(fixture("loud_noise.json", true, rate_class), kMinute);
    CHECK(finite(out.l));
    CHECK(finite(out.r));
    CHECK(peak(out.l) <= 1.0);
    CHECK(peak(out.r) <= 1.0);
    CHECK(peak(out.l) > 0.5);
  }
}

TEST_CASE("safety: pmo-render limits the blow-up Patch too, with the limiter on by default") {
  Scratch tmp;
  REQUIRE(std::system((quoted(PMO_RENDER_TEST_EXE) + " " + quoted(std::string(PMO_T13_FIXTURES) + "/blow_up.json") + " --seconds 60 --rate 48000 --out " +
                       quoted(tmp("o.wav"))).c_str()) == 0);
  const auto out = read_audio(tmp("o.wav"));
  REQUIRE(out.channels[0].size() == kMinute);
  CHECK(finite(out.channels[0]));
  CHECK(peak(out.channels[0]) <= 1.0);
  CHECK(peak(out.channels[0]) > 0.5);
}

TEST_CASE("safety: one NaN in a Feedback Cable's source is removed and reported once") {
  for (int block : {1, 16, 64})
    for (int kind : {0, 1, 2})
      for (int at : {0, 1000, 1007}) {
        CAPTURE(block);
        CAPTURE(kind);
        CAPTURE(at);
        auto b = [&](int count) {
          return Build(block).mod(1, "t13_noise", {{"level", 0.1}}).mod(2, "t13_gain").mod(3, "t13_gain", {{"gain", 0.5}})
              .mod(4, "t13_inject", {{"at", at}, {"count", count}, {"kind", kind}}).mod(5, "t13_nonfinite").mod(6, "t13_nonfinite").mod(7, "audio_out")
              .cable(1, "out", 2, "in").cable(2, "out", 3, "in").cable(3, "out", 4, "in").cable(4, "out", 2, "in");
        };
        auto e = make_engine(b(1).cable(2, "out", 5, "in").cable(4, "out", 6, "in").cable(5, "out", 7, "left").cable(6, "out", 7, "right").patch());
        const Stereo flags = run(*e, 4000);
        CHECK(silent(flags.l));
        CHECK(std::count(flags.r.begin(), flags.r.end(), 1.0f) == 1);
        CHECK(flags.r[size_t(at + block)] == 1.0f);
        CHECK(e->scrub_events() == 1);

        auto sound = [&](int count) { return render(b(count).cable(2, "out", 7, "left").patch(), 4000).l; };
        const auto hurt = sound(1), clean = sound(0);
        CHECK(first_difference(hurt, clean) == at + 2 * block);
        CHECK(hurt[size_t(at + 2 * block)] == expected_noise(0, 1, 0.1f, 4000)[size_t(at + block)]);
      }
  auto calm = make_engine(fixture("loud_noise.json", true));
  run(*calm, 4800);
  CHECK(calm->scrub_events() == 0);
}

TEST_CASE("safety: a Feedback Cable into a Parameter is scrubbed too") {
  auto e = make_engine(Build().mod(1, "t13_const", {{"value", 0.5}}).mod(2, "t13_gain").mod(3, "t13_inject", {{"at", 40}}).mod(4, "audio_out")
                           .cable(1, "out", 2, "in").cable(2, "out", 3, "in").mod_cable(3, "out", 2, "gain", 0.5).cable(2, "out", 4, "left").patch());
  const Stereo out = run(*e, 400);
  CHECK(e->scrub_events() == 1);
  CHECK(out.l[40 + 32] == 0.5f);
  CHECK(out.l[41 + 32] > 0.6f);
}

TEST_CASE("safety: after a NaN burst at Audio Out the clean level is back within 100 ms") {
  const pmo::Patch p = Build(16, true).mod(1, "t13_sine", {{"amp", 0.25}}).mod(2, "t13_inject", {{"at", 20000}, {"count", 4800}}).mod(3, "audio_out")
                           .cable(1, "out", 2, "in").cable(2, "out", 3, "left").patch();
  const Stereo out = render(p, 48000);
  CHECK(finite(out.l));
  CHECK(silent(std::vector<float>(out.l.begin() + 20016, out.l.begin() + 24816)));
  CHECK(std::abs(db(rms(out.l, 24816 + 4800, 4800) / rms(out.l, 9600, 4800))) <= 0.1);
}

TEST_CASE("safety: the limiter adds no latency") {
  for (int block : kBlocks) {
    const pmo::Patch p = Build(block, true).mod(1, "t13_impulse", {{"at", 300}, {"level", 0.5}}).mod(2, "audio_out").cable(1, "out", 2, "left").patch();
    auto e = make_engine(p);
    CHECK(e->latency() == block);
    const auto x = run(*e, 1000).l;
    for (size_t i = 0; i < x.size(); ++i) REQUIRE((x[i] != 0.0f) == (i == size_t(300 + block)));
  }
}

TEST_CASE("safety: on by default; switched off, only non-finite values change") {
  auto b = [](bool with_setting, bool on) {
    Build x = Build(16, on);
    const std::string key = "safety_limiter";
    x.set("seed", 4).mod(1, "t13_noise", {{"level", 100}}).mod(2, "t13_inject", {{"at", 500}, {"count", 20}}).mod(3, "audio_out")
        .cable(1, "out", 2, "in").cable(2, "out", 3, "left");
    pmo::Json j = pmo::Json::parse(x.json());
    if (!with_setting) j["settings"].erase(key);
    pmo::Patch p;
    REQUIRE(pmo::load_patch(j.dump(), pmo::Registry::global(), p).ok);
    return p;
  };
  const Stereo unset = render(b(false, true), 5000), on = render(b(true, true), 5000), off = render(b(true, false), 5000);
  CHECK(unset == on);
  CHECK(peak(on.l) <= 1.0);
  std::vector<float> want = expected_noise(4, 1, 100.0f, 4984);
  std::fill(want.begin() + 500, want.begin() + 520, 0.0f);
  CHECK(first_difference(off.l, want, 16) == -1);
  CHECK(first_difference(off.r, want, 16) == -1);

  for (bool setting : {true, false}) {
    pmo::Patch again;
    const std::string saved = pmo::save_patch(b(true, setting));
    REQUIRE(pmo::load_patch(saved, pmo::Registry::global(), again).ok);
    CHECK(again.settings.safety_limiter == setting);
    CHECK(pmo::save_patch(again) == saved);
  }
}

TEST_CASE("safety: several Audio Outs share one limiter") {
  Build sum = Build(16, true).mod(1, "t13_noise", {{"level", 0.9}}).mod(2, "t13_noise", {{"level", 0.9}});
  Build one = sum, two = sum;
  one.mod(5, "audio_out").cable(1, "out", 5, "left").cable(2, "out", 5, "left");
  two.mod(5, "audio_out").mod(6, "audio_out").cable(1, "out", 5, "left").cable(2, "out", 6, "left");
  const Stereo a = render(one.patch(), 48000), b = render(two.patch(), 48000);
  CHECK(peak(b.l) <= 1.0);
  CHECK(a == b);
}
