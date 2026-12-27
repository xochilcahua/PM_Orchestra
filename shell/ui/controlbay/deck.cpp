// SPDX-License-Identifier: GPL-3.0-or-later
#include <controlbay/deck.h>

#include <patchbay/history.h>
#include <tad/popups.h>
#include <tad/shadow.h>
#include <tad/tokens.h>
#include <tad/fill.h>
#include <pmo/dsp/safety_limiter.h>

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace pmo::ui {

namespace {

constexpr float kStackW = 120.0f;
constexpr float kWidestStack = 280.0f;
constexpr float kWidestSlider = 520.0f;
constexpr float kControlGap = 16.0f;
constexpr float kDeckGap = 20.0f;
constexpr float kHeadH = 13.5f;
constexpr float kBarGap = 5.0f;
constexpr float kBarH = 12.0f;
constexpr float kControlsH = kHeadH + kBarGap + kBarH;
constexpr float kMeterLabelW = 38.0f;
constexpr float kMeterRowH = 13.5f;
constexpr float kMeterGap = 5.0f;
constexpr float kSegW = 7.0f;
constexpr float kSegH = 10.0f;
constexpr float kSegGap = 2.0f;
constexpr int kSegCount = 14;
constexpr float kSegsW = kSegCount * kSegW + (kSegCount - 1) * kSegGap;
constexpr float kClipW = 28.0f;
constexpr float kMeterGapX = 8.0f;
constexpr float kMetersW = kMeterLabelW + kMeterGapX + kSegsW + kMeterGapX + kClipW;
constexpr float kMetersH = 2.0f * kMeterRowH + kMeterGap;
constexpr float kLimiterW = 80.0f;
constexpr float kLimiterGap = 6.0f;
constexpr float kLimiterLed = 8.0f;
constexpr float kSliderMin = 100.0f;
constexpr float kSliderMax = 196.0f;
constexpr float kMasterH = 36.0f;

void fill_rect(ImDrawList* dl, float x0, float y0, float x1, float y1, Color c) {
  fill::rect(dl, x0, y0, x1, y1, c);
}

void fill_border(ImDrawList* dl, const Rect& r, Color c, float t) {
  fill::outline(dl, r, c, t);
}

float text_width(ImFont* font, float size, const std::string& text) {
  if (font == nullptr || text.empty()) return 0.0f;
  return font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.c_str()).x;
}

void draw_text_center_y(ImDrawList* dl, ImFont* font, float size, float x, const Rect& r, Color c,
                        const std::string& text) {
  if (font == nullptr || text.empty()) return;
  const ImVec2 ts = font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.c_str());
  dl->AddText(font, size, ImVec2(x, r.cy() - ts.y * 0.5f), to_u32(c), text.c_str());
}

void draw_text_right(ImDrawList* dl, ImFont* font, float size, const Rect& r, Color c, const std::string& text) {
  if (font == nullptr || text.empty()) return;
  const float tw = text_width(font, size, text);
  draw_text_center_y(dl, font, size, r.x1 - tw, r, c, text);
}

std::string percent_text(float value, bool signed_value) {
  const int pct = int(std::lround(double(value) * 100.0));
  char buf[32];
  if (signed_value && pct != 0)
    std::snprintf(buf, sizeof buf, "%+d %%", pct);
  else
    std::snprintf(buf, sizeof buf, "%d %%", pct);
  return buf;
}

void fill_centered_segments(float x, float y, float s, std::array<Rect, kSegCount>& out) {
  for (int i = 0; i < kSegCount; ++i) {
    const float sx = x + float(i) * (kSegW + kSegGap) * s;
    out[size_t(i)] = {sx, y, sx + kSegW * s, y + kSegH * s};
  }
}

float clip_threshold() { return float(std::pow(10.0, 0.5 / 20.0)); }

void draw_lamp(ImDrawList* dl, const Rect& r, bool lit, const Theme& theme) {
  const ColorTokens& c = theme.colors().color;
  const float s = theme.scale();
  const ImVec2 centre(r.cx(), r.cy());
  const float radius = 0.5f * r.w();
  if (lit) {
    const Color halo{c.status_warning.r, c.status_warning.g, c.status_warning.b, 90};
    dl->AddCircleFilled(centre, radius + 3.0f * s, to_u32(halo), 24);
  }
  dl->AddCircleFilled(centre, radius, to_u32(c.ink_muted), 24);
  dl->AddCircleFilled(centre, radius - 1.0f * s, to_u32(lit ? c.status_warning : c.border_subtle), 24);
}

int lit_segments(float peak) {
  if (!(peak > 0.0f)) return 0;
  const double db = 20.0 * std::log10(std::max(double(peak), 1e-9));
  const double frac = std::clamp((db + 60.0) / 66.0, 0.0, 1.0);
  return int(std::lround(frac * double(kSegCount)));
}

uint32_t first_audio_out(const PatchEditor& editor) {
  for (const PatchModule& m : editor.patch().modules) {
    const ModuleInfo* info = editor.info_of(m.id);
    if (info != nullptr && std::string_view(info->type) == "audio_out") return m.id;
  }
  return 0;
}

double module_param_value(const PatchEditor& editor, uint32_t module, const char* param, double fallback) {
  if (module == 0) return fallback;
  if (const PatchModule* m = editor.find_module(module)) {
    const auto it = m->params.find(param);
    if (it != m->params.end()) return it->second;
  }
  if (const ParamInfo* p = editor.param_info(module, param)) return double(p->def);
  return fallback;
}

struct DeckFrame {
  float s = 1.0f;
  float gap = 0.0f;
  float top_inset = 0.0f;
  float bottom_inset = 0.0f;
  float content_x0 = 0.0f;
  float content_y0 = 0.0f;
  float content_w = 0.0f;
  float slider_w = 0.0f;
  Rect controls;
  Rect meters;
  Rect master_group;
  float content_h = 0.0f;
};

DeckFrame place_deck(const Rect& rect, bool boxed, const Theme& theme) {
  const float s = theme.scale();
  DeckFrame f;
  f.gap = kDeckGap * theme.scale();
  f.s = s;
  if (boxed) {
    f.content_x0 = rect.x0 + 1.0f * s + 18.0f * s;
    f.content_y0 = rect.y0 + 1.0f * s + 30.0f * s + 12.0f * s;
    f.top_inset = 1.0f * s + 30.0f * s + 12.0f * s;
    f.bottom_inset = 1.0f * s + 12.0f * s;
  } else {
    f.content_x0 = rect.x0 + 8.0f * s;
    f.content_y0 = rect.y0 + 1.0f * s + 12.0f * s;
    f.top_inset = 1.0f * s + 12.0f * s;
    f.bottom_inset = 2.0f * s;
  }
  const float content_x1 = boxed ? rect.x1 - 1.0f * s - 18.0f * s : rect.x1 - 8.0f * s;
  f.content_w = std::max(1.0f, content_x1 - f.content_x0);
  float controls_w = std::min(f.content_w, 3.0f * kStackW * s + 2.0f * kControlGap * s);
  const float meters_w = kMetersW * s;
  const float limiter_w = kLimiterW * s;
  const float gap = f.gap;
  const float slider_max = kSliderMax * s;
  const float slider_min = kSliderMin * s;
  float group_gap = gap;
  const float group_max = slider_max + gap + limiter_w;
  if (controls_w + gap + meters_w + gap + group_max <= f.content_w + 0.01f) {
    const float spare = f.content_w - (controls_w + gap + meters_w + gap + group_max);
    const float to_controls = std::min(spare * 0.5f, 3.0f * (kWidestStack - kStackW) * s);
    const float to_slider = std::min(spare * 0.35f, (kWidestSlider - kSliderMax) * s);
    controls_w += to_controls;
    f.slider_w = slider_max + to_slider;
    group_gap = gap + std::max(0.0f, spare - to_controls - to_slider) * 0.5f;
  } else if (meters_w + gap + group_max <= f.content_w + 0.01f) {
    f.slider_w = slider_max;
  } else {
    const float fit = f.content_w - meters_w - gap - gap - limiter_w;
    f.slider_w = std::clamp(fit, slider_min, slider_max);
  }
  const float master_w = f.slider_w + gap + limiter_w;
  float widths[3] = {controls_w, meters_w, master_w};
  const float heights[3] = {kControlsH * s, kMetersH * s, kMasterH * s};
  std::vector<std::vector<int>> rows;
  rows.emplace_back();
  float x = f.content_x0;
  for (int i = 0; i < 3; ++i) {
    if (!rows.back().empty() && x + widths[i] > content_x1 + 0.01f) {
      rows.emplace_back();
      x = f.content_x0;
    }
    rows.back().push_back(i);
    x += widths[i] + group_gap;
  }
  for (const std::vector<int>& row : rows) {
    if (rows.size() == 1) break;
    float spare = f.content_w - gap * float(row.size() - 1);
    for (int i : row) spare -= widths[i];
    if (spare <= 0.0f) continue;
    if (std::find(row.begin(), row.end(), 2) != row.end()) {
      const float more = std::min(spare, kWidestSlider * s - f.slider_w);
      f.slider_w += more;
      widths[2] += more;
      spare -= more;
    }
    if (row.front() == 0) widths[0] += std::min(spare, 3.0f * (kWidestStack - kStackW) * s);
  }
  float y = f.content_y0;
  for (size_t r = 0; r < rows.size(); ++r) {
    float row_h = 0.0f;
    for (int i : rows[r]) row_h = std::max(row_h, heights[i]);
    float cx = f.content_x0;
    for (int i : rows[r]) {
      const float cy = y + (row_h - heights[i]) * 0.5f;
      const Rect rr{cx, cy, cx + widths[i], cy + heights[i]};
      if (i == 0) f.controls = rr;
      if (i == 1) f.meters = rr;
      if (i == 2) f.master_group = rr;
      cx += widths[i] + group_gap;
    }
    f.content_h += row_h + (r + 1 < rows.size() ? gap : 0.0f);
    y += row_h + gap;
  }
  return f;
}

void geometry_from_frame(const Rect& rect, bool boxed, const DeckFrame& f, PerformanceDeckGeometry& g) {
  const float s = f.s;
  g.boxed = boxed;
  g.height = f.top_inset + f.content_h + f.bottom_inset;
  g.box = {rect.x0, rect.y0, rect.x1, rect.y0 + g.height};
  if (boxed) {
    g.header = {rect.x0 + 1.0f * s, rect.y0 + 1.0f * s, rect.x1 - 1.0f * s, rect.y0 + 1.0f * s + 30.0f * s};
    g.body = {rect.x0 + 1.0f * s, g.header.y1, rect.x1 - 1.0f * s, g.box.y1 - 1.0f * s};
  } else {
    g.header = {};
    g.body = g.box;
  }
  const float content_x1 = boxed ? rect.x1 - 1.0f * s - 18.0f * s : rect.x1 - 8.0f * s;
  g.content = {f.content_x0, f.content_y0, content_x1, f.content_y0 + f.content_h};
  g.controls = f.controls;
  g.meters = f.meters;
  g.master_group = f.master_group;

  const float stack_w = std::max(1.0f, (g.controls.w() - 2.0f * kControlGap * s) / 3.0f);
  auto place_stack = [&](int idx, Rect& stack, Rect& head, Rect& value, Rect& bar) {
    const float x0 = g.controls.x0 + float(idx) * (stack_w + kControlGap * s);
    stack = {x0, g.controls.y0, x0 + stack_w, g.controls.y1};
    head = {x0, g.controls.y0, x0 + stack_w, g.controls.y0 + kHeadH * s};
    const float vw = 48.0f * s;
    value = {std::max(head.x0, head.x1 - vw), head.y0, head.x1, head.y1};
    bar = {x0, head.y1 + kBarGap * s, x0 + stack_w, head.y1 + kBarGap * s + kBarH * s};
  };
  place_stack(0, g.pitch_bend, g.pitch_head, g.pitch_value, g.pitch_bar);
  place_stack(1, g.mod_wheel, g.mod_head, g.mod_value, g.mod_bar);
  place_stack(2, g.expression, g.expression_head, g.expression_value, g.expression_bar);

  g.meter_l = {g.meters.x0, g.meters.y0, g.meters.x1, g.meters.y0 + kMeterRowH * s};
  g.meter_r = {g.meters.x0, g.meter_l.y1 + kMeterGap * s, g.meters.x1, g.meters.y0 + kMetersH * s};
  g.meter_l_label = {g.meter_l.x0, g.meter_l.y0, g.meter_l.x0 + kMeterLabelW * s, g.meter_l.y1};
  g.meter_r_label = {g.meter_r.x0, g.meter_r.y0, g.meter_r.x0 + kMeterLabelW * s, g.meter_r.y1};
  const float segs_x = g.meter_l_label.x1 + kMeterGapX * s;
  g.meter_l_segs = {segs_x, g.meter_l.cy() - 5.0f * s, segs_x + kSegsW * s, g.meter_l.cy() + 5.0f * s};
  g.meter_r_segs = {segs_x, g.meter_r.cy() - 5.0f * s, segs_x + kSegsW * s, g.meter_r.cy() + 5.0f * s};
  fill_centered_segments(g.meter_l_segs.x0, g.meter_l_segs.y0, s, g.meter_l_seg);
  fill_centered_segments(g.meter_r_segs.x0, g.meter_r_segs.y0, s, g.meter_r_seg);
  g.clip = {g.meter_l_segs.x1 + kMeterGapX * s, g.meter_l.y0, g.meter_l_segs.x1 + kMeterGapX * s + kClipW * s,
            g.meter_l.y1};

  g.master = {g.master_group.x0, g.master_group.y0, g.master_group.x0 + f.slider_w, g.master_group.y1};
  g.limiter_group = {g.master.x1 + f.gap, g.master_group.y0, g.master_group.x1, g.master_group.y1};
  g.limiter_led = {g.limiter_group.x0, g.limiter_group.cy() - 0.5f * kLimiterLed * s,
                   g.limiter_group.x0 + kLimiterLed * s, g.limiter_group.cy() + 0.5f * kLimiterLed * s};
  g.limiter_check = {g.limiter_led.x1 + kLimiterGap * s, g.limiter_group.cy() - 8.0f * s, g.limiter_group.x1,
                     g.limiter_group.cy() + 8.0f * s};
}

float fraction_from_mouse(const Rect& bar, float mouse_x) {
  if (bar.w() <= 0.0f) return 0.0f;
  return std::clamp((mouse_x - bar.x0) / bar.w(), 0.0f, 1.0f);
}

void update_drag(bool dragging, pmo::Controller controller, const Rect& bar, float& sent, float min_v, float max_v,
                 const ImVec2& mouse, LiveControllers& controllers) {
  if (!dragging) return;
  const float frac = fraction_from_mouse(bar, mouse.x);
  const float value = controller_clamp(controller, min_v + frac * (max_v - min_v));
  if (std::fabs(value - sent) > 1e-6f) {
    sent = value;
    controllers.set(controller, value);
  }
}

void begin_drag(bool& dragging, pmo::Controller controller, const Rect& bar, float& sent, float min_v, float max_v,
                const ImVec2& mouse, LiveControllers& controllers) {
  dragging = true;
  const float frac = fraction_from_mouse(bar, mouse.x);
  sent = controller_clamp(controller, min_v + frac * (max_v - min_v));
  controllers.set(controller, sent);
}

}

float performance_deck_height(bool boxed, float width, const Theme& theme) {
  const Rect dummy{0.0f, 0.0f, width, 0.0f};
  const DeckFrame f = place_deck(dummy, boxed, theme);
  return f.top_inset + f.content_h + f.bottom_inset;
}

PerformanceDeckGeometry compute_performance_deck_geometry(const Rect& rect, bool boxed, const Theme& theme) {
  PerformanceDeckGeometry g;
  const DeckFrame f = place_deck(rect, boxed, theme);
  geometry_from_frame(rect, boxed, f, g);
  return g;
}

bool limiter_holds(const MeterLevels& levels) {
  return std::max(levels.peak[0], levels.peak[1]) > pmo::dsp::soft_limit(1.0f);
}

void cancel_performance_deck_drag(PerformanceDeckState& state, LiveControllers& controllers) {
  if (state.dragging_pitch) controllers.release(pmo::Controller::PitchBend);
  state.dragging_pitch = false;
  state.dragging_mod = false;
  state.dragging_expression = false;
}

void draw_performance_deck(const char* id, const PerformanceDeckGeometry& g, PatchEditor& editor,
                           LiveControllers& controllers, const MeterFeed* meter, PerformanceDeckState& state,
                           const Theme& theme, const FontSet& fonts, PatchHistory* history, bool input_blocked) {
  const std::string base = id == nullptr ? std::string("controlbay/deck") : std::string(id);
  const float s = theme.scale();
  const ColorTokens& c = theme.colors().color;
  const float micro = theme.font_size(FontSize::Micro);
  const float label = theme.font_size(FontSize::Label);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImGuiIO& io = ImGui::GetIO();

  if (state.dragging_pitch || state.dragging_mod || state.dragging_expression) {
    if (input_blocked || io.AppFocusLost || !io.MouseDown[0]) {
      if (state.dragging_pitch) controllers.release(pmo::Controller::PitchBend);
      state.dragging_pitch = false;
      state.dragging_mod = false;
      state.dragging_expression = false;
    }
  }
  if (!input_blocked && !state.dragging_pitch && !state.dragging_mod && !state.dragging_expression &&
      io.MouseClicked[0]) {
    const ImVec2 m = io.MousePos;
    if (g.pitch_bar.contains(m.x, m.y))
      begin_drag(state.dragging_pitch, pmo::Controller::PitchBend, g.pitch_bar, state.sent_pitch, -1.0f, 1.0f, m,
                 controllers);
    else if (g.mod_bar.contains(m.x, m.y))
      begin_drag(state.dragging_mod, pmo::Controller::ModWheel, g.mod_bar, state.sent_mod, 0.0f, 1.0f, m,
                 controllers);
    else if (g.expression_bar.contains(m.x, m.y))
      begin_drag(state.dragging_expression, pmo::Controller::Expression, g.expression_bar, state.sent_expression,
                 0.0f, 1.0f, m, controllers);
  }
  if (!input_blocked && state.dragging_pitch)
    update_drag(true, pmo::Controller::PitchBend, g.pitch_bar, state.sent_pitch, -1.0f, 1.0f, io.MousePos, controllers);
  if (!input_blocked && state.dragging_mod)
    update_drag(true, pmo::Controller::ModWheel, g.mod_bar, state.sent_mod, 0.0f, 1.0f, io.MousePos, controllers);
  if (!input_blocked && state.dragging_expression)
    update_drag(true, pmo::Controller::Expression, g.expression_bar, state.sent_expression, 0.0f, 1.0f, io.MousePos,
                controllers);

  gui::name_rect(base.c_str(), g.box);
  if (g.boxed) {
    draw_shadow(dl, g.box, kTokens.shadow.element_flat, theme);
    fill_rect(dl, g.box.x0, g.box.y0, g.box.x1, g.box.y1, c.panel);
    fill_border(dl, g.box, c.border, 1.0f * s);
    fill_rect(dl, g.header.x0, g.header.y0, g.header.x1, g.header.y1, c.module_header_bg);
    gui::name_rect((base + "/header").c_str(), g.header);
    const std::string title = "PERFORMANCE DECK";
    draw_text_center_y(dl, fonts.ui_bold, label, g.header.x0 + 12.0f * s, g.header, c.module_header_text, title);
  } else {
    fill_rect(dl, g.box.x0, g.box.y0, g.box.x1, g.box.y0 + 1.0f * s, c.border_subtle);
  }
  gui::name_rect((base + "/body").c_str(), g.body);
  gui::name_rect((base + "/content").c_str(), g.content);
  gui::name_rect((base + "/controls").c_str(), g.controls);

  const bool limiter_on = editor.patch().settings.safety_limiter;
  const MeterLevels levels = meter != nullptr ? meter->read() : MeterLevels{};
  const float threshold = clip_threshold();
  const bool above = levels.peak[0] > threshold || levels.peak[1] > threshold;
  const bool clipping = above && !limiter_on;
  if (!input_blocked && io.MouseClicked[0] && g.clip.contains(io.MousePos.x, io.MousePos.y)) state.clipped = false;
  if (clipping) state.clipped = true;

  const float pitch_value = state.dragging_pitch ? state.sent_pitch : controllers.position(pmo::Controller::PitchBend);
  const float mod_value = state.dragging_mod ? state.sent_mod : controllers.position(pmo::Controller::ModWheel);
  const float expr_value =
      state.dragging_expression ? state.sent_expression : controllers.position(pmo::Controller::Expression);

  const float label_room = g.pitch_head.w() - text_width(fonts.mono_bold, micro, "+100 %") - 4.0f * s;
  const bool short_labels = text_width(fonts.mono_bold, micro, "PITCH BEND") > label_room;

  auto draw_control = [&](const char* name, const char* label_text, const Rect& stack, const Rect& head,
                          const Rect& value_rect, const Rect& bar, float value, bool pitch) {
    const std::string b = base + "/" + name;
    gui::name_rect(b.c_str(), stack);
    gui::name_rect((b + "/head").c_str(), head);
    gui::name_rect((b + "/value").c_str(), value_rect);
    gui::name_rect((b + "/bar").c_str(), bar);
    gui::name_rect((b + "/label").c_str(),
                   {head.x0, head.y0, head.x0 + text_width(fonts.mono_bold, micro, label_text), head.y1});
    dl->PushClipRect(ImVec2(head.x0, head.y0), ImVec2(head.x1, head.y1), true);
    draw_text_center_y(dl, fonts.mono_bold, micro, head.x0, head, c.ink_muted, label_text);
    const std::string shown = percent_text(value, pitch);
    gui::name_rect((b + "/value/text").c_str(), {value_rect.x1 - text_width(fonts.mono_bold, micro, shown),
                                                 value_rect.y0, value_rect.x1, value_rect.y1});
    draw_text_right(dl, fonts.mono_bold, micro, value_rect, c.ink, shown);
    dl->PopClipRect();
    fill_rect(dl, bar.x0, bar.y0, bar.x1, bar.y1, c.bg);
    fill_border(dl, bar, c.border, 1.0f * s);
    const Rect inner{bar.x0 + 1.0f * s, bar.y0 + 1.0f * s, bar.x1 - 1.0f * s, bar.y1 - 1.0f * s};
    Rect fill{};
    if (pitch) {
      const float cx = inner.cx();
      const float half = std::clamp(value, -1.0f, 1.0f) * inner.w() * 0.5f;
      fill = {std::min(cx, cx + half), inner.y0, std::max(cx, cx + half), inner.y1};
    } else {
      const float w = std::clamp(value, 0.0f, 1.0f) * inner.w();
      fill = {inner.x0, inner.y0, inner.x0 + w, inner.y1};
    }
    gui::name_rect((b + "/fill").c_str(), fill);
    fill_rect(dl, fill.x0, fill.y0, fill.x1, fill.y1, c.ink);
  };
  draw_control("pitch_bend", short_labels ? "PITCH" : "PITCH BEND", g.pitch_bend, g.pitch_head, g.pitch_value, g.pitch_bar, pitch_value, true);
  draw_control("mod_wheel", short_labels ? "MOD" : "MOD WHEEL", g.mod_wheel, g.mod_head, g.mod_value, g.mod_bar, mod_value, false);
  draw_control("expression", short_labels ? "EXPR" : "EXPRESSION", g.expression, g.expression_head, g.expression_value, g.expression_bar,
               expr_value, false);

  gui::name_rect((base + "/meters").c_str(), g.meters);
  gui::name_rect((base + "/meters/out_l").c_str(), g.meter_l);
  gui::name_rect((base + "/meters/out_r").c_str(), g.meter_r);
  gui::name_rect((base + "/meters/out_l/label").c_str(), g.meter_l_label);
  gui::name_rect((base + "/meters/out_r/label").c_str(), g.meter_r_label);
  gui::name_rect((base + "/meters/out_l/segs").c_str(), g.meter_l_segs);
  gui::name_rect((base + "/meters/out_r/segs").c_str(), g.meter_r_segs);
  draw_text_center_y(dl, fonts.mono_bold, micro, g.meter_l_label.x0, g.meter_l, c.ink_muted, "OUT L");
  draw_text_center_y(dl, fonts.mono_bold, micro, g.meter_r_label.x0, g.meter_r, c.ink_muted, "OUT R");
  auto draw_segments = [&](const char* row_name, const std::array<Rect, kSegCount>& segs, float peak) {
    const int lit = lit_segments(peak);
    for (int i = 0; i < kSegCount; ++i) {
      const Rect& r = segs[size_t(i)];
      gui::name_rect((base + "/meters/" + row_name + "/seg/" + std::to_string(i)).c_str(), r);
      Color col = c.border_subtle;
      if (i < lit) {
        if (i == 13 && (clipping || state.clipped))
          col = c.status_error;
        else if (i >= 12)
          col = c.status_warning;
        else
          col = c.ink;
      }
      fill_rect(dl, r.x0, r.y0, r.x1, r.y1, col);
    }
  };
  draw_segments("out_l", g.meter_l_seg, levels.peak[0]);
  draw_segments("out_r", g.meter_r_seg, levels.peak[1]);
  gui::name_rect((base + "/clip").c_str(), g.clip);
  if (state.clipped)
    draw_text_center_y(dl, fonts.mono_bold, micro, g.clip.x0, g.clip, c.status_error, "CLIP");

  const uint32_t out_id = first_audio_out(editor);
  const double default_gain =
      out_id != 0 ? (editor.param_info(out_id, "gain") != nullptr ? double(editor.param_info(out_id, "gain")->def) : 0.0)
                  : 0.0;
  double gain = module_param_value(editor, out_id, "gain", 0.0);
  gui::name_rect((base + "/master_group").c_str(), g.master_group);
  ValueSpec spec;
  spec.id = "master_gain";
  spec.min = -60.0;
  spec.max = 6.0;
  spec.default_value = default_gain;
  spec.unit = "Decibels";
  spec.display_unit = "dB";
  spec.type = "float";
  if (const ParamInfo* p = editor.param_info(out_id, "gain")) spec.curve = p->curve;
  spec.centred = true;
  ValueWidgetOptions opts;
  const float slider_logical = g.master.w() / s;
  opts.label = slider_logical >= 160.0f ? "MASTER (AUDIO OUT)" : "MASTER";
  opts.name = base + "/master";
  opts.width = slider_logical;
  opts.ticks = 11;
  opts.accent_thumb = true;
  opts.disabled = out_id == 0 || input_blocked;
  opts.on_before_change = [history] {
    if (history != nullptr) history->record("EDIT MASTER GAIN");
  };
  opts.on_change = [&, out_id](double v) {
    if (out_id == 0) return;
    editor.set_param(out_id, "gain", six_digits(v));
  };
  const bool keyboard_nav = ImGui::GetIO().NavVisible;
  ImGui::PushItemFlag(keyboard_nav ? ImGuiItemFlags_NoNavDefaultFocus : ImGuiItemFlags_NoNav, true);
  ImGui::SetCursorScreenPos(ImVec2(g.master.x0, g.master.y0));
  draw_tick_slider(ValueUi{theme, fonts}, (base + "/master").c_str(), spec, gain, opts, state.master_slider);

  gui::name_rect((base + "/limiter_group").c_str(), g.limiter_group);
  const bool led_on = limiter_on && limiter_holds(levels);
  gui::name_rect((base + "/limiter_led").c_str(), g.limiter_led);
  draw_lamp(dl, g.limiter_led, led_on, theme);
  const Rect lamp_target{g.limiter_led.x0 - 5.0f * s, g.limiter_led.y0 - 5.0f * s,
                         g.limiter_led.x1 + 0.5f * kLimiterGap * s, g.limiter_led.y1 + 5.0f * s};
  const Rect screen{0.0f, 0.0f, io.DisplaySize.x, io.DisplaySize.y};
  if (input_blocked)
    hide_tooltip(state.limiter_tooltip);
  else
    draw_tooltip((base + "/limiter_tooltip").c_str(), state.limiter_tooltip, lamp_target,
                 "Lights up while the Safety Limiter holds the level down", theme, fonts, screen);
  bool limiter_value = limiter_on;
  ImGui::SetCursorScreenPos(ImVec2(g.limiter_check.x0, g.limiter_check.y0));
  if (draw_checkbox((base + "/limiter").c_str(), g.limiter_check, "LIMITER", &limiter_value, theme, fonts,
                    input_blocked)) {
    if (history != nullptr) history->record("EDIT SAFETY LIMITER");
    editor.set_safety_limiter(limiter_value);
  }
  ImGui::PopItemFlag();
}

}
