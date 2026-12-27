// SPDX-License-Identifier: GPL-3.0-or-later
#include <controlbay/layouts.h>

#include <controlbay/deck.h>
#include <tad/glyph.h>
#include <tad/tokens.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace pmo::ui {

namespace {

float line_h(float size) { return size * 1.35f; }
double js_round(double v) { return std::floor(v + 0.5); }

std::string upper(std::string_view s) {
  std::string out(s);
  for (char& c : out)
    if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
  return out;
}

float text_width(ImFont* font, float size, std::string_view text) {
  if (font == nullptr || text.empty()) return 0.0f;
  return font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.data(), text.data() + text.size()).x;
}

std::string ellipsize(ImFont* font, float size, std::string_view text, float max_w) {
  if (text.empty()) return "";
  if (text_width(font, size, text) <= max_w) return std::string(text);
  if (max_w <= 0.0f) return "";
  const std::string dots = "...";
  const float dots_w = text_width(font, size, dots);
  if (max_w <= dots_w) return dots;
  std::string out(text);
  while (!out.empty() && text_width(font, size, out + dots) > max_w) out.pop_back();
  return out + dots;
}

std::vector<std::string> wrap_words(ImFont* font, float size, std::string_view text, float max_w) {
  std::vector<std::string> lines;
  std::string line;
  size_t i = 0;
  while (i < text.size()) {
    while (i < text.size() && text[i] == ' ') ++i;
    if (i >= text.size()) break;
    size_t j = i;
    while (j < text.size() && text[j] != ' ') ++j;
    const std::string word(text.substr(i, j - i));
    const std::string candidate = line.empty() ? word : line + " " + word;
    if (!line.empty() && text_width(font, size, candidate) > max_w) {
      lines.push_back(line);
      line = word;
    } else {
      line = candidate;
    }
    i = j;
  }
  if (!line.empty() || lines.empty()) lines.push_back(line);
  return lines;
}

bool empty_table_b(const Json& table) {
  if (table.is_null()) return true;
  if (table.is_array()) return table.empty();
  if (!table.is_object()) return false;
  if (table.empty()) return true;
  return !table.contains("formula") && table.contains("modes") && table["modes"].is_array() &&
         table["modes"].empty();
}

bool modal_has_table_b(const PatchModule& module) {
  if (!module.data || !module.data->is_object()) return false;
  const auto it = module.data->find("table_b");
  if (it == module.data->end()) return false;
  return !empty_table_b(*it);
}

double param_value(const PatchModule& module, const char* id, double fallback) {
  const auto it = module.params.find(id);
  return it == module.params.end() ? fallback : it->second;
}

double module_param(const PatchEditor& editor, uint32_t module_id, std::string_view param) {
  const PatchModule* module = editor.find_module(module_id);
  const ParamInfo* info = editor.param_info(module_id, param);
  if (module != nullptr) {
    const auto it = module->params.find(std::string(param));
    if (it != module->params.end()) return it->second;
  }
  return info != nullptr ? double(info->def) : 0.0;
}

std::string effective_module_label(const PatchEditor& editor, uint32_t module) {
  const PatchModule* m = editor.find_module(module);
  if (m == nullptr) return std::to_string(module);
  if (m->label) return *m->label;
  if (const ModuleInfo* info = editor.info_of(module); info != nullptr && info->label != nullptr)
    return info->label;
  return m->type;
}

bool param_disabled(const PatchEditor& editor, uint32_t module, std::string_view param) {
  const PatchModule* m = editor.find_module(module);
  const ModuleInfo* info = editor.info_of(module);
  const ParamInfo* p = editor.param_info(module, param);
  if (m == nullptr || info == nullptr || p == nullptr) return false;
  const std::string_view type = info->type;
  if (type == "strike" && param == "length") return int(std::lround(param_value(*m, "model", 0.0))) == 0;
  if (type == "filter" && param == "gain") {
    const int response = int(std::lround(param_value(*m, "response", 0.0)));
    return !(response == 6 || response == 7 || response == 8);
  }
  if (type == "drive" && param == "crush") {
    const int model = int(std::lround(param_value(*m, "model", 0.0)));
    return !(model == 6 || model == 7);
  }
  if (type == "lfo" || type == "delay") {
    const int sync = int(std::lround(param_value(*m, "sync", 0.0)));
    if (param == "division") return sync != 1;
    if (type == "lfo" && param == "rate") return sync == 1;
    if (type == "delay" && param == "time") return sync == 1;
  }
  if (type == "modal" && (param == "b_ratio" || param == "coupling")) return !modal_has_table_b(*m);
  return false;
}

ValueSpec make_spec(const ParamInfo& param, double& to_display, double& to_engine) {
  to_display = 1.0;
  to_engine = 1.0;
  ValueSpec spec;
  spec.id = param.id != nullptr ? param.id : "";
  spec.min = param.min;
  spec.max = param.max;
  spec.default_value = param.def;
  spec.curve = param.curve;
  spec.centred = param.min < 0.0f && param.max > 0.0f;
  switch (param.unit) {
    case Unit::Choice:
      spec.type = "choice";
      spec.unit = "Choice";
      spec.display_unit = "list";
      for (const char* option : param.options) spec.choices.emplace_back(option != nullptr ? option : "");
      break;
    case Unit::Semitones:
      if (param.min == -1.0f && param.max == 1.0f) {
        spec.unit = "Plain";
        spec.display_unit = "cents";
        spec.min = double(param.min) * 100.0;
        spec.max = double(param.max) * 100.0;
        spec.default_value = double(param.def) * 100.0;
        to_display = 100.0;
        to_engine = 0.01;
        spec.curve = param.curve.scaled(to_display);
      } else {
        spec.unit = "Semitones";
        spec.display_unit = "Hz";
      }
      break;
    case Unit::Decibels:
      spec.unit = "Decibels";
      spec.display_unit = "dB";
      break;
    case Unit::Seconds:
      spec.unit = "Seconds";
      spec.display_unit = "s / ms";
      break;
    case Unit::Hertz:
      spec.unit = "Hertz";
      spec.display_unit = "Hz";
      break;
    default:
      spec.unit = "Plain";
      spec.display_unit = "";
      break;
  }
  return spec;
}

struct ControlInfo {
  int slot = 0;
  uint32_t module = 0;
  std::string param;
  std::string label;
  std::string group;
  ControlWidget widget = ControlWidget::Knob;
  bool choice = false;
  bool disabled = false;
  ValueSpec spec;
  double to_display = 1.0;
  double to_engine = 1.0;
  std::vector<std::string> choices;
};

std::vector<ControlInfo> collect_controls(const PatchEditor& editor) {
  std::vector<ControlInfo> out;
  for (const ExposedControl& e : editor.patch().exposed) {
    if (!e.visible.value_or(true)) continue;
    const PatchModule* module = editor.find_module(e.module);
    const ParamInfo* param = editor.param_info(e.module, e.param);
    if (module == nullptr || param == nullptr) continue;
    ControlInfo info;
    info.slot = e.slot;
    info.module = e.module;
    info.param = e.param;
    info.label = e.label;
    info.group = e.group ? *e.group : effective_module_label(editor, e.module);
    info.choice = param->unit == Unit::Choice;
    const ControlWidget requested =
        e.widget ? *e.widget : (info.choice ? ControlWidget::Dropdown : ControlWidget::Knob);
    if (info.choice)
      info.widget = (requested == ControlWidget::Switcher && param->options.size() <= 4) ? ControlWidget::Switcher
                                                                                         : ControlWidget::Dropdown;
    else if (requested == ControlWidget::VerticalSlider || requested == ControlWidget::TickSlider)
      info.widget = requested;
    else
      info.widget = ControlWidget::Knob;
    info.disabled = param_disabled(editor, e.module, e.param);
    info.spec = make_spec(*param, info.to_display, info.to_engine);
    info.choices = info.spec.choices;
    out.push_back(std::move(info));
  }
  return out;
}

constexpr float kLargestKnob = 132.0f;
constexpr float kLargestCompactKnob = 88.0f;
constexpr float kLargestFader = 220.0f;
constexpr float kGrowths[] = {2.5f, 2.2f, 2.0f, 1.8f, 1.6f, 1.4f, 1.2f, 1.0f};

struct Sizes {
  float base_knob = 62.0f;
  float minimal_knob = 66.0f;
  float base_fader = 104.0f;
  float minimal_fader = 108.0f;
  float compact_knob = 48.0f;
  float compact_fader = 76.0f;

  Sizes grown(float by) const {
    Sizes z = *this;
    z.base_knob = std::max(base_knob, std::min(kLargestKnob, base_knob * by));
    z.compact_knob = std::min(kLargestCompactKnob, compact_knob * by);
    z.base_fader = std::max(base_fader, std::min(kLargestFader, base_fader * by));
    z.compact_fader = std::min(kLargestFader, compact_fader * by);
    return z;
  }
};

Sizes proportional_sizes(const Rect& viewport, bool inspector_open, float scale) {
  const float s = std::max(scale, 0.01f);
  const float vw = viewport.w() / s -
                   (inspector_open ? float(kTokens.space.inspector_width) : float(kTokens.space.inspector_collapsed_strip));
  const float vh = viewport.h() / s;
  Sizes z;
  z.base_knob = float(js_round(std::max(46.0, std::min(82.0, std::min(vw * 0.052, vh * 0.084)))));
  z.minimal_knob = float(js_round(std::max(66.0, std::min(180.0, std::min(vw * 0.075, vh * 0.12)))));
  z.base_fader = float(js_round(std::max(76.0, std::min(132.0, vh * 0.13))));
  z.minimal_fader = float(js_round(std::max(108.0, std::min(188.0, vh * 0.21))));
  return z;
}

constexpr float kHandleAndScrollbar = 40.0f;
constexpr float kLeftPad = 24.0f;
constexpr float kLeastRoomWidth = 250.0f;
constexpr float kLeastRoomHeight = 312.0f;
constexpr float kLeastScale = 0.5f;
constexpr float kNarrowestTrack = 110.0f;
constexpr float kNarrowestGlyphTrack = 40.0f;

float covered_right(bool inspector_open, float scale) {
  const float covered =
      float(inspector_open ? kTokens.space.inspector_width : kTokens.space.inspector_collapsed_strip);
  return (covered + kHandleAndScrollbar) * scale;
}

float scale_that_fits(const Rect& stage, float right_inset, float scale) {
  const float by_width = (stage.w() - right_inset) / (kLeftPad + kLeastRoomWidth);
  const float by_height = stage.h() / kLeastRoomHeight;
  return std::min(scale, std::max(kLeastScale, std::min(by_width, by_height)));
}

constexpr int kMostLabelRows = 2;
constexpr float kNarrowestPanel = 190.0f;
constexpr float kNarrowestMacroPanel = 95.0f;

int columns_that_fit(float width, float gap, float narrowest, int most) {
  const int fit = int(std::floor((width + gap) / (narrowest + gap)));
  return std::clamp(fit, 1, most);
}

std::string two_row_label(ImFont* font, float size, const std::string& text, float max_w) {
  const std::vector<std::string> lines = wrap_words(font, size, text, max_w);
  if (lines.size() < 2) return ellipsize(font, size, text, max_w);
  std::string rest = lines[1];
  for (size_t i = 2; i < lines.size(); ++i) rest += " " + lines[i];
  return ellipsize(font, size, lines[0], max_w) + "\n" + ellipsize(font, size, rest, max_w);
}

float label_share(const std::vector<int>& indices, const std::vector<ControlBayItemLayout>& items, ImFont* font,
                  float size, float width, float gap) {
  float longest = 1.0f;
  for (const int idx : indices)
    for (const std::string& word : wrap_words(font, size, upper(items[size_t(idx)].label), 0.0f))
      longest = std::max(longest, text_width(font, size, word));
  const int most = std::max(1, int(indices.size()));
  const int per_line = std::clamp(int(std::floor((width + gap) / (longest + gap))), 1, most);
  return std::max(1.0f, (width - gap * float(per_line - 1)) / float(per_line));
}

struct PlanItem {
  int idx = -1;
  float w = 0.0f;
  float h = 0.0f;
  float label_budget = 0.0f;
  Rect label_rel;
  Rect widget_rel;
  bool has_label_rect = false;
};

PlanItem measure_item(ControlBayItemLayout& item, const PatchEditor& editor, const Theme& theme,
                      const FontSet& fonts, ControlSizeMode mode, float full_w, float label_budget,
                      const Sizes& sizes) {
  const float s = theme.scale();
  const float micro = theme.font_size(FontSize::Micro);
  const float lh = line_h(micro);
  const float gap3 = 3.0f * s;
  const float gap4 = 4.0f * s;
  const double engine = module_param(editor, item.module, item.param);
  const double display = engine * item.to_display;
  item.size = mode;
  PlanItem p;
  p.idx = -1;
  p.label_budget = std::max(0.0f, label_budget);
  item.label_max_width = p.label_budget;
  item.draw_label = two_row_label(fonts.mono_bold, micro, upper(item.label), p.label_budget);
  item.label_rows = 1;
  if (item.choice) {
    const float choice_h = 23.5f * s;
    const float box_h = lh + gap4 + choice_h;
    p.w = full_w;
    p.h = box_h;
    p.label_rel = {0.0f, 0.0f, full_w, lh};
    p.widget_rel = {0.0f, lh + gap4, full_w, box_h};
    p.has_label_rect = true;
    p.label_budget = full_w;
    item.label_max_width = full_w;
    item.draw_label = ellipsize(fonts.mono_bold, micro, upper(item.label), full_w);
    return p;
  }
  if (item.widget == ControlWidget::VerticalSlider) {
    const float logical = mode == ControlSizeMode::Minimal
                              ? sizes.minimal_fader
                              : mode == ControlSizeMode::Compact ? sizes.compact_fader : sizes.base_fader;
    const float w_px = 26.0f * s;
    const float h_px = logical * s;
    item.size_logical = logical;
    const float wrap_w = std::max(w_px, text_width(fonts.mono_bold, micro, item.draw_label));
    p.w = wrap_w;
    p.h = h_px + gap4 + lh;
    p.widget_rel = {0.0f, 0.0f, wrap_w, p.h};
    return p;
  }
  if (item.widget == ControlWidget::TickSlider) {
    const std::string value_text = format_spec_value(display, item.spec);
    const float value_w = text_width(fonts.mono_bold, micro, value_text);
    const float extra = 8.0f * s + value_w;
    const float max_label = std::max(0.0f, full_w - extra);
    p.label_budget = max_label;
    item.label_max_width = max_label;
    item.draw_label = ellipsize(fonts.mono_bold, micro, upper(item.label), max_label);
    const float label_w = text_width(fonts.mono_bold, micro, item.draw_label);
    const float wrap_w = std::max(full_w, label_w + extra);
    const float head_h = 15.0f * s;
    const float track_h = 18.0f * s;
    p.w = wrap_w;
    p.h = item.draw_label.empty() ? track_h : head_h + gap3 + track_h;
    p.widget_rel = {0.0f, 0.0f, wrap_w, p.h};
    return p;
  }
  const float logical = mode == ControlSizeMode::Minimal
                            ? sizes.minimal_knob
                            : mode == ControlSizeMode::Compact ? sizes.compact_knob : sizes.base_knob;
  item.size_logical = logical;
  const float size_px = logical * s;
  const std::string readout = format_spec_value(display, item.spec);
  const float ro_text_w = text_width(fonts.mono, micro, readout);
  const float ro_box_w = std::max(44.0f * s, ro_text_w);
  const float label_w = text_width(fonts.mono_bold, micro, item.draw_label);
  const float wrap_w = std::max({size_px, label_w, ro_box_w});
  const float wrap_h = size_px + gap3 + lh + gap3 + lh;
  p.w = wrap_w;
  p.h = wrap_h;
  p.widget_rel = {0.0f, 0.0f, wrap_w, wrap_h};
  return p;
}

void reserve_label_rows(std::vector<PlanItem>& plans, std::vector<ControlBayItemLayout>& items, const Theme& theme) {
  int rows = 1;
  for (const PlanItem& p : plans)
    if (items[size_t(p.idx)].draw_label.find('\n') != std::string::npos) rows = kMostLabelRows;
  for (PlanItem& p : plans) {
    ControlBayItemLayout& item = items[size_t(p.idx)];
    if (item.choice || item.widget == ControlWidget::TickSlider || item.label_rows == rows) continue;
    item.label_rows = rows;
    const float extra = float(rows - 1) * line_h(theme.font_size(FontSize::Micro));
    p.h += extra;
    p.widget_rel.y1 += extra;
  }
}

struct LinePlan {
  std::vector<PlanItem> items;
  float height = 0.0f;
};

std::vector<LinePlan> wrap_plans(const std::vector<PlanItem>& plans, float full_w, float gap) {
  std::vector<LinePlan> lines;
  for (const PlanItem& p : plans) {
    bool fits = false;
    if (!lines.empty()) {
      float w = 0.0f;
      for (size_t i = 0; i < lines.back().items.size(); ++i)
        w += lines.back().items[i].w + (i + 1 < lines.back().items.size() ? gap : 0.0f);
      fits = w + gap + p.w <= full_w + 0.01f;
    }
    if (!fits) lines.push_back(LinePlan{});
    lines.back().items.push_back(p);
    lines.back().height = std::max(lines.back().height, p.h);
  }
  return lines;
}

struct BoxPlan {
  ControlBayBoxKind kind = ControlBayBoxKind::Group;
  int col = 0;
  int row = 0;
  int span = 1;
  int item = -1;
  uint32_t module = 0;
  std::string group;
  std::vector<int> items;
  std::vector<int> upper_items;
  std::vector<int> slider_items;
  std::vector<LinePlan> lines;
  std::vector<PlanItem> slider_plans;
  float upper_h = 0.0f;
  float sliders_h = 0.0f;
  float pad_x = 14.0f;
  float pad_y = 12.0f;
  float full_w = 0.0f;
  float min_height = 0.0f;
  float x = 0.0f;
  float width = 0.0f;
};

int rows_at_most(std::vector<BoxPlan>& plans, int most) {
  int row = 0;
  int used = 0;
  for (BoxPlan& p : plans) {
    if (used > 0 && used + p.span > most) {
      ++row;
      used = 0;
    }
    p.row = row;
    p.col = used;
    used += p.span;
  }
  return row + 1;
}

void balance_rows(std::vector<BoxPlan>& plans, int cols) {
  const int rows = rows_at_most(plans, cols);
  int widest = 1;
  for (const BoxPlan& p : plans) widest = std::max(widest, p.span);
  for (int most = widest; most <= cols; ++most)
    if (rows_at_most(plans, most) <= rows) return;
}

void fill_rows(std::vector<BoxPlan>& plans, const Rect& content, float gap, float widest_beside_envelope) {
  for (size_t first = 0; first < plans.size();) {
    size_t last = first;
    int spans = 0;
    int envelopes = 0;
    int others = 0;
    for (; last < plans.size() && plans[last].row == plans[first].row; ++last) {
      spans += plans[last].span;
      plans[last].kind == ControlBayBoxKind::Envelope ? ++envelopes : ++others;
    }
    const float free = content.w() - gap * float(last - first - 1);
    const float share = free / float(spans);
    const float beside = envelopes > 0 ? std::min(share, widest_beside_envelope) : share;
    float x = content.x0;
    for (size_t i = first; i < last; ++i) {
      BoxPlan& p = plans[i];
      const bool envelope = p.kind == ControlBayBoxKind::Envelope;
      p.x = x;
      p.width = envelope ? (free - beside * float(others)) / float(envelopes) : share * float(p.span);
      if (!envelope && envelopes > 0) p.width = beside;
      x += p.width + gap;
    }
    first = last;
  }
}

float tallest_row(const BoxPlan& plan, float s) {
  if (plan.kind == ControlBayBoxKind::Envelope) return std::max(plan.min_height, std::min(plan.width * 0.5f, 720.0f * s));
  return plan.min_height * 1.35f;
}

void plan_group_box(BoxPlan& plan, std::vector<ControlBayItemLayout>& items, const std::vector<ControlInfo>& infos,
                    const PatchEditor& editor, const Theme& theme, const FontSet& fonts, float width, float s,
                    const Sizes& sizes, bool media_small) {
  const float border = 1.0f * s;
  const float gap10 = 10.0f * s;
  const float gap6 = 6.0f * s;
  plan.pad_x = (media_small ? 10.0f : 14.0f) * s;
  plan.pad_y = (media_small ? 10.0f : 12.0f) * s;
  plan.full_w = std::max(1.0f, width - 2.0f * border - 2.0f * plan.pad_x);
  std::vector<int> upper;
  std::vector<int> sliders;
  for (int idx : plan.items) {
    const ControlInfo& info = infos[size_t(idx)];
    if (!info.choice && (info.widget == ControlWidget::Knob || info.widget == ControlWidget::VerticalSlider))
      upper.push_back(idx);
    else
      sliders.push_back(idx);
  }
  plan.upper_items = upper;
  plan.slider_items = sliders;
  plan.lines.clear();
  plan.slider_plans.clear();
  plan.upper_h = 0.0f;
  plan.sliders_h = 0.0f;
  if (!upper.empty()) {
    const ControlSizeMode mode = upper.size() >= 3 ? ControlSizeMode::Compact : ControlSizeMode::Base;
    const float budget =
        label_share(upper, items, fonts.mono_bold, theme.font_size(FontSize::Micro), plan.full_w, gap10);
    std::vector<PlanItem> measured;
    for (int idx : upper) {
      PlanItem p = measure_item(items[size_t(idx)], editor, theme, fonts, mode, plan.full_w, budget, sizes);
      p.idx = idx;
      measured.push_back(p);
    }
    reserve_label_rows(measured, items, theme);
    plan.lines = wrap_plans(measured, plan.full_w, gap10);
    for (size_t i = 0; i < plan.lines.size(); ++i)
      plan.upper_h += plan.lines[i].height + (i + 1 < plan.lines.size() ? gap10 : 0.0f);
  }
  if (!sliders.empty()) {
    for (int idx : sliders) {
      PlanItem p = measure_item(items[size_t(idx)], editor, theme, fonts, ControlSizeMode::Base, plan.full_w,
                                plan.full_w, sizes);
      p.idx = idx;
      plan.slider_plans.push_back(p);
      plan.sliders_h += p.h;
    }
    plan.sliders_h += gap6 * float(sliders.size() - 1);
  }
  const float content_h = plan.upper_h + (!upper.empty() && !sliders.empty() ? gap10 : 0.0f) + plan.sliders_h;
  plan.min_height = 2.0f * border + 30.0f * s + 2.0f * plan.pad_y + content_h;
}

float header_slots(const Theme& theme, const FontSet& fonts, const Rect& header, const std::vector<int>& item_indices,
                   std::vector<ControlBayItemLayout>& items, const std::string& title_text, float title_font_size,
                   bool centered, Rect& title_rect, std::string& title_draw) {
  const float s = theme.scale();
  const float micro = theme.font_size(FontSize::Micro);
  const float gap = 4.0f * s;
  const float slot_lh = line_h(micro);
  const float inner_pad = centered ? 0.0f : 12.0f * s;
  const float inner_x0 = header.x0 + inner_pad;
  const float inner_x1 = header.x1 - inner_pad;
  float total = 0.0f;
  for (int idx : item_indices) total += text_width(fonts.mono_bold, micro, items[size_t(idx)].slot_text);
  if (!item_indices.empty()) total += gap * float(item_indices.size() - 1);
  const float line_box_h = centered ? line_h(title_font_size) : header.h();
  const float slot_y0 = header.y0 + (line_box_h - slot_lh) * 0.5f;
  float x = inner_x1 - total;
  for (int idx : item_indices) {
    ControlBayItemLayout& item = items[size_t(idx)];
    const float w = text_width(fonts.mono_bold, micro, item.slot_text);
    item.slot_rect = {x, slot_y0, x + w, slot_y0 + slot_lh};
    x += w + gap;
  }
  const float title_x1 = item_indices.empty() ? inner_x1 : (inner_x1 - total - 8.0f * s);
  title_rect = {inner_x0, header.y0, std::max(inner_x0, title_x1), centered ? header.y0 + line_box_h : header.y1};
  const float max_w = std::max(0.0f, title_rect.w());
  title_draw = ellipsize(fonts.ui_bold, title_font_size, upper(title_text), max_w);
  return max_w;
}

void place_item(ControlBayItemLayout& item, const PlanItem& plan, float x, float y) {
  item.cell = {x, y, x + plan.w, y + plan.h};
  item.widget_rect = {x + plan.widget_rel.x0, y + plan.widget_rel.y0, x + plan.widget_rel.x1, y + plan.widget_rel.y1};
  item.label_rect = plan.has_label_rect
                        ? Rect{x + plan.label_rel.x0, y + plan.label_rel.y0, x + plan.label_rel.x1, y + plan.label_rel.y1}
                        : Rect{};
}

void finalize_group_box(const BoxPlan& plan, ControlBayBoxLayout& box, std::vector<ControlBayItemLayout>& items,
                        const Theme& theme, const FontSet& fonts, const Rect& rect) {
  const float s = theme.scale();
  const float border = 1.0f * s;
  const float gap10 = 10.0f * s;
  const float gap6 = 6.0f * s;
  box.kind = ControlBayBoxKind::Group;
  box.rect = rect;
  box.header = {rect.x0 + border, rect.y0 + border, rect.x1 - border, rect.y0 + border + 30.0f * s};
  box.body = {rect.x0 + border, box.header.y1, rect.x1 - border, rect.y1 - border};
  box.group = plan.group;
  box.title = plan.group;
  box.items = plan.items;
  box.upper_items = plan.upper_items;
  box.slider_items = plan.slider_items;
  box.title_max_width = header_slots(theme, fonts, box.header, plan.items, items, plan.group,
                                     theme.font_size(FontSize::Label), false, box.title_rect, box.title_draw);
  const Rect content{box.body.x0 + plan.pad_x, box.body.y0 + plan.pad_y, box.body.x1 - plan.pad_x,
                     box.body.y1 - plan.pad_y};
  box.has_upper = !plan.lines.empty();
  box.has_sliders = !plan.slider_plans.empty();
  if (box.has_upper && box.has_sliders) {
    box.sliders = {content.x0, content.y1 - plan.sliders_h, content.x1, content.y1};
    box.upper = {content.x0, content.y0, content.x1, box.sliders.y0 - gap10};
  } else if (box.has_upper) {
    box.upper = content;
    box.sliders = {};
  } else if (box.has_sliders) {
    box.upper = {};
    const float top = content.y0 + std::max(0.0f, (content.h() - plan.sliders_h) * 0.5f);
    box.sliders = {content.x0, top, content.x1, top + plan.sliders_h};
  } else {
    box.upper = {};
    box.sliders = {};
  }
  if (box.has_upper) {
    const float total_gap = gap10 * float(plan.lines.size() - 1);
    float natural_sum = 0.0f;
    for (const LinePlan& line : plan.lines) natural_sum += line.height;
    const float available = std::max(0.0f, box.upper.h() - total_gap);
    const float per_line = plan.lines.empty() ? 0.0f : std::max(0.0f, available - natural_sum) / float(plan.lines.size());
    float y = box.upper.y0;
    for (const LinePlan& line : plan.lines) {
      const float line_h_actual = line.height + per_line;
      const float cy = y + line_h_actual * 0.5f;
      float sum_w = 0.0f;
      for (size_t i = 0; i < line.items.size(); ++i)
        sum_w += line.items[i].w + (i + 1 < line.items.size() ? gap10 : 0.0f);
      const float free = box.upper.w() - sum_w;
      const float space = line.items.empty() ? 0.0f : std::max(0.0f, free / float(line.items.size() + 1));
      float x = box.upper.x0 + space;
      for (size_t i = 0; i < line.items.size(); ++i) {
        const PlanItem& p = line.items[i];
        place_item(items[size_t(p.idx)], p, x, cy - p.h * 0.5f);
        x += p.w;
        if (i + 1 < line.items.size()) x += gap10 + space;
      }
      y += line_h_actual + gap10;
    }
  }
  if (box.has_sliders) {
    float y = box.sliders.y0;
    for (const PlanItem& p : plan.slider_plans) {
      place_item(items[size_t(p.idx)], p, box.sliders.x0, y);
      y += p.h + gap6;
    }
  }
}

void build_glyph_layout(ControlBayGlyphLayout& g, const Rect& cell, const std::string& caption,
                        const Theme& theme, const FontSet& fonts) {
  const float s = theme.scale();
  const float pad = 6.0f * s;
  const float gap = 8.0f * s;
  const float label_size = theme.font_size(FontSize::Label);
  const float lh = line_h(label_size);
  g.cell = cell;
  g.caption_text = upper(caption);
  const float inner_w = std::max(1.0f, cell.w() - 2.0f * pad);
  const float inner_h = std::max(1.0f, cell.h() - 2.0f * pad);
  g.caption_lines = wrap_words(fonts.ui_bold, label_size, g.caption_text, inner_w);
  const float caption_h = float(g.caption_lines.size()) * lh;
  const float max_glyph = std::max(16.0f * s, inner_h - gap - caption_h);
  const float glyph_size = std::max(16.0f * s, std::min({inner_w, max_glyph, std::max(16.0f * s, inner_h - 22.0f * s)}));
  const float total = glyph_size + gap + caption_h;
  const float top = cell.y0 + pad + std::max(0.0f, (inner_h - total) * 0.5f);
  const float gx0 = cell.cx() - glyph_size * 0.5f;
  g.glyph = {gx0, top, gx0 + glyph_size, top + glyph_size};
  g.caption = {cell.x0 + pad, g.glyph.y1 + gap, cell.x1 - pad, g.glyph.y1 + gap + caption_h};
}

}

ValueSpec control_value_spec(const ParamInfo& param, double& to_display, double& to_engine) {
  return make_spec(param, to_display, to_engine);
}

std::string control_slot_text(int slot) {
  char buf[16];
  std::snprintf(buf, sizeof buf, "%02d", slot);
  return buf;
}

std::string control_bay_layout_kind_name(ControlBayLayoutKind kind) {
  switch (kind) {
    case ControlBayLayoutKind::Empty: return "empty";
    case ControlBayLayoutKind::Minimal: return "minimal";
    case ControlBayLayoutKind::Macro: return "macro";
    case ControlBayLayoutKind::Grid: return "grid";
    case ControlBayLayoutKind::Dense: return "dense";
  }
  return "empty";
}

namespace {

ControlBayLayout lay_out(const PatchEditor& editor, const Rect& stage, const Rect& viewport, bool inspector_open,
                         float right_inset, const Theme& theme, const FontSet& fonts) {
  ControlBayLayout layout;
  const float s = theme.scale();
  layout.stage = stage;
  layout.root = stage;
  layout.inspector_open = inspector_open;
  layout.scale = s;
  layout.media_small = viewport.w() <= 960.0f;
  const Sizes sizes = proportional_sizes(viewport, inspector_open, s);
  layout.base_knob = sizes.base_knob;
  layout.minimal_knob = sizes.minimal_knob;
  layout.base_fader = sizes.base_fader;
  layout.minimal_fader = sizes.minimal_fader;
  const float pad_y = 19.0f * s;
  const float pad_x = kLeftPad * s;
  const float gap = 20.0f * theme.scale();
  const float left = stage.x0 + pad_x, top = stage.y0 + pad_y;
  layout.content = {left, top, std::max(left + kLeastRoomWidth * s, stage.x1 - right_inset),
                    std::max(top + 1.0f, stage.y1 - pad_y)};

  const std::vector<ControlInfo> infos = collect_controls(editor);
  std::vector<ControlBayItemLayout> items;
  items.reserve(infos.size());
  for (size_t i = 0; i < infos.size(); ++i) {
    const ControlInfo& info = infos[i];
    ControlBayItemLayout item;
    item.slot = info.slot;
    item.module = info.module;
    item.param = info.param;
    item.label = info.label;
    item.group = info.group;
    item.slot_text = control_slot_text(info.slot);
    item.widget = info.widget;
    item.choice = info.choice;
    item.disabled = info.disabled;
    item.spec = info.spec;
    item.to_display = info.to_display;
    item.to_engine = info.to_engine;
    item.choices = info.choices;
    items.push_back(std::move(item));
  }

  uint32_t env_module = 0;
  const PatchModule* env_mod = nullptr;
  std::vector<uint32_t> lfo_modules;
  for (const PatchModule& m : editor.patch().modules) {
    const ModuleInfo* info = editor.info_of(m.id);
    if (info == nullptr) continue;
    const std::string_view type = info->type;
    if (env_mod == nullptr && type == "envelope") {
      env_mod = &m;
      env_module = m.id;
    }
    if (type == "lfo") lfo_modules.push_back(m.id);
  }

  std::vector<std::string> group_order;
  std::vector<std::vector<int>> groups;
  for (size_t i = 0; i < infos.size(); ++i) {
    auto it = std::find(group_order.begin(), group_order.end(), infos[i].group);
    if (it == group_order.end()) {
      group_order.push_back(infos[i].group);
      groups.push_back({int(i)});
    } else {
      groups[size_t(it - group_order.begin())].push_back(int(i));
    }
  }

  const std::string caption = editor.patch().name && !editor.patch().name->empty() ? *editor.patch().name : "NO PRESET";

  const bool has_env = env_mod != nullptr;
  ControlBayLayoutKind kind = ControlBayLayoutKind::Grid;
  if (infos.empty())
    kind = ControlBayLayoutKind::Empty;
  else if (infos.size() > 20)
    kind = ControlBayLayoutKind::Dense;
  else if (group_order.size() <= 2 && !has_env && lfo_modules.empty())
    kind = ControlBayLayoutKind::Minimal;
  else if (group_order.size() >= 3 && group_order.size() <= 4 && has_env && lfo_modules.empty())
    kind = ControlBayLayoutKind::Macro;
  layout.kind = kind;
  const Rect full_content = layout.content;
  layout.deck_boxed = kind != ControlBayLayoutKind::Empty && kind != ControlBayLayoutKind::Minimal;
  layout.deck_height = performance_deck_height(layout.deck_boxed, full_content.w(), theme);
  float deck_y0 = full_content.y1 - layout.deck_height;
  if (deck_y0 < stage.y0 + 4.0f * s) deck_y0 = std::min(stage.y1 - layout.deck_height, stage.y0 + 4.0f * s);
  if (deck_y0 + layout.deck_height > stage.y1) deck_y0 = std::max(stage.y0, stage.y1 - layout.deck_height);
  layout.deck = {full_content.x0, deck_y0, full_content.x1, deck_y0 + layout.deck_height};
  layout.content = {full_content.x0, full_content.y0, full_content.x1,
                    std::max(full_content.y0 + 1.0f, layout.deck.y0 - gap)};
  const Rect content = layout.content;

  if (infos.empty()) {
    layout.kind = ControlBayLayoutKind::Empty;
    layout.grid = content;
    layout.empty_block = content;
    const float border = 1.0f * s;
    const float padding = 28.0f * s;
    const float gap10 = 10.0f * s;
    const float label_size = theme.font_size(FontSize::Label);
    const float micro = theme.font_size(FontSize::Micro);
    const float avail = std::max(40.0f, content.w() - 2.0f * padding - 2.0f * border);
    const std::string primary = "NO EXPOSED CONTROLS IN THIS PATCH";
    const std::string secondary = "OPEN PATCH BAY \xE2\x86\x92 SELECT A MODULE AND A PARAMETER \xE2\x86\x92 CHECK \"EXPOSE\"";
    layout.empty_primary_lines = wrap_words(fonts.mono, label_size, primary, avail);
    layout.empty_secondary_lines = wrap_words(fonts.mono, micro, secondary, avail);
    layout.empty_lines = layout.empty_primary_lines;
    layout.empty_lines.insert(layout.empty_lines.end(), layout.empty_secondary_lines.begin(),
                              layout.empty_secondary_lines.end());
    layout.empty_max_text_width = avail;
    float max_line = 0.0f;
    for (const std::string& line : layout.empty_primary_lines)
      max_line = std::max(max_line, text_width(fonts.mono, label_size, line));
    for (const std::string& line : layout.empty_secondary_lines)
      max_line = std::max(max_line, text_width(fonts.mono, micro, line));
    const float msg_w = std::min(content.w(), max_line + 2.0f * padding + 2.0f * border);
    const float primary_h = float(layout.empty_primary_lines.size()) * line_h(label_size);
    const float secondary_h = float(layout.empty_secondary_lines.size()) * line_h(micro);
    const float msg_h = primary_h + gap10 + secondary_h + 2.0f * padding + 2.0f * border;
    const float glyph_size = 168.0f * s;
    const float gap14 = 14.0f * s;
    const float total = glyph_size + gap14 + msg_h;
    const float top = content.y0 + std::max(0.0f, (content.h() - total) * 0.5f);
    layout.empty_glyph = {content.cx() - glyph_size * 0.5f, top, content.cx() + glyph_size * 0.5f, top + glyph_size};
    layout.empty_message = {content.cx() - msg_w * 0.5f, layout.empty_glyph.y1 + gap14, content.cx() + msg_w * 0.5f,
                            layout.empty_glyph.y1 + gap14 + msg_h};
    layout.empty_message_primary = {layout.empty_message.x0 + padding + border,
                                    layout.empty_message.y0 + padding + border,
                                    layout.empty_message.x1 - padding - border,
                                    layout.empty_message.y0 + padding + border + primary_h};
    layout.empty_message_secondary = {layout.empty_message_primary.x0,
                                      layout.empty_message_primary.y1 + gap10,
                                      layout.empty_message_primary.x1,
                                      layout.empty_message_primary.y1 + gap10 + secondary_h};
    layout.content_height = content.h();
    layout.scrollable = false;
    layout.max_scroll = 0.0f;
    layout.items.clear();
    return layout;
  }

  if (infos.size() > 20) {
    layout.kind = ControlBayLayoutKind::Dense;
    const float gap10 = 10.0f * s;
    struct DensePlan {
      int idx = -1;
      PlanItem item;
      float min_h = 0.0f;
      float row_h = 0.0f;
      Rect rect;
      int row = 0;
      int col = 0;
    };
    std::vector<DensePlan> dense;
    int cols = 1;
    int rows = 1;
    float card_w = 0.0f;
    float total = 0.0f;
    for (const float growth : kGrowths) {
      const float min_card = 152.0f * growth * s;
      cols = std::max(1, int(std::floor((content.w() + gap10) / (min_card + gap10))));
      card_w = (content.w() - gap10 * float(cols - 1)) / float(cols);
      dense.clear();
      for (size_t i = 0; i < items.size(); ++i) {
        DensePlan plan;
        plan.idx = int(i);
        const float inner_w = std::max(1.0f, card_w - 2.0f * s - 20.0f * s);
        plan.item = measure_item(items[i], editor, theme, fonts, ControlSizeMode::Compact, inner_w, inner_w, sizes.grown(growth));
        plan.item.idx = int(i);
        std::vector<PlanItem> alone{plan.item};
        reserve_label_rows(alone, items, theme);
        plan.item = alone.front();
        plan.min_h = 2.0f * s + 30.0f * s + 20.0f * s + plan.item.h;
        dense.push_back(plan);
      }
      rows = int((dense.size() + size_t(cols) - 1) / size_t(cols));
      total = 0.0f;
      for (int r = 0; r < rows; ++r) {
        float row_h = 0.0f;
        for (int c = 0; c < cols; ++c) {
          const size_t idx = size_t(r * cols + c);
          if (idx < dense.size()) {
            dense[idx].row = r;
            dense[idx].col = c;
            row_h = std::max(row_h, dense[idx].min_h);
          }
        }
        for (int c = 0; c < cols; ++c) {
          const size_t idx = size_t(r * cols + c);
          if (idx < dense.size()) dense[idx].row_h = row_h;
        }
        total += row_h + (r + 1 < rows ? gap10 : 0.0f);
      }
      if (total <= content.h()) break;
    }
    float y = content.y0;
    for (int r = 0; r < rows; ++r) {
      for (int c = 0; c < cols; ++c) {
        const size_t idx = size_t(r * cols + c);
        if (idx >= dense.size()) continue;
        DensePlan& plan = dense[idx];
        const float x = content.x0 + float(c) * (card_w + gap10);
        plan.rect = {x, y, x + card_w, y + plan.row_h};
      }
      const float row_h = [&] {
        for (int c = 0; c < cols; ++c) {
          const size_t idx = size_t(r * cols + c);
          if (idx < dense.size()) return dense[idx].row_h;
        }
        return 0.0f;
      }();
      y += row_h + gap10;
    }
    layout.content_height = std::max(content.h(), total);
    layout.scrollable = total > content.h() + 0.5f;
    layout.max_scroll = std::max(0.0f, layout.content_height - content.h());
    layout.grid = {content.x0, content.y0, content.x1, content.y0 + layout.content_height};
    for (DensePlan& plan : dense) {
      ControlBayBoxLayout box;
      box.kind = ControlBayBoxKind::DenseCard;
      box.rect = plan.rect;
      box.header = {plan.rect.x0 + s, plan.rect.y0 + s, plan.rect.x1 - s, plan.rect.y0 + s + 30.0f * s};
      box.body = {plan.rect.x0 + s, box.header.y1, plan.rect.x1 - s, plan.rect.y1 - s};
      box.group = items[size_t(plan.idx)].group;
      box.title = box.group;
      box.slot = items[size_t(plan.idx)].slot;
      box.slot_text = items[size_t(plan.idx)].slot_text;
      box.items = {plan.idx};
      box.title_max_width = header_slots(theme, fonts, box.header, {plan.idx}, items, box.group,
                                         theme.font_size(FontSize::Label), false, box.title_rect, box.title_draw);
      const float pad = 10.0f * s;
      const Rect body_content{box.body.x0 + pad, box.body.y0 + pad, box.body.x1 - pad, box.body.y1 - pad};
      const float x = body_content.x0 + std::max(0.0f, (body_content.w() - plan.item.w) * 0.5f);
      place_item(items[size_t(plan.idx)], plan.item, x, body_content.y0);
      layout.boxes.push_back(std::move(box));
    }
    layout.items = std::move(items);
    return layout;
  }

  const bool minimal = kind == ControlBayLayoutKind::Minimal;
  const bool macro = kind == ControlBayLayoutKind::Macro &&
                     columns_that_fit(content.w(), gap, kNarrowestMacroPanel * s, 4) == 4;

  if (minimal) {
    layout.kind = ControlBayLayoutKind::Minimal;
    const float pad_top = layout.media_small ? 6.0f * s : 8.0f * s;
    const float pad_side = layout.media_small ? 6.0f * s : 12.0f * s;
    const Rect inner{content.x0 + pad_side, content.y0 + pad_top, content.x1 - pad_side, content.y1 - pad_top};
    const float gap_min = (layout.media_small ? 12.0f : 20.0f) * s;
    const float min_side = (layout.media_small ? 160.0f : 190.0f) * s;
    const float frac = layout.media_small ? 0.30f : 0.27f;
    const bool alone = group_order.size() == 1;
    const float equal_side = (inner.w() - gap_min) * 0.5f;
    const float side_with_glyph = std::max(min_side, inner.w() * frac);
    const float glyph_w = alone ? equal_side : inner.w() - 2.0f * side_with_glyph - 2.0f * gap_min;
    const bool has_glyph = glyph_w >= (alone ? kNarrowestTrack : kNarrowestGlyphTrack) * s;
    const bool stacked = !alone && !has_glyph && equal_side < kNarrowestTrack * s;
    const float side = has_glyph ? (alone ? equal_side : side_with_glyph)
                                 : (alone || stacked ? inner.w() : equal_side);
    const float second_x = stacked ? inner.x0 : inner.x1 - side;
    const float heading_font = theme.font_size(FontSize::Body);
    const float heading_lh = line_h(heading_font);
    const float heading_h = heading_lh + 6.0f * s + 1.0f * s;
    const float gap18 = 18.0f * s;
    const float gap12 = 12.0f * s;
    float used_h = 0.0f;
    for (size_t g = 0; g < group_order.size() && g < 2; ++g) {
      const float track_w_g = side;
      const float track_x_g = g == 0 ? inner.x0 : second_x;
      std::vector<PlanItem> measured;
      const float budget =
          label_share(groups[g], items, fonts.mono_bold, theme.font_size(FontSize::Micro), track_w_g, gap12);
      for (int idx : groups[g]) {
        PlanItem p = measure_item(items[size_t(idx)], editor, theme, fonts, ControlSizeMode::Minimal, track_w_g, budget,
                                  sizes);
        p.idx = idx;
        measured.push_back(p);
      }
      reserve_label_rows(measured, items, theme);
      const std::vector<LinePlan> lines = wrap_plans(measured, track_w_g, gap12);
      float controls_h = 0.0f;
      for (size_t i = 0; i < lines.size(); ++i) controls_h += lines[i].height + (i + 1 < lines.size() ? gap12 : 0.0f);
      const float col_h = heading_h + gap18 + controls_h;
      const float col_y = stacked ? inner.y0 + (g == 0 ? 0.0f : used_h + gap18)
                                  : inner.y0 + std::max(0.0f, (inner.h() - col_h) * 0.5f);
      used_h = std::max(used_h, col_y + col_h - inner.y0);
      ControlBayMinimalColumn col;
      col.group = group_order[g];
      col.rect = {track_x_g, col_y, track_x_g + track_w_g, col_y + col_h};
      col.heading = {col.rect.x0, col_y, col.rect.x1, col_y + heading_h};
      col.controls = {col.rect.x0, col.heading.y1 + gap18, col.rect.x1, col.rect.y1};
      col.items = groups[g];
      col.title_max_width = header_slots(theme, fonts, col.heading, groups[g], items, group_order[g], heading_font, true,
                                         col.title_rect, col.title_draw);
      float y = col.controls.y0;
      for (const LinePlan& line : lines) {
        float sum_w = 0.0f;
        for (size_t i = 0; i < line.items.size(); ++i)
          sum_w += line.items[i].w + (i + 1 < line.items.size() ? gap12 : 0.0f);
        const float free = col.controls.w() - sum_w;
        const float space = line.items.empty() ? 0.0f : std::max(0.0f, free / float(line.items.size() + 1));
        float x = col.controls.x0 + space;
        for (size_t i = 0; i < line.items.size(); ++i) {
          const PlanItem& p = line.items[i];
          place_item(items[size_t(p.idx)], p, x, y + (line.height - p.h) * 0.5f);
          x += p.w;
          if (i + 1 < line.items.size()) x += gap12 + space;
        }
        y += line.height + gap12;
      }
      layout.minimal_columns.push_back(std::move(col));
    }
    if (has_glyph) {
      const float glyph_x = inner.x0 + side + gap_min;
      build_glyph_layout(layout.glyph, {glyph_x, inner.y0, glyph_x + glyph_w, inner.y1}, caption, theme, fonts);
    }
    layout.content_height = std::max({content.h(), 320.0f * s, used_h + 2.0f * pad_top});
    layout.scrollable = layout.content_height > content.h() + 0.5f;
    layout.max_scroll = std::max(0.0f, layout.content_height - content.h());
    layout.grid = {content.x0, content.y0, content.x1, content.y0 + layout.content_height};
    layout.items = std::move(items);
    return layout;
  }

  const int most = layout.media_small ? 2 : std::clamp(int(content.w() / (380.0f * s)), 4, 6);
  const int cols = macro ? 4 : columns_that_fit(content.w(), gap, kNarrowestPanel * s, most);
  const float col_w = (content.w() - gap * float(cols - 1)) / float(cols);
  auto col_x = [&](int c) { return content.x0 + float(c) * (col_w + gap); };
  auto span_w = [&](int span) { return float(span) * col_w + float(span - 1) * gap; };

  layout.kind = macro ? ControlBayLayoutKind::Macro : ControlBayLayoutKind::Grid;
  std::vector<BoxPlan> plans;
  plans.reserve(group_order.size() + 3);
  for (size_t g = 0; g < group_order.size(); ++g) {
    BoxPlan plan;
    plan.kind = ControlBayBoxKind::Group;
    plan.group = group_order[g];
    plan.items = groups[g];
    plans.push_back(std::move(plan));
  }
  if (macro) {
    const int mapping[4][2] = {{0, 0}, {0, 1}, {3, 0}, {3, 1}};
    for (size_t g = 0; g < group_order.size() && g < 4; ++g) {
      plans[g].col = mapping[g][0];
      plans[g].row = mapping[g][1];
      plans[g].span = 1;
    }
    BoxPlan env;
    env.kind = ControlBayBoxKind::Envelope;
    env.module = env_module;
    env.col = 1;
    env.row = 1;
    env.span = group_order.size() == 3 ? 3 : 2;
    plans.push_back(std::move(env));
    for (BoxPlan& p : plans) {
      p.x = col_x(p.col);
      p.width = span_w(p.span);
    }
  } else {
    const int sequence_lfo = std::min(2, int(lfo_modules.size()));
    std::vector<BoxPlan> appended;
    if (sequence_lfo >= 1) {
      BoxPlan lfo;
      lfo.kind = ControlBayBoxKind::Lfo;
      lfo.module = lfo_modules[0];
      lfo.span = 1;
      appended.push_back(std::move(lfo));
    }
    if (has_env) {
      BoxPlan env;
      env.kind = ControlBayBoxKind::Envelope;
      env.module = env_module;
      env.span = cols > 2 ? 2 : 1;
      appended.push_back(std::move(env));
    }
    if (sequence_lfo >= 2) {
      BoxPlan lfo;
      lfo.kind = ControlBayBoxKind::Lfo;
      lfo.module = lfo_modules[1];
      lfo.span = 1;
      appended.push_back(std::move(lfo));
    }
    for (BoxPlan& p : appended) plans.push_back(std::move(p));
    balance_rows(plans, cols);
    fill_rows(plans, content, gap, 420.0f * s);
  }
  const int rows = [&] {
    int max_row = 0;
    for (const BoxPlan& p : plans) max_row = std::max(max_row, p.row);
    return max_row + 1;
  }();
  const float row_min = (layout.media_small ? 176.0f : 186.0f) * s;
  const float total_gap = gap * float(rows - 1);
  std::vector<float> row_intrinsic;
  Sizes used = sizes;
  auto measure = [&](float growth) {
    used = sizes.grown(growth);
    row_intrinsic.assign(size_t(rows), row_min);
    size_t lines = 0;
    for (BoxPlan& plan : plans) {
      if (plan.kind == ControlBayBoxKind::Group)
        plan_group_box(plan, items, infos, editor, theme, fonts, plan.width, s, used, layout.media_small);
      if (plan.kind == ControlBayBoxKind::Envelope) plan.min_height = 166.5f * s;
      if (plan.kind == ControlBayBoxKind::Lfo) {
        const float knob_px = used.base_knob * s;
        const float micro = theme.font_size(FontSize::Micro);
        const float knob_wrap_h = knob_px + 3.0f * s + line_h(micro) + 3.0f * s + line_h(micro);
        const float div_block = line_h(theme.font_size(FontSize::Label)) + 4.0f * s + 24.0f * s;
        const float row_h = std::max(knob_wrap_h, div_block);
        plan.min_height = 2.0f * s + 30.0f * s + 24.0f * s + 24.0f * s + 24.0f * s + 20.0f * s + row_h;
      }
      row_intrinsic[size_t(plan.row)] = std::max(row_intrinsic[size_t(plan.row)], plan.min_height);
      lines += plan.lines.size();
    }
    return lines;
  };
  auto sum_of = [&](const std::vector<float>& heights) {
    float sum = total_gap;
    for (float h : heights) sum += h;
    return sum;
  };
  const size_t fewest_lines = measure(1.0f);
  for (const float growth : kGrowths) {
    const size_t lines = measure(growth);
    if (growth == 1.0f || (lines <= fewest_lines && sum_of(row_intrinsic) <= content.h())) break;
  }
  layout.base_knob = used.base_knob;
  std::vector<float> row_heights = row_intrinsic;
  float grid_top = content.y0;
  if (sum_of(row_intrinsic) <= content.h() + 0.001f) {
    std::vector<float> row_most = row_intrinsic;
    for (const BoxPlan& plan : plans)
      row_most[size_t(plan.row)] = std::max(row_most[size_t(plan.row)], tallest_row(plan, s));
    const float wanted = sum_of(row_most) - sum_of(row_intrinsic);
    const float extra = content.h() - sum_of(row_intrinsic);
    const float share = wanted > 0.0f ? std::min(1.0f, extra / wanted) : 0.0f;
    for (size_t r = 0; r < row_heights.size(); ++r) row_heights[r] += share * (row_most[r] - row_intrinsic[r]);
    grid_top += std::max(0.0f, content.h() - sum_of(row_heights)) * 0.5f;
    layout.content_height = content.h();
  } else {
    layout.content_height = sum_of(row_intrinsic);
  }
  layout.scrollable = layout.content_height > content.h() + 0.5f;
  layout.max_scroll = std::max(0.0f, layout.content_height - content.h());
  layout.grid = {content.x0, content.y0, content.x1, content.y0 + layout.content_height};
  std::vector<float> row_y(size_t(rows), grid_top);
  for (int r = 1; r < rows; ++r) row_y[size_t(r)] = row_y[size_t(r - 1)] + row_heights[size_t(r - 1)] + gap;
  for (const BoxPlan& plan : plans) {
    const float x = plan.x;
    const float y = row_y[size_t(plan.row)];
    const Rect rect{x, y, x + plan.width, y + row_heights[size_t(plan.row)]};
    if (plan.kind == ControlBayBoxKind::Group) {
      ControlBayBoxLayout box;
      box.kind = ControlBayBoxKind::Group;
      finalize_group_box(plan, box, items, theme, fonts, rect);
      layout.boxes.push_back(std::move(box));
    } else if (plan.kind == ControlBayBoxKind::Envelope) {
      ControlBayBoxLayout box;
      box.kind = ControlBayBoxKind::Envelope;
      box.rect = rect;
      box.module = plan.module;
      layout.boxes.push_back(std::move(box));
      layout.envelope_box = rect;
      layout.has_envelope = true;
      layout.envelope_module = plan.module;
    } else if (plan.kind == ControlBayBoxKind::Lfo) {
      ControlBayBoxLayout box;
      box.kind = ControlBayBoxKind::Lfo;
      box.rect = rect;
      box.module = plan.module;
      layout.boxes.push_back(std::move(box));
      layout.lfo_boxes.push_back(rect);
      layout.lfo_modules.push_back(plan.module);
    }
  }
  if (macro) {
    const Rect glyph_cell{col_x(1), row_y[0], col_x(1) + span_w(2), row_y[0] + row_heights[0]};
    build_glyph_layout(layout.glyph, glyph_cell, caption, theme, fonts);
  }
  layout.items = std::move(items);
  return layout;
}

}

ControlBayLayout compute_control_bay_layout(const PatchEditor& editor, const Rect& stage, const Rect& viewport,
                                            bool inspector_open, const Theme& theme, const FontSet& fonts) {
  const float right_inset = covered_right(inspector_open, theme.scale());
  Theme fitted = theme;
  fitted.set_zoomed_scale(scale_that_fits(stage, right_inset, theme.scale()));
  return lay_out(editor, stage, viewport, inspector_open, right_inset, fitted, fonts);
}

}
