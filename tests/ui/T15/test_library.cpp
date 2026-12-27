// SPDX-License-Identifier: GPL-3.0-or-later
#include "preset_rig.h"

using namespace t15test;

TEST_CASE("every gallery Patch is a factory preset without any file on disk") {
  pmo::ensure_builtin_modules();
  PresetLibrary library(pmo::Registry::global());
  library.scan(fresh_folder("no_files"));
  wait_for(library);
  size_t gallery_count = 0;
  for (const auto& entry : fs::directory_iterator(fs::path(PMO_SOURCE_DIR) / "gallery"))
    if (fs::exists(entry.path() / "patch.json")) ++gallery_count;
  REQUIRE(gallery_count > 0);
  REQUIRE(library.factory().size() == gallery_count);
  CHECK(library.files().empty());
  for (const Preset& preset : library.factory()) {
    CAPTURE(preset.id);
    CHECK(preset.factory());
    CHECK_FALSE(preset.broken());
    CHECK(preset.author == "PM Orchestra");
    CHECK(preset.category != kNoCategory);
    CHECK(preset.modules > 0);
    CHECK(preset.needs_audio_input == (preset.category == "EFFECTS"));
    pmo::Patch patch;
    REQUIRE(pmo::load_patch(preset.factory_text, pmo::Registry::global(), patch).ok);
    CHECK(preset.factory_text == slurp(std::string(PMO_SOURCE_DIR) + "/gallery/" + preset.id.substr(8) + "/patch.json"));
  }
}

TEST_CASE("the Patch folder is scanned with its subfolders, broken files are named and Mode Tables are left out") {
  const fs::path folder = fresh_folder("mixed");
  write_file(folder / "good.json", named_patch("Good", {"warm", "pad"}, "Ana"));
  write_file(folder / "Sub" / "deeper.JSON", named_patch("Deeper"));
  write_file(folder / "cut.json", named_patch("Cut").substr(0, 200));
  write_file(folder / "empty.json", "");
  write_file(folder / "future.json", "{\"format\": 999, \"modules\": [], \"cables\": []}");
  write_file(folder / "deep.json", std::string(200000, '['));
  write_file(folder / "table.json", slurp(std::string(PMO_MODETABLE_DIR) + "/marimba.json"));
  write_file(folder / "notes.txt", "not a Patch");
  write_file(folder / ".hidden.json", named_patch("Hidden"));
  fs::create_directory(folder / "folder.json");
  fs::create_symlink(folder, folder / "loop");
  PresetLibrary library(pmo::Registry::global());
  library.scan(folder);
  wait_for(library);
  std::vector<std::string> names, broken;
  for (const Preset& preset : library.files()) (preset.broken() ? broken : names).push_back(preset.name);
  CHECK(names == std::vector<std::string>{"Deeper", "Good"});
  CHECK(broken == std::vector<std::string>{"cut", "deep", "empty", "future"});
  const Preset* good = library.find("file/good.json");
  REQUIRE(good != nullptr);
  CHECK(good->category == "WARM");
  CHECK(good->author == "Ana");
  CHECK(library.find("file/Sub/deeper.JSON") != nullptr);
}

TEST_CASE("a second scan sees changed, new and removed files, and a missing folder is empty") {
  const fs::path folder = fresh_folder("changes");
  write_file(folder / "a.json", named_patch("First"));
  write_file(folder / "b.json", named_patch("Second"));
  PresetLibrary library(pmo::Registry::global());
  library.scan(folder);
  wait_for(library);
  CHECK(library.files().size() == 2);
  write_file(folder / "a.json", named_patch("First, longer name"));
  fs::remove(folder / "b.json");
  write_file(folder / "c.json", named_patch("Third"));
  library.scan(folder);
  library.scan(folder);
  wait_for(library);
  REQUIRE(library.files().size() == 2);
  CHECK(library.files()[0].name == "First, longer name");
  CHECK(library.files()[1].name == "Third");
  library.scan(folder / "missing");
  wait_for(library);
  CHECK(library.files().empty());
}

TEST_CASE("closing in the middle of a scan is safe") {
  const fs::path folder = fresh_folder("many");
  const std::string text = named_patch("Many");
  for (int i = 0; i < 300; ++i) write_file(folder / (std::to_string(i) + ".json"), text);
  for (int i = 0; i < 10; ++i) {
    PresetLibrary library(pmo::Registry::global());
    library.scan(folder);
    library.scan(folder);
  }
}

TEST_CASE("a file whose name is not UTF-8 does not hide the other presets") {
  const fs::path folder = fresh_folder("odd_name");
  write_file(folder / "a.json", named_patch("First"));
  std::ofstream(folder / "b\xff\xfe.json", std::ios::binary) << named_patch("Odd");
  write_file(folder / "c.json", named_patch("Last"));
  PresetLibrary library(pmo::Registry::global());
  library.scan(folder);
  wait_for(library);
  CHECK(library.find("file/a.json") != nullptr);
  CHECK(library.find("file/c.json") != nullptr);
}
