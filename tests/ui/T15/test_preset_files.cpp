// SPDX-License-Identifier: GPL-3.0-or-later
#include "preset_rig.h"

#include <file_write.h>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>

using namespace t15test;

namespace {

void empty_the_path_field(PresetRig& p) {
  p.rig.click("file/path");
  p.rig.chord(ImGuiMod_Ctrl, ImGuiKey_A);
  p.rig.tap(ImGuiKey_Backspace);
  p.rig.settle();
}

bool make_deep_folders(const fs::path& base, const std::string& name, int depth) {
  int at = ::open(base.c_str(), O_RDONLY | O_DIRECTORY);
  for (int i = 0; i < depth && at >= 0; ++i) {
    const bool made = ::mkdirat(at, name.c_str(), 0755) == 0;
    const int next = made ? ::openat(at, name.c_str(), O_RDONLY | O_DIRECTORY) : -1;
    ::close(at);
    at = next;
  }
  if (at < 0) return false;
  ::close(at);
  return true;
}

void remove_deep_folders(const fs::path& base, const std::string& name, int depth) {
  for (int level = depth; level > 0; --level) {
    int at = ::open(base.c_str(), O_RDONLY | O_DIRECTORY);
    for (int i = 1; i < level && at >= 0; ++i) {
      const int next = ::openat(at, name.c_str(), O_RDONLY | O_DIRECTORY);
      ::close(at);
      at = next;
    }
    if (at < 0) return;
    ::unlinkat(at, name.c_str(), AT_REMOVEDIR);
    ::close(at);
  }
}

}

TEST_CASE("Save with an emptied path field asks for a place and leaves the opened file alone") {
  const fs::path folder = fresh_folder("emptied");
  write_file(folder / "mine.json", named_patch("Mine"));
  PresetRig p(folder);
  p.open_bay();
  p.click("file/mine.json");
  const std::string text = slurp((folder / "mine.json").string());
  p.rig.ed().add_module("filter", 0.0f, 0.0f);
  p.rig.settle();
  empty_the_path_field(p);
  REQUIRE(p.rig.app().file_path().empty());
  p.rig.click("file/save");
  CHECK(slurp((folder / "mine.json").string()) == text);
  REQUIRE(p.panel.asked.size() == 1);
  CHECK(p.panel.asked[0].purpose == FilePurpose::SavePatch);
  p.panel.answer(folder / "other.json");
  p.scan();
  CHECK(slurp((folder / "mine.json").string()) == text);
  CHECK(slurp((folder / "other.json").string()) == p.rig.saved());
}

TEST_CASE("when the file window does not open, Open and Save As use the path field") {
  const fs::path folder = fresh_folder("panel_fails");
  write_file(folder / "mine.json", named_patch("Mine"));
  PresetRig p(folder);
  int asked = 0;
  p.rig.v14().set_file_panel([&](const FileRequest&, FileAnswer) {
    ++asked;
    return false;
  });
  p.open_bay();
  p.rig.click("file/save_as");
  CHECK(asked == 1);
  CHECK(p.rig.app().state().toast_remaining > 0.0f);
  CHECK(p.rig.app().state().toast.find("FILE PATH") != std::string::npos);
  CHECK_FALSE(p.rig.app().file_busy());
  p.rig.app().clear_toast();
  p.rig.settle();
  p.rig.click("file/open");
  CHECK(asked == 2);
  CHECK(p.rig.app().state().toast.find("FILE PATH") != std::string::npos);
  p.rig.settle();
  p.rig.type("mine.json");
  p.rig.click("file/open");
  CHECK(p.name() == "Mine");
}

TEST_CASE("Open refuses a folder and a file that is too large, and says why") {
  const fs::path folder = fresh_folder("refused");
  fs::create_directories(folder / "folder.json");
  write_file(folder / "huge.json", named_patch("Huge"));
  fs::resize_file(folder / "huge.json", 65u * 1024u * 1024u);
  PresetRig p(folder);
  p.open_bay();
  const std::string before = p.rig.saved();
  const auto refuses = [&](const char* name, const char* reason) {
    CAPTURE(name);
    p.rig.app().request_load(folder / name);
    CHECK(p.rig.app().state().alert.visible);
    CHECK(p.rig.app().state().toast.find(reason) != std::string::npos);
    CHECK(p.rig.saved() == before);
    p.rig.app().dismiss_alert();
    p.rig.settle();
  };
  refuses("folder.json", "not a file");
  refuses("huge.json", "too large");
  refuses("missing.json", "Cannot open");
}

TEST_CASE("CREATE that cannot write leaves the Patch, its file and undo as they were") {
  const fs::path folder = fresh_folder("create_fails");
  PresetRig p(folder);
  p.open_bay();
  p.click("factory/bell");
  const std::string before = p.rig.saved();
  const size_t steps = p.rig.v14().history().undo_depth();
  p.rig.click("inspector/tabs_switcher/seg/1");
  p.rig.click("preset/create/name");
  p.rig.chord(ImGuiMod_Ctrl, ImGuiKey_A);
  p.rig.type(std::string(300, 'n'));
  p.rig.click("preset/create/author");
  p.rig.type("Ana");
  p.rig.click("preset/create/save");
  p.rig.settle();
  CHECK(p.rig.app().state().alert.visible);
  CHECK(p.rig.saved() == before);
  CHECK(p.rig.v14().history().undo_depth() == steps);
  CHECK(p.rig.app().factory_preset() == "factory/bell");
  CHECK_FALSE(p.rig.app().unsaved());
}

TEST_CASE("CREATE is one undo step") {
  const fs::path folder = fresh_folder("create_undo");
  PresetRig p(folder);
  p.open_bay();
  p.click("factory/bell");
  const std::string before = p.rig.saved();
  const size_t steps = p.rig.v14().history().undo_depth();
  p.rig.click("inspector/tabs_switcher/seg/1");
  p.rig.click("preset/create/author");
  p.rig.type("Ana");
  p.rig.click("preset/create/save");
  p.scan();
  CHECK(p.rig.ed().patch().author == "Ana");
  CHECK(p.rig.v14().history().undo_depth() == steps + 1);
  CHECK(p.rig.v14().history().undo());
  CHECK(p.rig.saved() == before);
}

TEST_CASE("a preset locked while the delete question is open stays") {
  const fs::path folder = fresh_folder("locked_late");
  write_file(folder / "mine.json", named_patch("Mine"));
  PresetRig p(folder);
  p.open_bay();
  p.click("file/mine.json");
  p.rig.click("preset/info/delete");
  p.rig.settle();
  REQUIRE(p.rig.app().file_question_open());
  std::string error;
  REQUIRE(lock_file(folder / "mine.json", true, error));
  p.rig.click("file/question/confirm");
  p.rig.settle();
  CHECK(p.trashed.empty());
  CHECK(fs::exists(folder / "mine.json"));
  CHECK(p.rig.app().state().alert.visible);
  REQUIRE(lock_file(folder / "mine.json", false, error));
}

TEST_CASE("loading what is already there from elsewhere is an undo step that brings the file back") {
  const fs::path folder = fresh_folder("same_text");
  PresetRig p(folder);
  p.rig.click("patchbay/starter/synth");
  p.rig.settle();
  p.open_bay();
  p.rig.click("file/save_as");
  p.panel.answer(folder / "one.json");
  p.scan();
  REQUIRE(p.rig.app().current_file() == folder / "one.json");
  fs::copy_file(folder / "one.json", folder / "two.json");
  const std::string text = p.rig.saved();
  const auto back_to_one = [&] {
    CHECK(p.rig.v14().history().undo());
    p.rig.settle();
    CHECK(p.rig.app().current_file() == folder / "one.json");
    CHECK(p.rig.saved() == text);
  };
  p.rig.commands().load_starter(StarterPatch::Synthesizer);
  p.rig.settle();
  REQUIRE(p.rig.saved() == text);
  CHECK(p.rig.app().current_file().empty());
  back_to_one();
  p.rig.app().request_load(folder / "two.json");
  p.rig.settle();
  CHECK(p.rig.app().current_file() == folder / "two.json");
  back_to_one();
}

TEST_CASE("the Filter box stays in the window at every size and scale") {
  const fs::path folder = fresh_folder("filter_box");
  std::vector<std::string> tags;
  for (int i = 0; i < 40; ++i) tags.push_back("tag" + std::to_string(i));
  write_file(folder / "tags.json", named_patch("Tags", tags));
  for (const auto& [width, height] : {std::pair{800, 500}, {900, 600}, {1280, 800}})
    for (const int scale : {75, 100, 150, 200}) {
      CAPTURE(width);
      CAPTURE(scale);
      PresetRig p(folder, width, height);
      set_scale(p.rig, scale);
      p.open_bay();
      p.rig.click("preset/filter");
      p.rig.settle();
      REQUIRE(p.rig.has("preset/filter_popover"));
      p.rig.click("preset/filter_mode/seg/1");
      p.rig.settle();
      const Rect box = p.rig.rect("preset/filter_popover");
      CHECK(inside(box, {0.0f, 0.0f, float(width), float(height)}));
      CHECK(inside(p.rig.rect("preset/filter_apply"), box));
      CHECK(inside(p.rig.rect("preset/filter_clear"), box));
      p.rig.click("preset/filter_all");
      p.rig.click("preset/filter_apply");
      CHECK_FALSE(p.rig.has("preset/filter_popover"));
    }
}

TEST_CASE("the Filter box keeps its shape in a window too low for it") {
  PresetRig p(fresh_folder("filter_low"), 900, 200);
  p.open_bay();
  p.rig.click("preset/filter");
  set_scale(p.rig, 200);
  REQUIRE(p.rig.has("preset/filter_popover"));
  const Rect box = p.rig.rect("preset/filter_popover");
  const Rect clear = p.rig.rect("preset/filter_clear");
  const Rect apply = p.rig.rect("preset/filter_apply");
  CHECK(apply.y0 >= clear.y1);
  CHECK(inside(apply, box));
}

TEST_CASE("a folder that cannot be read to its end is shown as incomplete") {
  const fs::path base = fresh_folder("deep") / std::string(200, 'a') / std::string(200, 'b');
  write_file(base / "mine.json", named_patch("Mine"));
  const std::string deep(250, 'd');
  const int depth = 3;
  REQUIRE(make_deep_folders(base, deep, depth));
  PresetLibrary library(pmo::Registry::global());
  library.scan(base);
  wait_for(library);
#if defined(__APPLE__)
  CHECK(library.incomplete());
#else
  CHECK_FALSE(library.incomplete());
  CHECK(library.files().size() == 1);
#endif
  remove_deep_folders(base, deep, depth);
  library.scan(base);
  wait_for(library);
  CHECK_FALSE(library.incomplete());
  CHECK(library.files().size() == 1);
  library.scan(base / "not there");
  wait_for(library);
  CHECK_FALSE(library.incomplete());
}

TEST_CASE("the Preset Bay stays quick with 5000 files") {
  const fs::path folder = fresh_folder("many");
  for (int i = 0; i < 5000; ++i)
    write_file(folder / ("p" + std::to_string(i) + ".json"),
               "{\"format\":1,\"name\":\"Preset " + std::to_string(i) + "\",\"author\":\"Ana\",\"tags\":[\"t" +
                   std::to_string(i % 50) + "\",\"slow\"],\"notes\":\"" + std::string(200, 'x') +
                   "\",\"modules\":[{\"id\":1,\"type\":\"audio_out\",\"pos\":[0,0]}],\"cables\":[],\"exposed\":[]}");
  PresetRig p(folder);
  p.rig.tap(ImGuiKey_3);
  for (int i = 0; i < 3000 && p.rig.v14().presets().library().files().size() < 5000; ++i) {
    p.rig.v14().take_file_answers();
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  REQUIRE(p.rig.v14().presets().library().files().size() == 5000);
  p.rig.settle();
  const auto frame_ms = [&] {
    std::vector<double> times;
    for (int i = 0; i < 21; ++i) {
      const auto start = std::chrono::steady_clock::now();
      p.rig.ui().step();
      times.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
    }
    std::ranges::nth_element(times, times.begin() + 10);
    return times[10];
  };
  const double plain = frame_ms();
  p.rig.click("preset/filter");
  p.rig.settle();
  const double filtering = frame_ms();
  p.rig.tap(ImGuiKey_Escape);
  p.rig.click("preset/search");
  p.rig.type("preset 4999");
  CHECK(p.shows("file/p4999.json"));
  CHECK_FALSE(p.shows("file/p4998.json"));
  const double searching = frame_ms();
  std::printf("BENCH preset_bay_5000 plain_ms=%.2f filter_ms=%.2f search_ms=%.2f budget_ms=4.0\n", plain, filtering,
              searching);
  CHECK(plain < 4.0);
  CHECK(filtering < 4.0);
  CHECK(searching < 4.0);
}
