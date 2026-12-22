// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/registry.h>
#include <pmo/testing/module_rig.h>

#include <string>
#include <vector>

namespace {

std::vector<std::string> expected_modules() {
  std::vector<std::string> names;
  std::string rest = PMO_EXPECTED_MODULES;
  while (!rest.empty()) {
    const size_t comma = rest.find(',');
    names.push_back(rest.substr(0, comma));
    rest = comma == std::string::npos ? std::string() : rest.substr(comma + 1);
  }
  return names;
}

}

TEST_CASE("modules: the Registry holds every built Module and passes its own check") {
  const std::vector<std::string> expected = expected_modules();
  const std::vector<std::string> problems = pmo::Registry::global().check();
  for (const auto& p : problems) CAPTURE(p);
  REQUIRE(problems.empty());
  CHECK(pmo::Registry::global().entries().size() == expected.size());
  for (const auto& type : expected) {
    CAPTURE(type);
    CHECK(pmo::Registry::global().find(type) != nullptr);
  }
}
