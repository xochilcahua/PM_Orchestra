// SPDX-License-Identifier: GPL-3.0-or-later
#include "preset_rig.h"

using namespace t15test;

namespace {

const bool evidence_ready = fs::create_directories(PMO_EVIDENCE_DIR) || true;

fs::path sample_folder(const std::string& name) {
  const fs::path folder = fresh_folder(name);
  write_file(folder / "a.json", named_patch("Rainy Rhodes", {"warm", "keys"}, "Ana"));
  write_file(folder / "b.json", named_patch("A very long name that cannot fit on one card"));
  write_file(folder / "broken.json", "{\"format\": 1, \"modules\": 7}");
  return folder;
}

void check(PresetRig& p, const std::string& name) {
  p.rig.move(2.0f, 740.0f);
  p.rig.app().clear_toast();
  p.rig.settle();
  p.rig.ui().write_png(std::string(PMO_EVIDENCE_DIR) + "/" + name + ".png");
  const auto result = pmo::gui::check_golden(p.rig.ui().image(), std::string(PMO_GOLDEN_DIR) + "/" + name + ".png",
                                             std::string(PMO_EVIDENCE_DIR) + "/" + name + "_diff.png");
  CHECK_MESSAGE(result.ok, result.message);
}

}

TEST_CASE("Preset Bay pictures") {
  for (const ThemeMode mode : {ThemeMode::Light, ThemeMode::Dark}) {
    const std::string look = mode == ThemeMode::Light ? "light" : "dark";
    PresetRig p(sample_folder("picture_" + look), 1344, 756, 1.0f, mode, true);
    p.open_bay();
    p.click("factory/bell");
    check(p, "bay_" + look);
    p.rig.click("inspector/tabs_switcher/seg/1");
    check(p, "create_" + look);
    p.rig.click("preset/filter");
    p.rig.click("preset/filter_item/DRUMS");
    check(p, "filter_" + look);
  }
}

TEST_CASE("Preset Bay in the smallest window") {
  PresetRig p(sample_folder("picture_small"), 800, 500, 1.0f, ThemeMode::Light, true);
  p.open_bay();
  for (int i = 0; i < 60 && !p.rig.ui().widgets().has("preset/card/file/broken.json"); ++i) {
    p.rig.wheel(300.0f, 300.0f, -2.0f);
    p.rig.settle();
  }
  p.shows("file/broken.json");
  p.rig.click("preset/card/file/broken.json");
  p.rig.settle();
  check(p, "small_light");
}
