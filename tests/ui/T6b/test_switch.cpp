// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <modetable/mode_table_editor.h>
#include <wavetable/wavetable.h>
#include <wavetable/wavetable_picker.h>

#include "harness.h"

using namespace pmo::ui;
using pmo::Json;
using pmo::ModuleInfo;
using pmo::PatchModule;
using t6btest::Harness;
using t6btest::WindowRig;
using t6btest::fixture_path;
using t6btest::slurp;

namespace {

class EditorRig {
 public:
  EditorRig()
      : h_(900, 600),
        ed_(pmo::Registry::global()),
        history_(ed_),
        bay_(ed_, h_.theme(), h_.fonts()),
        commands_(ed_, history_, &bay_),
        modetable_(ed_),
        wavetable_(ed_) {
    pmo::ensure_builtin_modules();
    bay_.set_history(&history_);
    bay_.set_commands(&commands_);
    modetable_.set_history(&history_);
    wavetable_.set_history(&history_);
    modetable_.set_look({&h_.theme(), &h_.fonts()});
    wavetable_.set_look({&h_.theme(), &h_.fonts()});
    bay_.set_on_open_editor([this](uint32_t id) { open_editor(id); });
    h_.set_root_scene([this] {
      ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
      ImGui::SetNextWindowSize(ImVec2(900.0f, 600.0f));
      ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
      ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
      if (ImGui::Begin("##editor_bay", nullptr,
                       ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                           ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoBringToFrontOnFocus |
                           ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse))
        bay_.draw("patchbay", Rect{0.0f, 0.0f, 900.0f, 600.0f});
      ImGui::End();
      ImGui::PopStyleVar(2);
      modetable_.draw("Mode Table");
      wavetable_.draw("Wavetable");
    });
    const std::string text = slurp(fixture_path("commands.json"));
    REQUIRE(ed_.load(text).ok);
    bay_.set_view({0.0f, 0.0f, 1.0f});
    h_.settle();
  }

  void open_editor(uint32_t id) {
    const ModuleInfo* info = ed_.info_of(id);
    if (info == nullptr) return;
    const std::string_view type = info->type;
    if (type == "modal") modetable_.open(id, 0);
    else if (type == "wavetable") wavetable_.open(id);
  }

  Harness& h() { return h_; }
  PatchEditor& ed() { return ed_; }
  PatchHistory& history() { return history_; }
  PatchBay& bay() { return bay_; }
  ModeTableEditor& modetable() { return modetable_; }
  WavetablePicker& wavetable() { return wavetable_; }

 private:
  Harness h_;
  PatchEditor ed_;
  PatchHistory history_;
  PatchBay bay_;
  PatchCommands commands_;
  ModeTableEditor modetable_;
  WavetablePicker wavetable_;
};

}

TEST_CASE("T6b switch-over: the new Patch Bay opens the Mode Table editor and Wavetable picker") {
  EditorRig rig;
  REQUIRE(rig.h().has("patchbay/box/8/header/editor"));
  rig.h().click("patchbay/box/8/header/editor");
  rig.h().settle();
  CHECK(rig.modetable().is_open());
  CHECK(rig.modetable().module() == 8);
  CHECK(rig.h().has("modetable/close"));
  CHECK(rig.h().has("modetable/table_b"));
  rig.h().click("modetable/table_b");
  rig.h().settle();
  rig.h().click("modetable/close");
  rig.h().settle();
  CHECK_FALSE(rig.modetable().is_open());

  REQUIRE(rig.h().has("patchbay/box/9/header/editor"));
  rig.h().click("patchbay/box/9/header/editor");
  rig.h().settle();
  CHECK(rig.wavetable().is_open());
  CHECK(rig.wavetable().module() == 9);
  CHECK(rig.h().has("wavetable/close"));
  REQUIRE(!pmo::wavetable::factory_tables().empty());
  const std::string pick = pmo::wavetable::factory_tables().front().name;
  REQUIRE(rig.h().has("wavetable/item/" + pick));
  const Json before = rig.ed().patch().modules.at(8).data.value_or(Json());
  rig.history().clear();
  rig.h().click("wavetable/item/" + pick);
  rig.h().settle();
  const auto it = std::find_if(rig.ed().patch().modules.begin(), rig.ed().patch().modules.end(),
                               [](const PatchModule& m) { return m.id == 9; });
  REQUIRE(it != rig.ed().patch().modules.end());
  REQUIRE(it->data.has_value());
  CHECK(it->data->at("factory") == pick);
  CHECK(rig.history().undo_depth() == 1);
  REQUIRE(rig.history().undo());
  CHECK(rig.history().last_label() == "SELECT WAVETABLE");
  const auto restored = std::find_if(rig.ed().patch().modules.begin(), rig.ed().patch().modules.end(),
                                     [](const PatchModule& m) { return m.id == 9; });
  REQUIRE(restored != rig.ed().patch().modules.end());
  CHECK(restored->data.value_or(Json()) == before);
  (void)before;
}

TEST_CASE("T6b switch-over: Inspector Open Editor and the I shortcut route through the same editor opening") {
  WindowRig rig(900, 600);
  REQUIRE(rig.load_fixture("commands.json"));
  rig.h().settle();
  rig.select_module(8);
  rig.inspector().state().selected_param.clear();
  rig.inspector().state().open_editor_module = 0;
  rig.h().settle();
  REQUIRE(rig.h().has("inspector/open_editor"));
  rig.h().click("inspector/open_editor");
  rig.h().settle();
  CHECK(rig.editor_open());
  CHECK(rig.editor_module() == 8);
  CHECK(!rig.editor_opens().empty());
  if (!rig.editor_opens().empty()) CHECK(rig.editor_opens().back() == 8);
  rig.h().tap(ImGuiKey_U);
  CHECK_FALSE(rig.editor_open());
  rig.h().tap(ImGuiKey_I);
  CHECK(rig.editor_open());
  CHECK(rig.editor_module() == 8);
  rig.h().tap(ImGuiKey_U);
  rig.h().tap(ImGuiKey_Escape);
  CHECK_FALSE(rig.editor_open());
}
