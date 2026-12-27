// SPDX-License-Identifier: GPL-3.0-or-later
#include "rig.h"

#include <imgui_internal.h>
#include <patchbay/placement.h>
#include <tad/shortcut.h>

#include <algorithm>
#include <cstdint>
#include <fstream>

using namespace t18test;
namespace fs = std::filesystem;

namespace {

struct EditorRig {
  fs::path folder;
  FakePanel fake;
  std::unique_ptr<WindowRig> rig;

  explicit EditorRig(const std::string& name) : folder(fresh_dir(name) / "Patches") {
    AppSettings settings;
    settings.storage_path = folder.string();
    REQUIRE(save_user_settings(settings));
    rig = std::make_unique<WindowRig>(1280, 800);
    rig->v14().set_file_panel(fake.panel());
  }
  ~EditorRig() { save_user_settings(AppSettings{}); }

  WindowRig* operator->() { return rig.get(); }

  void open(const char* patch, const char* type) {
    REQUIRE(rig->load_text(slurp(std::string(PMO_GALLERY_DIR) + "/" + patch + "/patch.json")));
    rig->select_module(id_of(*rig, type));
    rig->move(300.0f, 60.0f);
    rig->tap(ImGuiKey_I);
    rig->settle();
  }

  void click(const char* name) {
    rig->click(name);
    rig->settle();
  }

  void answer(std::optional<fs::path> path) {
    fake.answer(std::move(path));
    rig->settle();
  }
};

void write_wav(const fs::path& path) {
  constexpr uint32_t frames = 2048;
  std::string data = "RIFF";
  const auto put = [&](uint32_t v, int bytes) {
    for (int i = 0; i < bytes; ++i) data.push_back(char((v >> (8 * i)) & 255u));
  };
  put(36 + frames * 2, 4);
  data += "WAVEfmt ";
  put(16, 4);
  put(1, 2);
  put(1, 2);
  put(48000, 4);
  put(96000, 4);
  put(2, 2);
  put(16, 2);
  data += "data";
  put(frames * 2, 4);
  for (uint32_t i = 0; i < frames; ++i) put(uint32_t(int32_t(i * 32) - 32768) & 0xffffu, 2);
  std::ofstream(path, std::ios::binary) << data;
}

void check_copies_clear(WindowRig& rig, const std::set<uint32_t>& copies) {
  const std::vector<CanvasBox> boxes = layout_canvas_boxes(rig.ed().patch(), pmo::Registry::global());
  for (const CanvasBox& copy : boxes) {
    if (!copies.contains(copy.module)) continue;
    for (const CanvasBox& other : boxes) {
      if (copies.contains(other.module)) continue;
      CAPTURE(copy.title);
      CAPTURE(other.title);
      CHECK_FALSE(overlaps(copy.world, other.world));
    }
  }
}

}

TEST_CASE("T18 Mode Table files are chosen in the native panels") {
  EditorRig f("modetable_files");
  f.open("bell", "modal");
  CHECK_FALSE(f->has("modetable/file_path"));

  f.click("modetable/export");
  REQUIRE(f.fake.asked.size() == 1);
  CHECK(f.fake.asked[0].purpose == FilePurpose::SaveModeTable);
  CHECK(f.fake.asked[0].folder == f.folder);
  CHECK(f.fake.asked[0].name == "Bell.json");
  f.click("modetable/import");
  CHECK(f.fake.asked.size() == 1);
  const fs::path file = f.folder / "Bell.json";
  f.answer(file);
  REQUIRE(fs::exists(file));
  CHECK(slurp(file.string()).find("\"modes\"") != std::string::npos);

  const std::string original = f->saved();
  f.click("modetable/formula/bar");
  REQUIRE(f->saved() != original);
  const std::string changed = f->saved();
  f.click("modetable/import");
  REQUIRE(f.fake.asked.size() == 2);
  CHECK(f.fake.asked[1].purpose == FilePurpose::OpenModeTable);
  f.answer(std::nullopt);
  CHECK(f->saved() == changed);
  f.click("modetable/import");
  f.answer(file);
  CHECK(f->saved() == original);

  std::ofstream(f.folder / "broken.json") << "{";
  f.click("modetable/import");
  f.answer(f.folder / "broken.json");
  CHECK(f->has("modetable/message"));
  CHECK(f->saved() == original);
}

TEST_CASE("T18 a file chosen after the editor closed or moved to another table changes nothing") {
  EditorRig f("late_editor");
  f.open("bell", "modal");
  f.click("modetable/export");
  REQUIRE(f.fake.asked.size() == 1);
  fs::create_directories(f.folder);
  f.answer(f.folder / "bell.json");
  f.click("modetable/formula/bar");
  const std::string before = f->saved();
  f.click("modetable/import");
  f.click("modetable/table_b");
  f.answer(f.folder / "bell.json");
  CHECK(f->saved() == before);
  f.click("modetable/import");
  f.click("modetable/close");
  f.answer(f.folder / "bell.json");
  CHECK(f->saved() == before);
}

TEST_CASE("T18 a Wavetable file is chosen in the native panel") {
  EditorRig f("wavetable_files");
  f.open("wavetable", "wavetable");
  CHECK_FALSE(f->has("wavetable/import_path"));
  const std::string before = f->saved();
  f.click("wavetable/import");
  REQUIRE(f.fake.asked.size() == 1);
  CHECK(f.fake.asked[0].purpose == FilePurpose::OpenWavetable);
  CHECK(f.fake.asked[0].folder == f.folder);
  f.answer(std::nullopt);
  CHECK(f->saved() == before);
  fs::create_directories(f.folder);
  write_wav(f.folder / "ramp.wav");
  f.click("wavetable/import");
  f.answer(f.folder / "ramp.wav");
  CHECK(f->saved() != before);
  CHECK_FALSE(f->has("wavetable/message"));
  std::ofstream(f.folder / "bad.wav") << "nothing";
  const std::string imported = f->saved();
  f.click("wavetable/import");
  f.answer(f.folder / "bad.wav");
  CHECK(f->has("wavetable/message"));
  CHECK(f->saved() == imported);
}

TEST_CASE("T18 a duplicate or a paste never lands on another Module") {
  for (const auto& e : fs::directory_iterator(PMO_GALLERY_DIR)) {
    if (!fs::exists(e.path() / "patch.json")) continue;
    CAPTURE(e.path().filename().string());
    WindowRig rig(1280, 800, 1.0f, ThemeMode::Light, "#C93B2B", 60, false);
    REQUIRE(rig.load_text(slurp((e.path() / "patch.json").string())));
    std::vector<uint32_t> ids;
    for (const pmo::PatchModule& m : rig.ed().patch().modules) ids.push_back(m.id);
    for (const uint32_t id : ids) {
      rig.bay().set_selected_modules({id});
      const CloneResult one = rig.commands().duplicate_selected();
      REQUIRE(one.clones.size() == 1);
      check_copies_clear(rig, {one.clones.begin(), one.clones.end()});
    }
    rig.bay().set_selected_modules({ids.begin(), ids.end()});
    REQUIRE(rig.commands().copy_selected());
    for (int i = 0; i < 3; ++i) {
      const CloneResult all = rig.commands().paste();
      REQUIRE(all.clones.size() == ids.size());
      check_copies_clear(rig, {all.clones.begin(), all.clones.end()});
      const pmo::PatchModule* first = rig.ed().find_module(all.originals[0]);
      const pmo::PatchModule* second = rig.ed().find_module(all.originals[1]);
      const pmo::PatchModule* first_copy = rig.ed().find_module(all.clones[0]);
      const pmo::PatchModule* second_copy = rig.ed().find_module(all.clones[1]);
      CHECK(second_copy->pos[0] - first_copy->pos[0] == doctest::Approx(second->pos[0] - first->pos[0]));
      CHECK(second_copy->pos[1] - first_copy->pos[1] == doctest::Approx(second->pos[1] - first->pos[1]));
    }
  }
}

TEST_CASE("T18 a copy is on screen after duplicate and after paste") {
  WindowRig rig(1280, 800);
  load_synth(rig);
  rig.select_module(id_of(rig, "analog_osc"));
  for (int i = 0; i < 6; ++i) {
    rig.move(300.0f, 60.0f);
    rig.press(ImGuiMod_Shift);
    rig.tap(ImGuiKey_D);
    rig.release(ImGuiMod_Shift);
    rig.settle();
    const uint32_t copy = *rig.bay().selected_modules().begin();
    const Rect shown = rig.rect(box(copy));
    CHECK(shown.x0 >= rig.bay().uncovered_area().x0);
    CHECK(shown.y0 >= rig.bay().uncovered_area().y0);
    CHECK(shown.x0 < rig.bay().uncovered_area().x1);
    CHECK(shown.y0 < rig.bay().uncovered_area().y1);
  }
}

TEST_CASE("T18 a Module left of and above the origin is copied and joined where it is") {
  for (const float at : {-900.0f, -4000.0f}) {
    CAPTURE(at);
    WindowRig rig(1280, 800);
    const uint32_t first = rig.ed().add_module("vca", double(at), double(at));
    REQUIRE(first != 0);
    rig.bay().set_view({-at + 200.0f, -at + 60.0f, 1.0f});
    rig.settle();
    const Rect area = uncovered(rig);
    const auto lands_in_view = [&](uint32_t id) {
      const Rect shown = rig.bay().box_rect_screen(id);
      CHECK(shown.x0 >= area.x0);
      CHECK(shown.y0 >= area.y0);
      CHECK(shown.x1 <= area.x1 + 0.5f);
      CHECK(shown.y1 <= area.y1 + 0.5f);
      const pmo::PatchModule* m = rig.ed().find_module(id);
      CHECK(std::hypot(m->pos[0] - double(at), m->pos[1] - double(at)) < 700.0);
    };
    const CanvasView before = rig.bay().view();
    rig.bay().set_selected_modules({first});
    const CloneResult copy = rig.commands().duplicate_selected();
    REQUIRE(copy.clones.size() == 1);
    rig.settle();
    lands_in_view(copy.clones[0]);
    rig.bay().set_selected_modules({first});
    REQUIRE(rig.commands().copy_selected());
    const CloneResult pasted = rig.commands().paste();
    REQUIRE(pasted.clones.size() == 1);
    rig.settle();
    lands_in_view(pasted.clones[0]);
    rig.click(area.x0 + 180.0f, area.y1 - 260.0f);
    rig.tap(ImGuiKey_Tab);
    rig.type("vca");
    rig.tap(ImGuiKey_Enter);
    REQUIRE(rig.ed().patch().modules.size() == 4);
    lands_in_view(rig.ed().patch().modules.back().id);
    CHECK(rig.bay().view().pan_x == before.pan_x);
    CHECK(rig.bay().view().pan_y == before.pan_y);
  }
}

TEST_CASE("T18 every Mode Table number is drawn whole inside its cell and edited at full precision") {
  for (const auto& [w, h] : {std::pair{900, 600}, std::pair{1280, 800}})
    for (const int scale : {75, 100, 200}) {
      CAPTURE(w);
      CAPTURE(scale);
      WindowRig rig(w, h, 1.0f, ThemeMode::Light, "#C93B2B", 60, false);
      set_scale(rig, scale);
      REQUIRE(rig.load_text(slurp(std::string(PMO_GALLERY_DIR) + "/bell/patch.json")));
      rig.select_module(id_of(rig, "modal"));
      rig.move(300.0f, 60.0f);
      rig.tap(ImGuiKey_I);
      rig.settle();
      rig.click("modetable/tab/list");
      for (const char* column : {"ratio", "gain", "t60", "k"}) {
        const std::string cell = std::string("modetable/") + column + "/0";
        CAPTURE(cell);
        REQUIRE(rig.has(cell + "/text"));
        CHECK(inside(rig.rect(cell + "/text"), rig.rect(cell)));
        CHECK(rig.rect(cell + "/text").w() > 1.0f);
      }
    }
  WindowRig rig(1280, 800);
  REQUIRE(rig.load_text(slurp(std::string(PMO_GALLERY_DIR) + "/bell/patch.json")));
  rig.select_module(id_of(rig, "modal"));
  rig.move(300.0f, 60.0f);
  rig.tap(ImGuiKey_I);
  rig.settle();
  rig.click("modetable/tab/list");
  const std::string before = rig.saved();
  rig.click("modetable/gain/1");
  rig.tap(ImGuiKey_End);
  rig.type("0");
  rig.tap(ImGuiKey_Enter);
  rig.settle();
  CHECK(rig.saved() == before);
}

TEST_CASE("T18 an open editor never covers the top bar, also when it wraps or the scale changes") {
  for (const auto& [patch, type, window] :
       {std::tuple{"bell", "modal", "Mode Table"}, std::tuple{"wavetable", "wavetable", "Wavetable"}})
    for (const bool grow_while_open : {false, true}) {
      CAPTURE(patch);
      CAPTURE(grow_while_open);
      WindowRig rig(900, 600);
      if (!grow_while_open) set_scale(rig, 200);
      REQUIRE(rig.load_text(slurp(std::string(PMO_GALLERY_DIR) + "/" + patch + "/patch.json")));
      rig.select_module(id_of(rig, type));
      rig.move(300.0f, 60.0f);
      rig.tap(ImGuiKey_I);
      rig.settle();
      if (grow_while_open) set_scale(rig, 200);
      const ImGuiWindow* editor = ImGui::FindWindowByName(window);
      REQUIRE(editor != nullptr);
      CHECK(editor->Pos.y >= rig.rect("topbar/bay/seg/0").y1);
      CHECK(editor->Pos.y + editor->Size.y <= 600.0f);
      CHECK(editor->Size.y >= 300.0f);
    }
}

TEST_CASE("T18 Mac shortcuts are split into the key symbols and the key") {
  const auto redo = shortcut_parts("SHIFT+CMD+Z", true);
  REQUIRE(redo.size() == 3);
  CHECK(redo[0].symbol == KeySymbol::Shift);
  CHECK(redo[1].symbol == KeySymbol::Command);
  CHECK(redo[2].text == "Z");
  const auto duplicate = shortcut_parts("SHIFT+D / OPTION+DRAG", true);
  REQUIRE(duplicate.size() == 4);
  CHECK(duplicate[0].symbol == KeySymbol::Shift);
  CHECK(duplicate[1].text == "D / ");
  CHECK(duplicate[2].symbol == KeySymbol::Option);
  CHECK(duplicate[3].text == "DRAG");
  CHECK(shortcut_parts("DELETE / X", true).size() == 1);
  CHECK(shortcut_parts("CTRL+Z", true)[0].symbol == KeySymbol::Control);
  CHECK(shortcut_parts("CTRL+Z", false)[0].text == "CTRL+Z");
}
