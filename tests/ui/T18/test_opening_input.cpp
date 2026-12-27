// SPDX-License-Identifier: GPL-3.0-or-later
#include "rig.h"

#include <settings/app_settings.h>
#include <tad/dialogs.h>
#include <tad/popups.h>

#include <fstream>

using namespace t18test;
namespace fs = std::filesystem;

namespace {

enum class Kind { Question, Folder, AddModule, Menu };

constexpr Rect kView{0.0f, 0.0f, 900.0f, 600.0f};

class PopupRig {
 public:
  explicit PopupRig(Kind kind) : h(900, 600), kind_(kind) {
    items_ = {{"FIRST", "", false, false, [this] { ++answers; }}, {"SECOND", "", false, false, [this] { ++answers; }}};
    modules_ = {{"one", "One", "Group", ""}, {"two", "Two", "Group", ""}};
    h.set_scene([this] {
      if (opener != ImGuiKey_None && !opened && ImGui::IsKeyPressed(opener, false)) open();
      draw();
    });
    h.settle();
  }

  void open() {
    opened = true;
    switch (kind_) {
      case Kind::Question: open_dialog(dialog_); break;
      case Kind::Folder: open_folder_dialog(folder_, "/tmp"); break;
      case Kind::AddModule: open_add_module_modal(add_, 200.0f, 100.0f); break;
      case Kind::Menu: open_context_menu(menu_, 200.0f, 100.0f); break;
    }
  }

  bool is_open() const { return dialog_.open || folder_.open || add_.open || menu_.open; }

  void hold(int frames) {
    for (int i = 0; i < frames; ++i) h.step();
  }

  t17test::Harness h;
  ImGuiKey opener = ImGuiKey_None;
  bool opened = false;
  int answers = 0;

 private:
  void draw() {
    switch (kind_) {
      case Kind::Question: {
        DialogSpec spec;
        spec.title = "QUESTION";
        spec.message = "Keep it?";
        spec.confirm_label = "SAVE";
        spec.cancel_label = "CANCEL";
        spec.discard_label = "DROP";
        answers += draw_dialog("dialog", dialog_, spec, h.theme(), h.fonts(), kView) != DialogResult::None ? 1 : 0;
        break;
      }
      case Kind::Folder:
        answers += draw_folder_dialog("dialog", folder_, h.theme(), h.fonts(), kView).result != DialogResult::None;
        break;
      case Kind::AddModule:
        answers += draw_add_module_modal("dialog", add_, modules_, h.theme(), h.fonts(), kView).empty() ? 0 : 1;
        break;
      case Kind::Menu: draw_context_menu("dialog", menu_, items_, h.theme(), h.fonts(), kView); break;
    }
  }

  Kind kind_;
  DialogState dialog_;
  FolderDialogState folder_;
  AddModuleModalState add_;
  ContextMenuState menu_;
  std::vector<MenuItem> items_;
  std::vector<AddModuleItem> modules_;
};

struct FileRig {
  fs::path folder;
  FakePanel fake;
  std::unique_ptr<WindowRig> rig;
  std::string mine;
  std::string work;

  FileRig(const std::string& name, bool with_panel) : folder(fresh_dir(name) / "Patches") {
    AppSettings settings;
    settings.storage_path = folder.string();
    REQUIRE(save_user_settings(settings));
    rig = std::make_unique<WindowRig>(1280, 800);
    load_synth(*rig);
    rig->v14().set_file_panel(fake.panel());
    rig->app().select_bay(chrome::Bay::Preset);
    rig->settle();
    rig->click("file/save");
    rig->settle();
    fake.answer(folder / "mine.json");
    rig->settle();
    mine = slurp((folder / "mine.json").string());
    pmo::Patch other = rig->ed().patch();
    other.name = "OTHER";
    std::ofstream(folder / "other.json", std::ios::binary) << pmo::save_patch(other);
    rig->ed().set_param(id_of(*rig, "analog_osc"), "pulse_width", 0.31);
    rig->settle();
    REQUIRE(rig->app().unsaved());
    work = rig->saved();
    if (!with_panel) rig->v14().set_file_panel({});
    rig->click("file/path");
    rig->type("other.json");
  }

  bool opened_and_undone() {
    const bool opened = !rig->has("file/question") && rig->ed().patch().name == "OTHER" && !rig->app().unsaved();
    rig->chord(ImGuiMod_Ctrl, ImGuiKey_Z);
    return opened && rig->saved() == work && rig->app().unsaved() &&
           rig->app().current_file() == folder / "mine.json" && slurp((folder / "mine.json").string()) == mine;
  }
};

}

TEST_CASE("T18 the key that opens a dialog, a list or a menu never answers it, however long it is held") {
  for (const Kind kind : {Kind::Question, Kind::Folder, Kind::AddModule, Kind::Menu})
    for (const ImGuiKey key :
         {ImGuiKey_Enter, ImGuiKey_KeypadEnter, ImGuiKey_Space, ImGuiKey_Escape, ImGuiKey_Tab}) {
      CAPTURE(int(kind));
      const std::string name = ImGui::GetCurrentContext() != nullptr ? ImGui::GetKeyName(key) : "key";
      CAPTURE(name);
      PopupRig rig(kind);
      rig.opener = key;
      rig.h.press(key);
      REQUIRE(rig.opened);
      rig.hold(120);
      CHECK(rig.is_open());
      CHECK(rig.answers == 0);
      rig.h.release(key);
      rig.h.settle();
      CHECK(rig.is_open());
      CHECK(rig.answers == 0);
      rig.h.tap(ImGuiKey_Escape);
      CHECK_FALSE(rig.is_open());
    }
}

TEST_CASE("T18 a new press after the opening one answers") {
  for (const Kind kind : {Kind::Question, Kind::AddModule, Kind::Menu}) {
    CAPTURE(int(kind));
    PopupRig rig(kind);
    rig.opener = ImGuiKey_Enter;
    rig.h.tap(ImGuiKey_Enter);
    REQUIRE(rig.is_open());
    rig.h.tap(ImGuiKey_Enter);
    CHECK(rig.answers == 1);
    CHECK((kind == Kind::AddModule || !rig.is_open()));
  }
}

TEST_CASE("T18 the second click of a double click does not close what the first one opened") {
  for (const Kind kind : {Kind::Question, Kind::Folder, Kind::AddModule, Kind::Menu}) {
    CAPTURE(int(kind));
    PopupRig rig(kind);
    rig.h.ui().mouse_move(20.0f, 580.0f);
    rig.h.step();
    const auto press = [&](bool down) {
      rig.h.ui().mouse_button(0, down);
      rig.h.step();
    };
    press(true);
    press(false);
    rig.open();
    press(true);
    press(false);
    CHECK(rig.is_open());
    CHECK(rig.answers == 0);
    rig.hold(60);
    press(true);
    press(false);
    CHECK_FALSE(rig.is_open());
  }
}

TEST_CASE("T18 Enter in the path field opens once, however long it is held, and undo brings the work back") {
  for (const ImGuiKey key : {ImGuiKey_Enter, ImGuiKey_KeypadEnter}) {
    CAPTURE(int(key));
    FileRig f(key == ImGuiKey_Enter ? "enter_question" : "keypad_question", true);
    f.rig->press(key);
    for (int i = 0; i < 120; ++i) f.rig->step();
    f.rig->release(key);
    f.rig->settle();
    CHECK(f.opened_and_undone());
    CHECK(f.rig->app().unsaved());
    CHECK(slurp((f.folder / "mine.json").string()) == f.mine);
  }
}

TEST_CASE("T18 a double click on Open keeps the unsaved work one undo away") {
  FileRig f("double_open", false);
  const Rect open = f.rig->rect("file/open");
  f.rig->ui().mouse_move(open.cx(), open.cy());
  f.rig->step();
  for (const bool down : {true, false, true, false}) {
    f.rig->ui().mouse_button(0, down);
    f.rig->step();
  }
  f.rig->settle();
  CHECK(f.opened_and_undone());
}

TEST_CASE("T18 a list opened by a key stays open while the key is held") {
  for (const ImGuiKey key : {ImGuiKey_Enter, ImGuiKey_Space}) {
    CAPTURE(int(key));
    t17test::Harness h(900, 600);
    DropdownState state;
    int selected = 1;
    h.set_scene([&] {
      draw_dropdown("list", {100.0f, 100.0f, 260.0f, 124.0f}, {"A", "B", "C"}, &selected, state, h.theme(), h.fonts(),
                    kView);
    });
    h.settle();
    h.tap(ImGuiKey_Tab);
    h.press(key);
    REQUIRE(state.open);
    for (int i = 0; i < 120; ++i) h.step();
    CHECK(state.open);
    CHECK_FALSE(state.activated);
    h.release(key);
    h.settle();
    CHECK(state.open);
    h.tap(ImGuiKey_DownArrow);
    h.tap(ImGuiKey_Enter);
    CHECK(selected == 2);
  }
}

TEST_CASE("T18 Enter on Add Module in the canvas menu opens the list and adds nothing") {
  WindowRig rig(1280, 800);
  rig.right_click(200.0f, 700.0f);
  rig.settle();
  REQUIRE(rig.bay().context_menu_open());
  rig.press(ImGuiKey_Enter);
  for (int i = 0; i < 120; ++i) rig.step();
  CHECK(rig.bay().add_module_modal_open());
  CHECK(rig.ed().patch().modules.empty());
  rig.release(ImGuiKey_Enter);
  rig.settle();
  rig.type("reverb");
  rig.tap(ImGuiKey_Enter);
  REQUIRE(rig.ed().patch().modules.size() == 1);
  CHECK(rig.ed().patch().modules.front().type == "reverb");
}
