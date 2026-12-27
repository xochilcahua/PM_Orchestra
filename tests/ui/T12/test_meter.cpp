// SPDX-License-Identifier: GPL-3.0-or-later
#include "../T11/graphics_rig.h"

#include <graphics/level_meter.h>

using namespace graphictest;
using t4btest::Rig;

TEST_CASE("Audio Out meter: each side is filled up to its real peak on the -60 to 6 dB scale") {
  Rig rig(800, 500);
  pmo::ui::MeterFeed feed;
  rig.bay().set_meter(&feed);
  show(rig, module_with("audio_out"));
  REQUIRE(rig.h().has("patchbay/box/1/graphic"));
  const auto frame = rig.h().rect("patchbay/box/1/graphic");
  CHECK(frame.h() == doctest::Approx(42.0f));
  const auto tracks = pmo::ui::level_meter_tracks(frame, 1.0f);
  const auto& col = rig.h().theme().colors().color;
  const auto filled = [&](size_t side, pmo::ui::Color ink) {
    const auto& t = tracks[side];
    const pmo::ui::Rect row{t.x0, t.y0 + 3.0f, t.x1, t.y0 + 4.0f};
    return float(t4btest::count_near(rig.h(), row, ink, 3)) / float(t4btest::count_near(rig.h(), row, ink, 255));
  };
  CHECK(filled(0, col.ink) == 0.0f);
  feed.publish(0.5f, 0.05f, 0.3f, 0.02f);
  rig.h().settle();
  picture(rig, "box_audio_out");
  for (size_t side : {size_t(0), size_t(1)}) {
    const double db = 20.0 * std::log10(side == 0 ? 0.5 : 0.05);
    CHECK(double(filled(side, col.ink)) == doctest::Approx((db + 60.0) / 66.0).epsilon(0.015));
  }
  feed.publish(1.5f, 0.05f, 1.0f, 0.02f);
  rig.h().settle();
  CHECK(filled(0, col.status_error) > 0.9f);
  CHECK(filled(1, col.status_error) == 0.0f);
}

TEST_CASE("Audio Out meter: with two Audio Outs neither shows the sum as its own level") {
  Rig rig(900, 500);
  pmo::ui::MeterFeed feed;
  feed.publish(0.5f, 0.5f, 0.3f, 0.3f);
  rig.bay().set_meter(&feed);
  pmo::Patch patch;
  for (uint32_t id : {1u, 2u}) {
    pmo::PatchModule m = module_with("audio_out");
    m.id = id;
    m.density = pmo::ModuleDensity::Expanded;
    m.pos = {60.0 + 350.0 * (id - 1), 80.0};
    patch.modules.push_back(m);
  }
  rig.ed().replace_patch(patch);
  rig.reset_view();
  for (const char* name : {"patchbay/box/1/graphic", "patchbay/box/2/graphic"}) {
    const auto track = pmo::ui::level_meter_tracks(rig.h().rect(name), 1.0f)[0];
    CHECK(t4btest::count_near(rig.h(), track, rig.h().theme().colors().color.ink, 3) == 0);
  }
}
