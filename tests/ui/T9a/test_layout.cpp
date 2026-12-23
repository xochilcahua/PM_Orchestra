// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <controlbay/layouts.h>
#include <pmo/patch.h>

#include <algorithm>
#include <cmath>
#include <set>
#include <string>
#include <vector>

#include "harness.h"

using namespace pmo::ui;
using namespace t9atest;

namespace {

struct Case {
  const char* name;
  void (*build)(PatchEditor&);
  int count;
  ControlBayLayoutKind kind;
};

const Case kCases[] = {
    {"empty", build_empty, 0, ControlBayLayoutKind::Empty},
    {"one", build_one, 1, ControlBayLayoutKind::Minimal},
    {"three", build_three, 3, ControlBayLayoutKind::Grid},
    {"four", build_four, 4, ControlBayLayoutKind::Macro},
    {"five", build_five, 5, ControlBayLayoutKind::Grid},
    {"twelve", build_twelve, 12, ControlBayLayoutKind::Grid},
    {"twenty", build_twenty, 20, ControlBayLayoutKind::Grid},
    {"sixtyfour", build_sixtyfour, 64, ControlBayLayoutKind::Dense},
};

void reset_rig(Rig& rig) {
  rig.ed().replace_patch(pmo::Patch{});
  rig.reload();
}

const ControlBayBoxLayout* find_box(const ControlBayLayout& layout, std::string_view group) {
  for (const ControlBayBoxLayout& b : layout.boxes)
    if (b.group == group) return &b;
  return nullptr;
}

float text_w(const Rig&, ImFont* font, float size, std::string_view text) {
  if (font == nullptr || text.empty()) return 0.0f;
  return font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.data(), text.data() + text.size()).x;
}

void check_no_text_overflow(const Rig& rig, const ControlBayLayout& layout) {
  const Theme& theme = rig.theme();
  const FontSet& fonts = rig.fonts();
  const float micro = theme.font_size(FontSize::Micro);
  const float label = theme.font_size(FontSize::Label);
  for (const ControlBayItemLayout& item : layout.items) {
    CHECK(item.draw_label.size() <= item.label.size() + 3);
    CHECK(text_w(rig, fonts.mono_bold, micro, item.draw_label) <= item.label_max_width + 0.75f);
  }
  for (const ControlBayBoxLayout& box : layout.boxes) {
    CHECK(text_w(rig, fonts.ui_bold, label, box.title_draw) <= box.title_max_width + 0.75f);
    for (int idx : box.items) {
      const ControlBayItemLayout& item = layout.items[size_t(idx)];
      CHECK(inside(item.slot_rect, box.header));
      CHECK_FALSE(overlaps(item.slot_rect, box.title_rect));
    }
  }
  for (const ControlBayMinimalColumn& col : layout.minimal_columns) {
    CHECK(text_w(rig, fonts.ui_bold, theme.font_size(FontSize::Body), col.title_draw) <= col.title_max_width + 0.75f);
    for (int idx : col.items) {
      const ControlBayItemLayout& item = layout.items[size_t(idx)];
      CHECK(inside(item.slot_rect, col.heading));
      CHECK_FALSE(overlaps(item.slot_rect, col.title_rect));
    }
  }
  for (const std::string& line : layout.glyph.caption_lines)
    CHECK(text_w(rig, fonts.ui_bold, label, line) <= layout.glyph.caption.w() + 0.75f);
  for (const std::string& line : layout.empty_lines)
    CHECK(text_w(rig, fonts.mono, label, line) <= layout.empty_max_text_width + 0.75f);
}

void check_layout_invariants(Rig& rig, const ControlBayLayout& l, int expected_count, ControlBayLayoutKind expected) {
  CHECK(l.kind == expected);
  CHECK(l.items.size() == size_t(expected_count));
  CHECK(l.stage.x0 == doctest::Approx(rig.app().stage_rect(float(rig.width()), float(rig.height()), rig.theme()).x0));
  CHECK(l.stage.y0 == doctest::Approx(rig.app().stage_rect(float(rig.width()), float(rig.height()), rig.theme()).y0));
  CHECK(l.stage.x1 == doctest::Approx(rig.app().stage_rect(float(rig.width()), float(rig.height()), rig.theme()).x1));
  CHECK(l.stage.y1 == doctest::Approx(rig.app().stage_rect(float(rig.width()), float(rig.height()), rig.theme()).y1));
  const float right_inset = l.inspector_open ? 300.0f : 24.0f;
  const float bottom = float(rig.height()) - 19.0f;
  CHECK(l.deck_boxed == (expected != ControlBayLayoutKind::Empty && expected != ControlBayLayoutKind::Minimal));
  CHECK(l.deck_height > 0.0f);
  CHECK(l.deck.x0 == doctest::Approx(24.0f));
  CHECK(l.deck.x1 == doctest::Approx(float(rig.width()) - right_inset));
  CHECK(l.deck.y1 == doctest::Approx(bottom));
  CHECK(l.deck.y0 == doctest::Approx(bottom - l.deck_height));
  CHECK(l.deck_height == doctest::Approx(l.deck.y1 - l.deck.y0));
  check_near(l.content, {24.0f, l.stage.y0 + 19.0f, float(rig.width()) - right_inset, l.deck.y0 - 20.0f});
  CHECK_FALSE(overlaps(l.content, l.deck));
  CHECK(l.grid.x0 == doctest::Approx(l.content.x0));
  CHECK(l.grid.x1 == doctest::Approx(l.content.x1));
  CHECK(l.grid.y0 == doctest::Approx(l.content.y0));
  CHECK(l.content_height >= l.grid.h() - 0.01f);
  const bool needs_scroll = l.content_height > l.content.h() + 0.5f;
  CHECK(l.scrollable == needs_scroll);
  if (l.scrollable)
    CHECK(l.max_scroll == doctest::Approx(l.content_height - l.content.h()));
  else
    CHECK(l.max_scroll == doctest::Approx(0.0f));

  std::set<int> slots;
  for (const ControlBayItemLayout& item : l.items) {
    CHECK(slots.insert(item.slot).second);
    char want[8];
    std::snprintf(want, sizeof want, "%02d", item.slot);
    CHECK(item.slot_text == want);
    CHECK(item.cell.x0 >= l.content.x0 - 0.01f);
    CHECK(item.cell.x1 <= l.content.x1 + 0.01f);
    CHECK(item.cell.y0 >= l.content.y0 - 0.01f);
    CHECK(item.cell.y1 <= l.content.y0 + l.content_height + 0.01f);
    CHECK(item.cell.w() > 1.0f);
    CHECK(item.cell.h() > 1.0f);
    if (!l.scrollable) {
      CHECK_FALSE(overlaps(item.cell, l.deck));
      CHECK_FALSE(overlaps(item.slot_rect, l.deck));
    }
    CHECK(item.slot_rect.x0 >= l.content.x0 - 0.01f);
    CHECK(item.slot_rect.x1 <= l.content.x1 + 0.01f);
    CHECK(item.slot_rect.y0 >= l.content.y0 - 0.01f);
    CHECK(item.slot_rect.y1 <= l.content.y0 + l.content_height + 0.01f);
    CHECK_FALSE(overlaps(item.slot_rect, item.cell));
    if (!item.label_rect.w()) CHECK(item.widget_rect.x0 == doctest::Approx(item.cell.x0));
    if (!item.label_rect.w()) CHECK(item.widget_rect.y0 == doctest::Approx(item.cell.y0));
  }
  for (size_t i = 0; i < l.items.size(); ++i)
    for (size_t j = i + 1; j < l.items.size(); ++j) CHECK_FALSE(overlaps(l.items[i].cell, l.items[j].cell));

  std::vector<Rect> boxes;
  for (const ControlBayBoxLayout& box : l.boxes) {
    if (box.kind == ControlBayBoxKind::Envelope || box.kind == ControlBayBoxKind::Lfo) {
      boxes.push_back(box.rect);
      CHECK(box.rect.x0 >= l.content.x0 - 0.01f);
      CHECK(box.rect.x1 <= l.content.x1 + 0.01f);
      CHECK(box.rect.y0 >= l.content.y0 - 0.01f);
      CHECK(box.rect.y1 <= l.content.y0 + l.content_height + 0.01f);
      continue;
    }
    CHECK(inside(box.header, box.rect));
    CHECK(inside(box.body, box.rect));
    CHECK(box.header.y1 == doctest::Approx(box.rect.y0 + 31.0f));
    CHECK(box.body.y0 == doctest::Approx(box.header.y1));
    CHECK(box.body.y1 == doctest::Approx(box.rect.y1 - 1.0f));
    for (int idx : box.items) {
      const ControlBayItemLayout& item = l.items[size_t(idx)];
      CHECK(inside(item.cell, box.body));
      CHECK(inside(item.slot_rect, box.header));
      CHECK_FALSE(overlaps(item.slot_rect, box.title_rect));
      CHECK(inside(box.title_rect, box.header));
    }
    boxes.push_back(box.rect);
  }
  for (size_t i = 0; i < boxes.size(); ++i) {
    CHECK(boxes[i].x0 >= l.content.x0 - 0.01f);
    CHECK(boxes[i].x1 <= l.content.x1 + 0.01f);
    CHECK(boxes[i].y0 >= l.content.y0 - 0.01f);
    CHECK(boxes[i].y1 <= l.content.y0 + l.content_height + 0.01f);
    if (!l.scrollable) CHECK_FALSE(overlaps(boxes[i], l.deck));
    for (size_t j = i + 1; j < boxes.size(); ++j) CHECK_FALSE(overlaps(boxes[i], boxes[j]));
  }
  for (const ControlBayMinimalColumn& col : l.minimal_columns) {
    CHECK(inside(col.heading, col.rect));
    CHECK(inside(col.controls, col.rect));
    CHECK(col.controls.y0 >= col.heading.y1 - 0.01f);
    for (int idx : col.items) {
      const ControlBayItemLayout& item = l.items[size_t(idx)];
      CHECK(inside(item.cell, col.rect));
      CHECK(item.slot_rect.x0 >= col.heading.x0 - 0.01f);
      CHECK(item.slot_rect.x1 <= col.heading.x1 + 0.01f);
    }
  }
  if (l.kind == ControlBayLayoutKind::Minimal) {
    CHECK(inside(l.glyph.cell, l.content));
    CHECK(inside(l.glyph.glyph, l.glyph.cell));
    CHECK(inside(l.glyph.caption, l.glyph.cell));
    CHECK(l.glyph.caption.y0 >= l.glyph.glyph.y1 - 0.01f);
  }
  if (l.kind == ControlBayLayoutKind::Empty) {
    CHECK(l.items.empty());
    check_near(l.empty_glyph, {l.empty_glyph.x0, l.empty_glyph.y0, l.empty_glyph.x0 + 168.0f, l.empty_glyph.y0 + 168.0f});
    CHECK(l.empty_glyph.cx() == doctest::Approx(l.content.cx()));
    CHECK(l.empty_message.y0 == doctest::Approx(l.empty_glyph.y1 + 14.0f));
    CHECK(l.empty_message.cx() == doctest::Approx(l.content.cx()));
    CHECK(inside(l.empty_glyph, l.content));
    CHECK(inside(l.empty_message, l.content));
    const float top = l.empty_glyph.y0 - l.content.y0;
    const float bottom = l.content.y1 - l.empty_message.y1;
    CHECK(std::abs(top - bottom) <= 1.0f);
  }
  if (expected_count > 0) {
    for (const ControlBayItemLayout& item : l.items) {
      CHECK(item.slot_rect.w() > 0.0f);
      CHECK(item.slot_rect.h() > 0.0f);
    }
  }
  for (const ControlBayItemLayout& item : l.items) CHECK(item.slot_rect.x1 <= l.content.x1 + 0.01f);
  if (!l.scrollable) {
    for (const ControlBayBoxLayout& box : l.boxes) CHECK(box.rect.y1 <= l.content.y1 + 0.01f);
    for (const ControlBayItemLayout& item : l.items) CHECK(item.cell.y1 <= l.content.y1 + 0.01f);
    for (const ControlBayMinimalColumn& col : l.minimal_columns) CHECK(col.rect.y1 <= l.content.y1 + 0.01f);
  }
  check_no_text_overflow(rig, l);
}

}

TEST_CASE("T9a layouts place real controls for 0 1 3 4 5 12 20 and 64 controls at both sizes") {
  for (const auto& size : {std::pair<int, int>{800, 500}, std::pair<int, int>{1344, 756}}) {
    INFO("size " << size.first << "x" << size.second);
    Rig rig(size.first, size.second);
    for (const Case& c : kCases) {
      INFO("case " << c.name);
      reset_rig(rig);
      c.build(rig.ed());
      rig.reload();
      const ControlBayLayout& l = rig.layout();
      CHECK(l.items.size() == size_t(c.count));
      check_layout_invariants(rig, l, c.count, c.kind);
      if (std::string_view(c.name) == "four") {
        CHECK(l.has_envelope);
        CHECK(l.lfo_boxes.empty());
      }
      if (std::string_view(c.name) == "twelve") {
        CHECK(l.has_envelope);
        CHECK(l.lfo_boxes.size() == 1);
      }
      if (std::string_view(c.name) == "twenty") {
        CHECK_FALSE(l.has_envelope);
        CHECK(l.lfo_boxes.size() == 1);
      }
      if (l.kind == ControlBayLayoutKind::Dense) {
        CHECK(l.items.size() == 64);
        CHECK(l.items.front().slot_text == "00");
        CHECK(l.items.back().slot_text == "63");
        CHECK(l.scrollable);
      }
      if (std::string_view(c.name) == "one") CHECK(l.scrollable == (size.second == 500));
      if (std::string_view(c.name) == "four") CHECK(l.scrollable == (size.second == 500));
      if (std::string_view(c.name) == "three") CHECK(l.scrollable == (size.second == 500));
    }
  }
}

TEST_CASE("T9a long names never overflow or overlap in every layout at both sizes") {
  for (const auto& size : {std::pair<int, int>{800, 500}, std::pair<int, int>{1344, 756}}) {
    INFO("size " << size.first << "x" << size.second);
    Rig rig(size.first, size.second);
    for (const Case& c : kCases) {
      INFO("long case " << c.name);
      reset_rig(rig);
      c.build(rig.ed());
      apply_long_names(rig.ed());
      rig.reload();
      const ControlBayLayout& l = rig.layout();
      CHECK(l.items.size() == size_t(c.count));
      check_layout_invariants(rig, l, c.count, c.kind);
      for (const ControlBayItemLayout& item : l.items) {
        CHECK(item.label.size() > 40);
        CHECK(item.slot_text.size() == 2);
      }
    }
  }
}

TEST_CASE("T9a layout geometry matches the prototype CSS rectangles") {
  {
    Rig rig(1344, 756);
    reset_rig(rig);
    build_four(rig.ed());
    rig.reload();
    const ControlBayLayout& l = rig.layout();
    REQUIRE(l.kind == ControlBayLayoutKind::Macro);
    check_near(l.content, {24.0f, 63.0f, 1044.0f, 625.0f});
    check_near(l.grid, {24.0f, 63.0f, 1044.0f, 625.0f});
    const ControlBayBoxLayout* m0 = find_box(l, "TIMBRE");
    const ControlBayBoxLayout* m1 = find_box(l, "DRIVE");
    const ControlBayBoxLayout* m2 = find_box(l, "FILTER");
    const ControlBayBoxLayout* m3 = find_box(l, "LEVEL");
    REQUIRE(m0 != nullptr);
    REQUIRE(m1 != nullptr);
    REQUIRE(m2 != nullptr);
    REQUIRE(m3 != nullptr);
    check_near(m0->rect, {24.0f, 63.0f, 264.0f, 334.0f});
    check_near(m0->header, {25.0f, 64.0f, 263.0f, 94.0f});
    check_near(m1->rect, {24.0f, 354.0f, 264.0f, 625.0f});
    check_near(m2->rect, {804.0f, 63.0f, 1044.0f, 334.0f});
    check_near(m3->rect, {804.0f, 354.0f, 1044.0f, 625.0f});
    check_near(l.glyph.cell, {284.0f, 63.0f, 784.0f, 334.0f});
    CHECK(l.has_envelope);
    check_near(l.envelope_box, {284.0f, 354.0f, 784.0f, 625.0f});
    REQUIRE(m0->items.size() == 1);
    const ControlBayItemLayout& first = l.items[size_t(m0->items[0])];
    CHECK(first.slot_text == "00");
    CHECK(first.cell.w() == doctest::Approx(55.0f).epsilon(0.02));
    CHECK(first.cell.h() == doctest::Approx(88.0f).epsilon(0.02));
    CHECK(first.cell.cx() == doctest::Approx(m0->body.cx()).epsilon(0.01));
    CHECK(first.cell.cy() == doctest::Approx(m0->body.cy()).epsilon(0.01));
    CHECK(l.items[size_t(m3->items[0])].slot_text == "63");
  }
  {
    Rig rig(800, 500);
    reset_rig(rig);
    build_four(rig.ed());
    rig.reload();
    const ControlBayLayout& l = rig.layout();
    REQUIRE(l.kind == ControlBayLayoutKind::Macro);
    check_near(l.content, {24.0f, 63.0f, 500.0f, 318.5f});
    const ControlBayBoxLayout* m0 = find_box(l, "TIMBRE");
    const ControlBayBoxLayout* m2 = find_box(l, "FILTER");
    REQUIRE(m0 != nullptr);
    REQUIRE(m2 != nullptr);
    check_near(m0->rect, {24.0f, 63.0f, 128.0f, 239.0f});
    check_near(m2->rect, {396.0f, 63.0f, 500.0f, 239.0f});
    check_near(l.glyph.cell, {148.0f, 63.0f, 376.0f, 239.0f});
    check_near(l.envelope_box, {148.0f, 259.0f, 376.0f, 435.0f});
    CHECK(l.scrollable);
  }
  {
    Rig rig(1344, 756);
    reset_rig(rig);
    build_five(rig.ed());
    rig.reload();
    const ControlBayLayout& l = rig.layout();
    REQUIRE(l.kind == ControlBayLayoutKind::Grid);
    check_near(l.content, {24.0f, 63.0f, 1044.0f, 625.0f});
    REQUIRE(l.boxes.size() == 5);
    check_near(l.boxes[0].rect, {24.0f, 63.0f, 264.0f, 334.0f});
    check_near(l.boxes[1].rect, {284.0f, 63.0f, 524.0f, 334.0f});
    check_near(l.boxes[2].rect, {544.0f, 63.0f, 784.0f, 334.0f});
    check_near(l.boxes[3].rect, {804.0f, 63.0f, 1044.0f, 334.0f});
    check_near(l.boxes[4].rect, {24.0f, 354.0f, 264.0f, 625.0f});
    CHECK_FALSE(l.scrollable);
  }
  {
    Rig rig(800, 500);
    reset_rig(rig);
    build_five(rig.ed());
    rig.reload();
    const ControlBayLayout& l = rig.layout();
    REQUIRE(l.kind == ControlBayLayoutKind::Grid);
    check_near(l.content, {24.0f, 63.0f, 500.0f, 318.5f});
    REQUIRE(l.boxes.size() == 5);
    check_near(l.boxes[0].rect, {24.0f, 63.0f, 252.0f, 239.0f});
    check_near(l.boxes[1].rect, {272.0f, 63.0f, 500.0f, 239.0f});
    check_near(l.boxes[2].rect, {24.0f, 259.0f, 252.0f, 435.0f});
    check_near(l.boxes[3].rect, {272.0f, 259.0f, 500.0f, 435.0f});
    check_near(l.boxes[4].rect, {24.0f, 455.0f, 252.0f, 631.0f});
    CHECK(l.scrollable);
    CHECK(l.content_height == doctest::Approx(568.0f).epsilon(0.01));
  }
  {
    Rig rig(1344, 756);
    reset_rig(rig);
    build_one(rig.ed());
    rig.reload();
    const ControlBayLayout& l = rig.layout();
    REQUIRE(l.kind == ControlBayLayoutKind::Minimal);
    check_near(l.content, {24.0f, 63.0f, 1044.0f, 666.0f});
    REQUIRE(l.minimal_columns.size() == 1);
    const ControlBayMinimalColumn& col = l.minimal_columns[0];
    check_near({col.rect.x0, 0.0f, col.rect.x1, 0.0f}, {36.0f, 0.0f, 304.92f, 0.0f}, 2.0f);
    CHECK(col.rect.cy() == doctest::Approx(l.content.cy()).epsilon(0.01));
    REQUIRE(col.items.size() == 1);
    const ControlBayItemLayout& item = l.items[size_t(col.items[0])];
    CHECK(item.cell.h() == doctest::Approx(113.0f).epsilon(0.02));
    CHECK(item.cell.cx() == doctest::Approx(col.rect.cx()).epsilon(0.01));
    check_near({l.glyph.cell.x0, 0.0f, l.glyph.cell.x1, 0.0f}, {324.92f, 0.0f, 743.08f, 0.0f}, 2.0f);
    CHECK(l.glyph.cell.cx() == doctest::Approx(l.content.cx()).epsilon(0.01));
  }
  {
    Rig rig(800, 500);
    reset_rig(rig);
    build_one(rig.ed());
    rig.reload();
    const ControlBayLayout& l = rig.layout();
    REQUIRE(l.kind == ControlBayLayoutKind::Minimal);
    check_near(l.content, {24.0f, 63.0f, 500.0f, 359.5f});
    REQUIRE(l.minimal_columns.size() == 1);
    const ControlBayMinimalColumn& col = l.minimal_columns[0];
    check_near({col.rect.x0, 0.0f, col.rect.x1, 0.0f}, {30.0f, 0.0f, 190.0f, 0.0f}, 1.0f);
    check_near({l.glyph.cell.x0, 0.0f, l.glyph.cell.x1, 0.0f}, {202.0f, 0.0f, 322.0f, 0.0f}, 1.0f);
    REQUIRE(col.items.size() == 1);
    const ControlBayItemLayout& item = l.items[size_t(col.items[0])];
    CHECK(item.cell.w() == doctest::Approx(66.0f).epsilon(0.02));
    CHECK(item.cell.h() == doctest::Approx(99.0f).epsilon(0.02));
  }
  {
    Rig rig(1344, 756);
    reset_rig(rig);
    build_sixtyfour(rig.ed());
    rig.reload();
    const ControlBayLayout& l = rig.layout();
    REQUIRE(l.kind == ControlBayLayoutKind::Dense);
    REQUIRE(l.boxes.size() == 64);
    check_near(l.boxes[0].rect, {24.0f, 63.0f, 185.6667f, 63.0f + l.boxes[0].rect.h()}, 2.0f);
    check_near(l.boxes[1].rect, {195.6667f, 63.0f, 357.3333f, 63.0f + l.boxes[1].rect.h()}, 2.0f);
    check_near(l.boxes[5].rect, {882.3333f, 63.0f, 1044.0f, 63.0f + l.boxes[5].rect.h()}, 2.0f);
    check_near(l.boxes[6].rect, {24.0f, 63.0f + l.boxes[0].rect.h() + 10.0f, 185.6667f,
                                 63.0f + l.boxes[0].rect.h() + 10.0f + l.boxes[6].rect.h()},
               2.0f);
    CHECK(l.scrollable);
  }
  {
    Rig rig(800, 500);
    reset_rig(rig);
    build_sixtyfour(rig.ed());
    rig.reload();
    const ControlBayLayout& l = rig.layout();
    REQUIRE(l.kind == ControlBayLayoutKind::Dense);
    REQUIRE(l.boxes.size() == 64);
    check_near(l.boxes[0].rect, {24.0f, 63.0f, 176.0f, 63.0f + l.boxes[0].rect.h()}, 2.0f);
    check_near(l.boxes[1].rect, {186.0f, 63.0f, 338.0f, 63.0f + l.boxes[1].rect.h()}, 2.0f);
    check_near(l.boxes[2].rect, {348.0f, 63.0f, 500.0f, 63.0f + l.boxes[2].rect.h()}, 2.0f);
    CHECK(l.scrollable);
  }
}

TEST_CASE("T9a Control Slots stop at 64 so a real 128-control Patch is refused") {
  Rig rig(800, 500);
  reset_rig(rig);
  pmo::Patch p;
  for (uint32_t i = 1; i <= 32; ++i) {
    pmo::PatchModule m;
    m.id = i;
    m.type = "analog_filter";
    for (const pmo::ParamInfo& info : rig.ed().registry().find("analog_filter")->info->params)
      m.params[info.id] = double(info.def);
    p.modules.push_back(std::move(m));
  }
  for (int i = 0; i < 128; ++i) {
    pmo::ExposedControl e;
    e.module = uint32_t(i % 32 + 1);
    e.param = "cutoff";
    e.label = "CUTOFF";
    e.slot = i % 64;
    p.exposed.push_back(std::move(e));
  }
  const std::string text = pmo::save_patch(p);
  const pmo::LoadResult r = rig.ed().load(text);
  CHECK_FALSE(r.ok);
  CHECK(r.error.find("Control Slot") != std::string::npos);
  ensure_evidence();
  std::ofstream out(std::string(PMO_EVIDENCE_DIR) + "/128_controls.txt", std::ios::trunc);
  out << "requested_exposed=128\ncontrol_slots=0..63\nloaded_ok=0\nerror=" << r.error << "\n";
}
