// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/denormals.h>

#include <cstdio>
#include <string>
#include <vector>

#include "dsp_kit_golden.h"
#include "support/dsp_render.h"

TEST_CASE("dsp kit: 1 s renders hash to the stored golden values") {
  pmo::DenormalGuard guard;
  std::vector<float> in = pmot::make_noise(24000, 4242, 0.5f);
  const std::vector<float> sweep = pmot::make_sweep(24000, 48000.0, 20.0, 20000.0, 0.8f);
  in.insert(in.end(), sweep.begin(), sweep.end());
  REQUIRE(in.size() == 48000);

  struct Row { std::string name; uint64_t hash; };
  std::vector<Row> actual;
  for (const auto& r : pmot::all_renderers()) {
    std::vector<float> out;
    r->run1(0, in, out);
    actual.push_back({r->name(), pmot::hash_floats(out)});
  }

  bool all_ok = true;
  for (const Row& a : actual) {
    const pmot::GoldenEntry* g = nullptr;
    for (const auto& e : pmot::kGolden) if (a.name == e.name) g = &e;
    if (!g) { all_ok = false; FAIL_CHECK("no entry for '" << a.name << "' in tests/dsp_kit_golden.h"); continue; }
    if (g->hash == 0) { all_ok = false; FAIL_CHECK(a.name << ": golden hash not recorded yet (actual " << pmot::hex64(a.hash) << ")"); }
    else if (g->hash != a.hash) { all_ok = false; FAIL_CHECK(a.name << ": expected " << pmot::hex64(g->hash) << " got " << pmot::hex64(a.hash)); }
  }
  CHECK(actual.size() == sizeof(pmot::kGolden) / sizeof(pmot::kGolden[0]));
  if (!all_ok) {
    std::printf("\n---- actual table for tests/dsp_kit_golden.h ----\n");
    for (const Row& a : actual) std::printf("    {\"%s\", %sULL},\n", a.name.c_str(), pmot::hex64(a.hash).substr(0, 18).c_str());
    std::printf("---- end ----\n");
  }
}
