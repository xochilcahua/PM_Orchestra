// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <settings/app_settings.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

using namespace pmo::ui;

namespace {

namespace fs = std::filesystem;

fs::path g_first_settings_path;

std::string slurp_file(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

void require_temp_settings_path() {
  const char* dir = std::getenv("PMO_SETTINGS_DIR");
  REQUIRE(dir != nullptr);
  REQUIRE(dir[0] != '\0');
  const char* guard = std::getenv("PMO_SETTINGS_GUARD");
  REQUIRE(guard != nullptr);
  REQUIRE(std::string(guard) == "1");
  const fs::path root = fs::weakly_canonical(fs::temp_directory_path() / "pmo-orchestra-test-settings");
  const fs::path actual = fs::weakly_canonical(fs::path(dir));
  const std::string prefix = root.string();
  const std::string value = actual.string();
  REQUIRE(value.size() > prefix.size());
  CHECK(value.rfind(prefix, 0) == 0);
  CHECK(user_settings_path() == fs::path(dir) / "settings.json");
}

}

TEST_CASE("settings guard: one test case writes only into its isolated temporary settings folder") {
  require_temp_settings_path();
  const fs::path path = user_settings_path();
  CHECK_FALSE(fs::exists(path));
  AppSettings settings;
  settings.theme_mode = ThemeMode::Dark;
  settings.ui_scale = 150;
  settings.storage_path = "/tmp/settings-isolation-guard";
  std::string error;
  REQUIRE(save_user_settings(settings, &error));
  CHECK(error.empty());
  REQUIRE(fs::exists(path));
  const AppSettingsLoad loaded = load_user_settings();
  REQUIRE(loaded.loaded);
  CHECK(loaded.settings.theme_mode == ThemeMode::Dark);
  CHECK(loaded.settings.ui_scale == 150);
  CHECK_FALSE(slurp_file(path).empty());
  g_first_settings_path = path;
}

TEST_CASE("settings guard: the next test case starts in a different fresh temporary settings folder") {
  require_temp_settings_path();
  if (!g_first_settings_path.empty()) CHECK(user_settings_path() != g_first_settings_path);
  CHECK_FALSE(fs::exists(user_settings_path()));
  CHECK_FALSE(load_user_settings().loaded);
}
