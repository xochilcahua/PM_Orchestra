// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <pmo/registry.h>
#include <tad/icons.h>

#include <map>
#include <string>

TEST_CASE("every Module in the registry has its own icon and no two share a cell") {
  pmo::ensure_builtin_modules();
  const pmo::Registry& registry = pmo::Registry::global();
  REQUIRE(!registry.entries().empty());
  const pmo::ui::IconAtlas& atlas = pmo::ui::IconAtlas::instance();
  std::map<int, std::string> owner;
  for (const auto& entry : registry.entries()) {
    const std::string type = entry.info->type;
    CAPTURE(type);
    const pmo::ui::IconEntry* icon = atlas.find(pmo::ui::IconCategory::Modules, type);
    REQUIRE(icon != nullptr);
    const auto [it, inserted] = owner.emplace(icon->index, type);
    CAPTURE(it->second);
    CAPTURE(icon->index);
    CHECK(inserted);
  }
}
