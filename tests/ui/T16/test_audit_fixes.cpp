// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <nlohmann/json.hpp>
#include <settings/app_settings.h>
#include <tad/tokens.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "../T17/harness.h"

using namespace pmo::ui;
using t17test::Rect;
using t17test::WindowRig;

namespace {

namespace fs = std::filesystem;

std::string slurp(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

void spit(const fs::path& path, const std::string& text) {
  fs::create_directories(path.parent_path());
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  out << text;
}

class EnvVar {
 public:
  explicit EnvVar(const char* name) : name_(name) {
    const char* old = std::getenv(name);
    if (old != nullptr) {
      had_ = true;
      old_ = old;
    }
  }
  ~EnvVar() {
    if (had_)
      set(old_);
    else
      unset();
  }
  void set(const std::string& value) {
#if defined(_WIN32)
    _putenv_s(name_.c_str(), value.c_str());
#else
    ::setenv(name_.c_str(), value.c_str(), 1);
#endif
  }
  void unset() {
#if defined(_WIN32)
    _putenv_s(name_.c_str(), "");
#else
    ::unsetenv(name_.c_str());
#endif
  }

 private:
  std::string name_;
  bool had_ = false;
  std::string old_;
};

class TempHome {
 public:
  explicit TempHome(const char* tag)
      : root_(fs::path(PMO_TEST_TMP_DIR) / (std::string("audit_settings_") + tag)),
        home_("HOME"),
        xdg_("XDG_CONFIG_HOME"),
        appdata_("APPDATA"),
        settings_("PMO_SETTINGS_DIR") {
    fs::remove_all(root_);
    fs::create_directories(root_ / "home");
    fs::create_directories(root_ / "config");
    fs::create_directories(root_ / "appdata");
    fs::create_directories(root_ / "settings");
    home_.set((root_ / "home").string());
    xdg_.set((root_ / "config").string());
    appdata_.set((root_ / "appdata").string());
    settings_.set((root_ / "settings").string());
  }
  ~TempHome() { fs::remove_all(root_); }
  TempHome(const TempHome&) = delete;
  TempHome& operator=(const TempHome&) = delete;

 private:
  fs::path root_;
  EnvVar home_;
  EnvVar xdg_;
  EnvVar appdata_;
  EnvVar settings_;
};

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

void open_app_settings(WindowRig& rig) {
  rig.h().settle();
  REQUIRE(rig.has("inspector/tabs_switcher/seg/2"));
  rig.h().click("inspector/tabs_switcher/seg/2");
  rig.h().settle();
  REQUIRE(rig.has("settings/app"));
}

}

TEST_CASE("V14 window: saving over a read-only target keeps the old file and shows the error") {
  const fs::path dir = fs::path(PMO_TEST_TMP_DIR) / "audit_read_only_save";
  fs::remove_all(dir);
  fs::create_directories(dir);
  const fs::path target = dir / "patch.json";
  spit(target, "OLD PATCH BYTES");
  fs::permissions(target, fs::perms::owner_read | fs::perms::group_read | fs::perms::others_read,
                  fs::perm_options::replace);

  WindowRig rig(1000, 650);
  REQUIRE(rig.load_fixture("bypass.json"));
  rig.h().settle();
  rig.app().set_file_path(target.string());
  rig.h().settle();
  rig.h().click("file/save");
  rig.h().settle();

  CHECK(slurp(target) == "OLD PATCH BYTES");
  CHECK(rig.has("alert"));
  CHECK(rig.app().state().alert.visible);
  CHECK(rig.app().state().alert.message.find("Permission denied") != std::string::npos);
  std::vector<std::string> names;
  for (const auto& e : fs::directory_iterator(dir)) names.push_back(e.path().filename().string());
  CHECK(names == std::vector<std::string>{"patch.json"});

  fs::permissions(target, fs::perms::owner_all, fs::perm_options::replace);
  fs::remove_all(dir);
}

TEST_CASE("V14 window: theme, accent and UI scale load when the window opens") {
  TempHome home("load");
  AppSettings saved;
  saved.theme_mode = ThemeMode::Dark;
  saved.accent_light = "#1E6B63";
  saved.accent_dark = "#6C3B8E";
  saved.ui_scale = 150;
  saved.storage_path = "/tmp/audit storage";
  std::string error;
  REQUIRE(save_app_settings(user_settings_path(), saved, &error));

  WindowRig rig(1000, 650);
  CHECK(rig.h().theme().mode() == ThemeMode::Dark);
  CHECK(rig.h().theme().accent_hex() == "#6C3B8E");
  CHECK(rig.h().theme().scale_percent() == 150);
}

TEST_CASE("V14 window: settings save on change and commit a drag once") {
  TempHome home("save");
  WindowRig rig(1000, 650);
  open_app_settings(rig);
  CHECK_FALSE(fs::exists(user_settings_path()));

  rig.h().click("settings/app/mode/seg/1");
  rig.h().settle();
  REQUIRE(fs::exists(user_settings_path()));
  AppSettingsLoad loaded = load_user_settings();
  REQUIRE(loaded.loaded);
  CHECK(loaded.settings.theme_mode == ThemeMode::Dark);

  rig.h().click("settings/app/accent");
  REQUIRE(rig.has("settings/app/accent/picker/swatch/4"));
  rig.h().click("settings/app/accent/picker/swatch/4");
  rig.h().settle();
  loaded = load_user_settings();
  REQUIRE(loaded.loaded);
  CHECK(loaded.settings.accent_dark == "#6C3B8E");

  scroll_to(rig, "settings/app/ui_scale/track");
  const Rect track = rig.rect("settings/app/ui_scale/track");
  const float y = track.cy();
  const float x0 = track.x0 + track.w() * 0.25f;
  const float x1 = track.x0 + track.w() * 0.75f;
  const int before_scale = loaded.settings.ui_scale;
  rig.h().move(x0, y);
  rig.h().ui().mouse_button(0, true);
  rig.h().ui().step();
  for (int i = 1; i <= 4; ++i) {
    rig.h().ui().mouse_move(x0 + (x1 - x0) * float(i) / 4.0f, y);
    rig.h().ui().step();
    AppSettingsLoad mid = load_user_settings();
    REQUIRE(mid.loaded);
    CHECK(mid.settings.ui_scale == before_scale);
  }
  rig.h().ui().mouse_button(0, false);
  rig.h().settle();
  loaded = load_user_settings();
  REQUIRE(loaded.loaded);
  CHECK(loaded.settings.ui_scale != before_scale);
  CHECK(loaded.settings.ui_scale == rig.h().theme().scale_percent());
}

TEST_CASE("V14 window: missing, damaged and future-version settings files survive opening") {
  {
    TempHome home("missing");
    WindowRig rig(1000, 650);
    CHECK(rig.h().theme().mode() == ThemeMode::Light);
    CHECK(rig.h().theme().scale_percent() == 100);
    CHECK_FALSE(fs::exists(user_settings_path()));
  }
  {
    TempHome home("damaged");
    spit(user_settings_path(), "{ broken");
    WindowRig rig(1000, 650);
    CHECK(rig.h().theme().mode() == ThemeMode::Light);
    CHECK(rig.h().theme().scale_percent() == 100);
    CHECK(slurp(user_settings_path()) == "{ broken");
  }
  {
    TempHome home("future");
    const std::string future =
        R"({"format":2,"theme_mode":"dark","accent_light":"#1E6B63","accent_dark":"#6C3B8E","ui_scale":150,"storage_path":"/new"})";
    spit(user_settings_path(), future);
    WindowRig rig(1000, 650);
    CHECK(rig.h().theme().mode() == ThemeMode::Light);
    CHECK(rig.h().theme().scale_percent() == 100);
    CHECK(slurp(user_settings_path()) == future);
  }
}

TEST_CASE("V14 window: two plugin instances write the same settings file without damaging it") {
  TempHome home("two");
  WindowRig a(800, 500, 1.0f, ThemeMode::Light, "#C93B2B", 60, false);
  WindowRig b(800, 500, 1.0f, ThemeMode::Light, "#C93B2B", 60, false);
  open_app_settings(a);
  open_app_settings(b);

  a.h().click("settings/app/mode/seg/1");
  a.h().settle();
  scroll_to(b, "settings/app/ui_scale/value");
  b.h().click("settings/app/ui_scale/value");
  b.h().type("150");
  b.h().tap(ImGuiKey_Enter);
  b.h().settle();

  const std::string text = slurp(user_settings_path());
  const nlohmann::json parsed = nlohmann::json::parse(text, nullptr, false);
  REQUIRE(parsed.is_object());
  const AppSettingsLoad loaded = load_user_settings();
  REQUIRE(loaded.loaded);
  CHECK(loaded.settings.theme_mode == ThemeMode::Dark);
  CHECK(loaded.settings.ui_scale == 150);
  std::vector<std::string> names;
  for (const auto& e : fs::directory_iterator(user_settings_path().parent_path()))
    names.push_back(e.path().filename().string());
  CHECK(names == std::vector<std::string>{"settings.json"});
}
