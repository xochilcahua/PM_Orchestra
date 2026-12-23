// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <inspector/expose.h>
#include <inspector/inspector.h>
#include <tad/format.h>

#include <cmath>
#include <string>

#include "harness.h"

using namespace pmo::ui;
using pmo::ParamInfo;
using t7test::Rig;

TEST_CASE("T7 Inspector shared entry accepts Delay Low Cut default text and never commits unchanged text") {
  Rig rig(800, 500);
  REQUIRE(rig.load_fixture("inspector_patch.json"));
  const uint32_t id = rig.ed().add_module("delay", 0.0, 0.0);
  REQUIRE(id > 0);
  rig.state().bay = InspectorBay::Patch;
  rig.state().selected_modules = {id};
  rig.state().selected_param = "low_cut";
  rig.settle();
  REQUIRE(rig.has("inspector/param/low_cut/control"));
  const ParamInfo& low_cut = *rig.ed().param_info(id, "low_cut");
  const std::string default_text = format_param_value(low_cut, double(low_cut.def));
  double parsed = 0.0;
  REQUIRE(parse_param_value(low_cut, default_text, parsed));
  CHECK(parsed == doctest::Approx(double(low_cut.def)).epsilon(0.01));

  const Rect value = rig.rect("inspector/param/low_cut/control");
  rig.click(value.cx(), value.cy());
  rig.key_tap(ImGuiKey_Enter);
  REQUIRE(rig.has("inspector/param/low_cut/control/edit"));
  const uint64_t revision = rig.ed().edit_revision();
  rig.key_tap(ImGuiKey_Enter);
  CHECK_FALSE(rig.has("inspector/param/low_cut/control/edit"));
  CHECK(rig.ed().find_module(id)->params.at("low_cut") == doctest::Approx(double(low_cut.def)));
  CHECK(rig.ed().edit_revision() == revision);

  rig.ed().set_param(id, "low_cut", 0.0);
  rig.settle();
  const Rect value2 = rig.rect("inspector/param/low_cut/control");
  rig.click(value2.cx(), value2.cy());
  rig.key_tap(ImGuiKey_Enter);
  REQUIRE(rig.has("inspector/param/low_cut/control/edit"));
  rig.type(default_text);
  rig.key_tap(ImGuiKey_Enter);
  CHECK_FALSE(rig.has("inspector/param/low_cut/control/edit"));
  CHECK(rig.ed().find_module(id)->params.at("low_cut") == doctest::Approx(double(low_cut.def)).epsilon(0.01));
}
