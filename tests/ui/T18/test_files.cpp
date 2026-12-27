// SPDX-License-Identifier: GPL-3.0-or-later
#include "rig.h"

#include <file_read.h>
#include <file_state.h>
#include <settings/app_settings.h>

#include <cstdlib>
#include <fstream>
#include <utility>

using namespace t18test;
namespace fs = std::filesystem;

namespace {

struct FileRig {
  fs::path folder;
  FakePanel fake;
  std::unique_ptr<WindowRig> rig;

  explicit FileRig(const std::string& name, bool with_panel = true, HostMode host = HostMode::Plugin) : folder(fresh_dir(name) / "Patches") {
    AppSettings settings;
    settings.storage_path = folder.string();
    REQUIRE(save_user_settings(settings));
    rig = std::make_unique<WindowRig>(1280, 800, 1.0f, ThemeMode::Light, "#C93B2B", 60, true, nullptr, host);
    if (with_panel) rig->v14().set_file_panel(fake.panel());
  }

  WindowRig& operator*() { return *rig; }
  WindowRig* operator->() { return rig.get(); }

  void click_file(const char* name) {
    if (std::string_view(name).starts_with("file/question"))
      rig->click(name);
    else
      rig->click_file(name);
    rig->settle();
  }

  void answer(std::optional<fs::path> path) {
    fake.answer(std::move(path));
    rig->settle();
  }

  fs::path write(const std::string& name, const std::string& patch_name) {
    fs::create_directories(folder);
    pmo::Patch p = rig->ed().patch();
    p.name = patch_name;
    std::ofstream(folder / name, std::ios::binary) << pmo::save_patch(p);
    return folder / name;
  }
};

}

TEST_CASE("T18 Save asks for a place the first time, starts in the Patch folder and then writes to that file") {
  FileRig f("save_first");
  load_synth(*f);
  f.click_file("file/save");
  REQUIRE(f.fake.asked.size() == 1);
  CHECK(f.fake.asked[0].purpose == FilePurpose::SavePatch);
  CHECK(f.fake.asked[0].folder == f.folder);
  CHECK(f.fake.asked[0].name == "NEW SYNTHESIZER.json");
  CHECK(fs::is_directory(f.folder));
  f.answer(f.folder / "mine.json");
  CHECK(slurp((f.folder / "mine.json").string()) == f->saved());
  CHECK(f->app().file_path() == "mine.json");
  CHECK_FALSE(f->app().unsaved());
  f->ed().set_param(id_of(*f, "analog_osc"), "pulse_width", 0.31);
  f->settle();
  CHECK(f->app().unsaved());
  f.click_file("file/save");
  CHECK(f.fake.asked.size() == 1);
  CHECK(slurp((f.folder / "mine.json").string()) == f->saved());
}

TEST_CASE("T18 Save As always asks and moves on to the new file") {
  FileRig f("save_as");
  load_synth(*f);
  f.click_file("file/save");
  f.answer(f.folder / "one.json");
  const std::string one = f->saved();
  f->ed().set_param(id_of(*f, "analog_osc"), "pulse_width", 0.31);
  f->settle();
  f.click_file("file/save_as");
  REQUIRE(f.fake.asked.size() == 2);
  CHECK(f.fake.asked[1].folder == f.folder);
  CHECK(f.fake.asked[1].name == "one.json");
  f.answer(f.folder / "two.json");
  CHECK(slurp((f.folder / "one.json").string()) == one);
  CHECK(slurp((f.folder / "two.json").string()) == f->saved());
  CHECK(f->app().current_file() == f.folder / "two.json");
}

TEST_CASE("T18 a cancelled panel changes nothing") {
  FileRig f("cancel");
  load_synth(*f);
  const std::string start = f->saved();
  f.click_file("file/save");
  f.answer(std::nullopt);
  f.click_file("file/open");
  CHECK(f.fake.asked.back().purpose == FilePurpose::OpenPatch);
  CHECK(f.fake.asked.back().folder == f.folder);
  f.answer(std::nullopt);
  CHECK(f->saved() == start);
  CHECK(f->app().current_file().empty());
  CHECK_FALSE(f->app().file_busy());
}

TEST_CASE("T18 opening another Patch asks nothing, writes nothing, and one undo brings the unsaved work back") {
  for (const bool saved_before : {false, true}) {
    CAPTURE(saved_before);
    FileRig f("unsaved");
    load_synth(*f);
    const fs::path other = f.write("other.json", "OTHER");
    const std::string other_text = slurp(other.string());
    if (saved_before) {
      f.click_file("file/save");
      f.answer(f.folder / "work.json");
      f->ed().set_param(id_of(*f, "analog_osc"), "pulse_width", 0.31);
      f->settle();
    }
    const std::string on_disk = slurp((f.folder / "work.json").string());
    const std::string work = f->saved();
    REQUIRE(f->app().unsaved());
    f.click_file("file/open");
    f.answer(other);
    CHECK_FALSE(f->has("file/question"));
    CHECK(f->ed().patch().name == "OTHER");
    CHECK_FALSE(f->app().unsaved());
    f->chord(ImGuiMod_Ctrl, ImGuiKey_Z);
    CHECK(f->saved() == work);
    CHECK(f->app().unsaved());
    CHECK(f->app().current_file() == (saved_before ? f.folder / "work.json" : fs::path()));
    CHECK(slurp((f.folder / "work.json").string()) == on_disk);
    CHECK(slurp(other.string()) == other_text);
    f->chord(ImGuiMod_Ctrl, ImGuiKey_Y);
    CHECK(f->app().current_file() == other);
    CHECK_FALSE(f->app().unsaved());
  }
}

TEST_CASE("T18 a saved Patch opens another one without a question and shows it whole") {
  FileRig f("clean_open");
  load_synth(*f);
  const fs::path other = f.write("other.json", "OTHER");
  f.click_file("file/save");
  f.answer(f.folder / "mine.json");
  f->bay().set_view({5000.0f, 5000.0f, 1.0f});
  f.click_file("file/open");
  f.answer(other);
  CHECK_FALSE(f->has("file/question"));
  CHECK(f->ed().patch().name == "OTHER");
  for (const CanvasBox& b : f->bay().boxes()) CHECK(inside(f->bay().box_rect_screen(b.module), uncovered(*f)));
}

TEST_CASE("T18 Save never writes an earlier or a new Patch over the opened file") {
  FileRig f("identity");
  load_synth(*f);
  f.click_file("file/save");
  f.answer(f.folder / "mine.json");
  const fs::path other = f.write("other.json", "OTHER");
  const std::string other_text = slurp(other.string());
  f.click_file("file/open");
  f.answer(other);
  REQUIRE(f->ed().patch().name == "OTHER");
  REQUIRE(f->commands().undo());
  f->settle();
  const size_t asked = f.fake.asked.size();
  CHECK(f->app().current_file() == f.folder / "mine.json");
  f.click_file("file/save");
  CHECK(f.fake.asked.size() == asked);
  CHECK(slurp((f.folder / "mine.json").string()) == f->saved());
  CHECK(slurp(other.string()) == other_text);

  f.click_file("file/open");
  f.answer(other);
  f->bay().select_all();
  REQUIRE(f->commands().delete_selected());
  f->settle();
  f->click("patchbay/starter/effect");
  f->settle();
  f.click_file("file/save");
  CHECK(slurp(other.string()) == other_text);
}

TEST_CASE("T18 a Patch that the host loads is not saved over the opened file") {
  FileRig f("host");
  load_synth(*f);
  f.click_file("file/save");
  f.answer(f.folder / "mine.json");
  const std::string mine = slurp((f.folder / "mine.json").string());
  pmo::Patch host = f->ed().patch();
  host.modules.pop_back();
  host.cables.clear();
  f->ed().replace_patch_silently(host);
  f->settle();
  f.click_file("file/save");
  CHECK(f.fake.asked.size() == 2);
  CHECK(slurp((f.folder / "mine.json").string()) == mine);
}

TEST_CASE("T18 a file panel's answer waits for the next tick") {
  FileRig f("later");
  load_synth(*f);
  f.click_file("file/save");
  f.fake.answer(f.folder / "mine.json");
  CHECK_FALSE(fs::exists(f.folder / "mine.json"));
  f->settle();
  CHECK(fs::exists(f.folder / "mine.json"));
}

TEST_CASE("T18 a host Patch with other Parameter values is not saved over the opened file") {
  FileRig f("host_values");
  load_synth(*f);
  f.click_file("file/save");
  f.answer(f.folder / "mine.json");
  const std::string mine = slurp((f.folder / "mine.json").string());
  const pmo::Patch same = f->ed().patch();
  f->ed().replace_patch_from_host(same);
  f->settle();
  CHECK(f->app().current_file() == f.folder / "mine.json");
  f->ed().set_param(id_of(*f, "analog_osc"), "pulse_width", 0.31);
  const pmo::Patch host = f->ed().patch();
  f->ed().replace_patch_silently(same, pmo::ui::PatchOrigin::Editing);
  f->settle();
  f->ed().replace_patch_from_host(host);
  f->settle();
  CHECK(f->app().unsaved());
  f.click_file("file/save");
  CHECK(f.fake.asked.size() == 2);
  CHECK(slurp((f.folder / "mine.json").string()) == mine);
}

TEST_CASE("T18 Control+S, Control+Shift+S and Control+O do what the buttons do, Command does so only in the standalone") {
  struct Case {
    HostMode host;
    bool mac;
    bool command;
    bool works;
  };
  for (const Case c : {Case{HostMode::Plugin, false, false, true}, Case{HostMode::Plugin, true, false, true},
                       Case{HostMode::Plugin, false, true, false}, Case{HostMode::Plugin, true, true, false},
                       Case{HostMode::Standalone, false, false, true}, Case{HostMode::Standalone, true, false, true},
                       Case{HostMode::Standalone, false, true, true}, Case{HostMode::Standalone, true, true, true}}) {
    CAPTURE(int(c.host));
    CAPTURE(c.mac);
    CAPTURE(c.command);
    FileRig f("keys", true, c.host);
    load_synth(*f);
    ImGui::GetIO().ConfigMacOSXBehaviors = c.mac;
    const ImGuiKey mod = c.command ? ImGuiMod_Super : ImGuiMod_Ctrl;
    const std::string before = f->saved();
    f->chord(mod, ImGuiKey_S);
    if (!c.works) {
      f->chord(mod, ImGuiKey_O);
      f->chord(mod, ImGuiKey_Z);
      f->chord(mod, ImGuiKey_A);
      CHECK(f.fake.asked.empty());
      CHECK(f->saved() == before);
      CHECK(f->bay().selected_modules().empty());
      continue;
    }
    REQUIRE(f.fake.asked.size() == 1);
    CHECK(f.fake.asked[0].purpose == FilePurpose::SavePatch);
    f.answer(f.folder / "mine.json");
    f->press(ImGuiMod_Shift);
    f->chord(mod, ImGuiKey_S);
    f->release(ImGuiMod_Shift);
    REQUIRE(f.fake.asked.size() == 2);
    CHECK(f.fake.asked[1].purpose == FilePurpose::SavePatch);
    f.answer(std::nullopt);
    f->chord(mod, ImGuiKey_O);
    REQUIRE(f.fake.asked.size() == 3);
    CHECK(f.fake.asked[2].purpose == FilePurpose::OpenPatch);
    f->chord(mod, ImGuiKey_O);
    CHECK(f.fake.asked.size() == 3);
    f.answer(std::nullopt);
  }
}

TEST_CASE("T18 the digits switch bays only without Control or Command") {
  WindowRig rig(1280, 800);
  for (const ImGuiKey mod : {ImGuiMod_Ctrl, ImGuiMod_Super})
    for (const ImGuiKey digit : {ImGuiKey_1, ImGuiKey_3}) {
      rig.chord(mod, digit);
      CHECK(rig.app().bay() == chrome::Bay::Patch);
    }
  rig.tap(ImGuiKey_1);
  CHECK(rig.app().bay() == chrome::Bay::Control);
}

TEST_CASE("T18 P and N open and close the Inspector, B and D bypass") {
  WindowRig rig(1280, 800);
  load_synth(rig);
  const uint32_t filter = id_of(rig, "vca");
  rig.select_module(filter);
  bool open = rig.app().inspector_open();
  for (const ImGuiKey key : {ImGuiKey_P, ImGuiKey_N}) {
    rig.tap(key);
    CHECK(rig.app().inspector_open() == !open);
    open = !open;
  }
  bool bypassed = false;
  for (const ImGuiKey key : {ImGuiKey_B, ImGuiKey_D}) {
    rig.tap(key);
    bypassed = !bypassed;
    CHECK(rig.ed().find_module(filter)->bypass.value_or(false) == bypassed);
  }
}

TEST_CASE("T18 a typed name goes to the Patch folder and asks before it replaces a file") {
  FileRig f("typed", false);
  load_synth(*f);
  fs::remove("typed.json");
  f->app().set_file_path("typed.json");
  f.click_file("file/save");
  const fs::path target = f.folder / "typed.json";
  REQUIRE(fs::exists(target));
  CHECK_FALSE(fs::exists("typed.json"));
  const fs::path other = f.write("other.json", "OTHER");
  const std::string other_text = slurp(other.string());
  f->app().set_file_path("other.json");
  f.click_file("file/save");
  REQUIRE(f->has("file/question"));
  f.click_file("file/question/cancel");
  CHECK(slurp(other.string()) == other_text);
  f->app().set_file_path("other.json");
  f.click_file("file/save");
  f.click_file("file/question/confirm");
  CHECK(slurp(other.string()) == f->saved());
}

TEST_CASE("T18 Enter in the path field opens the typed Patch") {
  FileRig f("enter");
  f.write("other.json", "OTHER");
  f->app().select_bay(chrome::Bay::Preset);
  f->settle();
  f->click("file/path");
  f->type("other.json");
  f->tap(ImGuiKey_Enter);
  CHECK(f->ed().patch().name == "OTHER");
}

TEST_CASE("T18 the PATH setting is chosen in the panel, stored and used by the next Save") {
  FileRig f("setting");
  load_synth(*f);
  const fs::path chosen = f.folder.parent_path() / "Elsewhere";
  fs::create_directories(chosen);
  f->click("inspector/tabs_switcher/seg/2");
  f->settle();
  for (int i = 0; i < 20 && f->rect("settings/app/folder_button").y1 > 780.0f; ++i) f->wheel(1100.0f, 500.0f, -3.0f);
  f->click("settings/app/folder_button");
  f->settle();
  REQUIRE(f.fake.asked.size() == 1);
  CHECK(f.fake.asked[0].purpose == FilePurpose::ChooseFolder);
  CHECK(f.fake.asked[0].folder == f.folder);
  f.answer(chosen);
  CHECK(expand_home(load_user_settings().settings.storage_path) == chosen);
  f.click_file("file/save");
  REQUIRE(f.fake.asked.size() == 2);
  CHECK(f.fake.asked[1].folder == chosen);
}

TEST_CASE("T18 an answer that comes after the window has gone is ignored") {
  FakePanel fake;
  {
    WindowRig rig(1280, 800);
    rig.v14().set_file_panel(fake.panel());
    load_synth(rig);
    rig.click_file("file/save");
    REQUIRE(fake.pending.has_value());
  }
  fake.answer(fresh_dir("late") / "late.json");
  CHECK_FALSE(fs::exists(fs::path(PMO_TEST_TMP_DIR) / "t18" / "late" / "late.json"));
}

TEST_CASE("T18 home shorthand expands and shortens") {
  const char* home = std::getenv("HOME");
  REQUIRE(home != nullptr);
  CHECK(expand_home("~/Documents/PM Orchestra") == fs::path(home) / "Documents/PM Orchestra");
  CHECK(expand_home("~") == fs::path(home));
  CHECK(expand_home("/a/b") == fs::path("/a/b"));
  CHECK(expand_home("~other/x") == fs::path("~other/x"));
  CHECK(shorten_home(fs::path(home) / "x/y.json") == "~/x/y.json");
  CHECK(shorten_home("/a/b") == "/a/b");
}

TEST_CASE("T18 NEW stands first, gives an empty unnamed Patch, asks nothing, writes nothing, and one undo brings all back") {
  for (const int saved_before : {0, 1, 2}) {
    CAPTURE(saved_before);
    FileRig f("new_patch");
    load_synth(*f);
    const fs::path work = f.folder / "work.json";
    if (saved_before > 0) {
      f.click_file("file/save");
      f.answer(work);
    }
    if (saved_before != 1) f->ed().set_param(id_of(*f, "analog_osc"), "pulse_width", 0.31);
    f->settle();
    const std::string before = f->saved();
    const std::string on_disk = slurp(work.string());
    const std::string path_before = f->app().file_path();
    const bool unsaved_before = f->app().unsaved();
    REQUIRE(unsaved_before == (saved_before != 1));
    const size_t steps = f->history().undo_depth();
    const size_t asked = f.fake.asked.size();
    f->app().select_bay(chrome::Bay::Preset);
    f->settle();
    CHECK(f->rect("file/new").x1 < f->rect("file/open").x0);
    f->click("file/new");
    f->settle();
    CHECK(f.fake.asked.size() == asked);
    CHECK_FALSE(f->has("file/question"));
    CHECK(f->app().bay() == chrome::Bay::Patch);
    CHECK(f->has("patchbay/starter/synth"));
    CHECK(f->saved() == pmo::save_patch(pmo::Patch{}));
    CHECK(f->app().current_file().empty());
    CHECK(f->app().file_path().empty());
    CHECK(f->history().undo_depth() == steps + 1);
    CHECK(slurp(work.string()) == on_disk);
    f->chord(ImGuiMod_Ctrl, ImGuiKey_Z);
    f->settle();
    CHECK(f->saved() == before);
    CHECK(f->app().file_path() == path_before);
    CHECK(f->app().current_file() == (saved_before > 0 ? work : fs::path()));
    CHECK(f->app().unsaved() == unsaved_before);
    CHECK(slurp(work.string()) == on_disk);
  }
}

TEST_CASE("T18 Save after NEW asks for a place and leaves the earlier file alone, locked or not") {
  for (const bool locked : {false, true}) {
    CAPTURE(locked);
    FileRig f(locked ? "new_locked" : "new_save");
    load_synth(*f);
    const fs::path work = f.folder / "work.json";
    f.click_file("file/save");
    f.answer(work);
    if (locked) f->app().set_locked(work, true);
    const std::string on_disk = slurp(work.string());
    f->chord(ImGuiMod_Ctrl, ImGuiKey_N);
    f->settle();
    REQUIRE(f->ed().patch().modules.empty());
    load_synth(*f);
    CHECK(f->app().unsaved());
    f->chord(ImGuiMod_Ctrl, ImGuiKey_S);
    f->settle();
    REQUIRE(f.fake.asked.size() == 2);
    CHECK(f.fake.asked[1].purpose == FilePurpose::SavePatch);
    CHECK(f.fake.asked[1].name.find("work") == std::string::npos);
    CHECK(slurp(work.string()) == on_disk);
    f.answer(f.folder / "second.json");
    CHECK(f->app().current_file() == f.folder / "second.json");
    CHECK(slurp(work.string()) == on_disk);
    if (locked) f->app().set_locked(work, false);
  }
}

TEST_CASE("T18 NEW on an empty unnamed Patch adds no undo step") {
  FileRig f("new_twice");
  f->chord(ImGuiMod_Ctrl, ImGuiKey_N);
  f->settle();
  CHECK_FALSE(f->history().can_undo());
  load_synth(*f);
  const std::string synth = f->saved();
  f->chord(ImGuiMod_Ctrl, ImGuiKey_N);
  f->chord(ImGuiMod_Ctrl, ImGuiKey_N);
  f->settle();
  f->chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  f->settle();
  CHECK(f->saved() == synth);
}

TEST_CASE("T18 the command key with N makes a new Patch, plain N, Shift and typing do not") {
  struct Case {
    HostMode host;
    ImGuiKey mod;
    bool works;
  };
  for (const Case c : {Case{HostMode::Plugin, ImGuiMod_Ctrl, true}, Case{HostMode::Plugin, ImGuiMod_Super, false},
                       Case{HostMode::Standalone, ImGuiMod_Ctrl, true}, Case{HostMode::Standalone, ImGuiMod_Super, true}}) {
    CAPTURE(int(c.host));
    CAPTURE(int(c.mod));
    FileRig f("new_keys", true, c.host);
    load_synth(*f);
    const std::string before = f->saved();
    f->press(ImGuiMod_Shift);
    f->chord(c.mod, ImGuiKey_N);
    f->release(ImGuiMod_Shift);
    CHECK(f->saved() == before);
    const bool open = f->app().inspector_open();
    f->chord(c.mod, ImGuiKey_N);
    f->settle();
    CHECK(f->app().inspector_open() == open);
    CHECK(f->ed().patch().modules.empty() == c.works);
  }
  FileRig f("new_typing");
  load_synth(*f);
  const std::string before = f->saved();
  f->tap(ImGuiKey_N);
  CHECK(f->saved() == before);
  f->app().select_bay(chrome::Bay::Preset);
  f->settle();
  f->click("file/path");
  f->settle();
  f->type("nine");
  f->chord(ImGuiMod_Ctrl, ImGuiKey_N);
  CHECK(f->saved() == before);
  CHECK(f->app().bay() == chrome::Bay::Preset);
}

TEST_CASE("T18 the canvas menu makes a new Patch") {
  FileRig f("new_menu");
  load_synth(*f);
  const Rect stage = uncovered(*f);
  f->ui().right_click(stage.x0 + 6.0f, stage.y1 - 6.0f);
  f->settle();
  std::string item;
  for (const std::string& name : f->h().names())
    if (name.starts_with("patchbay/menu") && name.ends_with("/item/6")) item = name;
  REQUIRE_FALSE(item.empty());
  f->click(item);
  f->settle();
  CHECK(f->ed().patch().modules.empty());
  f->chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(f->ed().patch().modules.size() == 6);
}

TEST_CASE("T18 the file buttons stand whole and apart at every window width and UI Scale") {
  FileRig f("new_widths");
  for (const auto& [w, h] : {std::pair{800, 500}, std::pair{1000, 700}, std::pair{1280, 800}, std::pair{1728, 1080}})
    for (const int scale : {75, 100, 125, 150, 200}) {
      CAPTURE(w);
      CAPTURE(scale);
      WindowRig rig(w, h, 1.0f);
      set_scale(rig, scale);
      rig.app().select_bay(chrome::Bay::Preset);
      rig.settle();
      const std::vector<std::string> names{"file/path", "file/new", "file/open", "file/save", "file/save_as"};
      for (size_t i = 0; i < names.size(); ++i) {
        INFO(names[i]);
        REQUIRE(rig.has(names[i]));
        const Rect r = rig.rect(names[i]);
        CHECK(r.x0 >= 0.0f);
        CHECK(r.x1 <= float(w));
        CHECK(r.w() > 20.0f);
        for (size_t j = i + 1; j < names.size(); ++j) CHECK_FALSE(overlaps(r, rig.rect(names[j])));
        for (const std::string& other : rig.h().names())
          if (other.starts_with("preset/card/factory/") && other.find('/', 20) == std::string::npos)
            CHECK_FALSE(overlaps(r, rig.rect(other)));
      }
    }
}

TEST_CASE("T18 the File menu acts while text is typed, after the typed value has reached the Patch it belongs to") {
  using chrome::FileCommand;
  FileRig f("menu_typing", true, HostMode::Standalone);
  load_synth(*f);
  const uint32_t osc = id_of(*f, "analog_osc");
  f->select_module(osc);
  f->click("inspector/param/pulse_width/control");
  f->tap(ImGuiKey_Enter);
  f->settle();
  f->type("0.31");
  f->step();
  REQUIRE(ImGui::GetIO().WantTextInput);
  const size_t steps = f->history().undo_depth();
  f->app().run(FileCommand::New);
  f->settle();
  CHECK(f->saved() == pmo::save_patch(pmo::Patch{}));
  CHECK_FALSE(f->app().unsaved());
  CHECK_FALSE(ImGui::GetIO().WantTextInput);
  CHECK(f->history().undo_depth() == steps + 2);
  REQUIRE(f->history().undo());
  CHECK(f->ed().find_module(osc)->params.at("pulse_width") == doctest::Approx(0.31));

  f->app().select_bay(chrome::Bay::Preset);
  f->settle();
  for (const FileCommand command : {FileCommand::SaveAs, FileCommand::Open, FileCommand::Save}) {
    CAPTURE(int(command));
    f->click("preset/search");
    f->settle();
    REQUIRE(ImGui::GetIO().WantTextInput);
    const size_t asked = f.fake.asked.size();
    f->app().run(command);
    f->settle();
    REQUIRE(f.fake.asked.size() == asked + 1);
    CHECK(f.fake.asked.back().purpose == (command == FileCommand::Open ? FilePurpose::OpenPatch : FilePurpose::SavePatch));
    f.answer(std::nullopt);
  }
}

TEST_CASE("T18 a File command given while text is typed asks for every frame that it needs") {
  FileRig f("menu_redraw", true, HostMode::Standalone);
  load_synth(*f);
  f->select_module(id_of(*f, "analog_osc"));
  f->click("inspector/param/pulse_width/control");
  f->tap(ImGuiKey_Enter);
  f->type("0.31");
  REQUIRE(ImGui::GetIO().WantTextInput);
  bool redraw = false;
  f->v14().set_on_settings_changed([&] { redraw = true; });
  f->app().run(chrome::FileCommand::New);
  f->step();
  for (int i = 0; i < 5 && std::exchange(redraw, false); ++i) f->step();
  CHECK(f->ed().patch().modules.empty());
}

TEST_CASE("T18 Save from the File menu writes the value that is still being typed") {
  FileRig f("menu_typed_save", true, HostMode::Standalone);
  load_synth(*f);
  const uint32_t osc = id_of(*f, "analog_osc");
  f.click_file("file/save");
  const fs::path file = f.folder / "typed.json";
  f.answer(file);
  f->select_module(osc);
  const auto saved_with = [&](const std::string& text) {
    f->type(text);
    f->step();
    REQUIRE(ImGui::GetIO().WantTextInput);
    f->app().run(chrome::FileCommand::Save);
    f->settle();
    CHECK(slurp(file.string()) == f->saved());
    CHECK_FALSE(f->app().unsaved());
  };
  f->click("inspector/param/pulse_width/control");
  f->tap(ImGuiKey_Enter);
  f->settle();
  saved_with("0.31");
  CHECK(f->ed().find_module(osc)->params.at("pulse_width") == doctest::Approx(0.31));
  f->click(box(osc) + "/param/pulse_width/value");
  f->settle();
  saved_with("0.42");
  CHECK(f->ed().find_module(osc)->params.at("pulse_width") == doctest::Approx(0.42));
  f->click("inspector/layout_spacing/value");
  f->settle();
  saved_with("70");
  CHECK(f->v14().settings().layout_spacing == 70);
  f->click("inspector/tabs_switcher/seg/1");
  f->settle();
  f->click("inspector/patch_settings/seed/val");
  f->settle();
  saved_with("77");
  CHECK(f->ed().patch().settings.seed == 77);
}

namespace {

void open_editor(WindowRig& rig, uint32_t id) {
  rig.select_module(id);
  rig.tap(ImGuiKey_I);
  rig.settle();
}

uint32_t add_and_edit(WindowRig& rig, const char* type) {
  const uint32_t id = rig.ed().add_module(type, 200.0, 200.0);
  rig.settle();
  open_editor(rig, id);
  return id;
}

void type_formula(WindowRig& rig, const std::string& formula) {
  rig.click("expr/input");
  rig.chord(ImGuiMod_Ctrl, ImGuiKey_A);
  rig.tap(ImGuiKey_Backspace);
  rig.type(formula);
  rig.settle();
}

}

TEST_CASE("T18 Control+S and Control+O act on the value that is still being typed") {
  FileRig f("keys_typing");
  load_synth(*f);
  const uint32_t osc = id_of(*f, "analog_osc");
  f.click_file("file/save");
  const fs::path file = f.folder / "typed.json";
  f.answer(file);
  f->select_module(osc);
  f->click("inspector/param/pulse_width/control");
  f->tap(ImGuiKey_Enter);
  f->settle();
  f->type("0.31");
  REQUIRE(ImGui::GetIO().WantTextInput);
  f->chord(ImGuiMod_Ctrl, ImGuiKey_S);
  f->settle();
  CHECK(f->ed().find_module(osc)->params.at("pulse_width") == doctest::Approx(0.31));
  CHECK(slurp(file.string()) == f->saved());
  CHECK_FALSE(f->app().unsaved());

  f->click("inspector/param/pulse_width/control");
  f->tap(ImGuiKey_Enter);
  f->settle();
  f->type("0.42");
  const size_t asked = f.fake.asked.size();
  f->chord(ImGuiMod_Ctrl, ImGuiKey_O);
  f->settle();
  REQUIRE(f.fake.asked.size() == asked + 1);
  CHECK(f->ed().find_module(osc)->params.at("pulse_width") == doctest::Approx(0.42));
  f.answer(std::nullopt);
}

TEST_CASE("T18 no key acts on the Patch behind an open list, dialog or alert") {
  FileRig f("keys_behind", true, HostMode::Standalone);
  load_synth(*f);
  const uint32_t vca = id_of(*f, "vca");
  const auto check_nothing_acts = [&](const char* open) {
    CAPTURE(open);
    const std::string before = f->saved();
    const bool inspector = f->app().inspector_open();
    const chrome::Bay bay = f->app().bay();
    const size_t asked = f.fake.asked.size();
    for (const ImGuiKey key : {ImGuiKey_P, ImGuiKey_N, ImGuiKey_RightBracket, ImGuiKey_X, ImGuiKey_Delete,
                               ImGuiKey_Backspace, ImGuiKey_B, ImGuiKey_D, ImGuiKey_1, ImGuiKey_3}) {
      CAPTURE(int(key));
      f->tap(key);
      CHECK(f->saved() == before);
      CHECK(f->app().inspector_open() == inspector);
      CHECK(f->app().bay() == bay);
    }
    for (const ImGuiKey key : {ImGuiKey_S, ImGuiKey_O, ImGuiKey_N}) {
      f->chord(ImGuiMod_Ctrl, key);
      f->settle();
      CHECK(f.fake.asked.size() == asked);
      CHECK(f->saved() == before);
    }
  };
  f->select_module(vca);
  f->app().show_alert(chrome::AlertKind::Warning, "A warning");
  f->settle();
  check_nothing_acts("alert");
  f->app().dismiss_alert();
  f->settle();
  f->click("inspector/tabs_switcher/seg/2");
  f->settle();
  f->click("settings/app/ui_scale");
  REQUIRE(f->has("settings/app/ui_scale/option/4"));
  check_nothing_acts("UI Scale list");
  f->tap(ImGuiKey_Escape);
  f->settle();
  REQUIRE_FALSE(f->has("settings/app/ui_scale/option/4"));
  const std::string before = f->saved();
  f->tap(ImGuiKey_B);
  CHECK(f->saved() != before);
}

TEST_CASE("T18 the brackets that change a Sequencer step leave the Inspector as it is") {
  WindowRig rig(1280, 800);
  add_and_edit(rig, "sequencer");
  const bool open = rig.app().inspector_open();
  rig.tap(ImGuiKey_RightBracket);
  CHECK(rig.app().inspector_open() == open);
  rig.tap(ImGuiKey_LeftBracket);
  CHECK(rig.app().inspector_open() == open);
}

TEST_CASE("T18 a formula that is not applied keeps the Patch unsaved, survives Save, and leaves with Undo") {
  FileRig f("draft");
  const uint32_t id = add_and_edit(*f, "expression");
  type_formula(*f, "a*2");
  f->click("expr/apply");
  f->settle();
  f.click_file("file/save");
  f.answer(f.folder / "formula.json");
  REQUIRE_FALSE(f->app().unsaved());
  open_editor(*f, id);
  type_formula(*f, "a*3");
  CHECK(f->app().unsaved());
  f->app().save_file();
  f->settle();
  CHECK(f->has("expr/draft"));
  CHECK(f->app().unsaved());
  CHECK(f->ed().data_of(id)->at("expr") == "a*2");
  const Rect header = f->rect("expr/header");
  f->click(header.x0 + 5.0f, header.cy());
  REQUIRE_FALSE(ImGui::GetIO().WantTextInput);
  CHECK(f->has("expr/draft"));
  REQUIRE(f->history().undo());
  f->settle();
  CHECK_FALSE(f->has("expr/draft"));
}

TEST_CASE("T18 the panel for the Patch folder keeps the window busy until it is answered") {
  FileRig f("folder_busy");
  REQUIRE_FALSE(f->app().file_busy());
  f->click("inspector/tabs_switcher/seg/2");
  f->settle();
  for (int i = 0; i < 20 && f->rect("settings/app/folder_button").y1 > 780.0f; ++i) f->wheel(1100.0f, 500.0f, -3.0f);
  f->click("settings/app/folder_button");
  f->settle();
  REQUIRE(f.fake.asked.size() == 1);
  CHECK(f->app().file_busy());
  f->chord(ImGuiMod_Ctrl, ImGuiKey_O);
  CHECK(f.fake.asked.size() == 1);
  f.answer(std::nullopt);
  CHECK_FALSE(f->app().file_busy());
}

TEST_CASE("T18 a file question lies over an open editor, and the editor takes no input behind it") {
  FileRig f("question_over_editor", false);
  load_synth(*f);
  f.write("taken.json", "Taken");
  const uint32_t id = add_and_edit(*f, "expression");
  type_formula(*f, "a*2");
  f->click("expr/apply");
  f->settle();
  const Rect input = f->rect("expr/input");
  f->app().set_file_path("taken.json");
  f->app().run(chrome::FileCommand::Save);
  f->settle();
  REQUIRE(f->app().file_question_open());
  REQUIRE(f->has("expr/input"));
  f->type("9");
  CHECK_FALSE(f->has("expr/draft"));
  const Rect cancel = f->rect("file/question/cancel");
  f->click(cancel.cx(), cancel.cy());
  f->settle();
  CHECK_FALSE(f->app().file_question_open());

  f->app().run(chrome::FileCommand::Save);
  f->settle();
  REQUIRE(f->app().file_question_open());
  f->click(input.x0 + 4.0f, input.cy());
  CHECK_FALSE(ImGui::GetIO().WantTextInput);
  CHECK(f->ed().data_of(id)->at("expr") == "a*2");
  CHECK_FALSE(f->has("expr/draft"));
}

TEST_CASE("T18 a file that is too large is not read when the window looks for changes on disk") {
  const fs::path file = fresh_dir("too_large") / "large.json";
  const std::string text(size_t(80) << 20, ' ');
  std::ofstream(file, std::ios::binary) << text;
  REQUIRE_FALSE(read_patch_file(file).ok());
  FileState state;
  state.path = file;
  state.content = content_mark(text);
  state.saved_text = "saved";
  state.compare_with_disk();
  CHECK(state.path == file);
  CHECK(state.saved_text.empty());
}

TEST_CASE("T18 frames without an edit write the Patch as text at most once") {
  WindowRig rig(1280, 800);
  load_synth(rig);
  const std::string* text = &rig.ed().saved_json();
  const char* at = text->data();
  for (int i = 0; i < 10; ++i) rig.step();
  CHECK(rig.ed().saved_json().data() == at);
  CHECK(rig.ed().saved_json() == pmo::save_patch(rig.ed().patch()));
  rig.ed().set_param(id_of(rig, "vca"), "gain", 0.123);
  CHECK(rig.ed().saved_json() == pmo::save_patch(rig.ed().patch()));
}

TEST_CASE("T18 a list left open in a closed window blocks no key in the next window") {
  for (int i = 0; i < 4; ++i) {
    WindowRig rig(1280, 800);
    const bool open = rig.app().inspector_open();
    rig.tap(ImGuiKey_P);
    CHECK(rig.app().inspector_open() == !open);
    if (open) rig.tap(ImGuiKey_P);
    rig.click("inspector/tabs_switcher/seg/2");
    rig.settle();
    rig.click("settings/app/ui_scale");
    for (int frame = 0; frame < 50; ++frame) rig.step();
    CHECK(any_popup_open());
  }
}

TEST_CASE("T18 a load promises that Undo brings changes back only for changes that Undo can bring back") {
  FileRig f("draft_promise");
  const uint32_t id = add_and_edit(*f, "expression");
  type_formula(*f, "a*2");
  f->click("expr/apply");
  f->settle();
  f.click_file("file/save");
  f.answer(f.folder / "formula.json");
  open_editor(*f, id);
  type_formula(*f, "a*3");
  REQUIRE(f->app().unsaved());
  f->app().run(chrome::FileCommand::New);
  f->settle();
  CHECK(f->ed().patch().modules.empty());
  CHECK(f->app().state().toast.find("UNDO BRINGS") == std::string::npos);
  add_and_edit(*f, "expression");
  f->app().run(chrome::FileCommand::New);
  f->settle();
  CHECK(f->app().state().toast.find("UNDO BRINGS") != std::string::npos);
}

TEST_CASE("T18 P and N open and close the Inspector while the mouse holds an empty place") {
  WindowRig rig(1280, 800);
  rig.tap(ImGuiKey_1);
  rig.settle();
  REQUIRE(rig.has("controlbay/deck/pitch_bend/bar"));
  const Rect bar = rig.rect("controlbay/deck/pitch_bend/bar");
  rig.move(bar.cx(), bar.cy());
  rig.step();
  ImGui::GetIO().AddMouseButtonEvent(0, true);
  rig.step();
  rig.step();
  bool open = rig.app().inspector_open();
  for (const ImGuiKey key : {ImGuiKey_P, ImGuiKey_N}) {
    rig.tap(key);
    CHECK(rig.app().inspector_open() == !open);
    open = !open;
  }
  ImGui::GetIO().AddMouseButtonEvent(0, false);
  rig.step();
}
