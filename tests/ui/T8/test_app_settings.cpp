// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <nlohmann/json.hpp>
#include <pmo/patch.h>
#include <pmo/registry.h>
#include <settings/accent_picker.h>
#include <settings/app_settings.h>
#include <tad/tokens.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "fake_audio_midi_host.h"
#include "harness.h"

using namespace pmo;
using namespace pmo::ui;
using t8test::Harness;
using t8test::Rect;
using t8test::check_px;
using t8test::count_color;
using t8test::fade;
using t8test::near;

namespace {

namespace fs = std::filesystem;

bool same_settings(const AppSettings& a, const AppSettings& b) {
  return a.theme_mode == b.theme_mode && a.accent_light == b.accent_light && a.accent_dark == b.accent_dark &&
         a.ui_scale == b.ui_scale && a.snap_to_grid == b.snap_to_grid && a.layout_spacing == b.layout_spacing && a.storage_path == b.storage_path;
}

void write_text(const fs::path& path, const std::string& text) {
  fs::create_directories(path.parent_path());
  std::ofstream f(path, std::ios::binary | std::ios::trunc);
  f << text;
}

struct AppRig {
  Harness h;
  HostMode host;
  AppSettings settings;
  t8test::FakeAudioMidiHost fake_host;
  AudioMidiHost* audio_midi = nullptr;
  AppSettingsPanelState state;
  AppSettingsCallbacks callbacks;
  AppSettingsPanelResult result;
  int changes = 0;
  Rect rect{24.0f, 24.0f, 280.0f, 1280.0f};
  Rect viewport{0.0f, 0.0f, 800.0f, 1300.0f};

  explicit AppRig(HostMode mode = HostMode::Standalone, AppSettings s = AppSettings(), float panel_width = 256.0f,
                  bool with_host = true)
      : h(800, 1300), host(mode), settings(std::move(s)), audio_midi(with_host ? &fake_host : nullptr) {
    rect = {24.0f, 24.0f, 24.0f + panel_width, 1280.0f};
    callbacks.on_change = [this] { ++changes; };
    h.set_scene([this] {
      ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(rect.x0, rect.y0), ImVec2(rect.x1, rect.y1),
                                                to_u32(h.theme().colors().color.panel));
      result = draw_app_settings("settings/app", rect, viewport, host, settings, audio_midi, state, h.theme(),
                                 h.fonts(), callbacks);
    });
    apply_app_settings(settings, h.theme());
    h.settle();
  }

  void redraw() {
    h.ui().step();
    h.settle();
  }

  Rect r(const char* suffix) const { return h.rect(std::string("settings/app/") + suffix); }
  bool has(const char* suffix) const { return h.has(std::string("settings/app/") + suffix); }
};

void pick_dropdown(AppRig& rig, const char* field, int index) {
  rig.h.click(std::string("settings/app/") + field);
  REQUIRE(rig.has((std::string(field) + "/popup").c_str()));
  rig.h.click(std::string("settings/app/") + field + "/option/" + std::to_string(index));
}

void enter_custom_scale(AppRig& rig, const char* text) {
  rig.h.click("settings/app/ui_scale");
  REQUIRE(rig.has("ui_scale/popup"));
  rig.h.key_tap(ImGuiKey_End);
  rig.h.key_tap(ImGuiKey_Enter);
  REQUIRE(rig.has("ui_scale/edit"));
  rig.h.type(text);
  rig.h.key_tap(ImGuiKey_Enter);
}

}

TEST_CASE("app settings: defaults, theme apply, version and per-user path") {
  const AppSettings d;
  CHECK(d.theme_mode == ThemeMode::Light);
  CHECK(d.accent_light == "#C93B2B");
  CHECK(d.accent_dark == "#3B6EA5");
  CHECK(d.accent() == "#C93B2B");
  CHECK(d.ui_scale == 100);
  CHECK(d.storage_path == "~/Documents/PM Orchestra");

  AppSettings m = d;
  m.set_accent("1e6b63");
  CHECK(m.accent_light == "#1E6B63");
  CHECK(m.accent_dark == "#3B6EA5");
  CHECK(m.accent() == "#1E6B63");
  m.theme_mode = ThemeMode::Dark;
  CHECK(m.accent() == "#3B6EA5");
  m.set_accent("#c45525");
  CHECK(m.accent_dark == "#C45525");
  CHECK(m.accent_light == "#1E6B63");
  m.set_accent("nonsense");
  CHECK(m.accent_dark == "#C93B2B");

  Theme theme;
  m.theme_mode = ThemeMode::Dark;
  m.ui_scale = 150;
  apply_app_settings(m, theme);
  CHECK(theme.mode() == ThemeMode::Dark);
  CHECK(theme.accent_hex() == "#C93B2B");
  CHECK(theme.scale_percent() == 150);
  m.theme_mode = ThemeMode::Light;
  m.ui_scale = 200;
  apply_app_settings(m, theme);
  CHECK(theme.mode() == ThemeMode::Light);
  CHECK(theme.accent_hex() == "#1E6B63");
  CHECK(theme.scale_percent() == 200);
  m.ui_scale = 500;
  apply_app_settings(m, theme);
  CHECK(theme.scale_percent() == 200);
  m.ui_scale = 10;
  apply_app_settings(m, theme);
  CHECK(theme.scale_percent() == 75);

  ensure_builtin_modules();
  const size_t module_count = Registry::global().entries().size();
  CHECK(module_count > 0);
  CHECK(app_version_string() == "v" PMO_VERSION " (" + std::to_string(module_count) + " MODULES)");

  auto clear_env = [](const char* name) {
#if defined(_WIN32)
    _putenv_s(name, "");
#else
    ::unsetenv(name);
#endif
  };
  const char* saved_dir = std::getenv("PMO_SETTINGS_DIR");
  const std::string saved_dir_text = saved_dir != nullptr ? saved_dir : "";
  const char* saved_guard = std::getenv("PMO_SETTINGS_GUARD");
  const std::string saved_guard_text = saved_guard != nullptr ? saved_guard : "";
  clear_env("PMO_SETTINGS_DIR");
  clear_env("PMO_SETTINGS_GUARD");
  const fs::path path = user_settings_path();
#if defined(_WIN32)
  if (!saved_dir_text.empty()) _putenv_s("PMO_SETTINGS_DIR", saved_dir_text.c_str());
  if (!saved_guard_text.empty()) _putenv_s("PMO_SETTINGS_GUARD", saved_guard_text.c_str());
#else
  if (!saved_dir_text.empty()) ::setenv("PMO_SETTINGS_DIR", saved_dir_text.c_str(), 1);
  if (!saved_guard_text.empty()) ::setenv("PMO_SETTINGS_GUARD", saved_guard_text.c_str(), 1);
#endif
  CHECK(path.filename() == "settings.json");
#if defined(__APPLE__)
  const char* home = std::getenv("HOME");
  REQUIRE(home != nullptr);
  CHECK(path == fs::path(home) / "Library" / "Application Support" / "PM Orchestra" / "settings.json");
#elif defined(_WIN32)
  const char* appdata = std::getenv("APPDATA");
  REQUIRE(appdata != nullptr);
  CHECK(path == fs::path(appdata) / "PM Orchestra" / "settings.json");
#else
  const char* xdg = std::getenv("XDG_CONFIG_HOME");
  if (xdg != nullptr && xdg[0] == '/') {
    CHECK(path == fs::path(xdg) / "pmo-orchestra" / "settings.json");
  } else {
    const char* home = std::getenv("HOME");
    REQUIRE(home != nullptr);
    CHECK(path == fs::path(home) / ".config" / "pmo-orchestra" / "settings.json");
  }
#endif
}

TEST_CASE("app settings persistence: per-user files round-trip and damaged files fall back to defaults") {
  const fs::path dir = fs::path(PMO_TEST_TMP_DIR) / "t8_settings_test";
  fs::remove_all(dir);
  const fs::path path = dir / "nested" / "settings.json";

  {
    const AppSettingsLoad missing = load_app_settings(path);
    CHECK_FALSE(missing.loaded);
    CHECK_FALSE(missing.damaged);
    CHECK(missing.error.empty());
    CHECK(same_settings(missing.settings, AppSettings()));
  }
  {
    const AppSettings defaults;
    std::string error;
    CHECK(save_app_settings(path, defaults, &error));
    CHECK(error.empty());
    REQUIRE(fs::exists(path));
    const AppSettingsLoad got = load_app_settings(path);
    CHECK(got.loaded);
    CHECK_FALSE(got.damaged);
    CHECK(got.error.empty());
    CHECK(same_settings(got.settings, defaults));
  }
  {
    AppSettings s;
    s.theme_mode = ThemeMode::Dark;
    s.accent_light = "#1E6B63";
    s.accent_dark = "#6C3B8E";
    s.ui_scale = 150;
    s.snap_to_grid = false;
    s.layout_spacing = 85;
    s.storage_path = "/Users/Shared/PM Orchestra";
    std::string error;
    CHECK(save_app_settings(path, s, &error));
    CHECK(error.empty());
    const AppSettingsLoad got = load_app_settings(path);
    REQUIRE(got.loaded);
    CHECK_FALSE(got.damaged);
    CHECK(same_settings(got.settings, s));
    std::ifstream in(path, std::ios::binary);
    const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    auto json = nlohmann::json::parse(text);
    CHECK(json.at("format") == 1);
    CHECK(json.at("theme_mode") == "dark");
    CHECK(json.at("ui_scale") == 150);
    CHECK(json.at("snap_to_grid") == false);
    CHECK(json.at("layout_spacing") == 85);
    CHECK_FALSE(json.contains("modules"));
    CHECK_FALSE(json.contains("cables"));
    CHECK_FALSE(json.contains("exposed"));
    CHECK_FALSE(json.contains("polyphony"));
    CHECK_FALSE(json.contains("glide_time"));
    CHECK_FALSE(json.contains("safety_limiter"));
    CHECK_FALSE(json.contains("patch_settings"));
    for (const char* key : {"device", "audio_in", "audio_out", "sample_rate", "buffer_size", "midi_in", "midi_out"})
      CHECK_FALSE(json.contains(key));
  }
  {
    write_text(path, R"({"format":1,"theme_mode":"dark","device":"FAKE SAVED DEVICE","audio_in":"FAKE SAVED INPUT","midi_out":"FAKE SAVED MIDI"})");
    const AppSettingsLoad got = load_app_settings(path);
    REQUIRE(got.loaded);
    CHECK(got.settings.theme_mode == ThemeMode::Dark);
    AppSettings expected;
    expected.theme_mode = ThemeMode::Dark;
    CHECK(same_settings(got.settings, expected));
    std::string error;
    CHECK(save_app_settings(path, got.settings, &error));
    std::ifstream in(path, std::ios::binary);
    const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    auto json = nlohmann::json::parse(text);
    CHECK_FALSE(json.contains("device"));
    CHECK_FALSE(json.contains("audio_in"));
    CHECK_FALSE(json.contains("midi_out"));
  }
  {
    const std::vector<std::string> broken = {
        "",
        "{",
        "[]",
        "{\"format\":1,\"theme_mode\":\"blue\"}",
        "{\"format\":2,\"theme_mode\":\"dark\"}",
        "{\"format\":1,\"theme_mode\":7}",
        "{\"format\":1,\"accent_light\":\"#ZZZZZZ\"}",
        "{\"format\":1,\"accent_dark\":\"red\"}",
        "{\"format\":1,\"ui_scale\":74}",
        "{\"format\":1,\"ui_scale\":201}",
        "{\"format\":1,\"ui_scale\":\"100\"}",
        "{\"format\":1,\"storage_path\":5}",
        "{\"format\":1,\"theme_mode\":\"dark\",\"ui_scale\":999}",
    };
    for (size_t i = 0; i < broken.size(); ++i) {
      INFO("case " << i << " " << broken[i]);
      write_text(path, broken[i]);
      const AppSettingsLoad got = load_app_settings(path);
      CHECK_FALSE(got.loaded);
      CHECK(got.damaged);
      CHECK_FALSE(got.error.empty());
      CHECK(same_settings(got.settings, AppSettings()));
    }
    AppSettings s;
    s.theme_mode = ThemeMode::Dark;
    s.ui_scale = 125;
    std::string error;
    CHECK(save_app_settings(path, s, &error));
    const AppSettingsLoad got = load_app_settings(path);
    REQUIRE(got.loaded);
    CHECK_FALSE(got.damaged);
    CHECK(got.settings.theme_mode == ThemeMode::Dark);
    CHECK(got.settings.ui_scale == 125);
  }
  {
    const fs::path as_dir = dir / "as_dir";
    fs::create_directories(as_dir);
    std::string error;
    CHECK_FALSE(save_app_settings(as_dir, AppSettings(), &error));
    CHECK_FALSE(error.empty());
    CHECK(fs::is_directory(as_dir));
  }
  fs::remove_all(dir);
}

TEST_CASE("the padding of an older settings file is neither an error nor the Layout Spacing") {
  const fs::path path = fs::path(PMO_TEST_TMP_DIR) / "old_spacing" / "settings.json";
  for (const char* old : {"75", "150", "100", "9000", "\"wide\"", "null"}) {
    CAPTURE(old);
    write_text(path, std::string("{\"format\":1,\"ui_scale\":125,\"spacing\":") + old + "}");
    const AppSettingsLoad got = load_app_settings(path);
    CHECK(got.loaded);
    CHECK_FALSE(got.damaged);
    CHECK(got.error.empty());
    CHECK(got.settings.ui_scale == 125);
    CHECK(got.settings.layout_spacing == 50);
    REQUIRE(save_app_settings(path, got.settings, nullptr));
    std::ifstream in(path, std::ios::binary);
    CHECK_FALSE(nlohmann::json::parse(in).contains("spacing"));
  }
  for (const char* bad : {"-1", "101", "50.5", "\"50\""}) {
    CAPTURE(bad);
    write_text(path, std::string("{\"format\":1,\"layout_spacing\":") + bad + "}");
    CHECK(load_app_settings(path).damaged);
  }
}

TEST_CASE("app settings panel: host supplies every Audio & MIDI row, selection and error") {
  AppRig rig;
  REQUIRE(rig.h.has("settings/app"));
  for (const char* name : {"heading/host", "heading/audio", "heading/interface", "heading/system", "row/host",
                           "row/fake_output", "row/fake_input", "row/fake_channels", "row/fake_rate",
                           "row/fake_buffer", "row/fake_midi", "row/mode", "row/accent", "row/mpe", "row/path",
                           "row/version", "host_mode", "fake_output", "fake_input", "fake_channels", "fake_rate",
                           "fake_buffer", "fake_midi", "mode", "mode/seg/0", "mode/seg/1", "accent",
                           "accent/swatch", "ui_scale", "snap_to_grid", "mpe", "path", "folder_button",
                           "version"}) {
    INFO(name);
    CHECK(rig.has(name));
  }
  for (const char* absent : {"spacing", "row/spacing", "row/device", "device", "row/audio_in", "audio_in", "row/audio_out", "audio_out",
                             "row/sample_rate", "sample_rate", "row/buffer_size", "buffer_size", "row/midi_in",
                             "midi_in", "row/midi_out", "midi_out", "mpe/seg/0", "host_mode/seg/0", "host_note",
                             "audio_error"}) {
    INFO(absent);
    CHECK_FALSE(rig.has(absent));
  }

  const Rect root = rig.h.rect("settings/app");
  const Rect content = rig.rect;
  CHECK(root.x0 >= content.x0 - 0.5f);
  CHECK(root.y0 >= content.y0 - 0.5f);
  CHECK(root.x1 <= content.x1 + 0.5f);
  CHECK(root.y1 <= content.y1 + 0.5f);
  CHECK(rig.result.height <= content.h() + 0.5f);
  for (const auto& name : rig.h.ui().widgets().names()) {
    const Rect r = rig.h.rect(name);
    INFO(name << " " << r.x0 << "," << r.y0 << " " << r.x1 << "," << r.y1);
    CHECK(r.x0 >= content.x0 - 0.5f);
    CHECK(r.y0 >= content.y0 - 0.5f);
    CHECK(r.x1 <= content.x1 + 0.5f);
    CHECK(r.y1 <= content.y1 + 0.5f);
  }

  const float scale = rig.h.theme().scale();
  const Rect row = rig.r("row/fake_output");
  const Rect ctrl = rig.r("fake_output");
  const Rect label = rig.r("label/fake_output");
  CHECK(near(row.x0, content.x0));
  CHECK(near(row.x1, content.x0 + 256.0f, 0.5f));
  CHECK(near(ctrl.x0, content.x0 + 92.0f * scale, 0.5f));
  CHECK(near(ctrl.x1, content.x0 + 256.0f, 0.5f));
  CHECK(near(ctrl.h(), 24.0f * scale, 0.5f));
  CHECK(near(label.x1, content.x0 + 84.0f * scale, 0.5f));
  CHECK(rig.r("row/fake_output").y1 <= rig.r("row/fake_input").y0 + 0.5f);
  CHECK(rig.r("row/fake_input").y1 <= rig.r("row/fake_channels").y0 + 0.5f);
  CHECK(rig.r("row/fake_rate").y0 > rig.r("row/fake_channels").y1);
  CHECK(rig.r("row/fake_buffer").y0 > rig.r("row/fake_rate").y1);
  CHECK(rig.r("row/fake_midi").y0 > rig.r("row/fake_buffer").y1);
  CHECK(rig.r("row/host").y1 < rig.r("heading/audio").y0);
  CHECK(rig.r("row/fake_midi").y1 < rig.r("heading/interface").y0);
  CHECK(rig.r("heading/interface").y1 < rig.r("row/mode").y0);
  CHECK(rig.r("heading/system").y1 < rig.r("row/mpe").y0);
  CHECK(rig.r("row/mpe").h() < rig.r("row/path").h() + 1.0f);

  const ColorTokens& c = rig.h.theme().colors().color;
  check_px(rig.h, int(rig.r("heading/host").x0) + 2, int(rig.r("heading/host").y1 - 0.5f), c.border);
  check_px(rig.h, int(rig.r("accent/swatch").cx()), int(rig.r("accent/swatch").cy()), c.accent);

  rig.h.click("settings/app/fake_output");
  REQUIRE(rig.has("fake_output/popup"));
  CHECK(rig.h.has("settings/app/fake_output/option/1"));
  rig.h.click("settings/app/fake_output/option/1");
  CHECK(rig.fake_host.select_calls() == 1);
  CHECK(rig.fake_host.last_key() == "fake_output");
  CHECK(rig.fake_host.last_option() == "fake_out_2");
  for (const pmo::ui::AudioMidiRow& r : rig.fake_host.current_rows())
    if (r.key == "fake_output") CHECK(r.selected == "fake_out_2");
  CHECK(rig.changes == 0);

  pick_dropdown(rig, "fake_input", 1);
  CHECK(rig.fake_host.last_option() == "fake_in_2");
  pick_dropdown(rig, "fake_channels", 1);
  CHECK(rig.fake_host.last_option() == "1");
  pick_dropdown(rig, "fake_rate", 1);
  CHECK(rig.fake_host.last_option() == "22222");
  pick_dropdown(rig, "fake_buffer", 1);
  CHECK(rig.fake_host.last_option() == "128");
  pick_dropdown(rig, "fake_midi", 1);
  CHECK(rig.fake_host.last_option() == "fake_midi_2");
  CHECK(rig.fake_host.select_calls() == 6);

  rig.fake_host.fail_select("fake_rate", "FAKE RATE ERROR");
  pick_dropdown(rig, "fake_rate", 0);
  CHECK(rig.fake_host.error() == "FAKE RATE ERROR");
  REQUIRE(rig.has("audio_error"));
  REQUIRE(rig.has("audio_error/icon"));
  REQUIRE(rig.has("audio_error/text"));
  const Rect err = rig.r("audio_error");
  CHECK(count_color(rig.h.ui().image(), {err.x0, err.y0, err.x1, err.y0 + 1.5f}, c.status_error, 0) > 10);
  CHECK(count_color(rig.h.ui().image(), err, c.status_error, 12) > 0);
  rig.fake_host.clear_failure();
  pick_dropdown(rig, "fake_rate", 0);
  CHECK_FALSE(rig.has("audio_error"));
  CHECK(rig.fake_host.error().empty());

  rig.fake_host.set_no_device();
  rig.redraw();
  CHECK(rig.has("heading/audio"));
  CHECK(rig.has("audio_error"));
  CHECK(rig.has("fake_midi"));
  CHECK_FALSE(rig.has("fake_output"));
  CHECK_FALSE(rig.has("fake_input"));
  CHECK_FALSE(rig.has("fake_channels"));
  CHECK_FALSE(rig.has("fake_rate"));
  CHECK_FALSE(rig.has("fake_buffer"));
  const Rect nd_err = rig.r("audio_error");
  CHECK(count_color(rig.h.ui().image(), {nd_err.x0, nd_err.y0, nd_err.x1, nd_err.y0 + 1.5f}, c.status_error, 0) > 10);
}

TEST_CASE("app settings panel: no host hides the whole Audio & MIDI group and plugin hides it too") {
  {
    AppRig nohost(HostMode::Standalone, AppSettings(), 256.0f, false);
    CHECK(nohost.has("host_mode"));
    CHECK(nohost.has("mode"));
    CHECK(nohost.has("accent"));
    CHECK(nohost.has("ui_scale"));
    CHECK(nohost.has("mpe"));
    CHECK(nohost.has("path"));
    CHECK(nohost.has("version"));
    CHECK_FALSE(nohost.has("heading/audio"));
    CHECK_FALSE(nohost.has("fake_output"));
    CHECK_FALSE(nohost.has("audio_error"));
    const Rect hv = nohost.r("host_mode");
    CHECK(nohost.r("heading/interface").y0 > hv.y1);
  }
  {
    AppRig plugin(HostMode::Plugin);
    CHECK(plugin.has("host_mode"));
    CHECK(plugin.has("host_note"));
    CHECK(plugin.has("host_note/icon"));
    CHECK(plugin.has("host_note/text"));
    CHECK(plugin.has("mpe"));
    CHECK(plugin.has("mode"));
    CHECK(plugin.has("accent"));
    CHECK(plugin.has("ui_scale"));
    CHECK(plugin.has("path"));
    CHECK(plugin.has("folder_button"));
    CHECK(plugin.has("version"));
    CHECK_FALSE(plugin.has("heading/audio"));
    CHECK_FALSE(plugin.has("fake_output"));
    CHECK_FALSE(plugin.has("fake_midi"));
    CHECK_FALSE(plugin.has("audio_error"));
    CHECK_FALSE(plugin.has("mpe/seg/0"));
    const Rect note = plugin.r("host_note");
    const ColorTokens& c = plugin.h.theme().colors().color;
    CHECK(plugin.r("row/mode").y0 > note.y1);
    CHECK(count_color(plugin.h.ui().image(), {note.x0, note.y0, note.x1, note.y0 + 1.5f}, c.border_subtle, 0) > 10);
  }
}

TEST_CASE("app settings panel: theme, accent picker, accent overrides and UI scale 75 to 200") {
  {
    AppRig rig;
    const ColorTokens& dark = rig.h.theme().colors().color;
    rig.h.click("settings/app/mode/seg/1");
    CHECK(rig.settings.theme_mode == ThemeMode::Dark);
    CHECK(rig.h.theme().mode() == ThemeMode::Dark);
    CHECK(rig.settings.accent() == "#3B6EA5");
    CHECK(rig.h.theme().accent_hex() == "#3B6EA5");
    rig.h.click("settings/app/mode/seg/0");
    CHECK(rig.settings.theme_mode == ThemeMode::Light);
    CHECK(rig.h.theme().mode() == ThemeMode::Light);
    CHECK(rig.h.theme().accent_hex() == "#C93B2B");
    check_px(rig.h, int(rig.r("accent/swatch").cx()), int(rig.r("accent/swatch").cy()), dark.accent);

    rig.h.click("settings/app/accent");
    REQUIRE(rig.has("accent/picker"));
    for (const char* n : {"accent/picker/sv", "accent/picker/hue", "accent/picker/hex",
                          "accent/picker/swatch/0", "accent/picker/swatch/11"})
      CHECK(rig.has(n));
    const Rect pop = rig.r("accent/picker");
    CHECK(pop.x0 >= rig.viewport.x0);
    CHECK(pop.y0 >= rig.viewport.y0);
    CHECK(pop.x1 <= rig.viewport.x1);
    CHECK(pop.y1 <= rig.viewport.y1);
    const Rect sw = rig.r("accent/picker/swatch/1");
    check_px(rig.h, int(sw.cx()), int(sw.cy()), parse_color("#3B6EA5"));
    rig.h.click("settings/app/accent/picker/swatch/1");
    CHECK(rig.settings.accent_light == "#3B6EA5");
    CHECK(rig.h.theme().accent_hex() == "#3B6EA5");
    const ColorTokens& lc = rig.h.theme().colors().color;
    check_px(rig.h, int(rig.r("accent/swatch").cx()), int(rig.r("accent/swatch").cy()), lc.accent);

    rig.h.click("settings/app/accent/picker/hex");
    rig.h.select_all();
    rig.h.type("#1E6B63");
    rig.h.key_tap(ImGuiKey_Enter);
    CHECK(rig.settings.accent_light == "#1E6B63");
    CHECK(rig.h.theme().accent_hex() == "#1E6B63");
    rig.h.click("settings/app/accent");
    CHECK_FALSE(rig.has("accent/picker"));

    rig.h.click("settings/app/mode/seg/1");
    CHECK(rig.h.theme().accent_hex() == "#3B6EA5");
    rig.h.click("settings/app/accent");
    REQUIRE(rig.has("accent/picker"));
    rig.h.click("settings/app/accent/picker/swatch/4");
    CHECK(rig.settings.accent_dark == "#6C3B8E");
    CHECK(rig.settings.accent_light == "#1E6B63");
    CHECK(rig.h.theme().accent_hex() == "#6C3B8E");
    rig.h.click("settings/app/accent");
    CHECK_FALSE(rig.has("accent/picker"));
    rig.h.click("settings/app/mode/seg/0");
    CHECK(rig.h.theme().accent_hex() == "#1E6B63");

    rig.h.click("settings/app/accent");
    REQUIRE(rig.has("accent/picker"));
    rig.h.key_tap(ImGuiKey_Escape);
    CHECK_FALSE(rig.has("accent/picker"));
    CHECK(rig.changes > 0);
  }
  {
    AppRig rig(HostMode::Standalone, AppSettings(), 424.0f);
    enter_custom_scale(rig, "150");
    CHECK(rig.settings.ui_scale == 150);
    CHECK(rig.h.theme().scale_percent() == 150);
    enter_custom_scale(rig, "300");
    CHECK(rig.settings.ui_scale == 150);
    CHECK(rig.h.theme().scale_percent() == 150);
    CHECK(rig.has("ui_scale_error"));
    pick_dropdown(rig, "ui_scale", 0);
    CHECK_FALSE(rig.has("ui_scale_error"));
    CHECK(rig.settings.ui_scale == 75);
    CHECK(rig.h.theme().scale_percent() == 75);
    enter_custom_scale(rig, "200");
    CHECK(rig.settings.ui_scale == 200);
    CHECK(rig.h.theme().scale_percent() == 200);
    for (const auto& name : rig.h.ui().widgets().names()) {
      const Rect r = rig.h.rect(name);
      INFO(name << " " << r.x0 << "," << r.y0 << " " << r.x1 << "," << r.y1);
      CHECK(r.x0 >= rig.rect.x0 - 0.5f);
      CHECK(r.x1 <= rig.rect.x1 + 0.5f);
      CHECK(r.y1 <= rig.rect.y1 + 0.5f);
    }
    pick_dropdown(rig, "ui_scale", 2);
    CHECK(rig.settings.ui_scale == 100);
    CHECK(rig.h.theme().scale_percent() == 100);
  }
}

TEST_CASE("app settings panel: folder chooser updates storage path, rejects empty and blocks underlying input") {
  AppRig rig;
  rig.h.click("settings/app/folder_button");
  REQUIRE(rig.has("folder_dialog"));
  REQUIRE(rig.has("folder_dialog/path"));
  REQUIRE(rig.has("folder_dialog/quick/1"));
  REQUIRE(rig.has("folder_dialog/confirm"));
  CHECK(rig.state.folder.path == "~/Documents/PM Orchestra");

  rig.h.click("settings/app/folder_dialog/quick/1");
  CHECK(rig.state.folder.path == "~/Music/PM Orchestra Library");
  rig.h.click("settings/app/folder_dialog/confirm");
  CHECK(rig.settings.storage_path == "~/Music/PM Orchestra Library");
  CHECK_FALSE(rig.has("folder_dialog"));

  rig.h.click("settings/app/folder_button");
  REQUIRE(rig.has("folder_dialog"));
  rig.h.click("settings/app/folder_dialog/quick/2");
  rig.h.click("settings/app/folder_dialog/cancel");
  CHECK(rig.settings.storage_path == "~/Music/PM Orchestra Library");
  CHECK_FALSE(rig.has("folder_dialog"));

  rig.h.click("settings/app/folder_button");
  REQUIRE(rig.has("folder_dialog"));
  rig.h.click("settings/app/folder_dialog/quick/0");
  rig.h.key_tap(ImGuiKey_Escape);
  CHECK(rig.settings.storage_path == "~/Music/PM Orchestra Library");
  CHECK_FALSE(rig.has("folder_dialog"));

  rig.h.click("settings/app/folder_button");
  REQUIRE(rig.has("folder_dialog"));
  rig.h.click("settings/app/folder_dialog/path");
  rig.h.select_all();
  rig.h.type("   ");
  rig.h.click("settings/app/folder_dialog/confirm");
  CHECK(rig.has("folder_dialog"));
  CHECK(rig.state.folder.invalid);
  const ColorTokens& c = rig.h.theme().colors().color;
  const Rect pr = rig.r("folder_dialog/path");
  CHECK(count_color(rig.h.ui().image(), {pr.x0, pr.y0, pr.x1, pr.y0 + 1.5f}, c.status_error, 8) > 10);
  rig.h.click("settings/app/folder_dialog/cancel");
  CHECK_FALSE(rig.has("folder_dialog"));
  CHECK(rig.settings.storage_path == "~/Music/PM Orchestra Library");

  rig.h.move(rig.r("folder_button").cx(), rig.r("folder_button").cy());
  REQUIRE(rig.has("folder_tooltip"));
  const Rect tip = rig.r("folder_tooltip");
  CHECK(tip.x0 >= rig.viewport.x0);
  CHECK(tip.x1 <= rig.viewport.x1);
}

TEST_CASE("app settings panel: colour tokens and idle redraw are stable") {
  AppRig rig;
  const ColorTokens& c = rig.h.theme().colors().color;
  const Rect root = rig.h.rect("settings/app");
  check_px(rig.h, int(root.x0) + 2, int(root.y0) + 2, c.panel);
  const Rect mode = rig.r("mode");
  check_px(rig.h, int(mode.x0) + 3, int(mode.y0) + 3, c.button_primary_bg);
  const Rect row = rig.r("row/mode");
  const Rect trigger = rig.r("accent");
  check_px(rig.h, int(trigger.x0) + 4, int(trigger.y0) + 4, c.panel);
  const Rect path = rig.r("path");
  check_px(rig.h, int(path.x0) + 3, int(path.y0) + 3, c.panel);
  const Rect folder = rig.r("folder_button");
  check_px(rig.h, int(folder.x0) + 3, int(folder.y0) + 3, c.button_secondary_bg);
  const uint64_t first = rig.h.ui().draw_hash();
  int changed = 0;
  for (int i = 0; i < 30; ++i) {
    rig.h.ui().step();
    if (rig.h.ui().draw_hash() != first) ++changed;
  }
  CHECK(changed == 0);
  (void)row;
}
