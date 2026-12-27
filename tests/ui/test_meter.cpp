// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <output_meter/output_meter.h>
#include <pmo/gui/ui.h>

#include <atomic>
#include <cstdint>
#include <filesystem>

using pmo::gui::Image;
using pmo::gui::Rect;
using pmo::gui::Ui;
using pmo::gui::UiConfig;

namespace {

int changed_pixels(const Image& a, const Image& b, const Rect& r) {
  int count = 0;
  const int x0 = std::max(0, int(r.x0));
  const int y0 = std::max(0, int(r.y0));
  const int x1 = std::min(a.width, int(r.x1));
  const int y1 = std::min(a.height, int(r.y1));
  for (int y = y0; y < y1; ++y)
    for (int x = x0; x < x1; ++x)
      if (a.at(x, y) != b.at(x, y)) ++count;
  return count;
}

}

TEST_CASE("meter: MeterFeed publishes and reads zero, stereo peak and true RMS without locks") {
  CHECK(std::atomic<uint32_t>::is_always_lock_free);
  pmo::ui::MeterFeed feed;
  pmo::ui::MeterLevels zero = feed.read();
  CHECK(zero.peak[0] == 0.0f);
  CHECK(zero.peak[1] == 0.0f);
  CHECK(zero.rms[0] == 0.0f);
  CHECK(zero.rms[1] == 0.0f);
  feed.publish(0.75f, 0.25f, 0.5f, 0.125f);
  const pmo::ui::MeterLevels levels = feed.read();
  CHECK(levels.peak[0] == 0.75f);
  CHECK(levels.peak[1] == 0.25f);
  CHECK(levels.rms[0] == 0.5f);
  CHECK(levels.rms[1] == 0.125f);
  feed.clear();
  const pmo::ui::MeterLevels cleared = feed.read();
  CHECK(cleared.peak[0] == 0.0f);
  CHECK(cleared.peak[1] == 0.0f);
  CHECK(cleared.rms[0] == 0.0f);
  CHECK(cleared.rms[1] == 0.0f);
}

TEST_CASE("meter: the read-only stereo meter draws two named bars driven by the feed") {
  UiConfig cfg;
  cfg.width = 260;
  cfg.height = 60;
  Ui ui(cfg);
  pmo::ui::MeterFeed feed;
  ui.set_scene([&] { pmo::ui::draw_output_meter("meter", feed, 20.0f, 10.0f, 140.0f, 36.0f); });
  ui.settle();
  REQUIRE(ui.widgets().has("meter"));
  REQUIRE(ui.widgets().has("meter/left"));
  REQUIRE(ui.widgets().has("meter/right"));
  const Rect outer = ui.widgets().rect("meter");
  const Rect left = ui.widgets().rect("meter/left");
  const Rect right = ui.widgets().rect("meter/right");
  CHECK(outer.x0 >= 20.0f);
  CHECK(outer.y0 >= 10.0f);
  CHECK(outer.x1 <= 160.0f);
  CHECK(outer.y1 <= 46.0f);
  CHECK(left.x0 >= outer.x0);
  CHECK(left.x1 <= outer.x1);
  CHECK(right.x0 >= outer.x0);
  CHECK(right.x1 <= outer.x1);
  CHECK(left.w() > 20.0f);
  CHECK(right.w() == doctest::Approx(left.w()));
  CHECK(left.h() > 3.0f);
  CHECK(right.h() > 3.0f);
  CHECK(left.y1 <= right.y0);
  const Image quiet = ui.image();

  feed.publish(1.0f, 0.25f, 0.5f, 0.125f);
  ui.settle();
  const Image active = ui.image();
  const int left_changed = changed_pixels(quiet, active, left);
  const int right_changed = changed_pixels(quiet, active, right);
  CAPTURE(left_changed);
  CAPTURE(right_changed);
  CHECK(left_changed > 20);
  CHECK(right_changed > 20);
  CHECK(left_changed > right_changed);

  std::filesystem::create_directories(PMO_EVIDENCE_DIR);
  CHECK(ui.write_png(std::string(PMO_EVIDENCE_DIR) + "/meter_ui.png"));

  feed.clear();
  ui.settle();
  CHECK(changed_pixels(quiet, ui.image(), outer) == 0);
}
