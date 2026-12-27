// SPDX-License-Identifier: GPL-3.0-or-later
#include "graphics_rig.h"

#include <patchbay/history.h>

using namespace graphictest;
using t4btest::Rig;

namespace {

double value_of(Rig& rig, const char* param) { return rig.ed().find_module(1)->params.at(param); }

}

TEST_CASE("Filter graphic: a drag moves Cutoff and Resonance with the pointer and is one undo step") {
  Rig rig(800, 700);
  pmo::ui::PatchHistory history(rig.ed());
  rig.bay().set_history(&history);
  rig.show_module("filter");
  const auto handle = rig.h().rect("patchbay/box/1/graphic/handle/cutoff");
  const auto plot = pmo::ui::graphic_plot_area(rig.h().rect("patchbay/box/1/graphic"), 1.0f);
  const double cutoff = value_of(rig, "cutoff"), resonance = value_of(rig, "resonance");
  rig.h().drag(handle.cx(), handle.cy(), handle.cx() + 40.0f, handle.cy() - 20.0f);
  CHECK(value_of(rig, "cutoff") == doctest::Approx(cutoff + 40.0 / double(plot.w()) * 135.0).epsilon(0.001));
  CHECK(value_of(rig, "resonance") == doctest::Approx(resonance + 20.0 / double(plot.h())).epsilon(0.001));
  CHECK(rig.h().rect("patchbay/box/1/graphic/handle/cutoff").cx() == doctest::Approx(handle.cx() + 40.0f).epsilon(0.001));
  CHECK(rig.ed().find_module(1)->pos[0] == 60.0);
  REQUIRE(history.undo());
  CHECK(value_of(rig, "cutoff") == cutoff);
  CHECK(value_of(rig, "resonance") == resonance);
  CHECK_FALSE(history.can_undo());
  picture(rig, "filter_handle");
}

TEST_CASE("Filter graphic: a click on the handle changes nothing, and values stay in their range") {
  Rig rig(800, 700);
  pmo::ui::PatchHistory history(rig.ed());
  rig.bay().set_history(&history);
  rig.show_module("filter");
  const auto handle = rig.h().rect("patchbay/box/1/graphic/handle/cutoff");
  rig.h().click(handle.cx(), handle.cy());
  CHECK_FALSE(history.can_undo());
  rig.h().drag(handle.cx(), handle.cy(), handle.cx() + 600.0f, handle.cy() + 300.0f);
  CHECK(value_of(rig, "cutoff") == 135.0);
  CHECK(value_of(rig, "resonance") == 0.0);
}

TEST_CASE("EQ graphic: each of the four points moves its own band, in one undo step") {
  struct Point {
    const char* note;
    const char* gain;
  };
  for (const Point& p : {Point{"low_freq", "low_gain"}, Point{"bell1_freq", "bell1_gain"},
                         Point{"bell2_freq", "bell2_gain"}, Point{"high_freq", "high_gain"}}) {
    INFO(p.note);
    Rig rig(800, 700);
    pmo::ui::PatchHistory history(rig.ed());
    rig.bay().set_history(&history);
    rig.show_module("eq");
    const auto before = rig.ed().find_module(1)->params;
    const std::string name = std::string("patchbay/box/1/graphic/handle/") + p.note;
    const auto handle = rig.h().rect(name);
    const auto plot = pmo::ui::graphic_plot_area(rig.h().rect("patchbay/box/1/graphic"), 1.0f);
    rig.h().drag(handle.cx(), handle.cy(), handle.cx() - 15.0f, handle.cy() - 10.0f);
    for (const auto& [id, value] : before) {
      INFO(id);
      const double moved = id == p.note   ? -15.0 / double(plot.w()) * 135.0
                           : id == p.gain ? 10.0 / double(plot.h()) * 30.0
                                          : 0.0;
      CHECK(value_of(rig, id.c_str()) == doctest::Approx(value + moved).epsilon(0.001));
    }
    REQUIRE(history.undo());
    CHECK(rig.ed().find_module(1)->params == before);
    CHECK_FALSE(history.can_undo());
  }
}
