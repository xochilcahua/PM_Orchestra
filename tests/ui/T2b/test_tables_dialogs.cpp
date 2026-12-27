// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <tad/dialogs.h>
#include <tad/popups.h>
#include <tad/tables.h>
#include <tad/tokens.h>

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

#include "harness.h"

using namespace pmo::ui;
using t2btest::Harness;
using t2btest::Rect;
using t2btest::check_px;
using t2btest::count_color;

namespace {

std::string trim(std::string_view s) {
  size_t a = 0, b = s.size();
  while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
  while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
  return std::string(s.substr(a, b - a));
}

bool parse_num(std::string_view s, double& out) {
  const std::string t = trim(s);
  if (t.empty()) return false;
  char* end = nullptr;
  const double v = std::strtod(t.c_str(), &end);
  if (end != t.c_str() + t.size() || !std::isfinite(v)) return false;
  out = v;
  return true;
}

std::string fmt1(double v) {
  char buf[64];
  std::snprintf(buf, sizeof buf, "%.1f", v);
  return buf;
}

TableData compressor_table() {
  TableData d;
  d.columns = {{"BAND", 1.0f}, {"THRESHOLD", 1.7f}, {"RATIO", 1.0f}, {"GAIN", 1.0f}};
  d.rows = {{"LOW", "-20.0", "4.0", "0.0"}, {"MID", "-20.0", "4.0", "0.0"}};
  d.editable = {{false, true, true, true}, {false, true, true, true}};
  return d;
}

TableEditCallback threshold_callback() {
  TableEditCallback cb;
  cb.apply = [](int, int col, std::string_view input, std::string& normalized) {
    double v = 0.0;
    if (!parse_num(input, v)) return false;
    double lo = -60.0, hi = 12.0;
    if (col == 2) { lo = 1.0; hi = 20.0; }
    if (col == 3) { lo = -24.0; hi = 24.0; }
    if (col == 0) return false;
    if (v < lo - 1e-9 || v > hi + 1e-9) return false;
    normalized = fmt1(v);
    return true;
  };
  return cb;
}

}

TEST_CASE("tables lay out columns, edit numeric cells through callbacks and reject invalid input") {
  Harness h(480, 240);
  TableData data = compressor_table();
  TableEditCallback cb = threshold_callback();
  TableState st;
  int changes = 0;
  h.set_scene([&] {
    if (draw_table("tbl", {20, 20, 460, 160}, data, cb, st, h.theme(), h.fonts())) ++changes;
  });
  h.settle();
  const ColorTokens& c = h.theme().colors().color;
  REQUIRE(h.has("tbl"));
  REQUIRE(h.has("tbl/header"));
  REQUIRE(h.has("tbl/header/0"));
  REQUIRE(h.has("tbl/header/3"));
  REQUIRE(h.has("tbl/cell/0/0"));
  REQUIRE(h.has("tbl/cell/1/3"));
  const Rect table = h.rect("tbl");
  const Rect h0 = h.rect("tbl/header/0");
  const Rect h3 = h.rect("tbl/header/3");
  const Rect c00 = h.rect("tbl/cell/0/0");
  const Rect c01 = h.rect("tbl/cell/0/1");
  const Rect c10 = h.rect("tbl/cell/1/0");
  CHECK(h0.x0 >= table.x0);
  CHECK(h3.x1 <= table.x1);
  CHECK(h3.x0 > h0.x0);
  CHECK(c00.y0 >= h0.y1);
  CHECK(c10.y0 >= c00.y0);
  CHECK(c01.x0 > c00.x0);
  check_px(h, int(h0.x1) - 4, int(h0.y0) + 2, c.module_header_bg);
  check_px(h, int(c00.x1) - 4, int(c00.y0) + 2, c.panel);

  h.click("tbl/cell/0/0");
  CHECK(st.edit_row == -1);

  h.click("tbl/cell/0/1");
  REQUIRE(h.has("tbl/cell/0/1/input"));
  CHECK(st.edit_row == 0);
  CHECK(st.edit_col == 1);
  h.type("5");
  h.key_tap(ImGuiKey_Enter);
  CHECK(data.rows[0][1] == "5.0");
  CHECK(changes >= 1);
  CHECK(st.edit_row == -1);
  CHECK_FALSE(st.invalid);
  CHECK_FALSE(h.has("tbl/cell/0/1/input"));

  h.click("tbl/cell/1/1");
  h.type("abc");
  h.key_tap(ImGuiKey_Enter);
  CHECK(data.rows[1][1] == "-20.0");
  CHECK(st.invalid);
  CHECK(st.edit_row == 1);
  REQUIRE(h.has("tbl/cell/1/1/input"));
  CHECK(count_color(h, h.rect("tbl/cell/1/1"), c.status_error) > 0);
  h.key_tap(ImGuiKey_Escape);
  CHECK(st.edit_row == -1);
  CHECK_FALSE(st.invalid);
  CHECK(data.rows[1][1] == "-20.0");

  h.click("tbl/cell/1/2");
  h.type("30");
  h.key_tap(ImGuiKey_Enter);
  CHECK(data.rows[1][2] == "4.0");
  CHECK(st.invalid);
  h.key_tap(ImGuiKey_Backspace);
  h.key_tap(ImGuiKey_Escape);
  CHECK_FALSE(st.invalid);

  h.click("tbl/cell/1/2");
  h.type("2.5");
  h.key_tap(ImGuiKey_Enter);
  CHECK(data.rows[1][2] == "2.5");
  CHECK_FALSE(st.invalid);
}

TEST_CASE("tables support keyboard-only editing and read-only cells") {
  Harness k(320, 140);
  TableData data;
  data.columns = {{"VALUE", 1.0f}};
  data.rows = {{"-20.0"}};
  data.editable = {{true}};
  TableEditCallback cb;
  cb.apply = [](int, int, std::string_view input, std::string& normalized) {
    double v = 0.0;
    if (!parse_num(input, v) || v < -60.0 || v > 60.0) return false;
    normalized = fmt1(v);
    return true;
  };
  TableState st;
  k.set_scene([&] { draw_table("k/tbl", {20, 20, 300, 100}, data, cb, st, k.theme(), k.fonts()); });
  k.settle();
  k.key_tap(ImGuiKey_Tab);
  const Rect cell = k.rect("k/tbl/cell/0/0");
  CHECK(count_color(k, {cell.x0 - 3, cell.y0 - 3, cell.x1 + 3, cell.y1 + 3}, k.theme().colors().color.accent) > 0);
  k.key_tap(ImGuiKey_Enter);
  REQUIRE(k.has("k/tbl/cell/0/0/input"));
  k.type("4.2");
  k.key_tap(ImGuiKey_Enter);
  CHECK(data.rows[0][0] == "4.2");

  Harness ro(320, 140);
  TableData rdata;
  rdata.columns = {{"VALUE", 1.0f}};
  rdata.rows = {{"1.0"}};
  rdata.editable = {{true}};
  TableEditCallback rcb;
  TableState rst;
  ro.set_scene([&] {
    draw_table("r/tbl", {20, 20, 300, 100}, rdata, rcb, rst, ro.theme(), ro.fonts(), true);
  });
  ro.settle();
  ro.click("r/tbl/cell/0/0");
  CHECK(rst.edit_row == -1);
  CHECK(rdata.rows[0][0] == "1.0");
}

TEST_CASE("dialogs centre, colour by token, wrap text and handle click, Escape, Tab and backdrop") {
  Harness h(800, 500);
  DialogState ds;
  DialogSpec spec;
  spec.title = "DELETE PRESET?";
  spec.message = "This cannot be undone.";
  spec.confirm_label = "DELETE";
  spec.cancel_label = "CANCEL";
  spec.danger = true;
  DialogResult last = DialogResult::None;
  h.set_scene([&] {
    const DialogResult r = draw_dialog("dlg", ds, spec, h.theme(), h.fonts(), {0, 0, 800, 500});
    if (r != DialogResult::None) last = r;
  });
  open_dialog(ds);
  h.settle();
  const ColorTokens& c = h.theme().colors().color;
  REQUIRE(h.has("dlg"));
  REQUIRE(h.has("dlg/backdrop"));
  REQUIRE(h.has("dlg/header"));
  REQUIRE(h.has("dlg/body"));
  REQUIRE(h.has("dlg/message"));
  REQUIRE(h.has("dlg/cancel"));
  REQUIRE(h.has("dlg/confirm"));
  const Rect dlg = h.rect("dlg");
  const Rect hdr = h.rect("dlg/header");
  const Rect body = h.rect("dlg/body");
  const Rect msg = h.rect("dlg/message");
  const Rect cancel = h.rect("dlg/cancel");
  const Rect confirm = h.rect("dlg/confirm");
  CHECK(dlg.w() == doctest::Approx(380.0));
  CHECK(dlg.x0 == doctest::Approx(210.0));
  CHECK(h.rect("dlg/backdrop").w() == 800.0);
  CHECK(h.rect("dlg/backdrop").h() == 500.0);
  CHECK(hdr.y0 == dlg.y0);
  CHECK(body.y0 >= hdr.y1);
  CHECK(msg.x0 >= body.x0);
  CHECK(msg.x1 <= body.x1);
  CHECK(cancel.x1 <= confirm.x0);
  CHECK(confirm.x1 <= dlg.x1);
  check_px(h, int(hdr.x0) + 4, int(hdr.y0) + 4, c.module_header_bg);
  check_px(h, int(body.x0) + 4, int(body.y0) + 4, c.panel);
  check_px(h, int(cancel.x0) + 3, int(cancel.y0) + 3, c.button_secondary_bg);
  check_px(h, int(confirm.x0) + 3, int(confirm.y0) + 3, c.accent);

  h.click("dlg/cancel");
  CHECK(last == DialogResult::Cancel);
  CHECK_FALSE(ds.open);

  last = DialogResult::None;
  open_dialog(ds);
  h.settle();
  h.click("dlg/confirm");
  CHECK(last == DialogResult::Confirm);
  CHECK_FALSE(ds.open);

  last = DialogResult::None;
  open_dialog(ds);
  h.settle();
  h.key_tap(ImGuiKey_Escape);
  CHECK(last == DialogResult::Cancel);
  CHECK_FALSE(ds.open);

  last = DialogResult::None;
  spec.danger = false;
  open_dialog(ds);
  h.settle();
  h.key_tap(ImGuiKey_Enter);
  CHECK(last == DialogResult::Confirm);
  CHECK_FALSE(ds.open);

  last = DialogResult::None;
  open_dialog(ds);
  h.settle();
  h.key_tap(ImGuiKey_Tab);
  h.key_tap(ImGuiKey_Tab);
  h.key_tap(ImGuiKey_Enter);
  CHECK(last == DialogResult::Confirm);
  CHECK_FALSE(ds.open);

  last = DialogResult::None;
  open_dialog(ds);
  h.settle();
  h.click(5, 5);
  CHECK(last == DialogResult::Cancel);
  CHECK_FALSE(ds.open);

  spec.message =
      "THIS IS A VERY LONG MESSAGE THAT MUST WRAP ACROSS SEVERAL LINES WITHOUT CLIPPING ANY TEXT INSIDE THE DIALOG "
      "BODY OR ITS BUTTONS.";
  open_dialog(ds);
  h.settle();
  const Rect long_dlg = h.rect("dlg");
  const Rect long_body = h.rect("dlg/body");
  const Rect long_msg = h.rect("dlg/message");
  CHECK(long_dlg.h() > dlg.h());
  CHECK(long_msg.x0 >= long_body.x0);
  CHECK(long_msg.x1 <= long_body.x1);
  CHECK(long_msg.y0 >= long_body.y0);
  CHECK(long_msg.y1 <= long_body.y1);
  h.click("dlg/cancel");
}

TEST_CASE("folder dialog quick folders, empty confirm, cancel, confirm and Escape") {
  Harness h(800, 500);
  FolderDialogState fs;
  FolderDialogResult last;
  h.set_scene([&] {
    const FolderDialogResult r = draw_folder_dialog("fld", fs, h.theme(), h.fonts(), {0, 0, 800, 500});
    if (r.result != DialogResult::None) last = r;
  });
  auto reset = [&] { last = {}; };
  open_folder_dialog(fs, "~/Documents/PM Orchestra");
  h.settle();
  const ColorTokens& c = h.theme().colors().color;
  REQUIRE(h.has("fld"));
  REQUIRE(h.has("fld/header"));
  REQUIRE(h.has("fld/body"));
  REQUIRE(h.has("fld/message"));
  REQUIRE(h.has("fld/path"));
  REQUIRE(h.has("fld/quick/0"));
  REQUIRE(h.has("fld/quick/1"));
  REQUIRE(h.has("fld/quick/2"));
  REQUIRE(h.has("fld/cancel"));
  REQUIRE(h.has("fld/confirm"));
  const Rect fld = h.rect("fld");
  CHECK(fld.w() == doctest::Approx(380.0));
  CHECK(fs.path == "~/Documents/PM Orchestra");
  check_px(h, int(h.rect("fld/header").x0) + 4, int(h.rect("fld/header").y0) + 4, c.module_header_bg);
  h.click("fld/quick/1");
  CHECK(fs.path == "~/Music/PM Orchestra Library");
  h.click("fld/confirm");
  CHECK(last.result == DialogResult::Confirm);
  CHECK(last.path == "~/Music/PM Orchestra Library");
  CHECK_FALSE(fs.open);

  reset();
  open_folder_dialog(fs, "~/Documents/PM Orchestra");
  h.settle();
  h.click("fld/cancel");
  CHECK(last.result == DialogResult::Cancel);
  CHECK_FALSE(fs.open);

  reset();
  open_folder_dialog(fs, "   ");
  h.settle();
  h.click("fld/confirm");
  CHECK(last.result == DialogResult::None);
  CHECK(fs.open);
  CHECK(fs.invalid);
  CHECK(count_color(h, {h.rect("fld/path").x0, h.rect("fld/path").y0, h.rect("fld/path").x1,
                        h.rect("fld/path").y1},
                    c.status_error) > 0);
  h.key_tap(ImGuiKey_Escape);
  CHECK(last.result == DialogResult::Cancel);
  CHECK_FALSE(fs.open);
}

TEST_CASE("Add-Module modal searches, groups, scrolls and handles Up Down Enter Esc Tab and click") {
  const std::vector<AddModuleItem> items = {
      {"analog_osc", "ANALOG OSC", "OSCILLATORS", "analog_osc"},
      {"operator", "OPERATOR", "OSCILLATORS", "operator"},
      {"filter", "FILTER", "FILTERS", "filter"},
      {"eq", "EQ", "FILTERS", "eq"},
      {"delay", "DELAY", "EFFECTS", "delay"},
      {"reverb", "REVERB", "EFFECTS", "reverb"},
  };
  Harness h(800, 500);
  AddModuleModalState st;
  std::string picked;
  h.set_scene([&] {
    const std::string id = draw_add_module_modal("add", st, items, h.theme(), h.fonts(), {0, 0, 800, 500});
    if (!id.empty()) picked = id;
  });
  open_add_module_modal(st, 200, 100);
  h.settle();
  const ColorTokens& c = h.theme().colors().color;
  REQUIRE(h.has("add"));
  REQUIRE(h.has("add/header"));
  REQUIRE(h.has("add/search"));
  REQUIRE(h.has("add/list"));
  REQUIRE(h.has("add/group/0"));
  REQUIRE(h.has("add/group/1"));
  REQUIRE(h.has("add/group/2"));
  REQUIRE(h.has("add/item/analog_osc"));
  REQUIRE(h.has("add/item/reverb"));
  const Rect modal = h.rect("add");
  CHECK(modal.w() == doctest::Approx(252.0));
  CHECK(modal.x0 >= 0.0f);
  CHECK(modal.x1 <= 800.0f);
  CHECK(modal.y0 >= 0.0f);
  CHECK(modal.y1 <= 500.0f);
  check_px(h, int(h.rect("add/header").x0) + 4, int(h.rect("add/header").y0) + 4, c.module_header_bg);
  const Rect active = h.rect("add/item/analog_osc");
  check_px(h, int(active.x0) + 3, int(active.y0) + 3, c.button_primary_bg);

  h.click("add/item/filter");
  CHECK(picked == "filter");
  CHECK_FALSE(st.open);

  picked.clear();
  open_add_module_modal(st, 200, 100);
  h.settle();
  h.type("filt");
  CHECK(h.has("add/item/filter"));
  CHECK_FALSE(h.has("add/item/analog_osc"));
  CHECK_FALSE(h.has("add/item/delay"));
  h.key_tap(ImGuiKey_Enter);
  CHECK(picked == "filter");
  CHECK_FALSE(st.open);

  picked.clear();
  open_add_module_modal(st, 200, 100);
  h.settle();
  h.key_tap(ImGuiKey_Escape);
  CHECK(st.open == false);
  CHECK(picked.empty());

  open_add_module_modal(st, 200, 100);
  h.settle();
  h.key_tap(ImGuiKey_Tab);
  CHECK_FALSE(st.open);

  picked.clear();
  open_add_module_modal(st, 200, 100);
  h.settle();
  h.type("zzz");
  REQUIRE(h.has("add/empty"));
  CHECK_FALSE(h.has("add/item/filter"));
  h.key_tap(ImGuiKey_Enter);
  CHECK(st.open);
  CHECK(picked.empty());
  h.key_tap(ImGuiKey_Escape);
  CHECK_FALSE(st.open);

  picked.clear();
  open_add_module_modal(st, 200, 100);
  h.settle();
  h.key_tap(ImGuiKey_DownArrow);
  CHECK(st.active == 1);
  h.key_tap(ImGuiKey_UpArrow);
  CHECK(st.active == 0);
  h.key_tap(ImGuiKey_UpArrow);
  CHECK(st.active == 0);
  h.key_tap(ImGuiKey_DownArrow);
  h.key_tap(ImGuiKey_DownArrow);
  CHECK(st.active == 2);
  h.key_tap(ImGuiKey_Enter);
  CHECK(picked == "filter");

  std::vector<AddModuleItem> many;
  for (int i = 0; i < 30; ++i) {
    const int g = i / 10;
    many.push_back({"m" + std::to_string(i), "MODULE " + std::to_string(i), "G" + std::to_string(g), "filter"});
  }
  Harness scroll(800, 500);
  AddModuleModalState ms;
  std::string mpick;
  scroll.set_scene([&] {
    const std::string id = draw_add_module_modal("many", ms, many, scroll.theme(), scroll.fonts(), {0, 0, 800, 500});
    if (!id.empty()) mpick = id;
  });
  open_add_module_modal(ms, 100, 40);
  scroll.settle();
  CHECK(scroll.rect("many").h() <= 400.5f);
  for (int i = 0; i < 20; ++i) scroll.key_tap(ImGuiKey_DownArrow);
  CHECK(ms.active == 20);
  REQUIRE(scroll.has("many/item/m20"));
  CHECK_FALSE(scroll.has("many/item/m0"));
  const Rect list = scroll.rect("many/list");
  const Rect row = scroll.rect("many/item/m20");
  CHECK(row.y0 >= list.y0);
  CHECK(row.y1 <= list.y1 + 0.5f);
  scroll.key_tap(ImGuiKey_Enter);
  CHECK(mpick == "m20");

  Harness clamp(800, 500);
  AddModuleModalState cs;
  clamp.set_scene([&] { draw_add_module_modal("cl", cs, items, clamp.theme(), clamp.fonts(), {0, 0, 800, 500}); });
  open_add_module_modal(cs, 790, 490);
  clamp.settle();
  const Rect cr = clamp.rect("cl");
  CHECK(cr.x0 >= 0.0f);
  CHECK(cr.y0 >= 0.0f);
  CHECK(cr.x1 <= 800.0f);
  CHECK(cr.y1 <= 500.0f);
}


TEST_CASE("folder dialog omits the prototype note and keeps quick paths as written") {
  Harness h(800, 500);
  FolderDialogState fs;
  h.set_scene([&] { draw_folder_dialog("fld", fs, h.theme(), h.fonts(), {0, 0, 800, 500}); });
  open_folder_dialog(fs, "~/Documents/PM Orchestra");
  h.settle();
  const ColorTokens& c = h.theme().colors().color;
  REQUIRE(h.has("fld/message"));
  const Rect msg = h.rect("fld/message");
  const float sz = h.theme().font_size(pmo::ui::FontSize::Body);
  const char* short_message = "Select a preset library directory:";
  const float expected_w =
      h.fonts().ui->CalcTextSizeA(sz, FLT_MAX, 0.0f, short_message, short_message + std::strlen(short_message)).x;
  int tail_ink = 0;
  for (int y = int(msg.y0); y < int(msg.y1); ++y) {
    for (int x = int(msg.x0 + expected_w + 8.0f); x < int(msg.x1); ++x) {
      const auto p = h.px(x, y);
      if (std::abs(int(p.r) - int(c.panel.r)) > 12 || std::abs(int(p.g) - int(c.panel.g)) > 12 ||
          std::abs(int(p.b) - int(c.panel.b)) > 12)
        ++tail_ink;
    }
  }
  CHECK(tail_ink == 0);
  REQUIRE(h.has("fld/quick/1"));
  const Rect q1 = h.rect("fld/quick/1");
  const float s = h.theme().scale();
  const float qsz = h.theme().font_size(pmo::ui::FontSize::Label);
  const char* quick = "~/Music/PM Orchestra Library";
  const ImVec2 qts = h.fonts().mono_bold->CalcTextSizeA(qsz, FLT_MAX, 0.0f, quick, quick + std::strlen(quick));
  const float text_top = q1.y0 + (q1.h() - qts.y) * 0.5f;
  int top_ink = 0;
  for (int y = int(text_top); y < int(text_top + qts.y * 0.5f); ++y) {
    for (int x = int(q1.x0 + 27.0f * s); x < int(q1.x1); ++x) {
      const auto p = h.px(x, y);
      if (p.r < 180 && p.g < 180 && p.b < 180) ++top_ink;
    }
  }
  CHECK(top_ink < 190);
}
