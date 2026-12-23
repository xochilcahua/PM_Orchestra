// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <controlbay/envelope.h>
#include <envelope/envelope.h>
#include <patchbay/patch_editor.h>
#include <pmo/gui/ui.h>
#include <pmo/registry.h>
#include <pmo/testing/module_rig.h>
#include <tad/font.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

#include "harness.h"

using namespace pmo::ui;
using t10test::check_px;
using t10test::check_rect_near;
using t10test::count_color;
using t10test::Harness;
using t10test::inside;

namespace {

double round3(double v) { return std::round(v * 1000.0) / 1000.0; }

double pow_round(double v, double p) { return std::pow(v, p); }

EnvelopeValues defaults() { return EnvelopeValues{}; }

EnvelopeValues applied_values() {
  return EnvelopeValues{0.2, 0.4, 0.3, 0.6, 0.5, 0.2, -0.2, 0.4};
}

void apply_params(PatchEditor& ed, const EnvelopeValues& v) {
  ed.set_param(1, "delay", v.delay);
  ed.set_param(1, "attack", v.attack);
  ed.set_param(1, "decay", v.decay);
  ed.set_param(1, "sustain", v.sustain);
  ed.set_param(1, "release", v.release);
  ed.set_param(1, "attack_curve", v.attack_curve);
  ed.set_param(1, "decay_curve", v.decay_curve);
  ed.set_param(1, "release_curve", v.release_curve);
}

struct RenderedEnvelope {
  EnvelopeGeometry geometry;
  std::vector<float> out;
};

RenderedEnvelope render_envelope(const EnvelopeValues& v) {
  pmo::testing::ModuleRig rig = pmo::testing::ModuleRig::of<pmo::envelope::Envelope>();
  const int gate_frames = 3000;
  const int frames = 4800;
  std::vector<float> gate(size_t(frames), 0.0f);
  for (int i = 0; i < gate_frames; ++i) gate[size_t(i)] = 1.0f;
  rig.set_inlet(pmo::envelope::EnvelopeInfo::kGate, pmo::testing::LaneSignals{gate});
  auto set = [&](int idx, double value) {
    rig.set_param(idx, pmo::testing::LaneSignals{std::vector<float>(size_t(frames), float(value))});
  };
  set(pmo::envelope::EnvelopeInfo::kDelay, v.delay);
  set(pmo::envelope::EnvelopeInfo::kAttack, v.attack);
  set(pmo::envelope::EnvelopeInfo::kDecay, v.decay);
  set(pmo::envelope::EnvelopeInfo::kSustain, v.sustain);
  set(pmo::envelope::EnvelopeInfo::kRelease, v.release);
  set(pmo::envelope::EnvelopeInfo::kAttackCurve, v.attack_curve);
  set(pmo::envelope::EnvelopeInfo::kDecayCurve, v.decay_curve);
  set(pmo::envelope::EnvelopeInfo::kReleaseCurve, v.release_curve);
  set(pmo::envelope::EnvelopeInfo::kVelocityAmount, 1.0);
  const pmo::testing::RigResult res = rig.run(frames);
  RenderedEnvelope out;
  out.out = res.outlets[0][0];
  out.geometry = compute_envelope_geometry({20.0f, 20.0f, 460.0f, 300.0f}, v, 4.0f, 1.0f);
  return out;
}

double expected_x(float canvas_x0, float usable_w, float pad_left, double t, double span) {
  const double n = t <= 0.0 ? 0.0 : pow_round(std::min(1.0, t / span), 0.72);
  return double(canvas_x0) + double(pad_left) + n * double(usable_w);
}

EnvelopeValues lfo_guard_values() {
  return EnvelopeValues{0.5, 0.5, 0.5, 0.5, 0.5, 0.0, 0.0, 0.0};
}

class EnvRig {
 public:
  EnvRig(int width, int height, Rect box_rect, float dpi = 1.0f, ThemeMode mode = ThemeMode::Light,
         std::string_view accent = "#C93B2B")
      : h(width, height, dpi, mode, accent), ed(pmo::Registry::global()), box(box_rect) {
    const auto r = ed.load(t10test::slurp(t10test::fixture_path("controls.json")));
    REQUIRE_MESSAGE(r.ok, r.error);
    REQUIRE(ed.patch().modules.size() == 3);
    ed.on_edit = [this](const Edit& e) {
      if (e.kind == Edit::Parameter) edits.push_back(e);
    };
    state.on_message = [this](std::string_view m) { messages.emplace_back(m); };
    h.set_scene([this] {
      draw_envelope("env", box, ed, 1, state, h.theme(), h.fonts());
    });
    h.settle();
  }

  EnvelopeValues values() const { return read_envelope_values(ed, 1); }
  EnvelopeGeometry geom() const {
    return compute_envelope_geometry(box, values(), state.view_span, h.theme().scale());
  }
  void apply(const EnvelopeValues& v) {
    apply_params(ed, v);
    h.settle();
  }
  double param(const char* name) const {
    const auto* m = ed.find_module(1);
    REQUIRE(m != nullptr);
    return m->params.at(name);
  }
  void clear() {
    edits.clear();
    messages.clear();
    state.message.clear();
  }
  bool edited(const char* name) const {
    return std::any_of(edits.begin(), edits.end(), [&](const Edit& e) {
      return e.module == 1 && e.param == name;
    });
  }
  void type_cell(int cell, const std::string& text) {
    h.click("env/cell/" + std::to_string(cell));
    REQUIRE(h.has("env/edit"));
    h.type(text);
    h.key_tap(ImGuiKey_Enter);
    h.settle();
  }

  Harness h;
  PatchEditor ed;
  EnvelopeControlState state;
  Rect box;
  std::vector<Edit> edits;
  std::vector<std::string> messages;
  int unused = 0;
};

TEST_CASE("T10 envelope curve shapes equal the rendered Envelope Module output") {
  const EnvelopeValues v{0.0, 0.02, 0.02, 0.5, 0.02, 0.8, -0.6, 0.9};
  const RenderedEnvelope rendered = render_envelope(v);
  const EnvelopeGeometry& g = rendered.geometry;
  REQUIRE(g.attack_px.size() == 41);
  REQUIRE(g.decay_px.size() == 41);
  REQUIRE(g.release_px.size() == 41);
  REQUIRE(rendered.out.size() == 4800);

  for (int s = 1; s <= 40; ++s) {
    const int idx = 24 * s - 1;
    const float level = (g.base_y - g.attack_px[size_t(s)].y) / g.usable_h;
    CHECK(level == doctest::Approx(rendered.out[size_t(idx)]).epsilon(0.0005));
  }
  for (int s = 1; s <= 40; ++s) {
    const int idx = 960 + 24 * s - 1;
    const float level = (g.base_y - g.decay_px[size_t(s)].y) / g.usable_h;
    CHECK(level == doctest::Approx(rendered.out[size_t(idx)]).epsilon(0.0005));
  }
  for (int s = 1; s <= 40; ++s) {
    const int idx = 3000 + 24 * s - 1;
    const float level = (g.base_y - g.release_px[size_t(s)].y) / g.usable_h;
    CHECK(level == doctest::Approx(rendered.out[size_t(idx)]).epsilon(0.0005));
  }

  const double attack_mid = envelope_curve_value(EnvelopeCurveKind::Attack, 0.5, 0.8);
  const double decay_mid = envelope_curve_value(EnvelopeCurveKind::Decay, 0.5, -0.6);
  const double release_mid = envelope_curve_value(EnvelopeCurveKind::Release, 0.5, 0.9);
  const float attack_level = (g.base_y - g.attack_px[20].y) / g.usable_h;
  const float decay_level = (g.base_y - g.decay_px[20].y) / g.usable_h;
  const float release_level = (g.base_y - g.release_px[20].y) / g.usable_h;
  CHECK(attack_level == doctest::Approx(attack_mid).epsilon(0.0005));
  CHECK(decay_level == doctest::Approx(1.0 + (0.5 - 1.0) * decay_mid).epsilon(0.0005));
  CHECK(release_level == doctest::Approx(0.5 * (1.0 - release_mid)).epsilon(0.0005));
  CHECK(rendered.out[479] == doctest::Approx(attack_mid).epsilon(0.0005));
  CHECK(rendered.out[1439] == doctest::Approx(1.0 - 0.5 * decay_mid).epsilon(0.0005));
  CHECK(rendered.out[3479] == doctest::Approx(0.5 * (1.0 - release_mid)).epsilon(0.0005));

  CHECK(envelope_curve_value(EnvelopeCurveKind::Attack, 0.0, 1.0) == doctest::Approx(0.0));
  CHECK(envelope_curve_value(EnvelopeCurveKind::Attack, 1.0, 1.0) == doctest::Approx(1.0));
  CHECK(envelope_curve_value(EnvelopeCurveKind::Attack, 0.5, 0.0) == doctest::Approx(0.5));
  CHECK(envelope_curve_value(EnvelopeCurveKind::Attack, 0.5, 1.0) > 0.7);
  CHECK(envelope_curve_value(EnvelopeCurveKind::Decay, 0.5, 1.0) < 0.3);
  CHECK(envelope_curve_value(EnvelopeCurveKind::Attack, 2.0, -1.0) == doctest::Approx(1.0));
  CHECK(envelope_curve_value(EnvelopeCurveKind::Attack, -1.0, 1.0) == doctest::Approx(0.0));

  const EnvelopeValues neg{0.0, 0.02, 0.02, 0.7, 0.02, -0.7, 0.4, -0.5};
  const RenderedEnvelope negr = render_envelope(neg);
  for (int s = 1; s <= 40; ++s) {
    const float attack = (negr.geometry.base_y - negr.geometry.attack_px[size_t(s)].y) / negr.geometry.usable_h;
    const float decay = (negr.geometry.base_y - negr.geometry.decay_px[size_t(s)].y) / negr.geometry.usable_h;
    const float release =
        (negr.geometry.base_y - negr.geometry.release_px[size_t(s)].y) / negr.geometry.usable_h;
    CHECK(attack == doctest::Approx(negr.out[size_t(24 * s - 1)]).epsilon(0.0005));
    CHECK(decay == doctest::Approx(negr.out[size_t(960 + 24 * s - 1)]).epsilon(0.0005));
    CHECK(release == doctest::Approx(negr.out[size_t(3000 + 24 * s - 1)]).epsilon(0.0005));
  }
}

TEST_CASE("T10 envelope format, parse and span helpers follow the prototype constants") {
  CHECK(format_envelope_time(0.0) == "0ms");
  CHECK(format_envelope_time(0.009) == "9ms");
  CHECK(format_envelope_time(0.25) == "250ms");
  CHECK(format_envelope_time(1.0) == "1.00s");
  CHECK(format_envelope_time(2.5) == "2.50s");
  CHECK(format_envelope_time(10.0) == "10.0s");
  CHECK(format_envelope_time(30.0) == "30.0s");

  CHECK(parse_envelope_time("0.25") == doctest::Approx(0.25));
  CHECK(parse_envelope_time("250 ms") == doctest::Approx(0.25));
  CHECK(parse_envelope_time("250ms") == doctest::Approx(0.25));
  CHECK(parse_envelope_time("1.5s") == doctest::Approx(1.5));
  CHECK(parse_envelope_time("0.4 sec") == doctest::Approx(0.4));
  CHECK(parse_envelope_time(".5") == doctest::Approx(0.5));
  CHECK(std::isnan(parse_envelope_time("-1")));
  CHECK(std::isnan(parse_envelope_time("abc")));
  CHECK(std::isnan(parse_envelope_time("")));
  CHECK(std::isnan(parse_envelope_time("5.")));
  CHECK(std::isnan(parse_envelope_time("1 min")));

  CHECK(nice_envelope_span(0.0f) == doctest::Approx(0.5f));
  CHECK(nice_envelope_span(0.9f) == doctest::Approx(2.0f));
  CHECK(nice_envelope_span(5.0f) == doctest::Approx(8.0f));
  CHECK(nice_envelope_span(200.0f) == doctest::Approx(120.0f));

  const EnvelopeValues v{0.5, 0.5, 0.5, 0.5, 0.5, 0.0, 0.0, 0.0};
  CHECK(envelope_hold_time(v, 4.0f) == doctest::Approx(0.4f));
  CHECK(envelope_hold_time(v, 1.0f) == doctest::Approx(0.22f));
  CHECK(envelope_auto_span(v, 4.0f) == doctest::Approx(4.0f));
  const EnvelopeValues big{0.5, 0.5, 0.5, 0.5, 3.5, 0.0, 0.0, 0.0};
  CHECK(envelope_auto_span(big, 4.0f) == doctest::Approx(8.0f));
  const EnvelopeValues small{0.0, 0.01, 0.1, 0.5, 0.2, 0.0, 0.0, 0.0};
  CHECK(envelope_auto_span(small, 4.0f) == doctest::Approx(4.0f));
}

TEST_CASE("T10 envelope layout, nodes, readout cells and header tools match prototype rectangles") {
  const Rect box{20.0f, 20.0f, 460.0f, 300.0f};
  EnvRig rig(480, 340, box);
  rig.clear();
  rig.apply(applied_values());
  REQUIRE(rig.state.view_span == doctest::Approx(4.0f));

  const Rect header{21.0f, 21.0f, 459.0f, 51.0f};
  const float strip_h = 1.0f + 13.5f + 10.0f;
  const Rect readout{21.0f, 299.0f - strip_h, 459.0f, 299.0f};
  const Rect canvas{21.0f, 51.0f, 459.0f, readout.y0};
  check_rect_near(rig.h.rect("env"), box);
  check_rect_near(rig.h.rect("env/header"), header);
  check_rect_near(rig.h.rect("env/readout"), readout);
  check_rect_near(rig.h.rect("env/canvas"), canvas);
  const float cell_w = readout.w() / 5.0f;
  for (int i = 0; i < 5; ++i) {
    const Rect want{readout.x0 + float(i) * cell_w, readout.y0, readout.x0 + float(i + 1) * cell_w, readout.y1};
    check_rect_near(rig.h.rect("env/cell/" + std::to_string(i)), want);
  }

  const float micro = 10.0f;
  const float lh = micro * 1.35f;
  const float fit_w = rig.h.fonts().mono_bold->CalcTextSizeA(micro, FLT_MAX, 0.0f, "FIT").x + 6.0f;
  const float four_w = rig.h.fonts().mono_bold->CalcTextSizeA(micro, FLT_MAX, 0.0f, "4S").x + 6.0f;
  const float scale_w = rig.h.fonts().mono->CalcTextSizeA(micro, FLT_MAX, 0.0f, "4.00S").x;
  const float tools_cy = 36.0f;
  const Rect fit{447.0f - fit_w, tools_cy - lh * 0.5f - 2.0f, 447.0f, tools_cy + lh * 0.5f + 2.0f};
  const Rect four{fit.x0 - 10.0f - four_w, fit.y0, fit.x0 - 10.0f, fit.y1};
  const Rect scale{four.x0 - 10.0f - scale_w, tools_cy - lh * 0.5f, four.x0 - 10.0f, tools_cy + lh * 0.5f};
  check_rect_near(rig.h.rect("env/fit"), fit);
  check_rect_near(rig.h.rect("env/4s"), four);
  check_rect_near(rig.h.rect("env/scale"), scale);
  CHECK(fit.y0 >= header.y0);
  CHECK(fit.y1 <= header.y1);
  CHECK(scale.x0 >= header.x0);

  const EnvelopeValues v = rig.values();
  const EnvelopeGeometry g = rig.geom();
  CHECK(g.pad_left == doctest::Approx(18.0f));
  CHECK(g.pad_right == doctest::Approx(16.0f));
  CHECK(g.pad_top == doctest::Approx(14.0f));
  CHECK(g.pad_bottom == doctest::Approx(22.0f));
  CHECK(g.usable_w == doctest::Approx(404.0f));
  CHECK(g.usable_h == doctest::Approx(187.5f));
  CHECK(g.base_y == doctest::Approx(252.5f));
  CHECK(g.peak_y == doctest::Approx(65.0f));
  CHECK(g.hold_time == doctest::Approx(0.28f));

  const double span = 4.0;
  const double xdly = expected_x(canvas.x0, g.usable_w, g.pad_left, v.delay, span);
  CHECK(g.x_delay == doctest::Approx(xdly).epsilon(0.001));
  const double xatk = std::max(xdly + 4.0, expected_x(canvas.x0, g.usable_w, g.pad_left, v.delay + v.attack, span));
  CHECK(g.x_attack == doctest::Approx(xatk).epsilon(0.001));
  const double xdec =
      std::max(xatk + 4.0, expected_x(canvas.x0, g.usable_w, g.pad_left, v.delay + v.attack + v.decay, span));
  const double ySus = g.base_y - v.sustain * g.usable_h;
  CHECK(g.x_decay == doctest::Approx(xdec).epsilon(0.001));
  CHECK(g.y_sustain == doctest::Approx(ySus).epsilon(0.001));
  const double xsus = std::min(double(canvas.x1) - double(g.pad_right),
                               std::max(xdec + 12.0, expected_x(canvas.x0, g.usable_w, g.pad_left,
                                                               v.delay + v.attack + v.decay + g.hold_time, span)));
  CHECK(g.x_sustain == doctest::Approx(xsus).epsilon(0.001));
  CHECK(g.delay_node.x == doctest::Approx(xdly).epsilon(0.001));
  CHECK(g.attack_node.x == doctest::Approx(xatk).epsilon(0.001));
  CHECK(g.decay_sustain_node.x == doctest::Approx(xdec).epsilon(0.001));
  CHECK(g.sustain_node.x == doctest::Approx(xsus).epsilon(0.001));
  CHECK(g.delay_node.y == doctest::Approx(g.base_y).epsilon(0.001));
  CHECK(g.attack_node.y == doctest::Approx(g.peak_y).epsilon(0.001));
  CHECK(g.decay_sustain_node.y == doctest::Approx(ySus).epsilon(0.001));
  CHECK(g.sustain_node.y == doctest::Approx(ySus).epsilon(0.001));
  CHECK(g.release_node.y == doctest::Approx(g.base_y).epsilon(0.001));
  CHECK(g.delay_node.r == doctest::Approx(4.3f));
  CHECK(g.attack_node.r == doctest::Approx(4.3f));
  CHECK_FALSE(g.delay_node.zero);

  const std::array<std::pair<const char*, EnvelopeNode>, 5> nodes = {{
      {"env/node/delay", g.delay_node},
      {"env/node/attack", g.attack_node},
      {"env/node/decay_sustain", g.decay_sustain_node},
      {"env/node/sustain", g.sustain_node},
      {"env/node/release", g.release_node},
  }};
  for (const auto& item : nodes) {
    REQUIRE(rig.h.has(item.first));
    const Rect r = rig.h.rect(item.first);
    CHECK(r.cx() == doctest::Approx(item.second.x).epsilon(0.001));
    CHECK(r.cy() == doctest::Approx(item.second.y).epsilon(0.001));
    CHECK(r.w() == doctest::Approx(2.0f * item.second.r).epsilon(0.001));
    CHECK(inside(r, canvas));
  }
  CHECK(rig.h.rect("env/node/delay").w() == doctest::Approx(8.6f));
  CHECK(g.attack_px.front().x == doctest::Approx(g.x_delay));
  CHECK(g.attack_px.back().x == doctest::Approx(g.x_attack));
  CHECK(g.decay_px.front().x == doctest::Approx(g.x_attack));
  CHECK(g.decay_px.back().x == doctest::Approx(g.x_decay));
  CHECK(g.release_px.front().x == doctest::Approx(g.x_sustain));
  CHECK(g.release_px.back().x == doctest::Approx(g.x_release));

  const Rect viewport = rig.h.viewport();
  for (const char* name : {"env", "env/header", "env/canvas", "env/readout", "env/scale", "env/4s", "env/fit"}) {
    CHECK(inside(rig.h.rect(name), viewport));
  }
  for (int i = 0; i < 5; ++i) CHECK(inside(rig.h.rect("env/cell/" + std::to_string(i)), readout));
}

TEST_CASE("T10 envelope token colours in light and dark") {
  const Rect box{20.0f, 20.0f, 460.0f, 300.0f};
  {
    EnvRig rig(480, 340, box, 1.0f, ThemeMode::Light, "#C93B2B");
    rig.apply(applied_values());
    const auto& c = rig.h.theme().colors().color;
    check_px(rig.h, 25, 100, c.panel);
    check_px(rig.h, 25, 45, c.module_header_bg);
    check_px(rig.h, 20, 100, c.border);
    check_px(rig.h, 25, 285, c.panel);
    CHECK(count_color(rig.h, rig.h.rect("env/canvas"), c.accent) > 20);
    rig.h.move(rig.h.rect("env/cell/1").x0 + 4.0f, rig.h.rect("env/cell/1").y0 + 4.0f);
    check_px(rig.h, int(rig.h.rect("env/cell/1").x0) + 2, int(rig.h.rect("env/cell/1").y0) + 2, c.surface_elevated);
    check_px(rig.h, int(rig.h.rect("env/cell/0").x0) + 2, int(rig.h.rect("env/cell/0").y0) + 2, c.panel);
  }
  {
    EnvRig rig(480, 340, box, 1.0f, ThemeMode::Dark, "#3B6EA5");
    rig.apply(applied_values());
    const auto& c = rig.h.theme().colors().color;
    check_px(rig.h, 25, 100, c.panel);
    check_px(rig.h, 25, 45, c.module_header_bg);
    check_px(rig.h, 20, 100, c.border);
    CHECK(count_color(rig.h, rig.h.rect("env/canvas"), c.accent) > 20);
  }
}

TEST_CASE("T10 envelope gestures: node drags, Shift fine, curve bends and clamping") {
  const Rect box{20.0f, 20.0f, 460.0f, 300.0f};
  EnvRig rig(500, 340, box);
  rig.clear();
  const EnvelopeValues v = lfo_guard_values();
  rig.apply(v);
  REQUIRE(rig.state.view_span == doctest::Approx(4.0f));

  {
    EnvelopeGeometry g = rig.geom();
    const Rect node = rig.h.rect("env/node/delay");
    const float dx = 50.0f;
    const double start_u = (double(node.cx()) - double(g.canvas.x0) - double(g.pad_left)) / double(g.usable_w);
    const double target = std::pow(std::max(0.0, start_u + double(dx) / double(g.usable_w)), 1.0 / 0.72) * 4.0;
    const double want = round3(std::clamp(target, 0.0, 30.0));
    rig.h.drag(node.cx(), node.cy(), node.cx() + dx, node.cy());
    CHECK(rig.param("delay") == doctest::Approx(want));
    CHECK(rig.edited("delay"));
  }
  {
    rig.apply(v);
    const EnvelopeGeometry g = rig.geom();
    const Rect node = rig.h.rect("env/node/attack");
    const float dx = 40.0f;
    const double start_u = (double(node.cx()) - double(g.canvas.x0) - double(g.pad_left)) / double(g.usable_w);
    const double target = std::pow(std::max(0.0, start_u + double(dx) / double(g.usable_w)), 1.0 / 0.72) * 4.0;
    const double want = round3(std::clamp(target - v.delay, 0.0, 30.0));
    rig.h.drag(node.cx(), node.cy(), node.cx() + dx, node.cy());
    CHECK(rig.param("attack") == doctest::Approx(want));
  }
  {
    rig.apply(v);
    rig.clear();
    const EnvelopeGeometry g = rig.geom();
    const Rect node = rig.h.rect("env/node/attack");
    const float dx = 40.0f;
    const double start_u = (double(node.cx()) - double(g.canvas.x0) - double(g.pad_left)) / double(g.usable_w);
    const double target = std::pow(std::max(0.0, start_u + double(dx) * 0.25 / double(g.usable_w)), 1.0 / 0.72) * 4.0;
    const double want = round3(std::clamp(target - v.delay, 0.0, 30.0));
    rig.h.shift_down();
    rig.h.drag(node.cx(), node.cy(), node.cx() + dx, node.cy());
    rig.h.shift_up();
    CHECK(rig.param("attack") == doctest::Approx(want));
  }
  {
    rig.apply(v);
    const EnvelopeGeometry g = rig.geom();
    const Rect node = rig.h.rect("env/node/decay_sustain");
    const float dx = 35.0f, dy = -30.0f;
    const double start_u = (double(node.cx()) - double(g.canvas.x0) - double(g.pad_left)) / double(g.usable_w);
    const double target = std::pow(std::max(0.0, start_u + double(dx) / double(g.usable_w)), 1.0 / 0.72) * 4.0;
    const double want_decay = round3(std::clamp(target - v.delay - v.attack, 0.0, 30.0));
    const double want_sustain = round3(std::clamp(v.sustain - double(dy) / double(g.usable_h), 0.0, 1.0));
    rig.h.drag(node.cx(), node.cy(), node.cx() + dx, node.cy() + dy);
    CHECK(rig.param("decay") == doctest::Approx(want_decay));
    CHECK(rig.param("sustain") == doctest::Approx(want_sustain));
  }
  {
    rig.apply(v);
    const EnvelopeGeometry g = rig.geom();
    const Rect node = rig.h.rect("env/node/sustain");
    const float dy = 25.0f;
    const double want = round3(std::clamp(v.sustain - double(dy) / double(g.usable_h), 0.0, 1.0));
    rig.h.drag(node.cx(), node.cy(), node.cx() + 12.0f, node.cy() + dy);
    CHECK(rig.param("sustain") == doctest::Approx(want));
    CHECK(rig.param("decay") == doctest::Approx(v.decay));
  }
  {
    rig.apply(v);
    const EnvelopeGeometry g = rig.geom();
    const Rect node = rig.h.rect("env/node/release");
    const float dx = 30.0f;
    const double start_u = (double(node.cx()) - double(g.canvas.x0) - double(g.pad_left)) / double(g.usable_w);
    const double target = std::pow(std::max(0.0, start_u + double(dx) / double(g.usable_w)), 1.0 / 0.72) * 4.0;
    const double want =
        round3(std::clamp(target - (v.delay + v.attack + v.decay + double(g.hold_time)), 0.0, 30.0));
    rig.h.drag(node.cx(), node.cy(), node.cx() + dx, node.cy());
    CHECK(rig.param("release") == doctest::Approx(want));
  }
  {
    rig.apply(v);
    const Rect node = rig.h.rect("env/node/delay");
    rig.h.drag(node.cx(), node.cy(), node.cx() - 5000.0f, node.cy());
    CHECK(rig.param("delay") == doctest::Approx(0.0));
    CHECK(rig.geom().delay_node.zero);
    CHECK(rig.h.rect("env/node/delay").w() == doctest::Approx(6.8f));
  }
  {
    const EnvelopeValues cv{0.0, 0.5, 0.5, 0.4, 0.5, 0.0, 0.0, 0.0};
    rig.apply(cv);
    EnvelopeGeometry g = rig.geom();
    const EnvelopePoint mid = g.attack_px[20];
    const float ax = std::round(mid.x), ay = std::round(mid.y);
    rig.h.drag(ax, ay, ax, ay + 26.0f);
    CHECK(rig.param("attack_curve") == doctest::Approx(0.4));
    g = rig.geom();
    const EnvelopePoint mid2 = g.attack_px[20];
    const float bx = std::round(mid2.x), by = std::round(mid2.y);
    rig.h.shift_down();
    rig.h.drag(bx, by, bx, by - 26.0f);
    rig.h.shift_up();
    CHECK(rig.param("attack_curve") == doctest::Approx(0.28));
    g = rig.geom();
    const EnvelopePoint dmid = g.decay_px[20];
    const float dx = std::round(dmid.x), dy = std::round(dmid.y);
    rig.h.drag(dx, dy, dx, dy + 26.0f);
    CHECK(rig.param("decay_curve") == doctest::Approx(-0.4));
    const EnvelopePoint rmid = g.release_px[20];
    const float rx = std::round(rmid.x), ry = std::round(rmid.y);
    rig.h.drag(rx, ry, rx, ry + 26.0f);
    CHECK(rig.param("release_curve") == doctest::Approx(-0.4));
    const EnvelopeValues after = rig.values();
    rig.clear();
    rig.h.click(g.canvas.x0 + 3.0f, g.canvas.y0 + 3.0f);
    CHECK(rig.edits.empty());
    CHECK(rig.values().attack == doctest::Approx(after.attack));
    CHECK(rig.values().decay_curve == doctest::Approx(after.decay_curve));
  }
}

TEST_CASE("T10 envelope typed readouts, invalid messages, Escape, blur and hover reset") {
  const Rect box{20.0f, 20.0f, 460.0f, 300.0f};
  EnvRig rig(500, 340, box);
  rig.apply(defaults());
  rig.clear();

  rig.type_cell(0, "0.25");
  CHECK(rig.param("delay") == doctest::Approx(0.25));
  CHECK_FALSE(rig.h.has("env/edit"));
  rig.type_cell(1, "250 ms");
  CHECK(rig.param("attack") == doctest::Approx(0.25));
  rig.type_cell(2, "1.5s");
  CHECK(rig.param("decay") == doctest::Approx(1.5));
  rig.type_cell(3, "75");
  CHECK(rig.param("sustain") == doctest::Approx(0.75));
  rig.type_cell(4, "0.4 sec");
  CHECK(rig.param("release") == doctest::Approx(0.4));
  CHECK(rig.edited("delay"));
  CHECK(rig.edited("sustain"));
  CHECK(rig.edited("release"));

  rig.h.click("env/cell/0");
  REQUIRE(rig.h.has("env/edit"));
  rig.h.type("9");
  rig.h.key_tap(ImGuiKey_Escape);
  CHECK(rig.param("delay") == doctest::Approx(0.25));
  CHECK_FALSE(rig.h.has("env/edit"));

  rig.h.click("env/cell/1");
  REQUIRE(rig.h.has("env/edit"));
  rig.h.type("0.3");
  rig.h.click(box.x0 + 50.0f, box.y0 + 10.0f);
  CHECK(rig.param("attack") == doctest::Approx(0.3));
  CHECK_FALSE(rig.h.has("env/edit"));

  rig.clear();
  rig.type_cell(2, "31");
  CHECK(rig.param("decay") == doctest::Approx(1.5));
  CHECK(rig.state.message == "ENVELOPE TIME MUST BE 0 S TO 30 S");
  REQUIRE(rig.messages.size() == 1);
  CHECK(rig.messages[0] == "ENVELOPE TIME MUST BE 0 S TO 30 S");
  rig.type_cell(4, "abc");
  CHECK(rig.param("release") == doctest::Approx(0.4));
  REQUIRE(rig.messages.size() == 2);
  rig.type_cell(0, "-1");
  CHECK(rig.param("delay") == doctest::Approx(0.25));
  REQUIRE(rig.messages.size() == 3);
  rig.type_cell(0, "30.001");
  CHECK(rig.param("delay") == doctest::Approx(0.25));
  REQUIRE(rig.messages.size() == 4);

  rig.type_cell(0, "30");
  CHECK(rig.param("delay") == doctest::Approx(30.0));
  rig.type_cell(0, "0");
  CHECK(rig.param("delay") == doctest::Approx(0.0));
  rig.type_cell(1, "10 ms");
  CHECK(rig.param("attack") == doctest::Approx(0.01));
  rig.type_cell(4, "0.0001");
  CHECK(rig.param("release") == doctest::Approx(0.0001));

  rig.clear();
  const double sustain_before = rig.param("sustain");
  rig.type_cell(3, "101");
  CHECK(rig.param("sustain") == doctest::Approx(sustain_before));
  CHECK(rig.messages.empty());
  rig.type_cell(3, "-5");
  CHECK(rig.param("sustain") == doctest::Approx(sustain_before));
  rig.type_cell(3, "100");
  CHECK(rig.param("sustain") == doctest::Approx(1.0));
  rig.type_cell(3, "0");
  CHECK(rig.param("sustain") == doctest::Approx(0.0));

  rig.apply(EnvelopeValues{0.3, 0.2, 0.4, 0.7, 0.5, 0.0, 0.0, 0.0});
  rig.clear();
  const Rect c0 = rig.h.rect("env/cell/0");
  rig.h.move(c0.cx(), c0.cy());
  rig.h.key_tap(ImGuiKey_Backspace);
  CHECK(rig.param("delay") == doctest::Approx(0.0));
  const Rect c3 = rig.h.rect("env/cell/3");
  rig.h.move(c3.cx(), c3.cy());
  rig.h.key_tap(ImGuiKey_Delete);
  CHECK(rig.param("sustain") == doctest::Approx(0.5));
  const Rect c4 = rig.h.rect("env/cell/4");
  rig.h.move(c4.cx(), c4.cy());
  rig.h.key_tap(ImGuiKey_Backspace);
  CHECK(rig.param("release") == doctest::Approx(0.2));
  CHECK(rig.edited("delay"));
  CHECK(rig.edited("sustain"));
  CHECK(rig.edited("release"));
}

TEST_CASE("T10 envelope wheel zoom, 4S, FIT and auto span") {
  const Rect box{20.0f, 20.0f, 460.0f, 300.0f};
  EnvRig rig(500, 340, box);
  rig.apply(defaults());
  const EnvelopeGeometry g0 = rig.geom();
  const float cx = g0.canvas.cx(), cy = g0.canvas.cy();

  rig.h.wheel(cx, cy, 10.0f);
  CHECK(rig.state.view_span == doctest::Approx(round3(4.0 * std::exp(0.045))));
  rig.h.wheel(cx, cy, -10.0f);
  CHECK(rig.state.view_span == doctest::Approx(round3(round3(4.0 * std::exp(0.045)) * std::exp(-0.045))));
  rig.state.view_span = 4.0f;
  rig.h.settle();
  rig.h.wheel(cx, cy, 100.0f);
  CHECK(rig.state.view_span == doctest::Approx(round3(4.0 * std::exp(40.0 * 0.0045))));

  rig.apply(EnvelopeValues{0.0, 0.0, 0.0, 0.5, 0.0, 0.0, 0.0, 0.0});
  for (int i = 0; i < 20; ++i) rig.h.wheel(cx, cy, -40.0f);
  CHECK(rig.state.view_span == doctest::Approx(0.25f));
  rig.h.wheel(cx, cy, -40.0f);
  CHECK(rig.state.view_span == doctest::Approx(0.25f));
  for (int i = 0; i < 45; ++i) rig.h.wheel(cx, cy, 40.0f);
  CHECK(rig.state.view_span == doctest::Approx(120.0f));
  rig.h.wheel(cx, cy, 40.0f);
  CHECK(rig.state.view_span == doctest::Approx(120.0f));

  rig.state.view_span = 4.0f;
  rig.apply(EnvelopeValues{0.3, 0.3, 0.3, 0.5, 0.3, 0.0, 0.0, 0.0});
  CHECK(rig.state.view_span == doctest::Approx(4.0f));
  rig.h.click("env/fit");
  CHECK(rig.state.view_span == doctest::Approx(2.0f));
  rig.h.click("env/4s");
  CHECK(rig.state.view_span == doctest::Approx(4.0f));

  rig.apply(EnvelopeValues{0.0, 0.5, 0.5, 0.5, 3.5, 0.0, 0.0, 0.0});
  CHECK(rig.state.view_span == doctest::Approx(8.0f));
  rig.h.click("env/4s");
  CHECK(rig.state.view_span > 4.0f);
  CHECK(rig.state.view_span == doctest::Approx(8.0f));
}

TEST_CASE("T10 envelope sustain bar is drawn accent along the hold and drags decay and sustain") {
  const Rect box{20.0f, 20.0f, 460.0f, 300.0f};
  EnvRig rig(500, 340, box);
  rig.apply(EnvelopeValues{0.0, 0.5, 0.5, 0.4, 0.5, 0.0, 0.0, 0.0});
  rig.clear();
  const EnvelopeGeometry g = rig.geom();
  const auto& accent = rig.h.theme().colors().color.accent;
  const float x0 = g.x_decay + 6.0f;
  const float x1 = g.x_sustain - 6.0f;
  const Rect band{x0, g.y_sustain - 3.0f, x1, g.y_sustain + 3.0f};
  CHECK(x1 > x0 + 10.0f);
  CHECK(count_color(rig.h, band, accent) > 12);
  for (int i = 0; i < 5; ++i) {
    const float bx0 = x0 + (x1 - x0) * float(i) / 5.0f;
    const float bx1 = x0 + (x1 - x0) * float(i + 1) / 5.0f;
    CHECK(count_color(rig.h, {bx0, g.y_sustain - 3.0f, bx1, g.y_sustain + 3.0f}, accent) > 1);
  }
  const float mid_x = (g.x_decay + g.x_sustain) * 0.5f;
  const float mid_y = g.y_sustain;
  {
    const double start_u = (double(g.x_decay) - double(g.canvas.x0) - double(g.pad_left)) / double(g.usable_w);
    const double dx = 20.0;
    const double target = std::pow(std::max(0.0, start_u + dx / double(g.usable_w)), 1.0 / 0.72) * 4.0;
    const double want_decay = round3(std::clamp(target - 0.5, 0.0, 30.0));
    rig.h.drag(mid_x, mid_y, mid_x + 20.0f, mid_y);
    CHECK(rig.param("decay") == doctest::Approx(want_decay));
    CHECK(rig.param("sustain") == doctest::Approx(0.4));
    CHECK(rig.edited("decay"));
  }
  rig.apply(EnvelopeValues{0.0, 0.5, 0.5, 0.4, 0.5, 0.0, 0.0, 0.0});
  rig.clear();
  {
    const EnvelopeGeometry g2 = rig.geom();
    const float mx = (g2.x_decay + g2.x_sustain) * 0.5f;
    const float my = g2.y_sustain;
    const double dy = -24.0;
    const double want_sustain = round3(std::clamp(0.4 - dy / double(g2.usable_h), 0.0, 1.0));
    rig.h.drag(mx, my, mx, my - 24.0f);
    CHECK(rig.param("sustain") == doctest::Approx(want_sustain));
    CHECK(rig.param("decay") == doctest::Approx(0.5));
    CHECK(rig.edited("sustain"));
  }
}

TEST_CASE("T10 envelope binds only to a real Envelope Module and stays idle with no redraw") {
  const Rect box{20.0f, 20.0f, 460.0f, 300.0f};
  EnvRig rig(500, 340, box);
  rig.apply(applied_values());
  rig.h.move(2.0f, 2.0f);
  uint64_t last = rig.h.ui().draw_hash();
  int changed = 0;
  for (int i = 0; i < 30; ++i) {
    rig.h.step();
    const uint64_t now = rig.h.ui().draw_hash();
    if (now != last) ++changed;
    last = now;
  }
  CHECK(changed == 0);

  Harness h(500, 340);
  PatchEditor ed(pmo::Registry::global());
  REQUIRE(ed.load(t10test::slurp(t10test::fixture_path("controls.json"))).ok);
  EnvelopeControlState s1, s2, s3;
  bool ok1 = false, ok2 = false, ok3 = false;
  h.set_scene([&] {
    ok1 = draw_envelope("good", box, ed, 1, s1, h.theme(), h.fonts());
    ok2 = draw_envelope("wrong", box, ed, 2, s2, h.theme(), h.fonts());
    ok3 = draw_envelope("missing", box, ed, 999, s3, h.theme(), h.fonts());
  });
  h.settle();
  CHECK(ok1);
  CHECK_FALSE(ok2);
  CHECK_FALSE(ok3);
  CHECK(h.has("good"));
  CHECK_FALSE(h.has("wrong"));
  CHECK_FALSE(h.has("missing"));
}

}
