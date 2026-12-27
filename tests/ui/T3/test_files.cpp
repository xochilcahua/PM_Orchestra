// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <chrome/alert.h>
#include <chrome/app.h>
#include <pmo/patch.h>
#include <pmo/registry.h>

#include <filesystem>
#include <string>

#include "app_rig.h"
#include "harness.h"

using namespace pmo::ui;
using namespace pmo::ui::chrome;
using t3test::AppRig;
using t3test::check_px;
using t3test::slurp;
using t3test::source_path;
using t3test::spit;

TEST_CASE("real Open and Save round-trip canonical Patch JSON, track unsaved changes and report errors") {
  const std::string dir = std::string(PMO_TEST_TMP_DIR) + "/t3";
  std::filesystem::remove_all(dir);
  std::filesystem::create_directories(dir);
  const std::string fixture = source_path("tests/ui/fixtures/three.json");
  const std::string fixture_text = slurp(fixture);
  REQUIRE_FALSE(fixture_text.empty());
  pmo::Patch fixture_patch;
  REQUIRE(pmo::load_patch(fixture_text, pmo::Registry::global(), fixture_patch).ok);
  const std::string fixture_canonical = pmo::save_patch(fixture_patch);

  AppRig rig(800, 500);
  rig.app().set_file_path(fixture);
  rig.settle();
  rig.click_file("file/open");
  CHECK(rig.app().unsaved() == false);
  CHECK(rig.ed().message().empty());
  CHECK(rig.ed().save() == fixture_canonical);
  CHECK_FALSE(rig.has("topbar/unsaved"));
  CHECK_FALSE(rig.has("alert"));
  REQUIRE(rig.has("topbar/toast"));

  const pmo::Patch loaded = rig.ed().patch();
  CHECK(loaded.modules.size() == 3);
  CHECK(loaded.cables.size() == 3);

  rig.ed().set_param(1, "freq", 64.0);
  rig.settle();
  REQUIRE(rig.app().unsaved());
  REQUIRE(rig.has("topbar/unsaved"));
  const ColorTokens& c = rig.theme().colors().color;
  const Rect dot = rig.rect("topbar/unsaved");
  check_px(rig.ui(), int(dot.cx()), int(dot.cy()), c.accent);

  const std::string save_path = dir + "/saved.json";
  std::filesystem::remove(save_path);
  rig.set_path_and_type(save_path);
  rig.app().select_bay(Bay::Patch);
  CHECK(rig.app().file_path() == save_path);
  rig.click_file("file/save");
  CHECK_FALSE(rig.app().unsaved());
  CHECK_FALSE(rig.has("topbar/unsaved"));
  CHECK(rig.ed().message().empty());
  CHECK(slurp(save_path) == rig.ed().save());
  CHECK(slurp(save_path) == pmo::save_patch(rig.ed().patch()));
  CHECK(slurp(save_path) != fixture_canonical);

  rig.ed().set_param(1, "freq", 60.0);
  rig.settle();
  CHECK(rig.has("topbar/unsaved"));
  rig.app().set_file_path(fixture);
  rig.settle();
  rig.click_file("file/open");
  CHECK_FALSE(rig.has("topbar/unsaved"));
  CHECK(rig.ed().save() == fixture_canonical);

  const std::string missing = dir + "/does_not_exist.json";
  rig.app().set_file_path(missing);
  rig.settle();
  rig.click_file("file/open");
  REQUIRE(rig.has("alert"));
  REQUIRE(rig.has("topbar/toast"));
  REQUIRE(rig.has("topbar/toast/icon"));
  CHECK(rig.ed().message() == "Cannot open " + missing);
  CHECK(rig.ed().save() == fixture_canonical);
  CHECK(rig.app().state().alert.visible);
  CHECK(rig.app().state().alert.kind == AlertKind::Error);
  CHECK(rig.app().state().alert.message == "Cannot open " + missing);
  CHECK(rig.has("file/message"));
  const Rect banner = rig.rect("alert");
  check_px(rig.ui(), 400, int(banner.y1) - 1, c.status_error);
  rig.click("alert/dismiss");
  CHECK_FALSE(rig.has("alert"));
  CHECK_FALSE(rig.app().state().alert.visible);
  CHECK_FALSE(rig.has("file/message"));

  const std::string broken_path = source_path("tests/patch/fixtures/broken/module_type_unknown.json");
  const std::string broken_text = slurp(broken_path);
  pmo::Patch scratch;
  const pmo::LoadResult broken_result = pmo::load_patch(broken_text, pmo::Registry::global(), scratch);
  REQUIRE_FALSE(broken_result.ok);
  rig.app().set_file_path(broken_path);
  rig.settle();
  rig.click_file("file/open");
  REQUIRE(rig.has("alert"));
  CHECK(rig.app().state().alert.message == broken_result.error);
  CHECK(rig.ed().message() == broken_result.error);
  CHECK(rig.ed().save() == fixture_canonical);
  CHECK_FALSE(rig.has("topbar/unsaved"));
  rig.click("alert/dismiss");
  CHECK_FALSE(rig.has("alert"));

  const std::string bad_save = dir + "/missing_dir/out.json";
  rig.app().set_file_path(bad_save);
  rig.settle();
  rig.click_file("file/save");
  REQUIRE(rig.has("alert"));
  CHECK(rig.app().state().alert.message == "Cannot write " + bad_save);
  CHECK(rig.ed().message() == "Cannot write " + bad_save);
  CHECK_FALSE(std::filesystem::exists(bad_save));
  rig.click("alert/dismiss");

  rig.app().show_alert(AlertKind::Warning, "warning sample");
  rig.app().mark_saved();
  rig.settle();
  REQUIRE(rig.has("alert"));
  const Rect warn = rig.rect("alert");
  check_px(rig.ui(), 400, int(warn.y1) - 1, c.status_warning);
  rig.click("alert/dismiss");
  CHECK_FALSE(rig.has("alert"));

  rig.app().show_toast("short toast", ToastKind::Info);
  rig.settle();
  REQUIRE(rig.has("topbar/toast"));
  CHECK(rig.app().update(2.5f));
  rig.settle();
  CHECK_FALSE(rig.has("topbar/toast"));
}
