// SPDX-License-Identifier: GPL-3.0-or-later
#include "fresh.h"

#include <settings/app_settings.h>

using namespace t18test;

namespace {

void show_settings(WindowRig& rig) {
  rig.click("inspector/tabs_switcher/seg/2");
  rig.settle();
  REQUIRE(rig.has("settings/app/ui_scale"));
}

void open_custom(WindowRig& rig) {
  rig.click("settings/app/ui_scale");
  rig.tap(ImGuiKey_End);
  rig.tap(ImGuiKey_Enter);
  REQUIRE(rig.has("settings/app/ui_scale/edit"));
}

int scale_of(WindowRig& rig) { return rig.h().theme().scale_percent(); }

}

TEST_CASE("V11 UI Scale: every listed size is chosen with one click and rescales the window once") {
  const int sizes[] = {75, 90, 100, 110, 125, 150, 175, 200};
  for (int i = 0; i < 8; ++i) {
    CAPTURE(sizes[i]);
    FreshRig rig(1280, 800);
    show_settings(rig);
    rig.click("settings/app/ui_scale");
    CHECK(scale_of(rig) == 100);
    rig.click("settings/app/ui_scale/option/" + std::to_string(i));
    CHECK(scale_of(rig) == sizes[i]);
    CHECK(load_user_settings().settings.ui_scale == sizes[i]);
  }
}

TEST_CASE("V11 UI Scale: CUSTOM takes any whole number from 75 to 200 on Enter and shows it in the list") {
  FreshRig rig(1280, 800);
  show_settings(rig);
  open_custom(rig);
  rig.type("135");
  CHECK(scale_of(rig) == 100);
  rig.tap(ImGuiKey_Enter);
  CHECK(scale_of(rig) == 135);
  CHECK(load_user_settings().settings.ui_scale == 135);
  rig.click("settings/app/ui_scale");
  rig.settle();
  CHECK(rig.has("settings/app/ui_scale/popup"));
  rig.tap(ImGuiKey_Enter);
  CHECK(scale_of(rig) == 135);
}

TEST_CASE("V11 UI Scale: a number outside the range is refused with a message, and Escape changes nothing") {
  for (const char* text : {"74", "201", "0", "-100", "abc"}) {
    CAPTURE(text);
    FreshRig rig(1280, 800);
    show_settings(rig);
    open_custom(rig);
    rig.type(text);
    rig.tap(ImGuiKey_Enter);
    CHECK(scale_of(rig) == 100);
    CHECK(rig.has("settings/app/ui_scale_error"));
    rig.click("settings/app/ui_scale");
    CHECK_FALSE(rig.has("settings/app/ui_scale_error"));
  }
  FreshRig rig(1280, 800);
  show_settings(rig);
  open_custom(rig);
  rig.type("150");
  rig.tap(ImGuiKey_Escape);
  CHECK(scale_of(rig) == 100);
  CHECK_FALSE(rig.has("settings/app/ui_scale/edit"));
  CHECK_FALSE(rig.has("settings/app/ui_scale_error"));
}
