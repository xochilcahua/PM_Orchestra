// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <inspector/expose.h>
#include <inspector/inspector.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <set>
#include <string>
#include <vector>

#include "harness.h"

using namespace pmo::ui;
using namespace t9atest;

namespace {

void reset_rig(Rig& rig) {
  rig.ed().replace_patch(pmo::Patch{});
  rig.reload();
}

void build_interaction(PatchEditor& ed) {
  set_patch_name(ed, "INTERACTION PATCH");
  const uint32_t filter = add_real_module(ed, "analog_filter");
  const uint32_t drive = add_real_module(ed, "drive");
  expose_param(ed, filter, "model");
  expose_param(ed, filter, "cutoff");
  expose_param(ed, filter, "resonance");
  expose_param(ed, drive, "drive");
  for (int i = 0; i < 4; ++i) group_control(ed, i, "TEST");
  add_real_module(ed, "envelope");
}

bool contains_spacing(const std::string& s) {
  std::string lower = s;
  for (char& c : lower) c = char(std::tolower(static_cast<unsigned char>(c)));
  return lower.find("spacing") != std::string::npos;
}

const ControlBayBoxLayout* find_box(const ControlBayLayout& l, std::string_view group) {
  for (const ControlBayBoxLayout& b : l.boxes)
    if (b.group == group) return &b;
  return nullptr;
}

}

TEST_CASE("T9a controls edit real Parameters and select real Control Slots") {
  Rig rig(1344, 756);
  reset_rig(rig);
  build_interaction(rig.ed());
  rig.reload();
  REQUIRE(rig.layout().kind == ControlBayLayoutKind::Grid);
  REQUIRE(rig.layout().items.size() == 4);
  REQUIRE(rig.has("controlbay/cell/0"));
  REQUIRE(rig.has("controlbay/cell/1"));
  REQUIRE(rig.has("controlbay/cell/2"));
  REQUIRE(rig.has("controlbay/cell/3"));
  REQUIRE(rig.has("controlbay/slot/00"));
  REQUIRE(rig.has("controlbay/slot/01"));
  REQUIRE(rig.has("controlbay/slot/02"));
  REQUIRE(rig.has("controlbay/slot/03"));
  CHECK(rig.view().state().selected_slot == -1);
  std::vector<Edit> edits;
  rig.ed().on_edit = [&](const Edit& e) { edits.push_back(e); };
  int selected = -1;
  rig.view().state().on_select = [&](int slot) { selected = slot; };
  InspectorPanel panel(rig.ed());
  panel.state().selected_control_slot = 0;
  auto bind_panel = [&](int) {
    rig.view().state().on_select = [&](int s) {
      selected = s;
      panel.state().selected_control_slot = s;
    };
  };
  bind_panel(0);

  const double cutoff_before = rig.ed().patch().modules[0].params.at("cutoff");
  const Rect svg = rig.rect("controlbay/control/1/svg");
  rig.drag(svg.cx(), svg.cy(), svg.cx(), svg.cy() - 35.0f);
  rig.settle();
  const double cutoff_after = rig.ed().patch().modules[0].params.at("cutoff");
  CHECK(cutoff_after != doctest::Approx(cutoff_before));
  CHECK(cutoff_after >= 0.0);
  CHECK(cutoff_after <= 127.0);
  CHECK(std::any_of(edits.begin(), edits.end(), [](const Edit& e) {
    return e.kind == Edit::Parameter && e.module == 1 && e.param == "cutoff";
  }));
  CHECK(rig.view().state().selected_slot == 1);
  CHECK(selected == 1);
  CHECK(panel.state().selected_control_slot == 1);

  edits.clear();
  rig.click("controlbay/control/0");
  REQUIRE(rig.has("controlbay/control/0/popup"));
  CHECK(rig.view().state().selected_slot == 0);
  CHECK(panel.state().selected_control_slot == 0);
  REQUIRE(rig.has("controlbay/control/0/option/2"));
  rig.click("controlbay/control/0/option/2");
  rig.settle();
  CHECK(rig.ed().patch().modules[0].params.at("model") == doctest::Approx(2.0));
  CHECK(std::any_of(edits.begin(), edits.end(), [](const Edit& e) {
    return e.kind == Edit::Parameter && e.module == 1 && e.param == "model" && e.value == 2.0;
  }));

  REQUIRE(set_exposed_widget(rig.ed(), 0, ControlWidget::Switcher));
  rig.reload();
  REQUIRE(rig.has("controlbay/control/0/seg/0"));
  REQUIRE(rig.has("controlbay/control/0/seg/1"));
  REQUIRE(rig.has("controlbay/control/0/seg/2"));
  rig.click("controlbay/control/0/seg/1");
  rig.settle();
  CHECK(rig.ed().patch().modules[0].params.at("model") == doctest::Approx(1.0));
  CHECK(rig.layout().items[0].slot == 0);
  CHECK(rig.layout().items[0].choice);
  CHECK(rig.layout().items[0].widget == ControlWidget::Switcher);

  edits.clear();
  REQUIRE(set_exposed_widget(rig.ed(), 1, ControlWidget::VerticalSlider));
  rig.reload();
  REQUIRE(rig.has("controlbay/control/1/svg"));
  CHECK_FALSE(rig.has("controlbay/control/1/readout"));
  CHECK(rig.layout().items[1].widget == ControlWidget::VerticalSlider);
  const double before_slider = rig.ed().patch().modules[0].params.at("cutoff");
  const Rect slider = rig.rect("controlbay/control/1/svg");
  rig.drag(slider.cx(), slider.cy(), slider.cx(), slider.cy() - 25.0f);
  rig.settle();
  CHECK(rig.ed().patch().modules[0].params.at("cutoff") != doctest::Approx(before_slider));
  CHECK(std::any_of(edits.begin(), edits.end(), [](const Edit& e) {
    return e.kind == Edit::Parameter && e.module == 1 && e.param == "cutoff";
  }));

  edits.clear();
  REQUIRE(set_exposed_widget(rig.ed(), 2, ControlWidget::TickSlider));
  rig.reload();
  REQUIRE(rig.has("controlbay/control/2/track"));
  CHECK(rig.layout().items[2].widget == ControlWidget::TickSlider);
  const double before_tick = rig.ed().patch().modules[0].params.at("resonance");
  const Rect track = rig.rect("controlbay/control/2/track");
  rig.click(track.x0 + track.w() * 0.75f, track.cy());
  CHECK(rig.ed().patch().modules[0].params.at("resonance") == doctest::Approx(before_tick));
  rig.drag(track.x0 + 10.0f, track.cy(), track.x0 + 10.0f + track.w() * 0.75f, track.cy());
  rig.settle();
  CHECK(rig.ed().patch().modules[0].params.at("resonance") != doctest::Approx(before_tick));
  CHECK(rig.ed().patch().modules[0].params.at("resonance") > 0.4);
  CHECK(std::any_of(edits.begin(), edits.end(), [](const Edit& e) {
    return e.kind == Edit::Parameter && e.module == 1 && e.param == "resonance";
  }));

  REQUIRE(set_exposed_group(rig.ed(), 0, "SOURCE"));
  REQUIRE(set_exposed_group(rig.ed(), 1, "SOURCE"));
  REQUIRE(set_exposed_group(rig.ed(), 2, "SOURCE"));
  REQUIRE(set_exposed_group(rig.ed(), 3, "OUTPUT"));
  rig.reload();
  const ControlBayBoxLayout* source = find_box(rig.layout(), "SOURCE");
  const ControlBayBoxLayout* output = find_box(rig.layout(), "OUTPUT");
  REQUIRE(source != nullptr);
  REQUIRE(output != nullptr);
  CHECK(source->items.size() == 3);
  CHECK(output->items.size() == 1);

  REQUIRE(set_exposed_visible(rig.ed(), 3, false));
  rig.reload();
  CHECK(rig.layout().items.size() == 3);
  CHECK_FALSE(rig.has("controlbay/cell/3"));
  CHECK(rig.has("controlbay/slot/00"));
  CHECK(rig.has("controlbay/slot/02"));

  REQUIRE(set_exposed_visible(rig.ed(), 3, true));
  REQUIRE(rig.ed().set_slot(1, 12));
  rig.reload();
  CHECK(rig.has("controlbay/slot/12"));
  CHECK_FALSE(rig.has("controlbay/slot/01"));
  bool found12 = false;
  for (const ControlBayItemLayout& item : rig.layout().items)
    if (item.slot == 12) {
      found12 = true;
      CHECK(item.slot_text == "12");
    }
  CHECK(found12);
}

TEST_CASE("T9a every layout shows slot 00-63 numbers and no Layout Spacing control") {
  Rig rig(1344, 756);
  struct Row {
    const char* name;
    void (*build)(PatchEditor&);
    int count;
  };
  const Row rows[] = {{"one", build_one, 1},
                      {"three", build_three, 3},
                      {"four", build_four, 4},
                      {"five", build_five, 5},
                      {"twelve", build_twelve, 12},
                      {"twenty", build_twenty, 20}};
  for (const Row& row : rows) {
    INFO(row.name);
    reset_rig(rig);
    row.build(rig.ed());
    rig.reload();
    for (const ControlBayItemLayout& item : rig.layout().items) {
      char want[8];
      std::snprintf(want, sizeof want, "%02d", item.slot);
      CHECK(rig.has(std::string("controlbay/slot/") + want));
      CHECK(rig.rect(std::string("controlbay/slot/") + want).w() > 0.0f);
    }
    for (const std::string& name : rig.names()) CHECK_FALSE(contains_spacing(name));
  }
  reset_rig(rig);
  build_sixtyfour(rig.ed());
  rig.reload();
  CHECK(rig.has("controlbay/slot/00"));
  CHECK(rig.has("controlbay/slot/01"));
  CHECK_FALSE(rig.has("controlbay/slot/63"));
  const Rect content = rig.layout().content;
  rig.wheel(content.cx(), content.cy(), -100.0f);
  rig.settle();
  CHECK(rig.view().state().scroll_y > 0.0f);
  CHECK(rig.has("controlbay/slot/63"));
  for (const std::string& name : rig.names()) CHECK_FALSE(contains_spacing(name));
}

TEST_CASE("T9a inspector covers no controls at 800x500 and collapsed content still fits") {
  Rig rig(800, 500);
  reset_rig(rig);
  build_four(rig.ed());
  rig.reload();
  REQUIRE(rig.has("inspector"));
  const Rect inspector = rig.rect("inspector");
  CHECK(inspector.x0 == doctest::Approx(520.0f));
  for (const ControlBayBoxLayout& box : rig.layout().boxes)
    CHECK(box.rect.x1 <= inspector.x0 - 19.0f);
  for (const ControlBayItemLayout& item : rig.layout().items)
    CHECK(item.cell.x1 <= inspector.x0 - 19.0f);
  for (const std::string& name : rig.names()) {
    if (name.rfind("controlbay/", 0) != 0) continue;
    if (name == "controlbay/" || name == "controlbay/root" || name == "controlbay/content" ||
        name == "controlbay/grid")
      continue;
    if (name.rfind("controlbay/scrollbar", 0) == 0) continue;
    const Rect r = rig.rect(name);
    CHECK_FALSE(overlaps(r, inspector));
    CHECK(r.x1 <= 500.01f);
  }
  rig.app().set_inspector_open(false);
  rig.settle();
  CHECK(rig.layout().content.x1 == doctest::Approx(748.0f));
  CHECK(rig.layout().inspector_open == false);
}

TEST_CASE("T9a scrolls only when the content needs it") {
  Rig rig(800, 500);
  reset_rig(rig);
  build_empty(rig.ed());
  rig.reload();
  CHECK_FALSE(rig.layout().scrollable);
  CHECK_FALSE(rig.has("controlbay/scrollbar"));
  const Rect content = rig.layout().content;
  rig.wheel(content.cx(), content.cy(), -3.0f);
  rig.settle();
  CHECK(rig.view().state().scroll_y == doctest::Approx(0.0f));

  reset_rig(rig);
  build_five(rig.ed());
  rig.reload();
  CHECK(rig.layout().scrollable);
  REQUIRE(rig.has("controlbay/scrollbar"));
  REQUIRE(rig.has("controlbay/scrollbar/thumb"));
  const Rect before = rig.rect("controlbay/box/0");
  rig.wheel(content.cx(), content.cy(), -2.0f);
  rig.settle();
  const float scrolled = rig.view().state().scroll_y;
  CHECK(scrolled > 0.0f);
  const Rect after = rig.rect("controlbay/box/0");
  CHECK(after.y0 == doctest::Approx(before.y0 - scrolled).epsilon(0.01));
  rig.wheel(content.cx(), content.cy(), -100.0f);
  rig.settle();
  CHECK(rig.view().state().scroll_y == doctest::Approx(rig.layout().max_scroll).epsilon(0.01));
  rig.wheel(content.cx(), content.cy(), 100.0f);
  rig.settle();
  CHECK(rig.view().state().scroll_y == doctest::Approx(0.0f));
}

TEST_CASE("T9a long names render inside their cells without overlapping named controls") {
  Rig rig(1344, 756);
  reset_rig(rig);
  build_four(rig.ed());
  apply_long_names(rig.ed());
  rig.reload();
  const Rect content = rig.layout().content;
  std::vector<Rect> cells;
  std::vector<Rect> slots;
  for (const std::string& name : rig.names()) {
    const Rect r = rig.rect(name);
    CHECK(r.x0 >= -0.5f);
    CHECK(r.y0 >= -0.5f);
    CHECK(r.x1 <= 1344.5f);
    CHECK(r.y1 <= 756.5f);
    if (name.rfind("controlbay/cell/", 0) == 0 && name.find('/', 16) == std::string::npos) {
      CHECK(inside(r, content));
      cells.push_back(r);
    }
    if (name.rfind("controlbay/slot/", 0) == 0 && name.find('/', 16) == std::string::npos) slots.push_back(r);
  }
  CHECK(cells.size() == 4);
  CHECK(slots.size() == 4);
  for (size_t i = 0; i < cells.size(); ++i)
    for (size_t j = i + 1; j < cells.size(); ++j) CHECK_FALSE(overlaps(cells[i], cells[j]));
  for (const Rect& s : slots)
    for (const Rect& c : cells) CHECK_FALSE(overlaps(s, c));
  const ControlBayBoxLayout* box = find_box(rig.layout(), rig.layout().boxes.front().group);
  REQUIRE(box != nullptr);
  CHECK(rig.has("controlbay/box/0/title"));
  CHECK(inside(rig.rect("controlbay/box/0/title"), box->header));
}

TEST_CASE("T9a idle redraw is zero over 30 idle ticks") {
  Rig rig(800, 500);
  reset_rig(rig);
  build_four(rig.ed());
  rig.reload();
  uint64_t last = rig.ui().draw_hash();
  for (int i = 0; i < 30; ++i) {
    rig.step();
    const uint64_t now = rig.ui().draw_hash();
    CHECK(now == last);
    last = now;
  }
}
