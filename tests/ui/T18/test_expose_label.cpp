// SPDX-License-Identifier: GPL-3.0-or-later
#include "rig.h"

using namespace t18test;

TEST_CASE("T18 the expose checkbox follows the selected Parameter and exposes that one alone") {
  WindowRig rig(1280, 1300);
  const uint32_t filter = rig.ed().add_module("analog_filter", 80.0f, 60.0f);
  rig.settle();
  rig.select_module(filter);
  const auto pixels = [&] {
    const Rect r = rig.rect("inspector/expose");
    std::vector<int> out;
    for (int y = int(r.y0); y < int(r.y1); ++y)
      for (int x = int(r.x0); x < int(r.x1); ++x) out.push_back(rig.px(x, y).r);
    return out;
  };
  rig.inspector().state().selected_param = "model";
  rig.move(5.0f, 1290.0f);
  const std::vector<int> model = pixels();
  rig.inspector().state().selected_param = "resonance";
  rig.settle();
  const bool label_changed = model != pixels();
  CHECK(label_changed);
  rig.click("inspector/expose");
  REQUIRE(rig.ed().patch().exposed.size() == 1);
  CHECK(rig.ed().patch().exposed.front().param == "resonance");
  CHECK(rig.app().state().toast == "RESONANCE EXPOSED TO SLOT 00 / 63");
}
