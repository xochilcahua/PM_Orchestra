// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <patchbay/patchbay.h>
#include <pmo/engine.h>
#include <pmo/registry.h>

#include <set>
#include <string>
#include <string_view>

TEST_CASE("palette: every registered Module has a named group and every palette id is registered") {
  const pmo::Registry& registry = pmo::Registry::global();
  CHECK(pmo::compile(pmo::Patch{}, registry, 48000.0).schedule != nullptr);
  REQUIRE(!registry.entries().empty());
  std::set<std::string> groups;
  for (const char* g : pmo::ui::palette_group_order()) groups.insert(g);
  for (const auto& entry : registry.entries()) {
    const char* group = pmo::ui::palette_group_of(entry.info->type);
    CAPTURE(std::string(entry.info->type));
    CHECK(groups.contains(group));
    CHECK(std::string_view(group) != "Other");
  }
  for (const pmo::ui::PaletteEntry& entry : pmo::ui::palette_entries()) {
    CAPTURE(std::string(entry.type));
    CHECK(registry.find(entry.type) != nullptr);
    CHECK(groups.contains(entry.group));
  }
}
