// SPDX-License-Identifier: GPL-3.0-or-later
#include "editor_rig.h"

#include <file_write.h>

#include <filesystem>

using namespace editortest;

namespace {

const std::string kThreeModes = patch_with(
    R"({"id": 1, "type": "modal", "pos": [56, 56], "data": {"format": 1, "name": "Own", "modes": [
        {"ratio": 1, "gain": 1, "t60": 1, "k": 1}, {"ratio": 2, "gain": 0.5, "t60": 1, "k": 2},
        {"ratio": 3, "gain": 0.25, "t60": 1, "k": 3}],
        "table_b": {"format": 1, "modes": [{"ratio": 1, "gain": 1, "t60": 1, "k": 1}, {"ratio": 5, "gain": 0.9, "t60": 1, "k": 2},
        {"ratio": 6, "gain": 0.8, "t60": 1, "k": 3}]}}})");

void type_third_gain(WindowRig& rig, const std::string& text) {
  rig.click("modetable/tab/list");
  rig.click("modetable/gain/2");
  rig.type(text);
}

void quick_click(WindowRig& rig, const std::string& name) {
  const Rect r = rig.rect(name);
  rig.ui().mouse_move(r.cx(), r.cy());
  rig.ui().mouse_button(0, true);
  rig.ui().mouse_button(0, false);
  rig.step();
  rig.settle();
}

void slow_click(WindowRig& rig, const std::string& name) {
  const Rect r = rig.rect(name);
  rig.ui().mouse_move(r.cx(), r.cy());
  rig.step();
  rig.ui().mouse_button(0, true);
  for (int i = 0; i < 4; ++i) rig.step();
  rig.ui().mouse_button(0, false);
  rig.step();
  rig.settle();
}

}

TEST_CASE("Audit: a typed number is stored whatever is clicked next, fast or slow") {
  for (const char* next : {"modetable/tab/tables", "modetable/table_b", "modetable/add_mode", "modetable/close"})
    for (const bool slow : {false, true}) {
      CAPTURE(std::string(next));
      CAPTURE(slow);
      WindowRig rig(1280, 800);
      open_editor(rig, kThreeModes);
      type_third_gain(rig, "0.7");
      slow ? slow_click(rig, next) : quick_click(rig, next);
      CHECK(data_of(rig)["modes"][2]["gain"] == 0.7);
      CHECK(data_of(rig)["table_b"]["modes"][2]["gain"] == 0.8);
    }
}

TEST_CASE("Audit: a typed number stays with its Mode when an earlier Mode is deleted next") {
  for (const bool slow : {false, true}) {
    CAPTURE(slow);
    WindowRig rig(1280, 800);
    open_editor(rig, kThreeModes);
    type_third_gain(rig, "0.7");
    slow ? slow_click(rig, "modetable/delete/0") : quick_click(rig, "modetable/delete/0");
    CHECK(data_of(rig)["modes"][data_of(rig)["modes"].size() - 1]["gain"] == 0.7);
    slow_click(rig, "modetable/delete/0");
    CHECK(data_of(rig)["modes"][data_of(rig)["modes"].size() - 1]["gain"] == 0.7);
  }
}

TEST_CASE("Audit: Tab stores a typed number, Escape drops it, U types") {
  WindowRig rig(1280, 800);
  open_editor(rig, kThreeModes);
  type_third_gain(rig, "0.7");
  rig.tap(ImGuiKey_Tab);
  rig.settle();
  CHECK(data_of(rig)["modes"][2]["gain"] == 0.7);
  type_third_gain(rig, "0.6");
  rig.tap(ImGuiKey_U);
  CHECK(rig.has("modetable/window"));
  rig.tap(ImGuiKey_Escape);
  rig.settle();
  CHECK(data_of(rig)["modes"][2]["gain"] == 0.7);
}

TEST_CASE("Audit: the table already shown records no undo step, even in a Modal without data") {
  WindowRig rig(1280, 800);
  open_editor(rig, patch_with(R"({"id": 1, "type": "modal", "pos": [56, 56]})"));
  rig.history().clear();
  rig.click("modetable/shipped/harmonic");
  CHECK(rig.history().undo_depth() == 0);
}

TEST_CASE("Audit: leaving the Patch Bay closes the editor and frees the Control Bay") {
  WindowRig rig(1280, 800);
  open_editor(rig, kThreeModes);
  rig.app().select_bay(pmo::ui::chrome::Bay::Control);
  rig.settle();
  CHECK_FALSE(rig.has("modetable/window"));
  rig.app().select_bay(pmo::ui::chrome::Bay::Patch);
  rig.settle();
  CHECK_FALSE(rig.has("modetable/window"));
}

TEST_CASE("Audit: only regular files are imported as a Mode Table") {
  const std::string link = std::string(PMO_TEST_TMP_DIR) + "/audit_device.json";
  std::filesystem::remove(link);
  std::filesystem::create_symlink("/dev/null", link);
  WindowRig rig(1280, 800);
  open_editor(rig, kThreeModes);
  const std::string before = rig.saved();
  rig.click("modetable/file_path");
  rig.type(link);
  rig.click("modetable/import");
  CHECK(rig.modetable().message() == "Not a file: " + link);
  CHECK(rig.saved() == before);
}

TEST_CASE("Audit: a row with widgets on both sides never overlaps") {
  WindowRig rig(1280, 800);
  std::vector<Rect> placed;
  rig.h().set_scene([&] {
    const EditorLook look{&rig.h().theme(), &rig.h().fonts()};
    EditorDraw right_then_left(look, {10.0f, 10.0f, 110.0f, 200.0f}), two_right(look, {10.0f, 10.0f, 110.0f, 200.0f});
    placed = {right_then_left.place_right(70.0f), right_then_left.place(60.0f), two_right.place_right(70.0f),
              two_right.place_right(60.0f)};
  });
  rig.step();
  const auto apart = [](const Rect& a, const Rect& b) { return a.y1 <= b.y0 || b.y1 <= a.y0 || a.x1 <= b.x0 || b.x1 <= a.x0; };
  CHECK(apart(placed[0], placed[1]));
  CHECK(apart(placed[2], placed[3]));
  CHECK(placed[3].x0 >= 10.0f);
}

TEST_CASE("Audit: a file is read only up to its limit, and never when it is not a regular file") {
  const std::string path = std::string(PMO_TEST_TMP_DIR) + "/audit_limit.txt";
  std::string text, error;
  REQUIRE(pmo::ui::write_file_atomic(path, "12345", error));
  CHECK(pmo::ui::read_file_capped(path, 5, text, error) == pmo::ui::ReadStatus::Read);
  CHECK(text == "12345");
  CHECK(pmo::ui::read_file_capped(path, 4, text, error) == pmo::ui::ReadStatus::TooLarge);
  CHECK(pmo::ui::read_file_capped("/dev/zero", 4, text, error) == pmo::ui::ReadStatus::Failed);
  CHECK(error == "Not a file: /dev/zero");
  CHECK(pmo::ui::read_file_capped(PMO_TEST_TMP_DIR, 4, text, error) == pmo::ui::ReadStatus::Failed);
  CHECK(pmo::ui::read_file_capped(path + ".none", 4, text, error) == pmo::ui::ReadStatus::Failed);
  CHECK(error == "Cannot open " + path + ".none");
}
