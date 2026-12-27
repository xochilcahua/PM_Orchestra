// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <patchbay/patchbay.h>
#include <patchbay/port_help.h>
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

TEST_CASE("every Port and Parameter of every Module says in a few words what goes in or out") {
  const auto check = [](const pmo::ModuleInfo& info, pmo::ui::PortKind kind, const char* id, const char* label) {
    const std::string help = pmo::ui::port_help(info, kind, id);
    CAPTURE(std::string(info.type));
    CAPTURE(std::string(id));
    CHECK(help.starts_with(std::string(label) + ": "));
    CHECK(help.size() < 90);
  };
  for (const auto& entry : pmo::Registry::global().entries()) {
    const pmo::ModuleInfo& info = *entry.info;
    for (const auto& port : info.inlets) check(info, pmo::ui::PortKind::Inlet, port.id, port.label);
    for (const auto& port : info.outlets) check(info, pmo::ui::PortKind::Outlet, port.id, port.label);
    for (const auto& param : info.params) check(info, pmo::ui::PortKind::Parameter, param.id, param.label);
  }
}

TEST_CASE("the envelope Module keeps its type and is shown as ADSR") {
  const pmo::RegistryEntry* entry = pmo::Registry::global().find("envelope");
  REQUIRE(entry != nullptr);
  CHECK(std::string(entry->info->label) == "ADSR");
  CHECK(pmo::ui::port_help(*entry->info, pmo::ui::PortKind::Inlet, "gate") == "Gate: opens while a key is held");
  CHECK(pmo::ui::port_help(*entry->info, pmo::ui::PortKind::Outlet, "out") ==
        "Out: shape from 0 to 1, for a VCA's Gain");
}
