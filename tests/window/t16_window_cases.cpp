// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#if PMO_UI_V14_CHROME
#include "window_rig.h"

#include <pmo/analyze/wav.h>
#include <tad/tokens.h>

using namespace pmo::ui;

namespace {

void key_press(Plugin& plug, void* view, ImGuiKey key) {
  plug.probe()->inject_key(plug.p, int(key), true);
  ui_tick(plug, view);
  plug.probe()->inject_key(plug.p, int(key), false);
  ui_tick(plug, view);
}

void key_chord(Plugin& plug, void* view, ImGuiKey mod, ImGuiKey key) {
  plug.probe()->inject_key(plug.p, int(mod), true);
  ui_tick(plug, view);
  key_press(plug, view, key);
  plug.probe()->inject_key(plug.p, int(mod), false);
  ui_tick(plug, view);
}

void fit_window(Plugin& plug, void* view) {
  ui_settle(plug, view, 4);
  key_press(plug, view, ImGuiKey_Home);
  ui_settle(plug, view, 4);
}

void click_widget(Plugin& plug, void* view, const char* name) {
  RectF r;
  REQUIRE_MESSAGE(rect_of(plug, name, r), name);
  inject_click(plug, view, r.cx(), r.cy());
  ui_settle(plug, view, 2);
}

void switch_control_bay(Plugin& plug, void* view) {
  click_widget(plug, view, "topbar/bay/seg/0");
  ui_settle(plug, view, 2);
}

}

TEST_CASE("T16 new window: GL read-back screenshot shows named Patch Bay boxes") {
  evidence_dir();
  const std::string fixture = slurp(std::string(kFixtures) + "/window_v14.json");
  REQUIRE_FALSE(fixture.empty());
  GuiHost host;
  REQUIRE(host.plug.load_state(fixture));
  REQUIRE(host.plug.host.registers == 0);
  key_press(host.plug, host.view, ImGuiKey_N);
  fit_window(host.plug, host.view);
  for (int i = 0; i < 20; ++i) {
    host.plug.fire_timer();
    pmo_test_window_pump(host.view);
  }
  const auto* probe = host.plug.probe();
  CHECK(probe->rendered_frames(host.plug.p) > 0);
  std::vector<uint8_t> pixels;
  uint32_t w = 0, h = 0;
  REQUIRE(read_frame(host.plug, pixels, w, h));
  REQUIRE(w > 0);
  REQUIRE(h > 0);
  write_png(std::string(kEvidence) + "/t16_window_new.png", pixels, w, h);
  float lw = 0, lh = 0;
  probe->display_size(host.plug.p, &lw, &lh);
  REQUIRE(lw > 0);
  REQUIRE(lh > 0);
  for (uint32_t id : {1u, 2u, 3u, 4u, 5u}) {
    const std::string name = "patchbay/box/" + std::to_string(id);
    RectF r;
    REQUIRE_MESSAGE(rect_of(host.plug, name.c_str(), r), name);
    CHECK_MESSAGE(box_has_ink(r, pixels, w, h, lw, lh), name);
    CHECK(r.x0 >= 0.0f);
    CHECK(r.y0 >= 0.0f);
    CHECK(r.x1 <= lw);
    CHECK(r.y1 <= lh);
  }
  const ColorTokens& c = kTokens.themes[0].color;
  auto px = [&](int x, int y) {
    const float sx = float(w) / lw;
    const float sy = float(h) / lh;
    const size_t at = (size_t(std::min(int(float(y) * sy), int(h) - 1)) * size_t(w) +
                       size_t(std::min(int(float(x) * sx), int(w) - 1))) *
                      4;
    return std::array<uint8_t, 3>{pixels[at], pixels[at + 1], pixels[at + 2]};
  };
  const auto top = px(4.0f, 2.0f);
  CHECK(top == std::array<uint8_t, 3>{c.panel.r, c.panel.g, c.panel.b});
  note_log("t16_window: frames=" + std::to_string(probe->rendered_frames(host.plug.p)) +
           " size=" + std::to_string(w) + "x" + std::to_string(h));
}

TEST_CASE("T16 new window: Patch Bay screenshot shows a musical Patch without overlaps") {
  evidence_dir();
  const std::string fixture = slurp(std::string(kFixtures) + "/patch-bay.json");
  REQUIRE_FALSE(fixture.empty());
  GuiHost host(1280, 800);
  REQUIRE(host.plug.load_state(fixture));
  key_press(host.plug, host.view, ImGuiKey_N);
  key_chord(host.plug, host.view, ImGuiMod_Shift, ImGuiKey_A);
  fit_window(host.plug, host.view);
  for (int i = 0; i < 16; ++i) {
    host.plug.fire_timer();
    pmo_test_window_pump(host.view);
  }
  const auto* probe = host.plug.probe();
  CHECK(probe->rendered_frames(host.plug.p) > 0);
  std::vector<uint8_t> pixels;
  uint32_t w = 0, h = 0;
  REQUIRE(read_frame(host.plug, pixels, w, h));
  REQUIRE(w > 0);
  REQUIRE(h > 0);
  write_png(std::string(kEvidence) + "/t16_patch_bay.png", pixels, w, h);
  float lw = 0, lh = 0;
  probe->display_size(host.plug.p, &lw, &lh);
  REQUIRE(lw > 0);
  REQUIRE(lh > 0);
  std::array<RectF, 9> boxes{};
  for (size_t i = 0; i < boxes.size(); ++i) {
    const std::string name = "patchbay/box/" + std::to_string(i + 1);
    REQUIRE_MESSAGE(rect_of(host.plug, name.c_str(), boxes[i]), name);
    CHECK_MESSAGE(box_has_ink(boxes[i], pixels, w, h, lw, lh), name);
    CHECK(boxes[i].x0 >= 0.0f);
    CHECK(boxes[i].y0 >= 0.0f);
    CHECK(boxes[i].x1 <= lw);
    CHECK(boxes[i].y1 <= lh);
  }
  for (size_t a = 0; a < boxes.size(); ++a)
    for (size_t b = a + 1; b < boxes.size(); ++b) {
      const bool apart = boxes[a].x1 <= boxes[b].x0 || boxes[b].x1 <= boxes[a].x0 ||
                         boxes[a].y1 <= boxes[b].y0 || boxes[b].y1 <= boxes[a].y0;
      CHECK_MESSAGE(apart, "boxes " << a + 1 << " and " << b + 1 << " overlap");
    }
  note_log("t16_patch_bay: frames=" + std::to_string(probe->rendered_frames(host.plug.p)) +
           " size=" + std::to_string(w) + "x" + std::to_string(h));
}

TEST_CASE("T16 new window: an injected Cable and Inspector edit are heard and save the expected Patch") {
  evidence_dir();
  const std::string fixture = slurp(std::string(kFixtures) + "/window_v14.json");
  REQUIRE_FALSE(fixture.empty());
  GuiHost host;
  Plugin& plug = host.plug;
  REQUIRE(plug.load_state(fixture));
  plug.activate(48000.0, 16);
  key_press(plug, host.view, ImGuiKey_N);
  fit_window(plug, host.view);

  constexpr uint64_t kBlocksPerTick = 48;
  std::vector<float> out_l, out_r;
  uint64_t blocks_done = 0;
  int note_block = -1;
  auto process_blocks = [&](uint64_t count) {
    for (uint64_t k = 0; k < count; ++k) {
      out_l.resize(size_t(blocks_done + 1) * kBlock, 0.0f);
      out_r.resize(size_t(blocks_done + 1) * kBlock, 0.0f);
      EventList ev;
      if (int(blocks_done) == note_block) ev.note_on(0, 60, 0.8);
      plug.process(uint32_t(kBlock), ev, out_l.data() + blocks_done * kBlock,
                   out_r.data() + blocks_done * kBlock, blocks_done * kBlock);
      ++blocks_done;
    }
  };
  auto advance_ui_then_audio = [&]() {
    ui_tick(plug, host.view);
    process_blocks(kBlocksPerTick);
  };

  ui_settle(plug, host.view, 4);
  process_blocks(kBlocksPerTick);
  const auto* probe = plug.probe();
  const uint64_t rev0 = probe->structure_revision(plug.p);
  RectF from, to;
  REQUIRE(rect_of(plug, "patchbay/box/2/port/outlet/out", from));
  REQUIRE(rect_of(plug, "patchbay/box/3/port/inlet/in", to));
  probe->inject_mouse_pos(plug.p, from.cx(), from.cy());
  advance_ui_then_audio();
  advance_ui_then_audio();
  probe->inject_mouse_button(plug.p, 0, true);
  advance_ui_then_audio();
  for (int i = 1; i <= 10; ++i) {
    const float t = float(i) / 10.0f;
    probe->inject_mouse_pos(plug.p, from.cx() + (to.cx() - from.cx()) * t,
                            from.cy() + (to.cy() - from.cy()) * t);
    advance_ui_then_audio();
  }
  note_block = int(blocks_done);
  process_blocks(1);
  probe->inject_mouse_button(plug.p, 0, false);
  int edit_block = -1;
  for (int i = 0; i < 30 && edit_block < 0; ++i) {
    ui_tick(plug, host.view);
    if (probe->structure_revision(plug.p) != rev0 && edit_block < 0) edit_block = int(blocks_done);
    process_blocks(kBlocksPerTick);
  }
  REQUIRE(edit_block >= 0);
  CHECK(note_block < edit_block);

  for (int i = 0; i < 4; ++i) advance_ui_then_audio();
  const uint64_t rev1 = probe->edit_revision(plug.p);
  RectF box;
  REQUIRE(rect_of(plug, "patchbay/box/3/header", box));
  inject_click(plug, host.view, box.x0 + box.w() * 0.5f, box.cy());
  ui_settle(plug, host.view, 2);
  key_press(plug, host.view, ImGuiKey_N);
  ui_settle(plug, host.view, 2);
  RectF control;
  bool have_control = false;
  for (int i = 0; i < 12; ++i) {
    if (rect_of(plug, "inspector/param/gain/control", control)) {
      have_control = true;
      break;
    }
    ui_tick(plug, host.view);
  }
  REQUIRE(have_control);
  inject_click(plug, host.view, control.cx(), control.cy());
  ui_settle(plug, host.view, 2);
  key_press(plug, host.view, ImGuiKey_Enter);
  RectF edit;
  bool have_edit = false;
  for (int i = 0; i < 12; ++i) {
    if (rect_of(plug, "inspector/param/gain/control/edit", edit)) {
      have_edit = true;
      break;
    }
    ui_tick(plug, host.view);
  }
  REQUIRE(have_edit);
  ui_settle(plug, host.view, 2);
  probe->inject_text(plug.p, "0.25");
  advance_ui_then_audio();
  key_press(plug, host.view, ImGuiKey_Enter);
  double gain = 0.0;
  for (int i = 0; i < 30; ++i) {
    advance_ui_then_audio();
    if (probe->edit_revision(plug.p) != rev1 && probe->param_value(plug.p, 3, "gain", &gain)) break;
  }
  REQUIRE(probe->param_value(plug.p, 3, "gain", &gain));
  CHECK(gain == doctest::Approx(0.25).epsilon(1e-6));
  for (int i = 0; i < 8; ++i) advance_ui_then_audio();

  AudioRun edited;
  edited.l = out_l;
  edited.r = out_r;
  const size_t total_blocks = edited.blocks();
  AudioRun baseline = render_plain(fixture, total_blocks, note_block);
  REQUIRE(any_equal_before(edited, baseline, size_t(edit_block)));
  const size_t d = first_diff_block(edited, baseline);
  CHECK(d >= size_t(edit_block));
  CHECK(d <= size_t(edit_block) + 4);
  CHECK(peak_in_blocks(edited, 0, d) > 0.01);
  const double pre_peak = peak_in_blocks(baseline, 0, d);
  CHECK(pre_peak > 0.01);
  const std::string saved = plug.save_state();
  const std::string expected =
      slurp(std::string(PMO_SOURCE_DIR) + "/tests/window/expected_edit_patch_v14.json");
  CHECK(saved == expected);
  write_wav(std::string(kEvidence) + "/t16_edit_baseline.wav", baseline);
  write_wav(std::string(kEvidence) + "/t16_edit_edited.wav", edited);
  note_log("t16_edit: note_block=" + std::to_string(note_block) + " edit_block=" +
           std::to_string(edit_block) + " first_diff=" + std::to_string(d) +
           " pre_peak=" + std::to_string(pre_peak) + " gain=" + std::to_string(gain));
}

TEST_CASE("T16 new window: Control Bay control edits the running Engine") {
  const std::string fixture = slurp(std::string(kFixtures) + "/alloc.json");
  REQUIRE_FALSE(fixture.empty());
  GuiHost host;
  Plugin& plug = host.plug;
  REQUIRE(plug.load_state(fixture));
  plug.activate(48000.0, 16);
  fit_window(plug, host.view);
  switch_control_bay(plug, host.view);
  const auto* probe = plug.probe();
  std::vector<float> out_l, out_r;
  uint64_t blocks_done = 0;
  auto process_blocks = [&](uint64_t count) {
    for (uint64_t k = 0; k < count; ++k) {
      out_l.resize(size_t(blocks_done + 1) * kBlock, 0.0f);
      out_r.resize(size_t(blocks_done + 1) * kBlock, 0.0f);
      EventList ev;
      plug.process(uint32_t(kBlock), ev, out_l.data() + blocks_done * kBlock,
                   out_r.data() + blocks_done * kBlock, blocks_done * kBlock);
      ++blocks_done;
    }
  };
  auto tick = [&]() {
    ui_tick(plug, host.view);
    process_blocks(1);
  };
  for (int i = 0; i < 4; ++i) tick();
  RectF knob;
  bool have_knob = false;
  for (int i = 0; i < 20; ++i) {
    if (rect_of(plug, "controlbay/control/0/svg", knob)) {
      have_knob = true;
      break;
    }
    tick();
  }
  REQUIRE(have_knob);
  double before = 0.0;
  REQUIRE(probe->param_value(plug.p, 2, "gain", &before));
  const uint64_t rev0 = probe->edit_revision(plug.p);
  probe->inject_mouse_pos(plug.p, knob.cx(), knob.cy());
  tick();
  probe->inject_mouse_button(plug.p, 0, true);
  tick();
  for (int i = 1; i <= 8; ++i) {
    probe->inject_mouse_pos(plug.p, knob.cx(), knob.cy() - float(i) * 4.0f);
    tick();
  }
  probe->inject_mouse_button(plug.p, 0, false);
  double after = before;
  int edit_block = -1;
  for (int i = 0; i < 16; ++i) {
    tick();
    if (probe->edit_revision(plug.p) != rev0 && probe->param_value(plug.p, 2, "gain", &after) &&
        std::abs(after - before) > 1e-6 && edit_block < 0)
      edit_block = int(blocks_done) - 1;
  }
  REQUIRE(edit_block >= 0);
  for (int i = 0; i < 8; ++i) tick();
  AudioRun edited;
  edited.l = out_l;
  edited.r = out_r;
  const AudioRun baseline = render_plain(fixture, edited.blocks(), -1);
  const double diff = max_abs_diff(edited, baseline, size_t(std::max(0, edit_block)));
  CHECK(diff > 1e-4);
  CHECK(probe->param_value(plug.p, 2, "gain", &after));
  CHECK(std::abs(after - before) > 1e-6);
  note_log("t16_controlbay: gain " + std::to_string(before) + " -> " + std::to_string(after) +
           " edit_block=" + std::to_string(edit_block) + " diff=" + std::to_string(diff));
}

TEST_CASE("T16 new window: live Parameter edit matches the exact Engine Slot render") {
  const std::string fixture = slurp(std::string(kFixtures) + "/alloc.json");
  REQUIRE_FALSE(fixture.empty());
  GuiHost host;
  Plugin& plug = host.plug;
  REQUIRE(plug.load_state(fixture));
  plug.activate(48000.0, 64);
  fit_window(plug, host.view);
  switch_control_bay(plug, host.view);
  const auto* probe = plug.probe();
  std::vector<float> out_l, out_r;
  uint64_t blocks_done = 0;
  auto process_blocks = [&](uint64_t count) {
    for (uint64_t k = 0; k < count; ++k) {
      out_l.resize(size_t(blocks_done + 1) * kBlock, 0.0f);
      out_r.resize(size_t(blocks_done + 1) * kBlock, 0.0f);
      EventList ev;
      plug.process(uint32_t(kBlock), ev, out_l.data() + blocks_done * kBlock,
                   out_r.data() + blocks_done * kBlock, blocks_done * kBlock);
      ++blocks_done;
    }
  };
  auto tick = [&]() {
    ui_tick(plug, host.view);
    process_blocks(1);
  };
  for (int i = 0; i < 4; ++i) tick();
  RectF readout;
  bool have_readout = false;
  for (int i = 0; i < 20; ++i) {
    if (rect_of(plug, "controlbay/control/0/readout", readout)) {
      have_readout = true;
      break;
    }
    tick();
  }
  REQUIRE(have_readout);
  double before = 0.0;
  REQUIRE(probe->param_value(plug.p, 2, "gain", &before));
  CHECK(before == doctest::Approx(0.25).epsilon(1e-12));
  const uint64_t rev0 = probe->edit_revision(plug.p);
  probe->inject_mouse_pos(plug.p, readout.cx(), readout.cy());
  tick();
  probe->inject_mouse_button(plug.p, 0, true);
  tick();
  probe->inject_mouse_button(plug.p, 0, false);
  for (int i = 0; i < 4; ++i) tick();
  probe->inject_text(plug.p, "0.5");
  tick();
  probe->inject_key(plug.p, int(ImGuiKey_Enter), true);
  ui_tick(plug, host.view);
  double gain = before;
  int edit_block = -1;
  if (probe->edit_revision(plug.p) != rev0 && probe->param_value(plug.p, 2, "gain", &gain) &&
      gain != before)
    edit_block = int(blocks_done);
  process_blocks(1);
  probe->inject_key(plug.p, int(ImGuiKey_Enter), false);
  for (int i = 0; i < 30 && edit_block < 0; ++i) {
    ui_tick(plug, host.view);
    if (probe->edit_revision(plug.p) != rev0 && probe->param_value(plug.p, 2, "gain", &gain) &&
        gain != before)
      edit_block = int(blocks_done);
    process_blocks(1);
  }
  REQUIRE(edit_block >= 0);
  CHECK(gain == doctest::Approx(0.5).epsilon(1e-12));
  for (int i = 0; i < 20; ++i) tick();
  AudioRun edited;
  edited.l = out_l;
  edited.r = out_r;
  const size_t total_blocks = edited.blocks();
  const AudioRun reference = render_plain_slot(fixture, total_blocks, edit_block, 0, vca_gain_slot(0.5f));
  REQUIRE(any_equal_before(edited, reference, size_t(edit_block)));
  CHECK(peak_in_blocks(reference, 0, size_t(edit_block)) > 0.01);
  CHECK(first_diff_block(edited, reference) == edited.blocks());
  const AudioRun unchanged = render_plain_slot(fixture, total_blocks, -1, 0, vca_gain_slot(0.5f));
  CHECK(max_abs_diff(edited, unchanged, size_t(edit_block)) > 1e-3);
  note_log("t16_liveparam: edit_block=" + std::to_string(edit_block) + " gain=" +
           std::to_string(gain) + " blocks=" + std::to_string(total_blocks));
}

TEST_CASE("T16 new window: Mode Table edit changes Modal with no step above -40 dB") {
  evidence_dir();
  const std::string fixture = slurp(std::string(kFixtures) + "/modal_table.json");
  REQUIRE_FALSE(fixture.empty());
  GuiHost host;
  Plugin& plug = host.plug;
  REQUIRE(plug.load_state(fixture));
  plug.activate(48000.0, 16);
  fit_window(plug, host.view);
  const auto* probe = plug.probe();
  std::vector<float> out_l, out_r;
  uint64_t blocks_done = 0;
  auto process_blocks = [&](uint64_t count) {
    for (uint64_t k = 0; k < count; ++k) {
      out_l.resize(size_t(blocks_done + 1) * kBlock, 0.0f);
      out_r.resize(size_t(blocks_done + 1) * kBlock, 0.0f);
      EventList ev;
      plug.process(uint32_t(kBlock), ev, out_l.data() + blocks_done * kBlock,
                   out_r.data() + blocks_done * kBlock, blocks_done * kBlock);
      ++blocks_done;
    }
  };
  auto tick = [&]() {
    ui_tick(plug, host.view);
    process_blocks(1);
  };
  for (int i = 0; i < 4; ++i) tick();
  RectF open;
  bool have_open = false;
  for (int i = 0; i < 20; ++i) {
    if (rect_of(plug, "patchbay/box/2/header/editor", open)) {
      have_open = true;
      break;
    }
    tick();
  }
  REQUIRE(have_open);
  probe->inject_mouse_pos(plug.p, open.cx(), open.cy());
  tick();
  probe->inject_mouse_button(plug.p, 0, true);
  tick();
  probe->inject_mouse_button(plug.p, 0, false);
  RectF numbers;
  for (int i = 0; i < 20 && !rect_of(plug, "modetable/tab/list", numbers); ++i) tick();
  REQUIRE(rect_of(plug, "modetable/tab/list", numbers));
  probe->inject_mouse_pos(plug.p, numbers.cx(), numbers.cy());
  tick();
  probe->inject_mouse_button(plug.p, 0, true);
  tick();
  probe->inject_mouse_button(plug.p, 0, false);
  RectF field;
  bool have_field = false;
  for (int i = 0; i < 20; ++i) {
    if (rect_of(plug, "modetable/ratio/0", field)) {
      have_field = true;
      break;
    }
    tick();
  }
  REQUIRE(have_field);
  const uint64_t rev0 = probe->edit_revision(plug.p);
  probe->inject_mouse_pos(plug.p, field.cx(), field.cy());
  tick();
  probe->inject_mouse_button(plug.p, 0, true);
  tick();
  probe->inject_mouse_button(plug.p, 0, false);
  for (int i = 0; i < 4; ++i) tick();
  probe->inject_text(plug.p, "1.5");
  tick();
  probe->inject_key(plug.p, int(ImGuiKey_Enter), true);
  int edit_block = -1;
  ui_tick(plug, host.view);
  if (probe->edit_revision(plug.p) != rev0) edit_block = int(blocks_done);
  process_blocks(1);
  probe->inject_key(plug.p, int(ImGuiKey_Enter), false);
  for (int i = 0; i < 20 && edit_block < 0; ++i) {
    ui_tick(plug, host.view);
    if (probe->edit_revision(plug.p) != rev0) edit_block = int(blocks_done);
    process_blocks(1);
  }
  REQUIRE(edit_block >= 0);
  process_blocks(240);
  AudioRun edited;
  edited.l = out_l;
  edited.r = out_r;
  const AudioRun baseline = render_plain(fixture, edited.blocks(), -1);
  REQUIRE(any_equal_before(edited, baseline, size_t(edit_block)));
  const size_t d = first_diff_block(edited, baseline);
  CHECK(d >= size_t(edit_block));
  CHECK(d <= size_t(edit_block) + 2);
  const size_t start = size_t(std::max(0, edit_block - 4)) * kBlock;
  double peak = 0.0;
  for (size_t i = start; i < edited.l.size(); ++i) {
    peak = std::max(peak, std::abs(double(edited.l[i])));
    peak = std::max(peak, std::abs(double(edited.r[i])));
  }
  double max_step = 0.0;
  for (size_t i = std::max<size_t>(start, 1); i < edited.l.size(); ++i) {
    max_step = std::max(max_step, std::abs(double(edited.l[i]) - double(edited.l[i - 1])));
    max_step = std::max(max_step, std::abs(double(edited.r[i]) - double(edited.r[i - 1])));
  }
  REQUIRE(peak > 1e-4);
  const double db = 20.0 * std::log10(max_step / peak);
  CHECK(db <= -40.0);
  note_log("t16_modetable: edit_block=" + std::to_string(edit_block) + " first_diff=" +
           std::to_string(d) + " peak=" + std::to_string(peak) +
           " step_db=" + std::to_string(db));
}

TEST_CASE("T16 new window: Mode Table edit preserves the table_a and table_b wrapper") {
  const std::string fixture = slurp(std::string(kFixtures) + "/modal_table_b.json");
  REQUIRE_FALSE(fixture.empty());
  const auto before_doc = nlohmann::json::parse(fixture);
  const auto table_b_before = before_doc.at("modules").at(1).at("data").at("table_b");
  GuiHost host;
  Plugin& plug = host.plug;
  REQUIRE(plug.load_state(fixture));
  fit_window(plug, host.view);
  const auto* probe = plug.probe();
  pump_until_widget(plug, host.view, "patchbay/box/2/header/editor");
  click_widget(plug, host.view, "patchbay/box/2/header/editor");
  pump_until_widget(plug, host.view, "modetable/tab/list");
  click_widget(plug, host.view, "modetable/tab/list");
  pump_until_widget(plug, host.view, "modetable/ratio/0");
  RectF field;
  REQUIRE(rect_of(plug, "modetable/ratio/0", field));
  const uint64_t rev0 = probe->edit_revision(plug.p);
  probe->inject_mouse_pos(plug.p, field.cx(), field.cy());
  ui_tick(plug, host.view);
  probe->inject_mouse_button(plug.p, 0, true);
  ui_tick(plug, host.view);
  probe->inject_mouse_button(plug.p, 0, false);
  for (int i = 0; i < 4; ++i) ui_tick(plug, host.view);
  probe->inject_text(plug.p, "1.5");
  ui_tick(plug, host.view);
  probe->inject_key(plug.p, int(ImGuiKey_Enter), true);
  for (int i = 0; i < 12 && probe->edit_revision(plug.p) == rev0; ++i) ui_tick(plug, host.view);
  REQUIRE(probe->edit_revision(plug.p) != rev0);
  probe->inject_key(plug.p, int(ImGuiKey_Enter), false);
  ui_settle(plug, host.view, 2);
  const auto after_doc = nlohmann::json::parse(plug.save_state());
  const auto& data = after_doc.at("modules").at(1).at("data");
  REQUIRE(data.contains("table_a"));
  REQUIRE(data.contains("table_b"));
  CHECK(data.at("table_b") == table_b_before);
  CHECK(data.at("table_a").at("modes").at(0).at("ratio") == doctest::Approx(1.5));
  CHECK(data.at("table_a").at("name") == "A");
  note_log("t16_modetable_b: preserved table_b");
}

TEST_CASE("T16 new window: picking a factory Wavetable changes the Wavetable sound") {
  const std::string fixture = slurp(std::string(kFixtures) + "/wavetable.json");
  REQUIRE_FALSE(fixture.empty());
  GuiHost host;
  Plugin& plug = host.plug;
  REQUIRE(plug.load_state(fixture));
  plug.activate(48000.0, 16);
  fit_window(plug, host.view);
  const auto* probe = plug.probe();
  std::vector<float> out_l, out_r;
  uint64_t blocks_done = 0;
  auto process_blocks = [&](uint64_t count) {
    for (uint64_t k = 0; k < count; ++k) {
      out_l.resize(size_t(blocks_done + 1) * kBlock, 0.0f);
      out_r.resize(size_t(blocks_done + 1) * kBlock, 0.0f);
      EventList ev;
      plug.process(uint32_t(kBlock), ev, out_l.data() + blocks_done * kBlock,
                   out_r.data() + blocks_done * kBlock, blocks_done * kBlock);
      ++blocks_done;
    }
  };
  auto tick = [&]() {
    ui_tick(plug, host.view);
    process_blocks(1);
  };
  for (int i = 0; i < 4; ++i) tick();
  RectF open;
  bool have_open = false;
  for (int i = 0; i < 20; ++i) {
    if (rect_of(plug, "patchbay/box/1/header/editor", open)) {
      have_open = true;
      break;
    }
    tick();
  }
  REQUIRE(have_open);
  probe->inject_mouse_pos(plug.p, open.cx(), open.cy());
  tick();
  probe->inject_mouse_button(plug.p, 0, true);
  tick();
  probe->inject_mouse_button(plug.p, 0, false);
  RectF generated;
  for (int i = 0; i < 20 && !rect_of(plug, "wavetable/category/generated", generated); ++i) tick();
  REQUIRE(rect_of(plug, "wavetable/category/generated", generated));
  probe->inject_mouse_pos(plug.p, generated.cx(), generated.cy());
  tick();
  probe->inject_mouse_button(plug.p, 0, true);
  tick();
  probe->inject_mouse_button(plug.p, 0, false);
  for (int i = 0; i < 4; ++i) tick();
  RectF item;
  bool have_item = false;
  for (int i = 0; i < 20; ++i) {
    if (rect_of(plug, "wavetable/item/formants", item)) {
      have_item = true;
      break;
    }
    tick();
  }
  REQUIRE(have_item);
  const uint64_t rev0 = probe->edit_revision(plug.p);
  probe->inject_mouse_pos(plug.p, item.cx(), item.cy());
  tick();
  probe->inject_mouse_button(plug.p, 0, true);
  tick();
  probe->inject_mouse_button(plug.p, 0, false);
  int edit_block = -1;
  for (int i = 0; i < 20 && edit_block < 0; ++i) {
    ui_tick(plug, host.view);
    if (probe->edit_revision(plug.p) != rev0) edit_block = int(blocks_done);
    process_blocks(1);
  }
  REQUIRE(edit_block >= 0);
  process_blocks(40);
  AudioRun edited;
  edited.l = out_l;
  edited.r = out_r;
  const AudioRun baseline = render_plain(fixture, edited.blocks(), -1);
  REQUIRE(any_equal_before(edited, baseline, size_t(edit_block)));
  const size_t d = first_diff_block(edited, baseline);
  CHECK(d >= size_t(edit_block));
  CHECK(d <= size_t(edit_block) + 2);
  CHECK(max_abs_diff(edited, baseline, size_t(edit_block)) > 1e-4);
  const auto doc = nlohmann::json::parse(plug.save_state());
  bool factory_stored = false;
  for (const auto& m : doc.at("modules"))
    if (m.at("id") == 1 && m.at("data") == nlohmann::json{{"factory", "formants"}}) factory_stored = true;
  CHECK(factory_stored);
  note_log("t16_wavetable: edit_block=" + std::to_string(edit_block) + " first_diff=" +
           std::to_string(d) + " factory=formants");
}

TEST_CASE("T16 new window: no allocation on the audio thread during a scripted 30 s GUI session") {
  const std::string fixture = slurp(std::string(kFixtures) + "/alloc.json");
  REQUIRE_FALSE(fixture.empty());
  GuiHost host;
  Plugin& plug = host.plug;
  REQUIRE(plug.load_state(fixture));
  plug.activate(48000.0, 16);
  fit_window(plug, host.view);
  switch_control_bay(plug, host.view);
  const auto* probe = plug.probe();
  RectF knob;
  bool have_knob = false;
  for (int i = 0; i < 20; ++i) {
    if (rect_of(plug, "controlbay/control/0/svg", knob)) {
      have_knob = true;
      break;
    }
    ui_tick(plug, host.view);
  }
  REQUIRE(have_knob);
  constexpr uint64_t kTotalBlocks = 90000;
  std::atomic<uint64_t> blocks_done{0};
  g_audio_allocs.store(0);
  std::thread audio([&] {
    float l[kBlock] = {};
    float r[kBlock] = {};
    float in_l[kBlock] = {};
    float in_r[kBlock] = {};
    float* in_ch[2] = {in_l, in_r};
    float* out_ch[2] = {l, r};
    clap_audio_buffer_t ib{};
    ib.data32 = in_ch;
    ib.channel_count = 2;
    clap_audio_buffer_t ob{};
    ob.data32 = out_ch;
    ob.channel_count = 2;
    EventList none;
    clap_input_events_t in_events = none.iface();
    clap_output_events_t out_events = {nullptr, out_push};
    clap_process_t pr{};
    pr.frames_count = uint32_t(kBlock);
    pr.audio_inputs = &ib;
    pr.audio_inputs_count = 1;
    pr.audio_outputs = &ob;
    pr.audio_outputs_count = 1;
    pr.in_events = &in_events;
    pr.out_events = &out_events;
    for (uint64_t b = 0; b < kTotalBlocks; ++b) {
      pr.steady_time = int64_t(b * kBlock);
      g_audio_hook = true;
      const clap_process_status st = plug.p->process(plug.p, &pr);
      g_audio_hook = false;
      if (st == CLAP_PROCESS_ERROR) break;
      blocks_done.fetch_add(1, std::memory_order_relaxed);
      if ((b & 255) == 0) std::this_thread::sleep_for(std::chrono::microseconds(100));
    }
  });
  int edits = 0;
  const uint64_t rev0 = probe->edit_revision(plug.p);
  for (int i = 0; i < 60 && blocks_done.load(std::memory_order_relaxed) < kTotalBlocks; ++i) {
    probe->inject_mouse_pos(plug.p, knob.cx(), knob.cy());
    ui_tick(plug, host.view);
    probe->inject_mouse_button(plug.p, 0, true);
    ui_tick(plug, host.view);
    probe->inject_mouse_pos(plug.p, knob.cx(), knob.cy() + (i % 2 ? 24.0f : -24.0f));
    ui_tick(plug, host.view);
    probe->inject_mouse_button(plug.p, 0, false);
    ui_tick(plug, host.view);
    if (probe->edit_revision(plug.p) != rev0) ++edits;
  }
  audio.join();
  CHECK(blocks_done.load() == kTotalBlocks);
  CHECK(edits > 0);
  CHECK(g_audio_allocs.load() == 0);
  note_log("t16_alloc: blocks=" + std::to_string(blocks_done.load()) + " edits=" +
           std::to_string(edits) + " audio_thread_allocs=" +
           std::to_string(g_audio_allocs.load()));
}

TEST_CASE("T16 new window: open and save a Patch JSON file") {
  evidence_dir();
  const std::string original = slurp(std::string(kFixtures) + "/controlbay.json");
  REQUIRE_FALSE(original.empty());
  const std::string dir = kEvidence;
  const std::string open_path = dir + "/t16_open_save_source.json";
  const std::string save_a = dir + "/t16_open_save_a.json";
  const std::string save_b = dir + "/t16_open_save_b.json";
  std::remove(save_a.c_str());
  std::remove(save_b.c_str());
  const std::string broken_path = dir + "/t16_open_save_broken.json";
  const std::string plugin_wav = dir + "/t16_open_save_plugin.wav";
  const std::string render_wav = dir + "/t16_open_save_render.wav";
  const std::string render_err = dir + "/t16_open_save_render.err";
  write_text(open_path, original);
  write_text(broken_path,
             R"({"format": 1, "modules": [{"id": 1, "type": "no_such_module"}]})");
  GuiHost host;
  Plugin& plug = host.plug;
  const auto* probe = plug.probe();
  REQUIRE(probe->message != nullptr);
  ui_settle(plug, host.view, 6);
  auto set_path = [&](const std::string& path) {
    RectF r;
    if (!rect_of(plug, "file/path", r)) {
      REQUIRE(rect_of(plug, "topbar/bay/seg/2", r));
      inject_click(plug, host.view, r.cx(), r.cy());
      ui_settle(plug, host.view, 2);
    }
    REQUIRE_MESSAGE(rect_of(plug, "file/path", r), "file/path");
    inject_click(plug, host.view, r.cx(), r.cy());
    probe->inject_text(plug.p, path.c_str());
    ui_settle(plug, host.view, 2);
  };
  auto click = [&](const char* name) {
    RectF r;
    REQUIRE_MESSAGE(rect_of(plug, name, r), name);
    inject_click(plug, host.view, r.cx(), r.cy());
    ui_settle(plug, host.view, 2);
  };
  set_path(open_path);
  click("file/open");
  REQUIRE(probe->message(plug.p) != nullptr);
  CHECK(probe->message(plug.p)[0] == '\0');
  CHECK(plug.save_state() == pmo::save_patch([&] {
          pmo::Patch p;
          REQUIRE(pmo::load_patch(original, pmo::Registry::global(), p).ok);
          return p;
        }()));
  plug.activate(48000.0, 16);
  constexpr size_t kFrames = 4800;
  std::vector<float> l(kFrames), r(kFrames);
  for (size_t at = 0; at < kFrames; at += kBlock) {
    EventList ev;
    plug.process(uint32_t(kBlock), ev, l.data() + at, r.data() + at, at);
  }
  plug.deactivate();
  pmo::analyze::Audio audio;
  audio.sample_rate = 48000.0;
  audio.channels = {l, r};
  std::string err;
  REQUIRE_MESSAGE(pmo::analyze::write_wav(plugin_wav, audio, pmo::analyze::WavFormat::Float32, &err), err);
  const std::string cmd = quoted(kRenderExe) + " " + quoted(open_path) + " --seconds 0.1 --out " +
                          quoted(render_wav) + " > /dev/null 2> " + quoted(render_err);
  REQUIRE_MESSAGE(std::system(cmd.c_str()) == 0, slurp(render_err));
  std::string diff_error;
  CHECK_MESSAGE(wavs_bit_identical(plugin_wav, render_wav, diff_error), diff_error);
  const std::string expected_saved = pmo::save_patch([&] {
    pmo::Patch p;
    REQUIRE(pmo::load_patch(original, pmo::Registry::global(), p).ok);
    return p;
  }());
  set_path(save_a);
  click("file/save");
  CHECK(slurp(save_a) == expected_saved);
  set_path(save_a);
  click("file/open");
  CHECK(probe->message(plug.p)[0] == '\0');
  set_path(save_b);
  click("file/save");
  CHECK(slurp(save_b) == slurp(save_a));
  const std::string before_broken = plug.save_state();
  const std::string broken_text = slurp(broken_path);
  pmo::Patch scratch;
  const pmo::LoadResult expected_error =
      pmo::load_patch(broken_text, pmo::Registry::global(), scratch);
  REQUIRE_FALSE(expected_error.ok);
  set_path(broken_path);
  click("file/open");
  CHECK(std::string(probe->message(plug.p)) == expected_error.error);
  RectF message_rect;
  CHECK(rect_of(plug, "file/message", message_rect));
  CHECK(plug.save_state() == before_broken);
  note_log("t16_files: render_bit_identical=1 save_roundtrip=1 error_shown=" + expected_error.error);
}

TEST_CASE("T16 new window: idle redraw stops and 60 Modules render under 2 ms") {
  evidence_dir();
  nlohmann::json doc;
  doc["format"] = 1;
  doc["settings"] = {{"polyphony", 8}, {"block_size", 16}, {"seed", 3}, {"safety_limiter", false}};
  doc["modules"] = nlohmann::json::array();
  for (int i = 0; i < 60; ++i)
    doc["modules"].push_back({{"id", i + 1},
                              {"type", "vca"},
                              {"params", {{"gain", 0.25}}},
                              {"pos", {20 + 190 * (i % 5), 30 + 150 * (i / 5)}}});
  doc["cables"] = nlohmann::json::array();
  doc["exposed"] = nlohmann::json::array();
  GuiHost host;
  Plugin& plug = host.plug;
  REQUIRE(plug.load_state(doc.dump()));
  fit_window(plug, host.view);
  const auto* probe = plug.probe();
  REQUIRE(probe->last_render_ns != nullptr);
  ui_settle(plug, host.view, 12);
  for (int i = 0; i < 20; ++i) ui_tick(plug, host.view);
  const uint64_t idle_start = probe->rendered_frames(plug.p);
  for (int i = 0; i < 30; ++i) ui_tick(plug, host.view);
  const uint64_t idle_end = probe->rendered_frames(plug.p);
  CHECK(idle_end == idle_start);
  std::vector<uint64_t> samples;
  for (int i = 0; i < 7; ++i) {
    const uint64_t before = probe->rendered_frames(plug.p);
    probe->inject_mouse_pos(plug.p, 80.0f + float(i), 80.0f);
    ui_tick(plug, host.view);
    REQUIRE(probe->rendered_frames(plug.p) > before);
    samples.push_back(probe->last_render_ns(plug.p));
  }
  std::sort(samples.begin(), samples.end());
  const uint64_t best = samples.front();
  const uint64_t median = samples[samples.size() / 2];
  const uint64_t budget_ns = PMO_SANITIZED_BUILD ? 20000000ull : 2000000ull;
  CHECK(best < budget_ns);
  note_log("t16_idle: extra_frames=" + std::to_string(idle_end - idle_start) +
           " 60_modules_best_us=" + std::to_string(best / 1000.0) +
           " median_us=" + std::to_string(median / 1000.0) +
           " limit_us=" + std::to_string(budget_ns / 1000.0));
}

TEST_CASE("T16 new window: Performance Deck output meters show stereo output") {
  const std::string patch = R"({
    "format": 1,
    "settings": {"block_size": 16, "safety_limiter": false},
    "modules": [
      {"id": 1, "type": "analog_osc", "params": {"coarse": 48, "shape": 0, "unison": 0}},
      {"id": 2, "type": "audio_out"}
    ],
    "cables": [
      {"from": {"module": 1, "outlet": "out"}, "to": {"module": 2, "inlet": "left"}},
      {"from": {"module": 1, "outlet": "out"}, "to": {"module": 2, "inlet": "right"}}
    ],
    "exposed": []
  })";
  GuiHost host;
  Plugin& plug = host.plug;
  REQUIRE(plug.load_state(patch));
  plug.activate(48000.0, kBlock);
  fit_window(plug, host.view);
  switch_control_bay(plug, host.view);
  for (int i = 0; i < 4; ++i) ui_settle(plug, host.view, 4);
  RectF meters, left, right;
  REQUIRE(rect_of(plug, "controlbay/deck/meters", meters));
  REQUIRE(rect_of(plug, "controlbay/deck/meters/out_l", left));
  REQUIRE(rect_of(plug, "controlbay/deck/meters/out_r", right));
  CHECK(left.w() > 20.0f);
  CHECK(right.w() == doctest::Approx(left.w()));
  CHECK(left.y1 <= right.y0);
  CHECK(meters.y0 >= 0.0f);
  std::vector<uint8_t> quiet;
  uint32_t qw = 0, qh = 0;
  REQUIRE(read_frame(plug, quiet, qw, qh));
  REQUIRE(qw > 0);
  REQUIRE(qh > 0);
  float lw = 0, lh = 0;
  plug.probe()->display_size(plug.p, &lw, &lh);
  std::vector<float> l(kBlock), r(kBlock);
  for (int i = 0; i < 8; ++i) plug.process(uint32_t(kBlock), EventList{}, l.data(), r.data(), uint64_t(i * kBlock), 0.25f);
  ui_settle(plug, host.view, 4);
  for (int i = 0; i < 4; ++i) ui_tick(plug, host.view);
  std::vector<uint8_t> active;
  uint32_t aw = 0, ah = 0;
  REQUIRE(read_frame(plug, active, aw, ah));
  REQUIRE(aw == qw);
  REQUIRE(ah == qh);
  const int left_changed = box_ink_difference(quiet, active, left, qw, qh, lw, lh);
  const int right_changed = box_ink_difference(quiet, active, right, qw, qh, lw, lh);
  CAPTURE(left_changed);
  CAPTURE(right_changed);
  CHECK(left_changed > 0);
  CHECK(right_changed > 0);
  write_png(std::string(kEvidence) + "/t16_meter_window.png", active, aw, ah);
  note_log("t16_meter: left_changed=" + std::to_string(left_changed) +
           " right_changed=" + std::to_string(right_changed));
  plug.deactivate();
}

TEST_CASE("T16 new window: two instances draw and ObjC pugl classes are prefixed") {
  const std::string fixture = slurp(std::string(kFixtures) + "/window_v14.json");
  REQUIRE_FALSE(fixture.empty());
  GuiHost a;
  GuiHost b;
  REQUIRE(a.plug.load_state(fixture));
  REQUIRE(b.plug.load_state(fixture));
  for (int i = 0; i < 8; ++i) {
    ui_tick(a.plug, a.view);
    ui_tick(b.plug, b.view);
  }
  CHECK(a.plug.probe()->live_imgui_contexts(a.plug.p) == 2);
  CHECK(a.plug.probe()->rendered_frames(a.plug.p) > 0);
  CHECK(b.plug.probe()->rendered_frames(b.plug.p) > 0);
  std::vector<uint8_t> pa, pb;
  uint32_t wa = 0, ha = 0, wb = 0, hb = 0;
  REQUIRE(read_frame(a.plug, pa, wa, ha));
  REQUIRE(read_frame(b.plug, pb, wb, hb));
  REQUIRE(wa > 0);
  REQUIRE(wb > 0);
  float lw = 0, lh = 0;
  a.plug.probe()->display_size(a.plug.p, &lw, &lh);
  RectF r;
  REQUIRE(rect_of(a.plug, "patchbay/box/2", r));
  CHECK(box_has_ink(r, pa, wa, ha, lw, lh));
  REQUIRE(rect_of(b.plug, "patchbay/box/2", r));
  CHECK(box_has_ink(r, pb, wb, hb, lw, lh));
  const char* classes[] = {"PuglWrapperView", "PuglWindow", "PuglOpenGLView",
                           "PuglApplicationDelegate", "PuglWindowDelegate"};
  for (const char* suffix : classes) {
    CHECK_FALSE(pmo_test_objc_class_exists(suffix));
    CHECK(pmo_test_objc_prefixed_class_exists(suffix));
  }
  const char* cls = a.plug.probe()->class_name(a.plug.p);
  REQUIRE(cls != nullptr);
  CHECK(std::string(cls).rfind("PMO_", 0) == 0);
  note_log(std::string("t16_two: class=") + cls + " a=" + std::to_string(wa) + "x" +
           std::to_string(ha) + " b=" + std::to_string(wb) + "x" + std::to_string(hb));
}

TEST_CASE("T16 new window: open and close 20 times leaks no GL objects or ImGui contexts") {
  const std::string fixture = slurp(std::string(kFixtures) + "/window_v14.json");
  REQUIRE_FALSE(fixture.empty());
  Plugin plug;
  REQUIRE(plug.load_state(fixture));
  void* view = pmo_test_window_create(900, 600);
  const auto* gui = plug.ext<clap_plugin_gui_t>(CLAP_EXT_GUI);
  const auto* probe = plug.probe();
  CHECK(probe->live_imgui_contexts(plug.p) == 0);
  CHECK(probe->live_gl_objects(plug.p) == 0);
  for (int i = 0; i < 20; ++i) {
    CAPTURE(i);
    REQUIRE(gui->create(plug.p, CLAP_WINDOW_API_COCOA, false));
    REQUIRE(gui->set_size(plug.p, 900, 600));
    clap_window_t win{};
    win.api = CLAP_WINDOW_API_COCOA;
    win.cocoa = view;
    REQUIRE(gui->set_parent(plug.p, &win));
    REQUIRE(gui->show(plug.p));
    CHECK(probe->live_imgui_contexts(plug.p) == 1);
    for (int k = 0; k < 3; ++k) {
      plug.fire_timer();
      pmo_test_window_pump(view);
    }
    CHECK(probe->live_gl_objects(plug.p) > 0);
    gui->destroy(plug.p);
    CHECK(probe->live_imgui_contexts(plug.p) == 0);
    CHECK(probe->live_gl_objects(plug.p) == 0);
  }
  pmo_test_window_destroy(view);
}

TEST_CASE("T16 new window: Mac view callbacks during shutdown do not touch destroyed state") {
  const std::string fixture = slurp(std::string(kFixtures) + "/window_v14.json");
  REQUIRE_FALSE(fixture.empty());
  Plugin plug;
  REQUIRE(plug.load_state(fixture));
  void* view = pmo_test_window_create(900, 600);
  const auto* gui = plug.ext<clap_plugin_gui_t>(CLAP_EXT_GUI);
  REQUIRE(gui->create(plug.p, CLAP_WINDOW_API_COCOA, false));
  REQUIRE(gui->set_size(plug.p, 900, 600));
  clap_window_t win{};
  win.api = CLAP_WINDOW_API_COCOA;
  win.cocoa = view;
  REQUIRE(gui->set_parent(plug.p, &win));
  REQUIRE(gui->show(plug.p));
  for (int k = 0; k < 3; ++k) {
    plug.fire_timer();
    pmo_test_window_pump(view);
  }
  pmo_test_fire_mac_callbacks_on_pugl_removal(true);
  gui->destroy(plug.p);
  pmo_test_fire_mac_callbacks_on_pugl_removal(false);
  CHECK(plug.probe()->live_imgui_contexts(plug.p) == 0);
  CHECK(plug.probe()->live_gl_objects(plug.p) == 0);
  pmo_test_window_destroy(view);
}

TEST_CASE("T16 new window: pugl recipe and Delete in a text field keeps the Module") {
  const std::string fixture = slurp(std::string(kFixtures) + "/window_v14.json");
  REQUIRE_FALSE(fixture.empty());
  GuiHost host;
  Plugin& plug = host.plug;
  REQUIRE(plug.load_state(fixture));
  fit_window(plug, host.view);
  const auto* probe = plug.probe();
  CHECK(plug.host.registers == 0);
  ui_settle(plug, host.view, 4);
  CHECK(probe->swap_interval(plug.p) == 0);
  CHECK(probe->display_scale(plug.p) > 0.0f);
  CHECK(probe->framebuffer_scale(plug.p) == doctest::Approx(probe->display_scale(plug.p)));
  const char* cls = probe->class_name(plug.p);
  REQUIRE(cls != nullptr);
  CHECK(std::string(cls).rfind("PMO_", 0) == 0);
  RectF box;
  REQUIRE(rect_of(plug, "patchbay/box/2/header", box));
  inject_click(plug, host.view, box.x0 + box.w() * 0.5f, box.cy());
  ui_settle(plug, host.view, 3);
  RectF control;
  bool have_control = false;
  for (int i = 0; i < 12; ++i) {
    if (rect_of(plug, "inspector/param/level/control", control)) {
      have_control = true;
      break;
    }
    ui_tick(plug, host.view);
  }
  REQUIRE(have_control);
  inject_click(plug, host.view, control.cx(), control.cy());
  ui_settle(plug, host.view, 2);
  key_press(plug, host.view, ImGuiKey_Enter);
  RectF edit;
  bool have_edit = false;
  for (int i = 0; i < 12; ++i) {
    if (rect_of(plug, "inspector/param/level/control/edit", edit)) {
      have_edit = true;
      break;
    }
    ui_tick(plug, host.view);
  }
  REQUIRE(have_edit);
  ui_settle(plug, host.view, 2);
  probe->inject_key(plug.p, int(ImGuiKey_Delete), true);
  ui_tick(plug, host.view);
  probe->inject_key(plug.p, int(ImGuiKey_Delete), false);
  ui_settle(plug, host.view, 3);
  const auto doc = nlohmann::json::parse(plug.save_state());
  CHECK(doc.at("modules").size() == 6);
  RectF still;
  CHECK(rect_of(plug, "patchbay/box/2", still));
  note_log("t16_recipe: swap=0 scale=" + std::to_string(probe->display_scale(plug.p)) +
           " fb_scale=" + std::to_string(probe->framebuffer_scale(plug.p)) + " class=" + cls);
}

TEST_CASE("T16 new window performance: 100 Modules with 200 Cables stays under 4 ms and idle redraw is zero") {
  evidence_dir();
  const std::string fixture = slurp(std::string(PMO_SOURCE_DIR) + "/tests/ui/T5/fixtures/stress100_200.json");
  REQUIRE_FALSE(fixture.empty());
  for (const auto& size : {std::pair<uint32_t, uint32_t>{800, 500}, std::pair<uint32_t, uint32_t>{1344, 756}}) {
    GuiHost host(size.first, size.second);
    Plugin& plug = host.plug;
    REQUIRE(plug.load_state(fixture));
    fit_window(plug, host.view);
    const auto* probe = plug.probe();
    ui_settle(plug, host.view, 12);
    for (int i = 0; i < 12; ++i) ui_tick(plug, host.view);
    const uint64_t idle_start = probe->rendered_frames(plug.p);
    for (int i = 0; i < 30; ++i) ui_tick(plug, host.view);
    CHECK(probe->rendered_frames(plug.p) == idle_start);
    std::vector<uint64_t> runs;
    for (int i = 0; i < 9; ++i) {
      probe->inject_mouse_pos(plug.p, 4.0f + float(i), 4.0f);
      ui_tick(plug, host.view);
      runs.push_back(probe->last_render_ns(plug.p));
    }
    std::sort(runs.begin(), runs.end());
    const double median_ms = double(runs[4]) / 1.0e6;
    const std::string tag = std::to_string(size.first) + "x" + std::to_string(size.second);
    const double budget_ms = PMO_SANITIZED_BUILD ? 50.0 : 4.0;
    std::printf("BENCH t16_window_100_200 flags=ON size=%s median_ms=%.4f budget_ms=%.1f\n", tag.c_str(),
                median_ms, budget_ms);
    CHECK(median_ms <= budget_ms);
    note_log("t16_perf_on: size=" + tag + " median_ms=" + std::to_string(median_ms));
  }
}
#endif
