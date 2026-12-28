// SPDX-License-Identifier: GPL-3.0-or-later
#include "preset_rig.h"

using namespace t15test;

TEST_CASE("the header has no file controls, the Preset Bay has them") {
  PresetRig p(fresh_folder("header"));
  for (const char* name : {"file/path", "file/open", "file/save", "file/save_as"}) CHECK_FALSE(p.rig.has(name));
  p.rig.click("topbar/bay/seg/2");
  p.scan();
  REQUIRE(p.rig.app().bay() == chrome::Bay::Preset);
  const Rect stage = p.rig.rect("preset");
  for (const char* name : {"file/path", "file/open", "file/save", "file/save_as", "preset/search", "preset/filter"}) {
    CAPTURE(name);
    REQUIRE(p.rig.has(name));
    CHECK(inside(p.rig.rect(name), stage));
  }
}

TEST_CASE("one click loads a preset and informs, a second click changes nothing more") {
  PresetRig p(fresh_folder("load"));
  p.open_bay();
  p.click("factory/bell");
  CHECK(p.rig.v14().presets().selected() == "factory/bell");
  CHECK(p.rig.has("preset/info/title"));
  CHECK_FALSE(p.rig.has("preset/info/input"));
  CHECK_FALSE(p.rig.has("preset/info/load"));
  CHECK_FALSE(p.rig.has("preset/info/lock"));
  CHECK_FALSE(p.rig.has("preset/info/delete"));
  CHECK(p.name() == p.rig.v14().presets().library().find("factory/bell")->name);
  CHECK(p.rig.app().factory_preset() == "factory/bell");
  CHECK(p.rig.app().current_file().empty());
  CHECK_FALSE(p.rig.app().unsaved());
  CHECK(p.rig.app().bay() == chrome::Bay::Preset);
  CHECK(p.rig.has("preset/open_mark"));
  const uint64_t loads = p.rig.app().load_generation();
  p.click("factory/bell");
  CHECK(p.rig.app().load_generation() == loads);
}

TEST_CASE("arrow keys walk through the presets and load each, Tab only moves the focus") {
  PresetRig p(fresh_folder("arrows"));
  p.open_bay();
  const std::vector<Preset>& presets = p.rig.v14().presets().library().factory();
  p.click(presets[0].id);
  for (size_t i = 1; i < presets.size(); ++i) {
    CAPTURE(i);
    p.rig.tap(ImGuiKey_RightArrow);
    CHECK(p.rig.app().factory_preset() == presets[i].id);
    CHECK(p.rig.v14().presets().selected() == presets[i].id);
  }
  p.rig.tap(ImGuiKey_LeftArrow);
  CHECK(p.rig.app().factory_preset() == presets[presets.size() - 2].id);
  p.click(presets[0].id);
  p.rig.tap(ImGuiKey_DownArrow);
  CHECK(p.rig.app().factory_preset() == presets[4].id);
  p.rig.tap(ImGuiKey_UpArrow);
  CHECK(p.rig.app().factory_preset() == presets[0].id);
  p.rig.tap(ImGuiKey_Tab);
  CHECK(p.rig.app().factory_preset() == presets[0].id);
}

TEST_CASE("browsing through more presets than the history holds never loses the changed Patch") {
  PresetRig p(fresh_folder("browse"));
  p.open_bay();
  p.click("factory/bell");
  p.rig.ed().add_module("filter", 0.0f, 0.0f);
  p.rig.settle();
  const std::string work = p.rig.saved();
  for (int i = 0; i < 80; ++i) p.click(i % 2 == 0 ? "factory/flute" : "factory/drum_kit");
  bool found = false;
  for (int i = 0; i < 80 && !found; ++i) {
    p.rig.chord(ImGuiMod_Ctrl, ImGuiKey_Z);
    found = p.rig.saved() == work;
  }
  CHECK(found);
  CHECK(p.rig.app().factory_preset() == "factory/bell");
  CHECK(p.rig.app().unsaved());
}

TEST_CASE("the audio effect preset says that it needs audio input") {
  PresetRig p(fresh_folder("input"));
  p.open_bay();
  p.shows("factory/effects_on_audio_in");
  p.rig.click("preset/card/factory/effects_on_audio_in");
  p.rig.settle();
  CHECK(p.rig.has("preset/info/input"));
}

TEST_CASE("a preset replaces changed work without a question, and one undo brings the work, its file and its dot back") {
  const fs::path folder = fresh_folder("unsaved");
  write_file(folder / "mine.json", named_patch("Mine"));
  PresetRig p(folder);
  p.open_bay();
  p.click("file/mine.json");
  p.rig.ed().add_module("filter", 0.0f, 0.0f);
  p.rig.settle();
  REQUIRE(p.rig.app().unsaved());
  const std::string changed = p.rig.saved();
  const std::string on_disk = slurp((folder / "mine.json").string());
  p.click("factory/flute");
  CHECK_FALSE(p.rig.app().file_question_open());
  CHECK(p.panel.asked.empty());
  CHECK(p.rig.app().factory_preset() == "factory/flute");
  CHECK_FALSE(p.rig.app().unsaved());
  CHECK(slurp((folder / "mine.json").string()) == on_disk);

  p.rig.chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(p.rig.saved() == changed);
  CHECK(p.rig.app().current_file() == folder / "mine.json");
  CHECK(p.rig.app().file_path() == "mine.json");
  CHECK(p.rig.app().unsaved());
  CHECK(p.rig.v14().presets().selected() == "file/mine.json");
  p.rig.chord(ImGuiMod_Ctrl, ImGuiKey_Y);
  CHECK(p.rig.app().factory_preset() == "factory/flute");
  CHECK(p.rig.app().current_file().empty());
  CHECK_FALSE(p.rig.app().unsaved());
  p.rig.chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  p.rig.click("file/save");
  CHECK(p.panel.asked.empty());
  CHECK(slurp((folder / "mine.json").string()) == changed);
  CHECK_FALSE(p.rig.app().unsaved());
}

TEST_CASE("after an undo the dot tells whether the file still holds the Patch") {
  const fs::path folder = fresh_folder("disk");
  write_file(folder / "mine.json", named_patch("Mine"));
  PresetRig p(folder);
  p.open_bay();
  p.click("file/mine.json");
  p.click("factory/flute");
  p.rig.chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(p.rig.app().current_file() == folder / "mine.json");
  CHECK_FALSE(p.rig.app().unsaved());
  p.click("factory/flute");
  write_file(folder / "mine.json", named_patch("Somebody else's"));
  p.rig.chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(p.rig.app().current_file() == folder / "mine.json");
  CHECK(p.rig.app().unsaved());
  p.click("factory/flute");
  fs::remove(folder / "mine.json");
  p.rig.chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(p.rig.app().current_file().empty());
  CHECK(p.rig.app().unsaved());
}

TEST_CASE("undoing an edit from before Save As keeps the new file") {
  const fs::path folder = fresh_folder("save_as_undo");
  write_file(folder / "mine.json", named_patch("Mine"));
  PresetRig p(folder);
  p.open_bay();
  p.click("file/mine.json");
  p.rig.commands().add_module("filter", 0.0, 0.0);
  p.rig.settle();
  p.rig.click("file/save_as");
  p.panel.answer(folder / "second.json");
  p.scan();
  p.rig.chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(p.rig.app().current_file() == folder / "second.json");
  CHECK(p.rig.app().unsaved());
}

TEST_CASE("Enter on a card loads it") {
  PresetRig p(fresh_folder("enter"));
  p.open_bay();
  p.click("factory/bell");
  const std::string clean = p.rig.saved();
  p.rig.ed().add_module("filter", 0.0f, 0.0f);
  p.rig.settle();
  p.rig.tap(ImGuiKey_Enter);
  CHECK(p.rig.saved() == clean);
  CHECK_FALSE(p.rig.app().unsaved());
}

TEST_CASE("a locked Patch cannot be overwritten or deleted, and Save on it becomes Save As") {
  const fs::path folder = fresh_folder("lock");
  write_file(folder / "mine.json", named_patch("Mine"));
  PresetRig p(folder);
  p.open_bay();
  p.click("file/mine.json");
  const std::string text = slurp((folder / "mine.json").string());
  p.rig.click("preset/info/lock");
  p.scan();
  REQUIRE(p.rig.v14().presets().library().find("file/mine.json")->locked);
  CHECK(slurp((folder / "mine.json").string()) == text);
  p.rig.click("preset/info/delete");
  CHECK_FALSE(p.rig.app().file_question_open());
  p.rig.ed().add_module("filter", 0.0f, 0.0f);
  p.rig.settle();
  p.rig.click("file/save");
  REQUIRE(p.panel.asked.size() == 1);
  CHECK(p.panel.asked[0].purpose == FilePurpose::SavePatch);
  CHECK(p.panel.asked[0].name == "mine copy.json");
  p.panel.answer(folder / "mine.json");
  p.rig.settle();
  CHECK(slurp((folder / "mine.json").string()) == text);
  CHECK(p.rig.app().state().alert.visible);
  p.rig.app().dismiss_alert();
  p.rig.settle();
  p.rig.click("file/path");
  p.rig.type("mine.json");
  p.rig.click("file/save");
  CHECK_FALSE(p.rig.app().file_question_open());
  CHECK(slurp((folder / "mine.json").string()) == text);
  p.rig.app().dismiss_alert();
  p.rig.settle();
  p.rig.click("file/save");
  p.panel.answer(folder / "mine copy.json");
  p.scan();
  CHECK(slurp((folder / "mine copy.json").string()) == p.rig.saved());
  CHECK_FALSE(p.rig.v14().presets().library().find("file/mine copy.json")->locked);

  p.click("file/mine.json");
  p.rig.click("preset/info/lock");
  p.scan();
  CHECK_FALSE(p.rig.v14().presets().library().find("file/mine.json")->locked);
  p.rig.ed().add_module("filter", 0.0f, 0.0f);
  p.rig.settle();
  p.rig.click("file/save");
  CHECK(slurp((folder / "mine.json").string()) == p.rig.saved());
}

TEST_CASE("Save on a factory preset asks for a place and never writes over the factory") {
  const fs::path folder = fresh_folder("save_factory");
  PresetRig p(folder);
  p.open_bay();
  p.click("factory/bell");
  p.rig.click("file/save");
  p.rig.settle();
  REQUIRE(p.panel.asked.size() == 1);
  CHECK(p.panel.asked[0].purpose == FilePurpose::SavePatch);
  CHECK(p.panel.asked[0].folder == folder);
  p.panel.answer(folder / "Mine.json");
  p.rig.settle();
  p.scan();
  CHECK(p.rig.app().current_file() == folder / "Mine.json");
  CHECK(p.rig.app().factory_preset().empty());
  CHECK(p.shows("file/Mine.json"));
  CHECK(p.rig.v14().presets().library().find("factory/bell")->factory_text == factory_text("bell"));
}

TEST_CASE("a file of the human loads and saves in place, a broken one says why and does not load") {
  const fs::path folder = fresh_folder("own");
  write_file(folder / "mine.json", named_patch("My Flute"));
  write_file(folder / "broken.json", "{\"format\": 1, \"modules\": 7}");
  PresetRig p(folder);
  p.open_bay();
  p.click("file/mine.json");
  CHECK(p.name() == "My Flute");
  CHECK(p.rig.app().current_file() == folder / "mine.json");
  p.rig.settle();
  p.click("file/broken.json");
  CHECK(p.name() == "My Flute");
  CHECK(p.rig.has("preset/info/problem"));
  CHECK_FALSE(p.rig.app().file_question_open());
}

TEST_CASE("search and filters narrow the grid") {
  PresetRig p(fresh_folder("search"));
  p.open_bay();
  p.rig.click("preset/search");
  p.rig.type("orchestra BELL");
  CHECK(p.shows("factory/bell"));
  CHECK_FALSE(p.shows("factory/drum_kit"));
  p.rig.type(" zzz");
  CHECK(p.rig.has("preset/no_match"));
  p.rig.chord(ImGuiMod_Ctrl, ImGuiKey_A);
  p.rig.tap(ImGuiKey_Backspace);
  CHECK(p.shows("factory/drum_kit"));

  p.rig.click("preset/filter");
  REQUIRE(p.rig.has("preset/filter_popover"));
  p.rig.click("preset/filter_item/DRUMS");
  p.rig.click("preset/filter_apply");
  CHECK_FALSE(p.rig.has("preset/filter_popover"));
  CHECK(p.shows("factory/drum_kit"));
  CHECK_FALSE(p.shows("factory/flute"));
  p.rig.click("preset/filter");
  p.rig.click("preset/filter_clear");
  p.rig.tap(ImGuiKey_Escape);
  CHECK_FALSE(p.shows("factory/flute"));
  p.rig.click("preset/filter");
  p.rig.click("preset/filter_clear");
  p.rig.click("preset/filter_apply");
  CHECK(p.shows("factory/flute"));
}

TEST_CASE("delete asks first and moves the file to the Trash") {
  const fs::path folder = fresh_folder("delete");
  write_file(folder / "mine.json", named_patch("Mine"));
  PresetRig p(folder);
  p.open_bay();
  p.click("file/mine.json");
  const std::string saved = p.rig.saved();
  p.rig.click("preset/info/delete");
  p.rig.settle();
  REQUIRE(p.rig.app().file_question_open());
  p.rig.tap(ImGuiKey_Escape);
  CHECK(p.trashed.empty());
  p.trash_fails = true;
  p.rig.click("preset/info/delete");
  p.rig.settle();
  p.rig.click("file/question/confirm");
  p.scan();
  CHECK(fs::exists(folder / "mine.json"));
  CHECK(p.rig.app().state().alert.visible);
  p.rig.app().dismiss_alert();
  p.trash_fails = false;
  p.rig.settle();
  p.rig.click("preset/info/delete");
  p.rig.settle();
  p.rig.click("file/question/confirm");
  p.scan();
  CHECK(p.trashed == std::vector<fs::path>{folder / "mine.json"});
  CHECK_FALSE(p.shows("file/mine.json"));
  CHECK(p.rig.app().current_file().empty());
  CHECK(p.rig.app().unsaved());
  CHECK(p.rig.saved() == saved);
}

TEST_CASE("CREATE writes the current Patch with its information and asks before it replaces a file") {
  const fs::path folder = fresh_folder("create");
  PresetRig p(folder);
  p.open_bay();
  p.click("factory/bell");
  p.rig.click("inspector/tabs_switcher/seg/1");
  REQUIRE(p.rig.has("preset/create/name"));
  p.rig.click("preset/create/name");
  p.rig.type("Night Bell");
  p.rig.click("preset/create/author");
  p.rig.type("Ana");
  p.rig.click("preset/create/tags");
  p.rig.type("dark, Slow, dark");
  p.rig.click("preset/create/save");
  p.scan();
  REQUIRE(fs::exists(folder / "Night Bell.json"));
  pmo::Patch patch;
  REQUIRE(pmo::load_patch(slurp((folder / "Night Bell.json").string()), pmo::Registry::global(), patch).ok);
  CHECK(patch.name == "Night Bell");
  CHECK(patch.author == "Ana");
  const std::string category = p.rig.v14().presets().library().find("factory/bell")->category;
  REQUIRE(patch.tags.has_value());
  CHECK(patch.tags->size() == 3);
  CHECK(category_of(*patch.tags) == category);
  CHECK((*patch.tags)[2] == "slow");
  CHECK(p.shows("file/Night Bell.json"));
  CHECK(p.rig.v14().presets().selected() == "file/Night Bell.json");
  CHECK_FALSE(p.rig.app().unsaved());
  CHECK(p.rig.app().current_file() == folder / "Night Bell.json");

  p.rig.click("inspector/tabs_switcher/seg/1");
  p.rig.click("preset/create/save");
  p.rig.settle();
  CHECK(p.rig.app().file_question_open());
}

TEST_CASE("without a native panel, Save As goes to the path field of the Preset Bay") {
  const fs::path folder = fresh_folder("typed");
  PresetRig p(folder);
  p.rig.v14().set_file_panel({});
  p.rig.settle();
  p.rig.chord(ImGuiMod_Ctrl, ImGuiKey_S);
  CHECK(p.rig.app().bay() == chrome::Bay::Preset);
  p.scan();
  p.rig.type("typed.json");
  p.rig.click("file/save");
  p.scan();
  CHECK(fs::exists(folder / "typed.json"));
}

TEST_CASE("undo steps back over a loaded preset") {
  PresetRig p(fresh_folder("undo"));
  const std::string before = p.rig.saved();
  p.open_bay();
  p.click("factory/bell");
  CHECK(p.rig.saved() != before);
  p.rig.chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(p.rig.saved() == before);
  CHECK(p.rig.app().factory_preset().empty());
}

TEST_CASE("everything fits at the smallest window and in every scale") {
  const fs::path folder = fresh_folder("small");
  write_file(folder / "long.json", named_patch(std::string(200, 'W')));
  for (const int scale : {75, 100, 150, 200}) {
    CAPTURE(scale);
    PresetRig p(folder, 800, 500);
    set_scale(p.rig, scale);
    p.open_bay();
    const Rect stage = p.rig.rect("preset");
    const std::vector<std::string> names{"preset/search", "preset/filter", "file/path",
                                         "file/open",     "file/save",     "file/save_as"};
    for (size_t i = 0; i < names.size(); ++i) {
      CAPTURE(names[i]);
      CHECK(p.rig.rect(names[i]).w() > 20.0f);
      if (scale <= 150) CHECK(inside(p.rig.rect(names[i]), stage));
      for (size_t j = i + 1; j < names.size(); ++j) CHECK_FALSE(overlaps(p.rig.rect(names[i]), p.rig.rect(names[j])));
    }
  }
}

TEST_CASE("the Preset Bay closes an open editor, so nothing lies over the presets") {
  PresetRig p(fresh_folder("editor"));
  REQUIRE(p.rig.load_text(factory_text("bell")));
  p.rig.select_module(id_of(p.rig, "modal"));
  p.rig.tap(ImGuiKey_I);
  p.rig.settle();
  REQUIRE(p.rig.has("modetable/tab/list"));
  p.rig.click("topbar/bay/seg/2");
  p.scan();
  CHECK_FALSE(p.rig.has("modetable/tab/list"));
  p.shows("factory/flute");
  p.rig.click("preset/card/factory/flute");
  CHECK(p.rig.v14().presets().selected() == "factory/flute");
}

TEST_CASE("a click beside the open Filter box closes it and loads no preset") {
  PresetRig p(fresh_folder("filter_click"));
  p.open_bay();
  p.click("factory/bell");
  p.rig.click("preset/filter");
  REQUIRE(p.rig.has("preset/filter_popover"));
  const Rect box = p.rig.rect("preset/filter_popover");
  std::string beside;
  for (const Preset& preset : p.rig.v14().presets().library().factory()) {
    const std::string card = "preset/card/" + preset.id;
    if (preset.id != "factory/bell" && p.rig.has(card) && p.rig.rect(card).w() > 0.0f && !overlaps(p.rig.rect(card), box) &&
        p.rig.rect(card).y1 < 700.0f) {
      beside = card;
      break;
    }
  }
  REQUIRE_FALSE(beside.empty());
  p.rig.click(beside);
  p.rig.settle();
  CHECK_FALSE(p.rig.has("preset/filter_popover"));
  CHECK(p.rig.v14().presets().selected() == "factory/bell");
  p.rig.click(beside);
  CHECK("preset/card/" + std::string(p.rig.v14().presets().selected()) == beside);
}
