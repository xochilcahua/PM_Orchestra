// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <pmo/registry.h>
#include <settings/app_settings.h>
#include <tad/tokens.h>

#include "../T17/harness.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>

using namespace pmo::ui;
using t17test::inside;
using t17test::WindowRig;

namespace {

void scroll_to(WindowRig& rig, const std::string& name) {
  REQUIRE(rig.has("inspector/scroll"));
  const Rect scroll = rig.rect("inspector/scroll");
  for (int i = 0; i < 40; ++i) {
    REQUIRE(rig.has(name));
    const Rect r = rig.rect(name);
    if (r.y0 >= scroll.y0 && r.y1 <= scroll.y1) return;
    rig.h().wheel(scroll.cx(), scroll.cy(), r.y1 > scroll.y1 ? -2.0f : 2.0f);
  }
  FAIL("could not scroll to " << name);
}

void type_into(WindowRig& rig, const std::string& name, const std::string& text) {
  scroll_to(rig, name);
  rig.h().click(name);
  rig.h().type(text);
  rig.h().tap(ImGuiKey_Enter);
  rig.h().settle();
}

void choose_scale(WindowRig& rig, int percent) {
  scroll_to(rig, "settings/app/ui_scale");
  rig.h().click("settings/app/ui_scale");
  REQUIRE(rig.has("settings/app/ui_scale/popup"));
  rig.h().tap(ImGuiKey_End);
  rig.h().tap(ImGuiKey_Enter);
  rig.h().type(std::to_string(percent));
  rig.h().tap(ImGuiKey_Enter);
  rig.h().settle();
}

void write_text(const std::filesystem::path& path, const std::string& text) {
  if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path());
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  REQUIRE(out.is_open());
  out.write(text.data(), static_cast<std::streamsize>(text.size()));
  REQUIRE(out.good());
}

std::string read_text(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  REQUIRE(in.is_open());
  return std::string{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::filesystem::path backup_path(const std::filesystem::path& path, int index) {
  if (index <= 1) return std::filesystem::path(path.string() + ".backup");
  return std::filesystem::path(path.string() + ".backup" + std::to_string(index));
}

bool contains_ci(std::string_view haystack, std::string_view needle) {
  if (needle.empty()) return true;
  auto eq = [](char a, char b) {
    return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
  };
  return std::search(haystack.begin(), haystack.end(), needle.begin(), needle.end(), eq) != haystack.end();
}

std::string window_message(const WindowRig& rig) {
  if (rig.app().state().alert.visible && !rig.app().state().alert.message.empty())
    return rig.app().state().alert.message;
  return rig.app().state().toast;
}

void open_settings_tab(WindowRig& rig) {
  REQUIRE(rig.has("inspector/tabs_switcher/seg/2"));
  rig.h().click("inspector/tabs_switcher/seg/2");
  rig.h().settle();
  REQUIRE(rig.has("settings/app"));
}

}

TEST_CASE("T16 window composition: Inspector shows Patch and app Settings pages, plugin host mode and live theme/scale controls") {
  WindowRig rig(1000, 650);
  REQUIRE(rig.load_fixture("bypass.json"));
  rig.h().settle();
  REQUIRE(rig.has("inspector/tabs_switcher/seg/1"));
  REQUIRE(rig.has("inspector/tabs_switcher/seg/2"));

  rig.h().click("inspector/tabs_switcher/seg/1");
  rig.h().settle();
  REQUIRE(rig.has("inspector/patch_settings"));
  REQUIRE(rig.has("inspector/patch_settings/limiter"));

  rig.h().click("inspector/tabs_switcher/seg/2");
  rig.h().settle();
  REQUIRE(rig.has("settings/app"));
  CHECK(rig.has("settings/app/host_mode"));
  CHECK(rig.has("settings/app/host_note"));
  CHECK(rig.has("settings/app/mode"));
  CHECK(rig.has("settings/app/mode/seg/0"));
  CHECK(rig.has("settings/app/mode/seg/1"));
  CHECK(rig.has("settings/app/accent"));
  CHECK(rig.has("settings/app/ui_scale"));
  CHECK(rig.has("settings/app/snap_to_grid"));
  CHECK(rig.has("settings/app/path"));
  CHECK(rig.has("settings/app/folder_button"));
  CHECK(rig.has("settings/app/version"));
  CHECK_FALSE(rig.has("audio_in"));
  CHECK_FALSE(rig.has("output_device"));
  CHECK_FALSE(rig.has("input_device"));
  CHECK(inside(rig.rect("settings/app"), rig.rect("inspector")));

  CHECK(rig.h().theme().mode() == ThemeMode::Light);
  rig.h().click("settings/app/mode/seg/1");
  rig.h().settle();
  CHECK(rig.h().theme().mode() == ThemeMode::Dark);
  CHECK(rig.h().theme().accent_hex() == "#3B6EA5");
  rig.h().click("settings/app/mode/seg/0");
  rig.h().settle();
  CHECK(rig.h().theme().mode() == ThemeMode::Light);
  CHECK(rig.h().theme().accent_hex() == "#C93B2B");

  const float top100 = rig.rect("topbar").h();
  const float bar100 = rig.rect("topbar").h();
  choose_scale(rig, 150);
  CHECK(rig.h().theme().scale_percent() == 150);
  CHECK(rig.rect("topbar").h() > top100);
  choose_scale(rig, 75);
  CHECK(rig.h().theme().scale_percent() == 75);
  CHECK(rig.rect("topbar").h() < top100);
  choose_scale(rig, 200);
  CHECK(rig.h().theme().scale_percent() == 200);
  const float top200 = rig.rect("topbar").h();
  const float s200 = rig.h().theme().scale();
  const float row1_h = float(kTokens.space.topbar_height) * s200;
  REQUIRE(rig.has("topbar/bay"));
  const float row2_controls_h = rig.rect("topbar/bay").h();
  const float top200_max = row1_h + row2_controls_h + 12.0f * s200;
  CHECK(top200 > top100);
  CHECK(top200 >= doctest::Approx(bar100 * 2.0f).epsilon(0.01));
  CHECK(top200 <= doctest::Approx(top200_max).epsilon(0.01));
  choose_scale(rig, 100);
  CHECK(rig.h().theme().scale_percent() == 100);
  CHECK(rig.rect("topbar").h() == doctest::Approx(top100));

  REQUIRE(rig.has("topbar/bay/seg/0"));
  rig.h().click("topbar/bay/seg/0");
  rig.h().settle();
  CHECK(rig.app().bay() == pmo::ui::chrome::Bay::Control);
  REQUIRE(rig.has("controlbay/control/0/svg"));
  rig.h().click("inspector/tabs_switcher/seg/0");
  rig.h().settle();
  REQUIRE(rig.has("inspector/control/label_input"));
  CHECK(rig.inspector().state().bay == InspectorBay::Control);
}

TEST_CASE("T16 settings backup: corrupt settings file is backed up once before first write") {
  const std::filesystem::path path = user_settings_path();
  const std::string corrupt = "{not valid json\n";
  write_text(path, corrupt);
  const std::filesystem::path backup = backup_path(path, 1);

  WindowRig rig(1000, 650);
  REQUIRE(rig.load_fixture("bypass.json"));
  rig.h().settle();
  open_settings_tab(rig);

  REQUIRE(rig.has("settings/app/mode/seg/1"));
  rig.h().click("settings/app/mode/seg/1");
  rig.h().settle();

  REQUIRE(std::filesystem::exists(backup));
  CHECK(read_text(backup) == corrupt);
  const AppSettingsLoad reloaded = load_app_settings(path);
  REQUIRE(reloaded.loaded);
  CHECK(reloaded.settings.theme_mode == ThemeMode::Dark);
  const std::string msg = window_message(rig);
  CHECK_FALSE(msg.empty());
  CHECK(contains_ci(msg, "backup"));

  rig.app().dismiss_alert();
  rig.app().clear_toast();
  REQUIRE(rig.has("settings/app/mode/seg/0"));
  rig.h().click("settings/app/mode/seg/0");
  rig.h().settle();

  CHECK(read_text(backup) == corrupt);
  CHECK_FALSE(std::filesystem::exists(backup_path(path, 2)));
  CHECK(window_message(rig).empty());
  CHECK(load_app_settings(path).settings.theme_mode == ThemeMode::Light);
}

TEST_CASE("T16 settings backup: newer format settings file is backed up once before first write") {
  const std::filesystem::path path = user_settings_path();
  const std::string newer = R"({"format": 2, "theme_mode": "dark", "ui_scale": 125})" "\n";
  write_text(path, newer);
  const std::filesystem::path backup = backup_path(path, 1);

  WindowRig rig(1000, 650);
  REQUIRE(rig.load_fixture("bypass.json"));
  rig.h().settle();
  open_settings_tab(rig);

  REQUIRE(rig.has("settings/app/mode/seg/1"));
  rig.h().click("settings/app/mode/seg/1");
  rig.h().settle();

  REQUIRE(std::filesystem::exists(backup));
  CHECK(read_text(backup) == newer);
  const AppSettingsLoad reloaded = load_app_settings(path);
  REQUIRE(reloaded.loaded);
  CHECK(reloaded.settings.theme_mode == ThemeMode::Dark);
  const std::string msg = window_message(rig);
  CHECK_FALSE(msg.empty());
  CHECK(contains_ci(msg, "backup"));

  rig.app().dismiss_alert();
  rig.app().clear_toast();
  REQUIRE(rig.has("settings/app/mode/seg/0"));
  rig.h().click("settings/app/mode/seg/0");
  rig.h().settle();

  CHECK(read_text(backup) == newer);
  CHECK_FALSE(std::filesystem::exists(backup_path(path, 2)));
  CHECK(window_message(rig).empty());
}

TEST_CASE("T16 settings backup: existing backup is never replaced for later corrupt files") {
  const std::filesystem::path path = user_settings_path();
  const std::string first = "{first corrupt\n";
  const std::string second = "{second corrupt\n";
  const std::string third = "{third corrupt\n";

  AppSettings settings;
  std::string error;

  write_text(path, first);
  settings.theme_mode = ThemeMode::Dark;
  REQUIRE(save_app_settings(path, settings, &error));
  REQUIRE(std::filesystem::exists(backup_path(path, 1)));
  CHECK(read_text(backup_path(path, 1)) == first);

  write_text(path, second);
  settings.theme_mode = ThemeMode::Light;
  REQUIRE(save_app_settings(path, settings, &error));
  CHECK(read_text(backup_path(path, 1)) == first);
  REQUIRE(std::filesystem::exists(backup_path(path, 2)));
  CHECK(read_text(backup_path(path, 2)) == second);

  write_text(path, third);
  settings.ui_scale = 125;
  REQUIRE(save_app_settings(path, settings, &error));
  CHECK(read_text(backup_path(path, 1)) == first);
  CHECK(read_text(backup_path(path, 2)) == second);
  REQUIRE(std::filesystem::exists(backup_path(path, 3)));
  CHECK(read_text(backup_path(path, 3)) == third);
  CHECK(load_app_settings(path).loaded);
}
