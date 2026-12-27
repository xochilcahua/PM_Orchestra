// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <rig.h>

#include <library/factory_presets.h>
#include <library/preset_library.h>

#include <chrono>
#include <fstream>
#include <string>
#include <thread>

namespace t15test {

using namespace t18test;
namespace fs = std::filesystem;

inline fs::path fresh_folder(const std::string& name) {
  const fs::path dir = fs::path(PMO_TEST_TMP_DIR) / "t15" / name;
  fs::remove_all(dir);
  fs::create_directories(dir);
  return dir;
}

inline void write_file(const fs::path& path, const std::string& text) {
  fs::create_directories(path.parent_path());
  std::ofstream(path, std::ios::binary | std::ios::trunc) << text;
}

inline std::string factory_text(std::string_view id) {
  for (const FactoryPreset& preset : factory_presets())
    if (preset.id == id) return std::string(preset.text);
  return {};
}

inline std::string named_patch(const std::string& name, const std::vector<std::string>& tags = {},
                               const std::string& author = "") {
  pmo::Patch patch;
  REQUIRE(pmo::load_patch(factory_text("flute"), pmo::Registry::global(), patch).ok);
  patch.name = name;
  patch.author = author.empty() ? std::nullopt : std::optional(author);
  patch.tags = tags.empty() ? std::nullopt : std::optional(tags);
  return pmo::save_patch(patch);
}

inline void wait_for(PresetLibrary& library) {
  for (int i = 0; i < 2000 && library.scanning(); ++i) {
    library.poll();
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  REQUIRE_FALSE(library.scanning());
}

class PresetRig {
 public:
  explicit PresetRig(const fs::path& folder, int width = 1344, int height = 756, float dpi = 1.0f,
                     ThemeMode mode = ThemeMode::Light, bool rasterize = false)
      : rig(width, height, dpi, mode, "#C93B2B", 60, rasterize) {
    rig.v14().set_file_panel(panel.panel());
    rig.app().set_trash([this](const fs::path& path, std::string& error) {
      if (trash_fails) {
        error = "The Trash said no";
        return false;
      }
      trashed.push_back(path);
      fs::remove(path);
      return true;
    });
    rig.v14().settings().storage_path = folder.string();
  }

  void open_bay() {
    rig.tap(ImGuiKey_3);
    scan();
  }

  void scan() {
    rig.settle();
    for (int i = 0; i < 2000 && rig.v14().presets().library().scanning(); ++i) {
      rig.v14().take_file_answers();
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    rig.settle();
  }

  bool shows(const std::string& id) const { return rig.has("preset/card/" + id); }

  void click(const std::string& id) {
    rig.click("preset/card/" + id);
    scan();
  }

  std::string name() const { return rig.ed().patch().name.value_or(""); }

  FakePanel panel;
  std::vector<fs::path> trashed;
  bool trash_fails = false;
  WindowRig rig;
};

}
