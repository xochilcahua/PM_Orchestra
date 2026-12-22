// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/registry.h>

#include <string_view>

#include "module/registry_fixtures.h"

using t9_registry::FixtureA;
using t9_registry::FixtureB;

TEST_CASE("module_api_registry: Modules from two object libraries are found by type string") {
  const pmo::Registry& reg = pmo::Registry::global();
  const pmo::RegistryEntry* a = reg.find("t9_fixture_a");
  const pmo::RegistryEntry* b = reg.find("t9_fixture_b");
  REQUIRE(a != nullptr);
  REQUIRE(b != nullptr);
  REQUIRE(a->info != nullptr);
  REQUIRE(b->info != nullptr);

  CHECK(std::string_view(a->info->type) == "t9_fixture_a");
  CHECK(std::string_view(a->info->label) == "Fixture A");
  REQUIRE(a->info->inlets.size() == 1);
  REQUIRE(a->info->outlets.size() == 2);
  REQUIRE(a->info->params.size() == 1);
  CHECK(std::string_view(a->info->outlets[1].id) == "right");
  CHECK(std::string_view(a->info->params[0].id) == "cutoff");
  CHECK(a->info->params[0].min == 0.0f);
  CHECK(a->info->params[0].max == 135.0f);
  CHECK(a->info->params[0].def == 100.0f);
  CHECK(a->info->params[0].unit == pmo::Unit::Semitones);

  CHECK(std::string_view(b->info->label) == "Fixture B");
  REQUIRE(b->info->params.size() == 1);
  CHECK(b->info->params[0].unit == pmo::Unit::Choice);
  REQUIRE(b->info->params[0].options.size() == 3);
  CHECK(std::string_view(b->info->params[0].options[0]) == "Plain");
  CHECK(std::string_view(b->info->params[0].options[2]) == "Dark");
  CHECK(a->info->params[0].options.empty());

  CHECK(a->form == pmo::Form::Scalar);
  CHECK(b->form == pmo::Form::Simd);
}

TEST_CASE("module_api_registry: lists each Module once, knows nothing else, and passes the startup check") {
  const pmo::Registry& reg = pmo::Registry::global();
  int as = 0, bs = 0, all = 0;
  for (const pmo::RegistryEntry& e : reg.entries()) {
    ++all;
    as += std::string_view(e.info->type) == "t9_fixture_a";
    bs += std::string_view(e.info->type) == "t9_fixture_b";
  }
  CHECK(all == 2);
  CHECK(as == 1);
  CHECK(bs == 1);
  CHECK(reg.find("t9_fixture") == nullptr);
  CHECK(reg.find("") == nullptr);
  CHECK(reg.check().empty());
}
