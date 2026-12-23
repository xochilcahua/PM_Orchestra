// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <chrome/app.h>
#include <file_write.h>
#include <settings/app_settings.h>

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>
#include <vector>

#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

#include "app_rig.h"
#include "harness.h"

using namespace pmo::ui;
using namespace pmo::ui::chrome;
using t3test::AppRig;
using t3test::slurp;
using t3test::source_path;
using t3test::spit;

namespace {

namespace fs = std::filesystem;

class FileSizeLimit {
 public:
  explicit FileSizeLimit(rlim_t bytes) {
    struct rlimit now {};
    if (getrlimit(RLIMIT_FSIZE, &now) != 0) return;
    old_ = now;
    previous_ = std::signal(SIGXFSZ, SIG_IGN);
    struct rlimit lim = now;
    lim.rlim_cur = bytes;
    if (lim.rlim_max != RLIM_INFINITY && lim.rlim_max < bytes) lim.rlim_cur = lim.rlim_max;
    active_ = setrlimit(RLIMIT_FSIZE, &lim) == 0;
  }
  ~FileSizeLimit() {
    if (!active_) return;
    setrlimit(RLIMIT_FSIZE, &old_);
    std::signal(SIGXFSZ, previous_);
  }
  FileSizeLimit(const FileSizeLimit&) = delete;
  FileSizeLimit& operator=(const FileSizeLimit&) = delete;

 private:
  struct rlimit old_ {};
  void (*previous_)(int) = SIG_DFL;
  bool active_ = false;
};

void chmod_path(const fs::path& path, mode_t mode) { REQUIRE(::chmod(path.c_str(), mode) == 0); }

mode_t mode_of(const fs::path& path) {
  struct stat st {};
  REQUIRE(::stat(path.c_str(), &st) == 0);
  return st.st_mode & 0777;
}

std::vector<std::string> entries(const fs::path& dir) {
  std::vector<std::string> out;
  for (const auto& e : fs::directory_iterator(dir)) out.push_back(e.path().filename().string());
  std::sort(out.begin(), out.end());
  return out;
}

std::string reason(int err) { return std::error_code(err, std::generic_category()).message(); }

}

TEST_CASE("write_file_atomic replaces atomically, preserves permissions and follows symbolic links") {
  const fs::path dir = fs::path(PMO_TEST_TMP_DIR) / "t3_file_write";
  fs::remove_all(dir);
  fs::create_directories(dir);
  const fs::path target = dir / "patch.json";
  std::string error = "stale";
  CHECK(write_file_atomic(target, "old bytes", error));
  CHECK(error.empty());
  CHECK(slurp(target.string()) == "old bytes");
  CHECK(entries(dir) == std::vector<std::string>{"patch.json"});

  chmod_path(target, 0600);
  const std::string next(291, 'x');
  error = "stale";
  CHECK(write_file_atomic(target, next, error));
  CHECK(error.empty());
  CHECK(slurp(target.string()) == next);
  CHECK(mode_of(target) == 0600);
  CHECK(entries(dir) == std::vector<std::string>{"patch.json"});

  const fs::path real_dir = dir / "real";
  const fs::path link_dir = dir / "links";
  fs::create_directories(real_dir);
  fs::create_directories(link_dir);
  const fs::path real_target = real_dir / "linked.json";
  const fs::path link_path = link_dir / "linked.json";
  REQUIRE(write_file_atomic(real_target, "real old", error));
  chmod_path(real_target, 0640);
  fs::create_directory_symlink(real_dir, link_dir / "parent_link");
  const fs::path linked_via_dir = link_dir / "parent_link" / "linked.json";
  CHECK(write_file_atomic(linked_via_dir, "real new", error));
  CHECK(slurp(real_target.string()) == "real new");
  CHECK(mode_of(real_target) == 0640);
  fs::create_symlink(fs::relative(real_target, link_dir), link_path);
  REQUIRE(fs::is_symlink(link_path));
  CHECK(write_file_atomic(link_path, "through link", error));
  CHECK(error.empty());
  CHECK(fs::is_symlink(link_path));
  CHECK(fs::equivalent(link_path, real_target));
  CHECK(slurp(real_target.string()) == "through link");
  CHECK(mode_of(real_target) == 0640);
  CHECK(entries(real_dir) == std::vector<std::string>{"linked.json"});

  fs::remove_all(dir);
}

TEST_CASE("write_file_atomic fails cleanly with a file size limit, read-only folder and missing folder") {
  const fs::path dir = fs::path(PMO_TEST_TMP_DIR) / "t3_file_write_errors";
  fs::remove_all(dir);
  fs::create_directories(dir);
  const fs::path target = dir / "target.json";
  const std::string old_text(291, 'a');
  const std::string new_text(291, 'b');
  std::string error;
  REQUIRE(write_file_atomic(target, old_text, error));

  {
    FileSizeLimit limit(64);
    error.clear();
    CHECK_FALSE(write_file_atomic(target, new_text, error));
    CHECK(error.find(reason(EFBIG)) != std::string::npos);
  }
  CHECK(slurp(target.string()) == old_text);
  CHECK(entries(dir) == std::vector<std::string>{"target.json"});

  const fs::path ro_dir = dir / "read_only";
  fs::create_directories(ro_dir);
  const fs::path ro_target = ro_dir / "target.json";
  REQUIRE(write_file_atomic(ro_target, "ro old", error));
  chmod_path(ro_dir, 0555);
  error.clear();
  CHECK_FALSE(write_file_atomic(ro_target, "ro new", error));
  CHECK(error.find(reason(EACCES)) != std::string::npos);
  chmod_path(ro_dir, 0755);
  CHECK(slurp(ro_target.string()) == "ro old");
  CHECK(entries(ro_dir) == std::vector<std::string>{"target.json"});

  const fs::path missing = dir / "missing" / "target.json";
  error.clear();
  CHECK_FALSE(write_file_atomic(missing, "missing", error));
  CHECK(error.find(reason(ENOENT)) != std::string::npos);
  CHECK_FALSE(fs::exists(missing));
  CHECK_FALSE(fs::exists(missing.parent_path()));

  fs::remove_all(dir);
}

TEST_CASE("Chrome Patch save keeps the old file, removes the temporary and keeps the unsaved dot on failure") {
  const fs::path dir = fs::path(PMO_TEST_TMP_DIR) / "t3_chrome_save_errors";
  fs::remove_all(dir);
  fs::create_directories(dir);
  AppRig rig(800, 500);
  rig.load_three();
  rig.ed().set_param(1, "freq", 64.0);
  rig.settle();
  REQUIRE(rig.app().unsaved());
  REQUIRE(rig.has("topbar/unsaved"));

  const fs::path target = dir / "target.json";
  const std::string old_text(291, 'o');
  spit(target.string(), old_text);
  rig.app().set_file_path(target.string());
  {
    FileSizeLimit limit(64);
    CHECK_FALSE(rig.app().save_file());
  }
  rig.settle();
  CHECK(slurp(target.string()) == old_text);
  CHECK(entries(dir) == std::vector<std::string>{"target.json"});
  CHECK(rig.app().unsaved());
  CHECK(rig.has("topbar/unsaved"));
  REQUIRE(rig.has("alert"));
  CHECK(rig.app().state().alert.message.find(reason(EFBIG)) != std::string::npos);
  rig.click("alert/dismiss");

  const fs::path ro_dir = dir / "read_only";
  fs::create_directories(ro_dir);
  const fs::path ro_target = ro_dir / "target.json";
  spit(ro_target.string(), "ro old");
  chmod_path(ro_dir, 0555);
  rig.app().set_file_path(ro_target.string());
  CHECK_FALSE(rig.app().save_file());
  chmod_path(ro_dir, 0755);
  rig.settle();
  CHECK(slurp(ro_target.string()) == "ro old");
  CHECK(entries(ro_dir) == std::vector<std::string>{"target.json"});
  CHECK(rig.app().unsaved());
  CHECK(rig.has("topbar/unsaved"));
  REQUIRE(rig.has("alert"));
  CHECK(rig.app().state().alert.message.find(reason(EACCES)) != std::string::npos);
  rig.click("alert/dismiss");

  const fs::path missing = dir / "missing" / "out.json";
  rig.app().set_file_path(missing.string());
  CHECK_FALSE(rig.app().save_file());
  rig.settle();
  CHECK_FALSE(fs::exists(missing));
  CHECK(rig.app().unsaved());
  CHECK(rig.has("topbar/unsaved"));
  REQUIRE(rig.has("alert"));

  fs::remove_all(dir);
}

TEST_CASE("settings save keeps the old file on failure and keeps permissions and symlink targets") {
  const fs::path dir = fs::path(PMO_TEST_TMP_DIR) / "t3_settings_write";
  fs::remove_all(dir);
  fs::create_directories(dir);
  const fs::path path = dir / "settings.json";
  spit(path.string(), "OLD SETTINGS DATA");
  chmod_path(path, 0600);
  AppSettings settings;
  settings.theme_mode = ThemeMode::Dark;
  settings.ui_scale = 150;
  std::string error;
  {
    FileSizeLimit limit(64);
    CHECK_FALSE(save_app_settings(path, settings, &error));
    CHECK(error.find(reason(EFBIG)) != std::string::npos);
  }
  CHECK(slurp(path.string()) == "OLD SETTINGS DATA");
  CHECK(mode_of(path) == 0600);
  CHECK(entries(dir) == std::vector<std::string>{"settings.json"});

  error.clear();
  {
    FileSizeLimit limit(64);
    CHECK_FALSE(save_app_settings(path, settings, &error));
    CHECK(error.find(reason(EFBIG)) != std::string::npos);
  }
  CHECK(slurp(path.string()) == "OLD SETTINGS DATA");
  CHECK(mode_of(path) == 0600);
  CHECK(entries(dir) == std::vector<std::string>{"settings.json"});

  error.clear();
  CHECK(save_app_settings(path, settings, &error));
  CHECK(error.empty());
  CHECK(mode_of(path) == 0600);
  CHECK(entries(dir) == std::vector<std::string>{"settings.json", "settings.json.backup"});
  CHECK(slurp((dir / "settings.json.backup").string()) == "OLD SETTINGS DATA");
  const AppSettingsLoad loaded = load_app_settings(path);
  REQUIRE(loaded.loaded);
  CHECK(loaded.settings.theme_mode == ThemeMode::Dark);
  CHECK(loaded.settings.ui_scale == 150);

  const fs::path real_target = dir / "real_settings.json";
  const fs::path link_path = dir / "link_settings.json";
  REQUIRE(save_app_settings(real_target, AppSettings(), &error));
  fs::create_symlink(real_target.filename(), link_path);
  settings.ui_scale = 125;
  CHECK(save_app_settings(link_path, settings, &error));
  CHECK(fs::is_symlink(link_path));
  CHECK(fs::equivalent(link_path, real_target));
  CHECK(entries(dir) ==
        std::vector<std::string>{"link_settings.json", "real_settings.json", "settings.json", "settings.json.backup"});
  const AppSettingsLoad linked = load_app_settings(link_path);
  REQUIRE(linked.loaded);
  CHECK(linked.settings.ui_scale == 125);

  fs::remove_all(dir);
}
