// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <controlbay/envelope.h>
#include <controlbay/lfo.h>
#include <patchbay/patch_editor.h>
#include <pmo/gui/golden.h>
#include <pmo/gui/ui.h>
#include <pmo/registry.h>
#include <tad/font.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <string>
#include <vector>

#include "harness.h"

using namespace pmo::ui;
using t10test::inside;
using t10test::overlaps;

namespace {

struct GoldenLayout {
  Rect envelope;
  Rect lfo_free;
  Rect lfo_tempo;
};

GoldenLayout golden_layout(int width, int height) {
  const float margin = width <= 800 ? 16.0f : 20.0f;
  const float gap = margin;
  const float avail_w = float(width) - 2.0f * margin - gap;
  const float left_w = std::round(avail_w * 0.55f);
  const float right_h = std::floor((float(height) - 2.0f * margin - gap) * 0.5f);
  GoldenLayout l;
  l.envelope = {margin, margin, margin + left_w, float(height) - margin};
  l.lfo_free = {margin + left_w + gap, margin, float(width) - margin, margin + right_h};
  l.lfo_tempo = {margin + left_w + gap, margin + right_h + gap, float(width) - margin, float(height) - margin};
  return l;
}

void check_page_bounds(t10test::Harness& h, const GoldenLayout& l, bool with_tempo = true) {
  const Rect viewport = h.viewport();
  CHECK(inside(l.envelope, viewport));
  CHECK(inside(l.lfo_free, viewport));
  CHECK(inside(l.lfo_tempo, viewport));
  CHECK_FALSE(overlaps(l.envelope, l.lfo_tempo));
  CHECK_FALSE(overlaps(l.envelope, l.lfo_free));
  CHECK_FALSE(overlaps(l.lfo_free, l.lfo_tempo));
  CHECK(inside(h.rect("env/header"), h.rect("env")));
  CHECK(inside(h.rect("env/canvas"), h.rect("env")));
  CHECK(inside(h.rect("env/readout"), h.rect("env")));
  CHECK(inside(h.rect("env/scale"), h.rect("env/header")));
  CHECK(inside(h.rect("env/4s"), h.rect("env/header")));
  CHECK(inside(h.rect("env/fit"), h.rect("env/header")));
  for (int i = 0; i < 5; ++i) CHECK(inside(h.rect("env/cell/" + std::to_string(i)), h.rect("env/readout")));
  for (const char* n : {"env/node/delay", "env/node/attack", "env/node/decay_sustain", "env/node/sustain",
                        "env/node/release"}) {
    CHECK(inside(h.rect(n), h.rect("env/canvas")));
  }
  for (const char* n : {"lfo/header", "lfo/body", "lfo/row", "lfo/shape", "lfo/switcher", "lfo/rate"}) {
    CHECK(inside(h.rect(n), h.rect("lfo")));
  }
  for (const char* n : {"lfo/row", "lfo/shape", "lfo/switcher"}) {
    CHECK(inside(h.rect(n), h.rect("lfo/body")));
  }
  CHECK_FALSE(overlaps(h.rect("lfo/rate"), h.rect("lfo/shape")));
  CHECK_FALSE(overlaps(h.rect("lfo/shape"), h.rect("lfo/switcher")));
  if (with_tempo) {
    for (const char* n : {"lfo_tempo/header", "lfo_tempo/body", "lfo_tempo/row", "lfo_tempo/shape",
                          "lfo_tempo/switcher", "lfo_tempo/division_label", "lfo_tempo/division"}) {
      CHECK(inside(h.rect(n), h.rect("lfo_tempo")));
    }
    CHECK(inside(h.rect("lfo_tempo/row"), h.rect("lfo_tempo/body")));
    CHECK(inside(h.rect("lfo_tempo/division_label"), h.rect("lfo_tempo/row")));
    CHECK(inside(h.rect("lfo_tempo/division"), h.rect("lfo_tempo/row")));
    CHECK_FALSE(overlaps(h.rect("lfo_tempo/shape"), h.rect("lfo_tempo/switcher")));
  }
}

struct GoldenRig {
  t10test::Harness h;
  PatchEditor ed;
  EnvelopeControlState env;
  LfoControlState free_state;
  LfoControlState tempo_state;
  GoldenLayout layout;
  bool open_popup = false;

  GoldenRig(int width, int height, float dpi, ThemeMode mode, std::string_view accent, bool popup)
      : h(width, height, dpi, mode, accent), ed(pmo::Registry::global()), layout(golden_layout(width, height)),
        open_popup(popup) {
    const auto r = ed.load(t10test::slurp(t10test::fixture_path("controls.json")));
    REQUIRE_MESSAGE(r.ok, r.error);
    REQUIRE(ed.patch().modules.size() == 3);
    if (open_popup) {
      free_state.shape.open = true;
      free_state.shape.active = 0;
      free_state.shape.scroll_first = 0;
    }
    h.set_scene([this] {
      draw_envelope("env", layout.envelope, ed, 1, env, h.theme(), h.fonts());
      draw_lfo("lfo", layout.lfo_free, ed, 2, free_state, h.theme(), h.fonts(), h.viewport(), 46.0f);
      if (!open_popup)
        draw_lfo("lfo_tempo", layout.lfo_tempo, ed, 3, tempo_state, h.theme(), h.fonts(), h.viewport(), 46.0f);
    });
    h.settle();
  }
};

void golden_shot(const std::string& name, int width, int height, float dpi, ThemeMode mode, const char* accent,
                 bool popup = false) {
  GoldenRig rig(width, height, dpi, mode, accent, popup);
  t10test::ensure_evidence();
  check_page_bounds(rig.h, rig.layout, !popup);
  if (popup) {
    REQUIRE(rig.h.has("lfo/shape/popup"));
    for (int i = 0; i < 6; ++i) CHECK(rig.h.has("lfo/shape/option/" + std::to_string(i)));
    CHECK(inside(rig.h.rect("lfo/shape/popup"), rig.h.viewport()));
  }
  const std::string out = std::string(PMO_EVIDENCE_DIR) + "/" + name + ".png";
  CHECK(rig.h.write_png(out));
  const std::string golden = std::string(PMO_GOLDEN_DIR) + "/" + name + ".png";
  const std::string diff = std::string(PMO_TEST_TMP_DIR) + "/" + name + "-diff.png";
  const auto res = pmo::gui::check_golden(rig.h.ui().image(), golden, diff, 2);
  CHECK_MESSAGE(res.ok, res.message);
}

}

TEST_CASE("T10 goldens: envelope and LFO controls light at both sizes, one dark sample and the open Shape list") {
  for (const auto& size : {std::pair<int, int>{800, 500}, std::pair<int, int>{1344, 756}}) {
    const std::string tag = std::to_string(size.first) + "x" + std::to_string(size.second);
    golden_shot("controls_light_" + tag + "_1x", size.first, size.second, 1.0f, ThemeMode::Light, "#C93B2B");
    golden_shot("controls_light_" + tag + "_2x", size.first, size.second, 2.0f, ThemeMode::Light, "#C93B2B");
  }
  golden_shot("controls_dark_800x500_1x", 800, 500, 1.0f, ThemeMode::Dark, "#3B6EA5");
  golden_shot("controls_popup_light_800x500_1x", 800, 500, 1.0f, ThemeMode::Light, "#C93B2B", true);
}
