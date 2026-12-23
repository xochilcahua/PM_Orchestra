// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <chrome/app.h>
#include <pmo/gui/golden.h>
#include <pmo/patch.h>
#include <pmo/registry.h>

#include <filesystem>
#include <string>

#include "app_rig.h"
#include "harness.h"

using namespace pmo::ui::chrome;
using pmo::ui::ThemeMode;
using t3test::AppRig;
using t3test::source_path;
using t3test::slurp;
using t3test::spit;

namespace {

enum class Page { Main, Alert };

void prepare_fixture_file(const std::string& name, const std::string& source) {
  const std::string text = slurp(source_path(source));
  REQUIRE_FALSE(text.empty());
  spit((std::filesystem::current_path() / name).string(), text);
}

void set_patch_name(AppRig& rig, const char* name) {
  pmo::Patch p = rig.ed().patch();
  p.name = name;
  rig.ed().replace_patch(p);
  rig.app().mark_saved();
}

void build_page(AppRig& rig, Page page) {
  prepare_fixture_file("THREE.JSON", "tests/ui/fixtures/three.json");
  rig.app().set_file_path("THREE.JSON");
  rig.settle();
  REQUIRE(rig.app().open_file());
  set_patch_name(rig, "THREE");
  rig.settle();
  if (page == Page::Main) {
    rig.ed().set_param(1, "freq", 64.0);
    rig.settle();
    return;
  }
  prepare_fixture_file("BROKEN.JSON", "tests/patch/fixtures/broken/module_type_unknown.json");
  rig.app().set_file_path("BROKEN.JSON");
  rig.settle();
  CHECK_FALSE(rig.app().open_file());
  rig.app().update(3.0f);
  rig.app().set_inspector_open(false);
  rig.settle();
}

void golden(const std::string& name, Page page, int w, int h, float dpi, ThemeMode mode, const char* accent) {
  AppRig rig(w, h, dpi, mode, accent);
  build_page(rig, page);
  std::filesystem::create_directories(PMO_EVIDENCE_DIR);
  const std::string out = std::string(PMO_EVIDENCE_DIR) + "/" + name + ".png";
  REQUIRE(rig.ui().write_png(out));
  const std::string golden_path = std::string(PMO_GOLDEN_DIR) + "/" + name + ".png";
  const std::string diff = std::string(PMO_EVIDENCE_DIR) + "/" + name + "-diff.png";
  const auto res = pmo::gui::check_golden(rig.ui().image(), golden_path, diff, 2);
  CHECK_MESSAGE(res.ok, res.message);
}

}

TEST_CASE("chrome goldens: light main and alert pages at both sizes, 1x/2x, plus one dark sample") {
  golden("chrome_main_light_800x500_1x", Page::Main, 800, 500, 1.0f, ThemeMode::Light, "#C93B2B");
  golden("chrome_main_light_800x500_2x", Page::Main, 800, 500, 2.0f, ThemeMode::Light, "#C93B2B");
  golden("chrome_main_light_1344x756_1x", Page::Main, 1344, 756, 1.0f, ThemeMode::Light, "#C93B2B");
  golden("chrome_main_light_1344x756_2x", Page::Main, 1344, 756, 2.0f, ThemeMode::Light, "#C93B2B");
  golden("chrome_alert_light_800x500_1x", Page::Alert, 800, 500, 1.0f, ThemeMode::Light, "#C93B2B");
  golden("chrome_alert_light_800x500_2x", Page::Alert, 800, 500, 2.0f, ThemeMode::Light, "#C93B2B");
  golden("chrome_alert_light_1344x756_1x", Page::Alert, 1344, 756, 1.0f, ThemeMode::Light, "#C93B2B");
  golden("chrome_alert_light_1344x756_2x", Page::Alert, 1344, 756, 2.0f, ThemeMode::Light, "#C93B2B");
  golden("chrome_main_dark_800x500_1x", Page::Main, 800, 500, 1.0f, ThemeMode::Dark, "#3B6EA5");
}
