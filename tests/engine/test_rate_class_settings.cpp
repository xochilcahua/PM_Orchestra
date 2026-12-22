// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "engine/t13.h"
using namespace t13;

namespace {
Build patch_of(const char* cls) {
  return Build().set("rate_class", cls).mod(1, "t13_impulse", {{"at", 100}}).mod(2, "t13_ring").mod(3, "audio_out")
      .cable(1, "out", 2, "in").cable(2, "out", 3, "left");
}
}

TEST_CASE("rate_class: the class round-trips in Patch JSON and the Engine follows it") {
  const struct { const char* name; double rate; int latency; } cases[] = {{"eco", 24000, 36}, {"normal", 48000, 16}, {"high", 96000, 10}};
  for (const auto& c : cases) {
    INFO(c.name);
    const std::string saved = pmo::save_patch(patch_of(c.name).patch());
    CHECK(saved.find(std::string("\"rate_class\": \"") + c.name + "\"") != std::string::npos);
    pmo::Patch again;
    REQUIRE(pmo::load_patch(saved, pmo::Registry::global(), again).ok);
    CHECK(pmo::save_patch(again) == saved);
    auto e = make_engine(again);
    CHECK(e->internal_rate() == c.rate);
    CHECK(e->latency() == c.latency);
  }
  pmo::Patch p;
  REQUIRE(pmo::load_patch(R"({"format": 1})", pmo::Registry::global(), p).ok);
  CHECK(make_engine(p)->internal_rate() == 48000.0);
}

TEST_CASE("rate_class: changing the class builds new instances that start from silence") {
  pmo::Patch p = patch_of("normal").patch();
  auto e = make_engine(p);
  CHECK(rms(run(*e, 4000).l, 3000, 900) > 0.1);
  p.settings.rate_class = pmo::RateClass::High;
  auto next = make_engine(p);
  CHECK(next->latency() == 10);
  CHECK(next->internal_rate() == 96000.0);
  const Stereo out = run(*next, 4000);
  CHECK(silent(std::vector<float>(out.l.begin(), out.l.begin() + 50)));
  CHECK(rms(out.l, 3000, 900) > 0.1);
}

TEST_CASE("rate_class: --rate-class overrides the Patch, which is used without it") {
  Scratch tmp;
  spit(tmp("p.json"), Build().set("rate_class", "eco").mod(1, "t13_loaded").data(1).mod(2, "audio_out").cable(1, "rate", 2, "left").json());
  auto rate_with = [&](const std::string& args) {
    REQUIRE(std::system((quoted(PMO_RENDER_TEST_EXE) + " " + quoted(tmp("p.json")) + " --seconds 0.2 --rate 48000 " + args + " --out " + quoted(tmp("o.wav"))).c_str()) == 0);
    return read_audio(tmp("o.wav")).channels[0].at(9000);
  };
  CHECK(rate_with("") == doctest::Approx(24000).epsilon(1e-5));
  CHECK(rate_with("--rate-class normal") == doctest::Approx(48000).epsilon(1e-5));
  CHECK(rate_with("--rate-class high") == doctest::Approx(96000).epsilon(1e-5));
  CHECK(std::system((quoted(PMO_RENDER_TEST_EXE) + " " + quoted(tmp("p.json")) + " --seconds 0.1 --rate-class ultra --out " + quoted(tmp("x.wav")) + " 2> /dev/null").c_str()) != 0);
}
