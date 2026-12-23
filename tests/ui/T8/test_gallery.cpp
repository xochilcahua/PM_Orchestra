// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <pmo/gui/golden.h>
#include <pmo/gui/ui.h>
#include <tad/tokens.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <string>
#include <vector>

#include "gallery.h"
#include "harness.h"

using namespace pmo;
using namespace pmo::ui;
using t8test::GalleryPage;
using t8test::GalleryScene;
using t8test::Harness;
using t8test::Rect;
using t8test::host_begin;
using t8test::host_end;

namespace {

struct GalleryRig {
  int w;
  int h;
  GalleryScene scene;
  gui::Ui ui;

  GalleryRig(int width, int height, GalleryPage page, float dpi = 1.0f)
      : w(width), h(height), ui(make_ui(width, height, dpi)) {
    REQUIRE(t8test::init_gallery(scene, page));
    ui.set_scene([this] {
      host_begin(w, h);
      t8test::draw_gallery(scene, w, h);
      host_end();
    });
    ui.settle();
  }

  static gui::UiConfig make_ui(int width, int height, float dpi) {
    gui::UiConfig cfg;
    cfg.width = width;
    cfg.height = height;
    cfg.dpi_scale = dpi;
    cfg.clear = {0xF1, 0xEF, 0xEA, 255};
    return cfg;
  }

  bool has(const std::string& n) const { return ui.widgets().has(n); }
  Rect rect(const std::string& n) const { return ui.widgets().rect(n); }
};

void ensure_evidence() { std::filesystem::create_directories(PMO_EVIDENCE_DIR); }

void golden_case(const char* name, GalleryPage page, int w, int h, float dpi) {
  INFO(name);
  GalleryRig rig(w, h, page, dpi);
  ensure_evidence();
  const std::string out = std::string(PMO_EVIDENCE_DIR) + "/" + name + ".png";
  CHECK(rig.ui.write_png(out));
  const std::string golden = std::string(PMO_GOLDEN_DIR) + "/" + name + ".png";
  const std::string diff = std::string(PMO_EVIDENCE_DIR) + "/" + name + "-diff.png";
  const gui::GoldenResult res = gui::check_golden(rig.ui.image(), golden, diff, 2);
  CHECK_MESSAGE(res.ok, res.message);
}

}

TEST_CASE("gallery: real fixture Patches carry the settings shown in the panels") {
  GalleryScene scene;
  REQUIRE(t8test::init_gallery(scene, GalleryPage::Compact));
  CHECK(scene.default_patch.settings.polyphony == 8);
  CHECK_FALSE(scene.default_patch.settings.mono);
  CHECK(scene.default_patch.settings.seed == 0);
  REQUIRE(t8test::init_gallery(scene, GalleryPage::Full));
  CHECK(scene.low_patch.settings.polyphony == 1);
  CHECK(scene.low_patch.settings.mono);
  CHECK(scene.low_patch.settings.legato);
  CHECK(scene.low_patch.settings.glide_time == doctest::Approx(0.35));
  CHECK(scene.low_patch.settings.note_priority == NotePriority::Low);
  CHECK(scene.low_patch.settings.rate_class == RateClass::Eco);
  CHECK(scene.low_patch.settings.block_size == 1);
  CHECK_FALSE(scene.low_patch.settings.safety_limiter);
  REQUIRE(t8test::init_gallery(scene, GalleryPage::Dark));
  CHECK(scene.high_patch.settings.polyphony == 128);
  CHECK(scene.high_patch.settings.glide_time == doctest::Approx(10.0));
  CHECK(scene.high_patch.settings.note_priority == NotePriority::High);
  CHECK(scene.high_patch.settings.rate_class == RateClass::High);
  CHECK(scene.high_patch.settings.block_size == 64);
  CHECK(scene.high_patch.settings.seed == 4294967295ull);
  CHECK(scene.high_patch.settings.safety_limiter);
}

TEST_CASE("gallery: all settings panels fit inside 800x500 and 1344x756 with token colours") {
  struct Case {
    GalleryPage page;
    int w;
    int h;
  };
  const Case cases[] = {{GalleryPage::Compact, 800, 500}, {GalleryPage::Full, 1344, 756}, {GalleryPage::Dark, 800, 500}};
  for (const Case& c : cases) {
    INFO("page " << int(c.page));
    GalleryRig rig(c.w, c.h, c.page);
    for (const auto& n : rig.ui.widgets().names()) {
      const Rect r = rig.rect(n);
      INFO(n << " " << r.x0 << "," << r.y0 << " " << r.x1 << "," << r.y1);
      CHECK(r.x0 >= -0.5f);
      CHECK(r.y0 >= -0.5f);
      CHECK(r.x1 <= float(c.w) + 0.5f);
      CHECK(r.y1 <= float(c.h) + 0.5f);
    }
    const ColorTokens& col = rig.scene.theme.colors().color;
    std::vector<Rect> frames;
    for (const auto& n : rig.ui.widgets().names()) {
      if (n.rfind("gallery/panel/", 0) == 0) {
        const Rect r = rig.rect(n);
        frames.push_back(r);
        CHECK(t8test::rgba_eq(rig.ui.image().at(int(r.x0) + 6, int(r.y0) + 6), col.panel));
        for (const Rect& other : frames) {
          if (&other == &frames.back()) continue;
          const float ox = std::min(r.x1, other.x1) - std::max(r.x0, other.x0);
          const float oy = std::min(r.y1, other.y1) - std::max(r.y0, other.y0);
          CHECK((ox <= 0.0f || oy <= 0.0f));
        }
      }
    }
    CHECK(frames.size() >= 2);
    CHECK(rig.has("gallery/title"));
    CHECK(rig.has("gallery/status"));
  }
}

TEST_CASE("gallery: settings goldens in light plus one dark sample, 1x and 2x") {
  golden_case("settings_light_800x500_1x", GalleryPage::Compact, 800, 500, 1.0f);
  golden_case("settings_light_800x500_2x", GalleryPage::Compact, 800, 500, 2.0f);
  golden_case("settings_light_1344x756_1x", GalleryPage::Full, 1344, 756, 1.0f);
  golden_case("settings_light_1344x756_2x", GalleryPage::Full, 1344, 756, 2.0f);
  golden_case("settings_dark_800x500_1x", GalleryPage::Dark, 800, 500, 1.0f);
}

TEST_CASE("gallery: idle redraw is zero over thirty idle ticks") {
  for (GalleryPage page : {GalleryPage::Compact, GalleryPage::Full, GalleryPage::Dark}) {
    const int w = page == GalleryPage::Full ? 1344 : 800;
    const int h = page == GalleryPage::Full ? 756 : 500;
    INFO("page " << int(page));
    GalleryRig rig(w, h, page);
    const uint64_t first = rig.ui.draw_hash();
    int changed = 0;
    for (int i = 0; i < 30; ++i) {
      rig.ui.step();
      if (rig.ui.draw_hash() != first) ++changed;
    }
    CHECK(changed == 0);
  }
}
