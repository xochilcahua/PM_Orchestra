// SPDX-License-Identifier: GPL-3.0-or-later
#include "editor_rig.h"

#include <graphics/graphic.h>

using namespace editortest;

namespace {

const std::string kEq = patch_with(
    R"({"id": 1, "type": "eq", "pos": [56, 56], "params": {"bell1_gain": 6, "bell2_gain": -4, "low_gain": 3}},
     {"id": 2, "type": "lfo", "pos": [344, 56]})");
const std::string kThree = patch_with(
    R"({"id": 1, "type": "compressor", "pos": [56, 56], "params": {"bands": 1, "low_upper_ratio": 8, "high_lower_ratio": 3}},
     {"id": 2, "type": "modal", "pos": [344, 56]})");

double value_of(WindowRig& rig, const std::string& param) {
  const auto& params = rig.ed().find_module(1)->params;
  const auto it = params.find(param);
  return it != params.end() ? it->second : double(rig.ed().param_info(1, param)->def);
}

void type_into(WindowRig& rig, const std::string& name, const std::string& text) {
  rig.click(name);
  rig.type(text);
  rig.tap(ImGuiKey_Enter);
  rig.settle();
}

}

TEST_CASE("T14b EQ opens as one large curve with its four bands below") {
  WindowRig rig(1280, 800);
  open_editor(rig, kEq);
  const Rect window = rig.rect("curve/window"), graph = rig.rect("curve/graph");
  CHECK(graph.w() > 0.9f * window.w());
  CHECK(graph.h() > 0.5f * window.h());
  for (const char* param : {"low_freq", "low_gain", "bell1_freq", "bell1_gain", "bell1_q", "bell2_freq", "bell2_gain",
                            "bell2_q", "high_freq", "high_gain"})
    CHECK(rig.has(std::string("curve/field/") + param));
}

TEST_CASE("T14b an EQ point is dragged for its pitch and gain in one undo step") {
  WindowRig rig(1280, 800);
  open_editor(rig, kEq);
  rig.history().clear();
  const Rect at = rig.rect("curve/graph/handle/bell1_freq");
  const Rect plot = graphic_plot_area(rig.rect("curve/graph"), 1.0f);
  rig.drag(at.cx(), at.cy(), at.cx() + 0.1f * plot.w(), at.cy() - 0.1f * plot.h(), 10);
  rig.settle();
  CHECK(value_of(rig, "bell1_freq") == doctest::Approx(62.90 + 13.5).epsilon(0.01));
  CHECK(value_of(rig, "bell1_gain") == doctest::Approx(9.0).epsilon(0.02));
  CHECK(rig.history().undo_depth() == 1);
  rig.chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(value_of(rig, "bell1_gain") == doctest::Approx(6.0));
  CHECK(rig.has("curve/window"));
}

TEST_CASE("T14b the wheel over a bell changes its Q in one undo step, and nothing over a shelf") {
  WindowRig rig(1280, 800);
  open_editor(rig, kEq);
  rig.history().clear();
  const Rect bell = rig.rect("curve/graph/handle/bell1_freq");
  rig.wheel(bell.cx(), bell.cy(), 1.0f);
  rig.wheel(bell.cx(), bell.cy(), 1.0f);
  CHECK(value_of(rig, "bell1_q") > 1.1);
  CHECK(rig.history().undo_depth() == 1);
  const std::string before = rig.saved();
  const Rect shelf = rig.rect("curve/graph/handle/low_freq");
  rig.wheel(shelf.cx(), shelf.cy(), 1.0f);
  CHECK(rig.saved() == before);
}

TEST_CASE("T14b typed values reach the Parameter and wrong ones change nothing") {
  WindowRig rig(1280, 800);
  open_editor(rig, kEq);
  rig.history().clear();
  type_into(rig, "curve/field/bell2_gain", "5.5");
  CHECK(value_of(rig, "bell2_gain") == doctest::Approx(5.5));
  CHECK(rig.history().undo_depth() == 1);
  type_into(rig, "curve/field/bell2_gain", "loud");
  CHECK(value_of(rig, "bell2_gain") == doctest::Approx(5.5));
  rig.click("curve/field/bell2_gain");
  rig.tap(ImGuiKey_Enter);
  rig.settle();
  CHECK(rig.history().undo_depth() == 1);
  type_into(rig, "curve/field/bell2_gain", "400");
  CHECK(value_of(rig, "bell2_gain") <= 12.0);
}

TEST_CASE("T14b the Compressor shows the band in use, one band has no band choice") {
  WindowRig rig(1280, 800);
  open_editor(rig, kThree);
  CHECK(rig.has("curve/field/mid_upper_threshold"));
  rig.click("curve/band/low");
  CHECK(rig.has("curve/field/low_upper_ratio"));
  CHECK_FALSE(rig.has("curve/field/mid_upper_ratio"));
  rig.history().clear();
  rig.click("curve/bands/1");
  CHECK(value_of(rig, "bands") == 0.0);
  CHECK(rig.history().undo_depth() == 1);
  CHECK_FALSE(rig.has("curve/band/low"));
  CHECK(rig.has("curve/field/mid_upper_threshold"));
}

TEST_CASE("T14b Compressor points set threshold and gain, and lie on the curve the band makes") {
  WindowRig rig(1280, 800);
  open_editor(rig, kThree);
  rig.click("curve/band/low");
  const Rect plot = graphic_plot_area(rig.rect("curve/graph"), 1.0f);
  const Rect at = rig.rect("curve/graph/handle/low_upper_threshold");
  CHECK((at.cx() - plot.x0) / plot.w() == doctest::Approx((-20.0 + 60.0) / 72.0).epsilon(0.01));
  CHECK((plot.y1 - at.cy()) / plot.h() == doctest::Approx((-20.0 + 60.0) / 72.0).epsilon(0.01));
  rig.history().clear();
  rig.drag(at.cx(), at.cy(), at.cx() - plot.w() / 72.0f * 6.0f, at.cy(), 8);
  rig.settle();
  CHECK(value_of(rig, "low_upper_threshold") == doctest::Approx(-26.0).epsilon(0.02));
  CHECK(value_of(rig, "low_gain") == doctest::Approx(0.0));
  CHECK(rig.history().undo_depth() == 1);
  const Rect lower = rig.rect("curve/graph/handle/low_lower_threshold");
  rig.wheel(lower.cx(), lower.cy(), 1.0f);
  CHECK(value_of(rig, "low_lower_ratio") > 1.0);
}

TEST_CASE("T14b Escape, U, the button and a lost Module close the editor, and only one editor is open") {
  WindowRig rig(1280, 800);
  open_editor(rig, kThree);
  rig.tap(ImGuiKey_Escape);
  CHECK_FALSE(rig.has("curve/window"));
  open_editor(rig, kThree);
  rig.tap(ImGuiKey_U);
  CHECK_FALSE(rig.has("curve/window"));
  open_editor(rig, kThree);
  rig.click("curve/close");
  CHECK_FALSE(rig.has("curve/window"));
  open_editor(rig, kThree);
  REQUIRE(rig.ed().delete_module(1));
  rig.settle();
  CHECK_FALSE(rig.has("curve/window"));
  open_editor(rig, kThree);
  rig.inspector().hooks().open_editor(2);
  rig.settle();
  CHECK(rig.has("modetable/window"));
  CHECK_FALSE(rig.has("curve/window"));
}

TEST_CASE("T14b the editors cut no text at any size") {
  for (const std::string& patch : {kEq, kThree})
    for (const auto& [w, h, scale] : {std::tuple{1344, 756, 100}, std::tuple{800, 500, 100},
                                      std::tuple{1280, 800, 75}, std::tuple{1280, 800, 150}, std::tuple{900, 600, 200}}) {
      CAPTURE(w);
      CAPTURE(scale);
      WindowRig rig(w, h, 1.0f, ThemeMode::Light, "#C93B2B", 60, false);
      set_scale(rig, scale);
      open_editor(rig, patch);
      CHECK(rig.rect("curve/window").y1 <= float(h));
      check_whole(rig, "curve/", "/handle/");
    }
}

TEST_CASE("T14b pictures of EQ and Compressor") {
  for (const bool dark : {false, true}) {
    const std::string tone = dark ? "_dark" : "_light";
    WindowRig rig(1280, 800, 1.0f, dark ? ThemeMode::Dark : ThemeMode::Light, dark ? "#3B6EA5" : "#C93B2B");
    open_editor(rig, kEq);
    rig.move(5.0f, 790.0f);
    check_picture(rig, "eq" + tone);
    open_editor(rig, kThree);
    rig.move(5.0f, 790.0f);
    check_picture(rig, "compressor" + tone);
  }
}

TEST_CASE("T14b a typed value is kept when an earlier field is clicked next") {
  WindowRig rig(1280, 800);
  open_editor(rig, kEq);
  rig.click("curve/field/high_gain");
  rig.type("7");
  rig.click("curve/field/low_gain");
  rig.settle();
  CHECK(value_of(rig, "high_gain") == doctest::Approx(7.0));
  CHECK(value_of(rig, "low_gain") == doctest::Approx(3.0));
}

TEST_CASE("T14b loading another Patch closes the editor") {
  WindowRig rig(1280, 800);
  open_editor(rig, kEq);
  pmo::Patch other;
  REQUIRE(pmo::load_patch(kThree, pmo::Registry::global(), other).ok);
  rig.ed().replace_patch_from_host(other, false);
  rig.settle();
  CHECK_FALSE(rig.has("curve/window"));
}
