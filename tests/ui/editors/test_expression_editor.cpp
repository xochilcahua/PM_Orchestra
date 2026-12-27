// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <expression/expression.h>
#include <expression/expression_editor.h>
#include <expression/formula.h>
#include <patchbay/history.h>
#include <patchbay/patch_editor.h>
#include <pmo/gui/ui.h>
#include <pmo/registry.h>
#include <tad/theme.h>

#include <array>

#include <cstdint>
#include <exception>
#include <string>

using pmo::Json;

namespace {

pmo::gui::UiConfig cfg() {
  pmo::gui::UiConfig c;
  c.width = 900;
  c.height = 500;
  c.rasterize = false;
  return c;
}

std::string load_error(const std::string& expr) {
  try {
    pmo::expression_block::load_expression_data(Json{{"expr", expr}}, pmo::Setup{48000.0f, 64});
    return {};
  } catch (const std::exception& e) {
    return e.what();
  }
}

struct Rig {
  pmo::gui::Ui ui;
  pmo::ui::PatchEditor ed;
  pmo::ui::PatchHistory history;
  pmo::ui::Theme theme;
  pmo::ui::ExpressionEditor expr;
  uint32_t id = 0;

  Rig() : ui(cfg()), ed(pmo::Registry::global()), history(ed), expr(ed) {
    expr.set_history(&history);
    expr.set_look({&theme, nullptr});
    id = ed.add_module("expression", 100.0, 100.0);
    history.clear();
    ui.set_scene([this] { expr.draw("Expression"); });
    ui.settle();
  }

  void open() {
    expr.open(id);
    ui.settle();
  }

  bool has(const std::string& name) const { return ui.widgets().has(name); }

  void click(const std::string& name) {
    REQUIRE_MESSAGE(has(name), name);
    ui.click(name);
    ui.settle();
  }

  void tap(ImGuiKey key, bool ctrl = false) {
    if (ctrl) ui.key(ImGuiMod_Ctrl, true);
    ui.key(key, true);
    ui.step();
    ui.key(key, false);
    if (ctrl) ui.key(ImGuiMod_Ctrl, false);
    ui.settle();
  }

  void replace_input(const std::string& text) {
    click("expr/input");
    tap(ImGuiKey_A, true);
    tap(ImGuiKey_Backspace);
    if (!text.empty()) {
      ui.type_text(text);
      ui.settle();
    }
  }

  std::string stored_expr() const {
    const Json* d = ed.data_of(id);
    if (d == nullptr || !d->contains("expr")) return "a";
    return d->at("expr").get<std::string>();
  }
};

}

TEST_CASE("expression_editor: opens with all controls and closes cleanly") {
  Rig g;
  g.open();
  CHECK(g.expr.is_open());
  CHECK(g.expr.module() == g.id);
  CHECK(g.expr.message().empty());
  CHECK(g.has("expr/window"));
  CHECK(g.has("expr/close"));
  CHECK(g.has("expr/input"));
  CHECK(g.has("expr/apply"));
  CHECK(g.has("expr/reset"));
  CHECK(g.has("expr/ref/vars"));
  CHECK(g.has("expr/ref/funcs"));
  CHECK(g.has("expr/ref/vars/a"));
  CHECK(g.has("expr/ref/funcs/sin"));
  g.click("expr/close");
  CHECK_FALSE(g.expr.is_open());
}

TEST_CASE("expression_editor: apply by button and keyboard, chips insert tokens, reset restores default") {
  Rig g;
  g.ed.set_data(g.id, Json{{"expr", "a"}, {"keep", 7}});
  g.open();
  g.history.clear();

  g.replace_input("a * sin(b) + c");
  CHECK(g.expr.message().empty());
  g.click("expr/apply");
  CHECK(g.stored_expr() == "a * sin(b) + c");
  CHECK(g.ed.data_of(g.id)->at("keep") == 7);
  CHECK(g.history.undo_depth() == 1);
  REQUIRE(g.history.undo());
  g.ui.settle();
  CHECK(g.history.last_label() == "EDIT EXPRESSION");
  REQUIRE(g.history.redo());
  g.ui.settle();
  CHECK(g.stored_expr() == "a * sin(b) + c");
  CHECK(g.history.undo_depth() == 1);

  g.replace_input("x + y");
  g.tap(ImGuiKey_Enter, true);
  CHECK(g.stored_expr() == "x + y");
  CHECK(g.history.undo_depth() == 2);

  g.replace_input("");
  g.click("expr/ref/funcs/sin");
  g.click("expr/ref/vars/a");
  g.ui.type_text(")");
  g.ui.settle();
  CHECK(g.expr.message().empty());
  g.tap(ImGuiKey_Enter);
  CHECK(g.stored_expr() == "sin(a)");
  CHECK(g.history.undo_depth() == 3);

  g.click("expr/reset");
  CHECK(g.stored_expr() == "a");
  CHECK(g.ed.data_of(g.id)->at("keep") == 7);
  CHECK(g.history.undo_depth() == 4);
}

TEST_CASE("expression_editor: live validation matches load() and blocks bad formulas") {
  Rig g;
  g.ed.set_data(g.id, Json{{"expr", "a + b"}});
  g.open();
  g.history.clear();
  const std::string before = g.ed.save();

  for (const std::string& bad :
       {std::string(""), std::string("sin("), std::string("a + @"), std::string("unknown_var"),
        std::string(260, 'a')}) {
    CAPTURE(bad);
    g.replace_input(bad);
    const std::string expected = load_error(bad);
    REQUIRE_FALSE(expected.empty());
    CHECK(g.expr.message() == expected);
    CHECK(g.has("expr/message"));
    g.click("expr/apply");
    g.tap(ImGuiKey_Enter, true);
    CHECK(g.ed.save() == before);
    CHECK(g.history.undo_depth() == 0);
  }

  g.replace_input("cos(a)");
  CHECK(g.expr.message().empty());
  g.click("expr/apply");
  CHECK(g.stored_expr() == "cos(a)");
  CHECK(g.history.undo_depth() == 1);
}

TEST_CASE("expression_editor: undo, reload and module deletion") {
  Rig g;
  g.open();
  g.history.clear();

  g.replace_input("a + 1");
  g.click("expr/apply");
  CHECK(g.stored_expr() == "a + 1");

  REQUIRE(g.history.undo());
  g.ui.settle();
  CHECK(g.stored_expr() == "a");
  CHECK(g.expr.message().empty());

  g.ed.set_data(g.id, Json{{"expr", "b * 2"}});
  g.ui.settle();
  CHECK(g.expr.message().empty());

  REQUIRE(g.ed.delete_module(g.id));
  g.ui.settle();
  CHECK_FALSE(g.expr.is_open());
}

TEST_CASE("expression_editor: Ctrl+Enter and Command+Enter both apply") {
  Rig g;
  g.open();
  int count = 0;
  for (const ImGuiKey chord : {ImGuiMod_Ctrl, ImGuiMod_Super}) {
    const std::string text = "a + " + std::to_string(++count);
    g.replace_input(text);
    g.ui.key(chord, true);
    g.tap(ImGuiKey_Enter);
    g.ui.key(chord, false);
    g.ui.settle();
    CHECK(g.stored_expr() == text);
  }
}

TEST_CASE("expression_editor: a formula not applied stays as a draft of its Module") {
  Rig g;
  const uint32_t other = g.ed.add_module("expression", 300.0, 100.0);
  g.ed.set_data(g.id, Json{{"expr", "a + b"}});
  g.open();
  g.history.clear();

  g.replace_input("a * 2");
  CHECK(g.has("expr/draft"));
  g.click("expr/close");
  g.expr.open(other);
  g.ui.settle();
  CHECK_FALSE(g.has("expr/draft"));
  g.open();
  CHECK(g.has("expr/draft"));
  CHECK(g.stored_expr() == "a + b");
  CHECK(g.history.undo_depth() == 0);

  g.click("expr/apply");
  CHECK(g.stored_expr() == "a * 2");
  CHECK_FALSE(g.has("expr/draft"));

  g.replace_input("a * 3");
  g.ed.set_data(g.id, Json{{"expr", "c"}});
  g.ui.settle();
  CHECK(g.has("expr/draft"));
  g.click("expr/reset");
  CHECK(g.stored_expr() == "c");
  CHECK_FALSE(g.has("expr/draft"));
  g.click("expr/reset");
  CHECK(g.stored_expr() == "a");

  g.replace_input("a * 4");
  g.click("expr/close");
  g.open();
  g.click("expr/apply");
  CHECK(g.stored_expr() == "a * 4");
}

TEST_CASE("expression_editor: a draft goes with its Module and with its Patch") {
  Rig g;
  g.open();
  g.replace_input("a * 5");
  g.click("expr/close");
  const pmo::Patch kept = g.ed.patch();
  g.ed.replace_patch_from_host(pmo::Patch{}, false);
  g.ui.settle();
  g.ed.replace_patch_from_host(kept, true);
  g.open();
  CHECK_FALSE(g.has("expr/draft"));

  g.replace_input("a * 6");
  g.click("expr/close");
  REQUIRE(g.history.undo() == false);
  g.history.record("DELETE MODULE");
  REQUIRE(g.ed.delete_module(g.id));
  g.ui.settle();
  REQUIRE(g.history.undo());
  g.ui.settle();
  g.open();
  CHECK_FALSE(g.has("expr/draft"));
}

TEST_CASE("expression_editor: the apply chord acts only while the editor has the keyboard") {
  Rig g;
  std::array<char, 16> value{};
  g.ui.set_scene([&] {
    g.expr.draw("Expression");
    ImGui::SetNextWindowPos({0.0f, 0.0f});
    ImGui::SetNextWindowSize({90.0f, 40.0f});
    ImGui::Begin("Inspector", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoFocusOnAppearing);
    ImGui::InputText("##value", value.data(), value.size());
    const auto min = ImGui::GetItemRectMin();
    const auto max = ImGui::GetItemRectMax();
    pmo::gui::name_rect("inspector/value", {min.x, min.y, max.x, max.y});
    ImGui::End();
  });
  g.open();
  g.history.clear();
  g.replace_input("a * 7");

  const auto chord = [&g] {
    for (const ImGuiKey mod : {ImGuiMod_Ctrl, ImGuiMod_Super}) {
      g.ui.key(mod, true);
      g.tap(ImGuiKey_Enter);
      g.ui.key(mod, false);
      g.ui.settle();
    }
  };

  g.click("inspector/value");
  chord();
  CHECK(g.stored_expr() == "a");
  CHECK(g.history.undo_depth() == 0);

  g.click("expr/header");
  g.expr.set_keys_blocked(true);
  chord();
  CHECK(g.stored_expr() == "a");
  CHECK(g.history.undo_depth() == 0);

  g.expr.set_keys_blocked(false);
  g.click("expr/input");
  chord();
  CHECK(g.stored_expr() == "a * 7");
  CHECK(g.history.undo_depth() == 1);
}
