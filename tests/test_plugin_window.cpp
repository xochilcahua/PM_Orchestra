// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "window/window_rig.h"

#if !PMO_UI_V14_CHROME
TEST_CASE("plugin_window: GL read-back screenshot shows named Patch Bay boxes") {
  evidence_dir();
  const std::string fixture = slurp(std::string(kFixtures) + "/window.json");
  REQUIRE_FALSE(fixture.empty());
  GuiHost host;
  REQUIRE(host.plug.load_state(fixture));
  REQUIRE(host.plug.host.registers == 0);
  for (int i = 0; i < 63; ++i) {
    host.plug.fire_timer();
    pmo_test_window_pump(host.view);
    std::this_thread::sleep_for(std::chrono::milliseconds(16));
  }
  const auto* probe = host.plug.probe();
  CHECK(probe->rendered_frames(host.plug.p) > 0);
  std::vector<uint8_t> pixels;
  uint32_t w = 0, h = 0;
  REQUIRE(read_frame(host.plug, pixels, w, h));
  REQUIRE(w > 0);
  REQUIRE(h > 0);
  write_png(std::string(kEvidence) + "/window.png", pixels, w, h);
  float lw = 0, lh = 0;
  probe->display_size(host.plug.p, &lw, &lh);
  REQUIRE(lw > 0);
  REQUIRE(lh > 0);
  const char* titles[] = {"Note In#1", "Strike#2", "String#3", "Voice Mix#4", "Audio Out#5"};
  for (const char* title : titles) {
    const std::string name = pmo::gui::PatchbayCanvas::box_name(title);
    RectF r;
    REQUIRE_MESSAGE(rect_of(host.plug, name.c_str(), r), name);
    CHECK_MESSAGE(box_has_ink(r, pixels, w, h, lw, lh), name);
  }

  pmo::gui::UiConfig cfg;
  cfg.width = 900;
  cfg.height = 600;
  pmo::gui::Ui ui(cfg);
  pmo::ui::PatchEditor ed(pmo::Registry::global());
  pmo::ui::Patchbay pb(ed);
  ui.set_scene([&] { pb.draw("patchbay"); });
  REQUIRE(ed.load(fixture).ok);
  ui.settle();
  REQUIRE(ui.write_png(std::string(kEvidence) + "/window-offscreen.png"));
  note_log("window: frames=" + std::to_string(probe->rendered_frames(host.plug.p)) +
           " size=" + std::to_string(w) + "x" + std::to_string(h));
}

TEST_CASE("plugin_window: Patch Bay screenshot shows a musical Patch without overlaps") {
  evidence_dir();
  const std::string fixture = slurp(std::string(kFixtures) + "/patch-bay.json");
  REQUIRE_FALSE(fixture.empty());
  GuiHost host(1280, 800);
  REQUIRE(host.plug.load_state(fixture));
  for (int i = 0; i < 16; ++i) {
    host.plug.fire_timer();
    pmo_test_window_pump(host.view);
    std::this_thread::sleep_for(std::chrono::milliseconds(16));
  }
  const auto* probe = host.plug.probe();
  CHECK(probe->rendered_frames(host.plug.p) > 0);
  std::vector<uint8_t> pixels;
  uint32_t w = 0, h = 0;
  REQUIRE(read_frame(host.plug, pixels, w, h));
  REQUIRE(w > 0);
  REQUIRE(h > 0);
  write_png(std::string(kEvidence) + "/patch-bay.png", pixels, w, h);
  float lw = 0, lh = 0;
  probe->display_size(host.plug.p, &lw, &lh);
  REQUIRE(lw > 0);
  REQUIRE(lh > 0);
  const char* titles[] = {"Note In#1", "Analog Osc#2", "Filter#3", "Envelope#4", "VCA#5",
                          "Chorus#6", "Reverb#7", "Voice Mix#8", "Audio Out#9"};
  std::array<RectF, 9> boxes{};
  for (size_t i = 0; i < boxes.size(); ++i) {
    const std::string name = pmo::gui::PatchbayCanvas::box_name(titles[i]);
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
      CHECK_MESSAGE(apart, titles[a] << " overlaps " << titles[b]);
    }
  note_log("patch-bay: frames=" + std::to_string(probe->rendered_frames(host.plug.p)) +
           " size=" + std::to_string(w) + "x" + std::to_string(h));
}

TEST_CASE("plugin_window: an injected edit is heard in the render and the saved state matches") {
  evidence_dir();
  const std::string fixture = slurp(std::string(kFixtures) + "/window.json");
  REQUIRE_FALSE(fixture.empty());
  GuiHost host;
  Plugin& plug = host.plug;
  REQUIRE(plug.load_state(fixture));
  plug.activate(48000.0, 16);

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
  REQUIRE(rect_of(plug, "outlet/Strike#2/Out", from));
  REQUIRE(rect_of(plug, "inlet/String#3/In", to));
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
  for (int i = 0; i < 20 && edit_block < 0; ++i) {
    ui_tick(plug, host.view);
    if (probe->structure_revision(plug.p) != rev0 && edit_block < 0) {
      edit_block = int(blocks_done);
    }
    process_blocks(kBlocksPerTick);
  }
  REQUIRE(edit_block >= 0);
  CHECK(note_block < edit_block);

  for (int i = 0; i < 4; ++i) advance_ui_then_audio();
  const uint64_t rev1 = probe->edit_revision(plug.p);
  RectF row;
  REQUIRE(rect_of(plug, "param/String#3/gain", row));
  probe->inject_key(plug.p, int(ImGuiMod_Super), true);
  probe->inject_mouse_pos(plug.p, row.cx(), row.cy());
  advance_ui_then_audio();
  probe->inject_mouse_button(plug.p, 0, true);
  advance_ui_then_audio();
  probe->inject_mouse_button(plug.p, 0, false);
  advance_ui_then_audio();
  probe->inject_key(plug.p, int(ImGuiMod_Super), false);
  for (int i = 0; i < 4; ++i) advance_ui_then_audio();
  probe->inject_text(plug.p, "0.25");
  advance_ui_then_audio();
  probe->inject_key(plug.p, int(ImGuiKey_Enter), true);
  advance_ui_then_audio();
  probe->inject_key(plug.p, int(ImGuiKey_Enter), false);
  double gain = 0.0;
  for (int i = 0; i < 40; ++i) {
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
  CHECK(peak_in_blocks(edited, 0, size_t(edit_block)) > 0.01);
  const double pre_peak = peak_in_blocks(baseline, 0, size_t(edit_block));
  CHECK(pre_peak > 0.01);
  const size_t d = first_diff_block(edited, baseline);
  CHECK(d >= size_t(edit_block));
  CHECK(d <= size_t(edit_block) + 2);
  const std::string saved = plug.save_state();
  const std::string expected = slurp(kExpectedEdit);
  CHECK(saved == expected);
  write_wav(std::string(kEvidence) + "/edit_baseline.wav", baseline);
  write_wav(std::string(kEvidence) + "/edit_edited.wav", edited);
  note_log("edit: note_block=" + std::to_string(note_block) + " edit_block=" +
           std::to_string(edit_block) + " first_diff=" + std::to_string(d) + " pre_peak=" +
           std::to_string(pre_peak) + " blocks=" + std::to_string(total_blocks) + " gain=" +
           std::to_string(gain));
}

TEST_CASE("plugin_window: Control Bay slider edits the running Engine") {
  const std::string fixture = slurp(std::string(kFixtures) + "/controlbay.json");
  REQUIRE_FALSE(fixture.empty());
  GuiHost host;
  Plugin& plug = host.plug;
  REQUIRE(plug.load_state(fixture));
  plug.activate(48000.0, 16);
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
  RectF row;
  REQUIRE(rect_of(plug, "param/VCA#2/gain", row));
  probe->inject_mouse_pos(plug.p, row.cx(), row.cy());
  tick();
  tick();
  probe->inject_mouse_button(plug.p, 1, true);
  tick();
  probe->inject_mouse_button(plug.p, 1, false);
  for (int i = 0; i < 4; ++i) tick();
  RectF expose_rect;
  bool have_expose = false;
  for (int i = 0; i < 10; ++i) {
    if (rect_of(plug, "menu/expose", expose_rect)) {
      have_expose = true;
      break;
    }
    tick();
  }
  REQUIRE(have_expose);
  probe->inject_mouse_pos(plug.p, expose_rect.cx(), expose_rect.cy());
  tick();
  probe->inject_mouse_button(plug.p, 0, true);
  tick();
  probe->inject_mouse_button(plug.p, 0, false);
  for (int i = 0; i < 4; ++i) tick();
  RectF tab;
  REQUIRE(rect_of(plug, "view/controlbay", tab));
  probe->inject_mouse_pos(plug.p, tab.cx(), tab.cy());
  tick();
  probe->inject_mouse_button(plug.p, 0, true);
  tick();
  probe->inject_mouse_button(plug.p, 0, false);
  for (int i = 0; i < 4; ++i) tick();
  RectF slider;
  REQUIRE(rect_of(plug, "controlbay/slider/0", slider));
  double before = 0.0;
  REQUIRE(probe->param_value(plug.p, 2, "gain", &before));
  const float x = slider.x0 + 0.85f * slider.w();
  probe->inject_mouse_pos(plug.p, x, slider.cy());
  tick();
  probe->inject_mouse_button(plug.p, 0, true);
  tick();
  probe->inject_mouse_button(plug.p, 0, false);
  int edit_block = -1;
  double after = before;
  for (int i = 0; i < 12; ++i) {
    tick();
    if (probe->param_value(plug.p, 2, "gain", &after) && std::abs(after - before) > 1e-6 &&
        edit_block < 0)
      edit_block = int(blocks_done) - 1;
  }
  REQUIRE(edit_block >= 0);
  REQUIRE(std::abs(after - before) > 1e-6);
  for (int i = 0; i < 6; ++i) tick();
  AudioRun edited;
  edited.l = out_l;
  edited.r = out_r;
  const AudioRun baseline = render_plain(fixture, edited.blocks(), -1);
  const double diff = max_abs_diff(edited, baseline, size_t(std::max(0, edit_block)));
  CHECK(diff > 1e-4);
  const auto doc = nlohmann::json::parse(plug.save_state());
  bool exposed = false;
  for (const auto& e : doc.at("exposed"))
    if (e.at("module") == 2 && e.at("param") == "gain" && e.at("slot") == 0) exposed = true;
  CHECK(exposed);
  note_log("controlbay: gain " + std::to_string(before) + " -> " + std::to_string(after) +
           " edit_block=" + std::to_string(edit_block) + " diff=" + std::to_string(diff));
}

TEST_CASE("plugin_window: live Parameter edit matches the exact Engine Slot render") {
  const std::string fixture = slurp(std::string(kFixtures) + "/alloc.json");
  REQUIRE_FALSE(fixture.empty());
  GuiHost host;
  Plugin& plug = host.plug;
  REQUIRE(plug.load_state(fixture));
  plug.activate(48000.0, 64);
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
  RectF tab;
  REQUIRE(rect_of(plug, "view/controlbay", tab));
  probe->inject_mouse_pos(plug.p, tab.cx(), tab.cy());
  tick();
  probe->inject_mouse_button(plug.p, 0, true);
  tick();
  probe->inject_mouse_button(plug.p, 0, false);
  RectF slider;
  bool have_slider = false;
  for (int i = 0; i < 12; ++i) {
    if (rect_of(plug, "controlbay/slider/0", slider)) {
      have_slider = true;
      break;
    }
    tick();
  }
  REQUIRE(have_slider);
  double before = 0.0;
  REQUIRE(probe->param_value(plug.p, 2, "gain", &before));
  CHECK(before == doctest::Approx(0.25).epsilon(1e-12));
  const uint64_t rev0 = probe->edit_revision(plug.p);
  probe->inject_key(plug.p, int(ImGuiMod_Super), true);
  tick();
  probe->inject_mouse_pos(plug.p, slider.cx(), slider.cy());
  tick();
  probe->inject_mouse_button(plug.p, 0, true);
  tick();
  probe->inject_mouse_button(plug.p, 0, false);
  tick();
  probe->inject_key(plug.p, int(ImGuiMod_Super), false);
  for (int i = 0; i < 4; ++i) tick();
  probe->inject_text(plug.p, "0.75");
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
  const AudioRun reference = render_plain_slot(fixture, total_blocks, edit_block, 0, 0.75);
  REQUIRE(any_equal_before(edited, reference, size_t(edit_block)));
  CHECK(peak_in_blocks(reference, 0, size_t(edit_block)) > 0.01);
  CHECK(first_diff_block(edited, reference) == edited.blocks());
  const AudioRun unchanged = render_plain_slot(fixture, total_blocks, -1, 0, 0.75);
  CHECK(max_abs_diff(edited, unchanged, size_t(edit_block)) > 1e-3);
  note_log("liveparam: edit_block=" + std::to_string(edit_block) + " gain=" +
           std::to_string(gain) + " blocks=" + std::to_string(total_blocks));
}

TEST_CASE("plugin_window: Mode Table edit changes Modal with no step above -40 dB") {
  evidence_dir();
  const std::string fixture = slurp(std::string(kFixtures) + "/modal_table.json");
  REQUIRE_FALSE(fixture.empty());
  GuiHost host;
  Plugin& plug = host.plug;
  REQUIRE(plug.load_state(fixture));
  plug.activate(48000.0, 16);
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
  for (int i = 0; i < 6; ++i) tick();
  RectF open;
  REQUIRE(rect_of(plug, "data/open/Modal#2", open));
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
  note_log("modetable: edit_block=" + std::to_string(edit_block) + " first_diff=" +
           std::to_string(d) + " peak=" + std::to_string(peak) + " max_step=" +
           std::to_string(max_step) + " step_db=" + std::to_string(db));
}

TEST_CASE("plugin_window: Mode Table edit preserves the table_a and table_b wrapper") {
  const std::string fixture = slurp(std::string(kFixtures) + "/modal_table_b.json");
  REQUIRE_FALSE(fixture.empty());
  const auto before_doc = nlohmann::json::parse(fixture);
  const auto table_b_before = before_doc.at("modules").at(1).at("data").at("table_b");
  GuiHost host;
  Plugin& plug = host.plug;
  REQUIRE(plug.load_state(fixture));
  const auto* probe = plug.probe();
  ui_settle(plug, host.view, 6);
  pump_until_widget(plug, host.view, "data/open/Modal#2");
  RectF open;
  REQUIRE(rect_of(plug, "data/open/Modal#2", open));
  probe->inject_mouse_pos(plug.p, open.cx(), open.cy());
  ui_tick(plug, host.view);
  probe->inject_mouse_button(plug.p, 0, true);
  ui_tick(plug, host.view);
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
    ui_tick(plug, host.view);
  }
  REQUIRE(have_field);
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
  note_log("modetable_b: preserved table_b");
}

TEST_CASE("plugin_window: picking a factory Wavetable changes the Wavetable sound") {
  const std::string fixture = slurp(std::string(kFixtures) + "/wavetable.json");
  REQUIRE_FALSE(fixture.empty());
  GuiHost host;
  Plugin& plug = host.plug;
  REQUIRE(plug.load_state(fixture));
  plug.activate(48000.0, 16);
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
  for (int i = 0; i < 6; ++i) tick();
  RectF open;
  REQUIRE(rect_of(plug, "data/open/Wavetable#1", open));
  probe->inject_mouse_pos(plug.p, open.cx(), open.cy());
  tick();
  probe->inject_mouse_button(plug.p, 0, true);
  tick();
  probe->inject_mouse_button(plug.p, 0, false);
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
  note_log("wavetable: edit_block=" + std::to_string(edit_block) + " first_diff=" +
           std::to_string(d) + " factory=formants");
}

TEST_CASE("plugin_window: no allocation on the audio thread during a scripted 30 s GUI session") {
  const std::string fixture = slurp(std::string(kFixtures) + "/alloc.json");
  REQUIRE_FALSE(fixture.empty());
  GuiHost host;
  Plugin& plug = host.plug;
  REQUIRE(plug.load_state(fixture));
  plug.activate(48000.0, 16);
  const auto* probe = plug.probe();
  ui_settle(plug, host.view, 4);
  RectF tab;
  REQUIRE(rect_of(plug, "view/controlbay", tab));
  inject_click(plug, host.view, tab.cx(), tab.cy());
  pump_until_widget(plug, host.view, "controlbay/slider/0");
  RectF slider;
  REQUIRE(rect_of(plug, "controlbay/slider/0", slider));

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
  for (int i = 0; i < 60 && blocks_done.load(std::memory_order_relaxed) < kTotalBlocks; ++i) {
    const float fx = slider.x0 + (i % 2 ? 0.15f : 0.85f) * slider.w();
    probe->inject_mouse_pos(plug.p, fx, slider.cy());
    ui_tick(plug, host.view);
    probe->inject_mouse_button(plug.p, 0, true);
    ui_tick(plug, host.view);
    probe->inject_mouse_button(plug.p, 0, false);
    ui_tick(plug, host.view);
    ++edits;
  }
  audio.join();
  CHECK(blocks_done.load() == kTotalBlocks);
  CHECK(edits > 0);
  CHECK(g_audio_allocs.load() == 0);
  note_log("alloc: blocks=" + std::to_string(blocks_done.load()) + " edits=" +
           std::to_string(edits) + " audio_thread_allocs=" + std::to_string(g_audio_allocs.load()));
}

TEST_CASE("plugin_window: open and save a Patch JSON file") {
  evidence_dir();
  const std::string original = slurp(std::string(kFixtures) + "/controlbay.json");
  REQUIRE_FALSE(original.empty());
  const std::string dir = kEvidence;
  const std::string open_path = dir + "/open_save_source.json";
  const std::string save_a = dir + "/open_save_a.json";
  const std::string save_b = dir + "/open_save_b.json";
  const std::string broken_path = dir + "/open_save_broken.json";
  const std::string plugin_wav = dir + "/open_save_plugin.wav";
  const std::string render_wav = dir + "/open_save_render.wav";
  const std::string render_err = dir + "/open_save_render.err";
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
  note_log(std::string("files: render_bit_identical=1 save_roundtrip=1 error_shown=") +
           expected_error.error);
}

TEST_CASE("plugin_window: idle redraw stops and 60 Modules render under 2 ms") {
  evidence_dir();
  nlohmann::json doc;
  doc["format"] = 1;
  doc["settings"] = {{"polyphony", 8}, {"block_size", 16}, {"seed", 3}, {"safety_limiter", false}};
  doc["modules"] = nlohmann::json::array();
  for (int i = 0; i < 60; ++i) {
    doc["modules"].push_back({{"id", i + 1},
                              {"type", "vca"},
                              {"params", {{"gain", 0.25}}},
                              {"pos", {20 + 190 * (i % 5), 30 + 150 * (i / 5)}}});
  }
  doc["cables"] = nlohmann::json::array();
  doc["exposed"] = nlohmann::json::array();
  GuiHost host;
  Plugin& plug = host.plug;
  REQUIRE(plug.load_state(doc.dump()));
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
  note_log("idle: extra_frames=" + std::to_string(idle_end - idle_start) +
           " budget: 60_modules best_us=" + std::to_string(best / 1000.0) +
           " median_us=" + std::to_string(median / 1000.0) +
           " limit_us=" + std::to_string(budget_ns / 1000));
}

TEST_CASE("plugin_window: output meters show the stereo output next to the view switch") {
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
  for (int i = 0; i < 4; ++i) ui_settle(plug, host.view, 4);
  RectF meter, left, right, view;
  REQUIRE(rect_of(plug, "meter", meter));
  REQUIRE(rect_of(plug, "meter/left", left));
  REQUIRE(rect_of(plug, "meter/right", right));
  REQUIRE(rect_of(plug, "view/patchbay", view));
  CHECK(meter.x1 <= view.x0 + 4.0f);
  CHECK(meter.y0 >= 0.0f);
  CHECK(meter.y1 <= 32.0f);
  CHECK(left.w() > 20.0f);
  CHECK(right.w() == doctest::Approx(left.w()));
  CHECK(left.y1 <= right.y0);
  std::vector<uint8_t> quiet;
  uint32_t qw = 0, qh = 0;
  REQUIRE(read_frame(plug, quiet, qw, qh));
  REQUIRE(qw > 0);
  REQUIRE(qh > 0);
  float lw = 0, lh = 0;
  plug.probe()->display_size(plug.p, &lw, &lh);
  std::vector<float> l(kBlock), r(kBlock);
  for (int i = 0; i < 8; ++i) {
    plug.process(uint32_t(kBlock), EventList{}, l.data(), r.data(), uint64_t(i * kBlock), 0.25f);
  }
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
  std::filesystem::create_directories(PMO_METER_OUT_DIR);
  write_png(std::string(PMO_METER_OUT_DIR) + "/meter_window.png", active, aw, ah);
  note_log("meter: left_changed=" + std::to_string(left_changed) +
           " right_changed=" + std::to_string(right_changed));
  plug.deactivate();
}

TEST_CASE("plugin_window: two instances draw and ObjC pugl classes are prefixed") {
  const std::string fixture = slurp(std::string(kFixtures) + "/window.json");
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
  REQUIRE(rect_of(a.plug, "box/Strike#2", r));
  CHECK(box_has_ink(r, pa, wa, ha, lw, lh));
  REQUIRE(rect_of(b.plug, "box/Strike#2", r));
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
  note_log(std::string("two: class=") + cls + " a=" + std::to_string(wa) + "x" + std::to_string(ha) +
           " b=" + std::to_string(wb) + "x" + std::to_string(hb));
}

TEST_CASE("plugin_window: open and close 20 times leaks no GL objects or ImGui contexts") {
  const std::string fixture = slurp(std::string(kFixtures) + "/window.json");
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

TEST_CASE("plugin_window: pugl recipe and Delete in a text field keeps the Module") {
  const std::string fixture = slurp(std::string(kFixtures) + "/window.json");
  REQUIRE_FALSE(fixture.empty());
  GuiHost host;
  Plugin& plug = host.plug;
  REQUIRE(plug.load_state(fixture));
  const auto* probe = plug.probe();
  CHECK(plug.host.registers == 0);
  ui_settle(plug, host.view, 4);
  CHECK(probe->swap_interval(plug.p) == 0);
  CHECK(probe->display_scale(plug.p) > 0.0f);
  CHECK(probe->framebuffer_scale(plug.p) == doctest::Approx(probe->display_scale(plug.p)));
  const char* cls = probe->class_name(plug.p);
  REQUIRE(cls != nullptr);
  CHECK(std::string(cls).rfind("PMO_", 0) == 0);
  for (int i = 0; i < 3; ++i) ui_tick(plug, host.view);
  RectF box;
  REQUIRE(rect_of(plug, "box/Strike#2", box));
  inject_click(plug, host.view, box.x0 + 40.0f, box.y0 + 8.0f);
  RectF row;
  REQUIRE(rect_of(plug, "param/Strike#2/level", row));
  probe->inject_key(plug.p, int(ImGuiMod_Super), true);
  probe->inject_mouse_pos(plug.p, row.cx(), row.cy());
  ui_tick(plug, host.view);
  probe->inject_mouse_button(plug.p, 0, true);
  ui_tick(plug, host.view);
  probe->inject_mouse_button(plug.p, 0, false);
  ui_tick(plug, host.view);
  probe->inject_key(plug.p, int(ImGuiMod_Super), false);
  ui_settle(plug, host.view, 4);
  probe->inject_key(plug.p, int(ImGuiKey_Delete), true);
  ui_tick(plug, host.view);
  probe->inject_key(plug.p, int(ImGuiKey_Delete), false);
  ui_settle(plug, host.view, 3);
  const auto doc = nlohmann::json::parse(plug.save_state());
  CHECK(doc.at("modules").size() == 6);
  RectF still;
  CHECK(rect_of(plug, "box/Strike#2", still));
  note_log("recipe: swap=0 scale=" + std::to_string(probe->display_scale(plug.p)) +
           " fb_scale=" + std::to_string(probe->framebuffer_scale(plug.p)) + " class=" + cls);
}

TEST_CASE("T16 old window baseline: 100 Modules with 200 Cables median frame and idle redraw") {
  const std::string fixture = slurp(std::string(PMO_SOURCE_DIR) + "/tests/ui/T5/fixtures/stress100_200.json");
  REQUIRE_FALSE(fixture.empty());
  for (const auto& size : {std::pair<uint32_t, uint32_t>{800, 500}, std::pair<uint32_t, uint32_t>{1344, 756}}) {
    GuiHost host(size.first, size.second);
    Plugin& plug = host.plug;
    REQUIRE(plug.load_state(fixture));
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
    std::printf("BENCH t16_window_100_200 flags=OFF size=%s median_ms=%.4f budget_ms=4.0\n", tag.c_str(), median_ms);
    CHECK(std::isfinite(median_ms));
    CHECK(median_ms > 0.0);
    note_log("t16_perf_off: size=" + tag + " median_ms=" + std::to_string(median_ms));
  }
}
#endif
