// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/registry.h>

#include <string>
#include <vector>

TEST_CASE("module_api_registry_dup: the startup check names the duplicate type string") {
  const std::vector<std::string> problems = pmo::Registry::global().check();
  REQUIRE(problems.size() == 1);
  CAPTURE(problems[0]);
  CHECK(problems[0].find("t9_fixture_a") != std::string::npos);
}
