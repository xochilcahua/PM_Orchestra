// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "engine/t13.h"
using namespace t13;

namespace {
enum { kValue, kNote, kModel };
constexpr const char* kOut[] = {"value", "note", "model"};
constexpr const char* kSteady[] = {"value_steady", "note_steady", "model_steady"};

Stereo probe(int block, int param, std::vector<pmo::Event> events, size_t frames, double rate = 48000.0,
             const char* rate_class = "normal") {
  const pmo::Patch p = Build(block).set("rate_class", rate_class).mod(7, "t13_probe").mod(9, "audio_out").cable(7, kOut[param], 9, "left")
                           .cable(7, kSteady[param], 9, "right").expose(7, "value", 3).expose(7, "note", 4).expose(7, "model", 5)
                           .patch();
  Stereo s = render(p, frames + size_t(block), {.rate = rate, .events = std::move(events)});
  s.l.erase(s.l.begin(), s.l.begin() + block);
  s.r.erase(s.r.begin(), s.r.begin() + block);
  return s;
}

void check_steady_contract(const Stereo& s, int block) {
  const size_t b = size_t(block);
  for (size_t at = 0; at + b <= s.l.size(); at += b) {
    const float before = at ? s.l[at - 1] : 0.0f;
    bool same = at > 0;
    for (size_t i = at; i < at + b; ++i) {
      same = same && s.l[i] == before;
      REQUIRE(s.r[i] == s.r[at]);
    }
    if (!same) REQUIRE(s.r[at] == 0.0f);
  }
}

void check_ramp(const Stereo& s, size_t n, size_t length, float from, float to) {
  for (size_t i = 0; i < n; ++i) REQUIRE(s.l[i] == from);
  for (size_t i = 0; i < length; ++i) {
    const double want = from + (double(to) - from) * double(i + 1) / double(length);
    REQUIRE(std::abs(s.l[n + i] - want) <= 1e-6 * std::max(std::abs(from), std::abs(to)));
  }
  for (size_t i = n + length - 1; i < s.l.size(); ++i) REQUIRE(s.l[i] == to);
}
}

TEST_CASE("engine: without a change a Parameter is constant and steady") {
  for (int block : kBlocks)
    for (int param : {kValue, kNote, kModel}) {
      CAPTURE(block);
      const Stereo s = probe(block, param, {}, 1024);
      const float def[] = {0.25f, 69.0f, 0.0f};
      for (size_t i = 0; i < s.l.size(); ++i) {
        REQUIRE(s.l[i] == def[param]);
        REQUIRE(s.r[i] == (i < size_t(block) ? 0.0f : 1.0f));
      }
    }
}

TEST_CASE("engine: a change is a 240-sample line that ends exactly on the new value") {
  for (int block : kBlocks)
    for (size_t n : {size_t(64), size_t(64 + 5), size_t(127), size_t(200)}) {
      CAPTURE(block);
      CAPTURE(n);
      const Stereo s = probe(block, kValue, {param_event(int(n), 7, kValue, 0.9f)}, 1024);
      check_ramp(s, n, 240, 0.25f, 0.9f);
      check_steady_contract(s, block);
      const size_t b = size_t(block), first = n / b * b, after = (n + 240 + b - 1) / b * b;
      for (size_t i = b; i < s.r.size(); ++i) REQUIRE(s.r[i] == (i >= first && i < after ? 0.0f : 1.0f));
    }
}

TEST_CASE("engine: the ramp lasts 5 ms at other rates") {
  check_ramp(probe(16, kValue, {param_event(100, 7, kValue, -0.5f)}, 2048, 96000.0, "high"), 100, 480, 0.25f, -0.5f);
}

TEST_CASE("engine: a second change starts from the value reached") {
  for (int block : {1, 16, 64}) {
    CAPTURE(block);
    const Stereo s = probe(block, kNote, {param_event(64, 7, kNote, 100.0f), param_event(64 + 100, 7, kNote, 40.0f)}, 1024);
    for (size_t i = 0; i < 100; ++i) REQUIRE(std::abs(s.l[64 + i] - (69.0 + 31.0 * double(i + 1) / 240.0)) < 1e-4);
    const double reached = s.l[163];
    for (size_t i = 0; i < 240; ++i) REQUIRE(std::abs(s.l[164 + i] - (reached + (40.0 - reached) * double(i + 1) / 240.0)) < 1e-4);
    for (size_t i = 164 + 239; i < s.l.size(); ++i) REQUIRE(s.l[i] == 40.0f);
    check_steady_contract(s, block);
  }
}

TEST_CASE("engine: an event outside the range is clamped to it") {
  check_ramp(probe(16, kValue, {param_event(80, 7, kValue, 5.0f)}, 1024), 80, 240, 0.25f, 1.0f);
  check_ramp(probe(16, kNote, {param_event(80, 7, kNote, -5.0f)}, 1024), 80, 240, 69.0f, 24.0f);
}

TEST_CASE("engine: a Choice changes at a block boundary, without a ramp") {
  for (int block : kBlocks)
    for (int n : {64, 69, 127}) {
      CAPTURE(block);
      CAPTURE(n);
      const Stereo s = probe(block, kModel, {param_event(n, 7, kModel, 2.0f)}, 512);
      const size_t from = size_t((n + block - 1) / block * block);
      for (size_t i = 0; i < s.l.size(); ++i) REQUIRE(s.l[i] == (i < from ? 0.0f : 2.0f));
      check_steady_contract(s, block);
      CHECK(s.r[from + size_t(block)] == 1.0f);
    }
}

TEST_CASE("engine: a Control Slot sets its Parameter, mapped to the range and smoothed") {
  struct { int param, slot; float value, from, to; } cases[] = {
      {kValue, 3, 0.75f, 0.25f, 0.5f}, {kValue, 3, 0.0f, 0.25f, -1.0f}, {kValue, 3, 1.0f, 0.25f, 1.0f},
      {kNote, 4, 0.5f, 69.0f, 66.0f},  {kNote, 4, 0.25f, 69.0f, 45.0f}, {kNote, 4, 1.0f, 69.0f, 108.0f}};
  for (const auto& c : cases) {
    CAPTURE(c.slot);
    CAPTURE(c.value);
    check_ramp(probe(16, c.param, {slot_event(100, c.slot, c.value)}, 1024), 100, 240, c.from, c.to);
  }
  const std::pair<float, float> choices[] = {{1.0f, 3.0f}, {0.4f, 1.0f}, {0.7f, 2.0f}, {0.1f, 0.0f}};
  for (const auto& [slot, want] : choices) {
    CAPTURE(slot);
    const Stereo s = probe(16, kModel, {slot_event(96, 5, slot)}, 512);
    CHECK(s.l[95] == 0.0f);
    CHECK(s.l[96] == want);
    CHECK(s.l[500] == want);
  }
}

TEST_CASE("engine: a Control Slot without an Exposed Control, or with another one, changes nothing") {
  const Stereo s = probe(16, kValue, {slot_event(50, 0, 1.0f), slot_event(60, 63, 1.0f), slot_event(70, 4, 1.0f)}, 1024);
  for (size_t i = 0; i < s.l.size(); ++i) {
    REQUIRE(s.l[i] == 0.25f);
    REQUIRE(s.r[i] == (i < 16 ? 0.0f : 1.0f));
  }
}
