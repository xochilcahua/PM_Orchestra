// SPDX-License-Identifier: GPL-3.0-or-later
#include <graphics/level_meter.h>
#include <graphics/tap_views.h>
#include <patchbay/module_box.h>

#include <tad/focus.h>
#include <tad/icons.h>
#include <tad/shadow.h>
#include <tad/tokens.h>
#include <tad/fill.h>

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <optional>
#include <string>
#include <vector>

namespace pmo::ui {

namespace {

constexpr float kMonoCharWidth = 6.0f;
constexpr float kParamsPadX = 12.0f;
constexpr float kHeaderPadLeft = 6.0f;
constexpr float kHeaderPadRight = 8.0f;
constexpr float kPortRowHeight = 10.0f;
constexpr float kPortRowGap = 6.0f;
constexpr float kErrorPadX = 6.0f;
constexpr float kErrorPadY = 4.0f;
constexpr float kErrorIconSize = 12.0f;
constexpr float kErrorGap = 6.0f;
constexpr float kChoiceHeight = 24.0f;
constexpr float kCompactRowHeight = 18.0f;
constexpr float kLabelLineHeight = 13.5f;
constexpr float kKnobSize = 38.0f;
constexpr float kKnobLabelGap = 3.0f;
constexpr float kFaderWidth = 26.0f;
constexpr float kFaderHeight = 72.0f;
constexpr float kFaderLabelGap = 4.0f;
constexpr float kTickHeadHeight = 15.0f;
constexpr float kTickGap = 3.0f;
constexpr float kTickTrackHeight = 18.0f;
constexpr float kFlexGapX = 12.0f;
constexpr float kFlexGapY = 10.0f;
constexpr float kParamsGap = 7.0f;
constexpr float kStepWidth = 88.0f;
constexpr float kDropdownWidth = 112.0f;
constexpr float kGraphicMarginX = 10.0f;

float line_h(float font) { return font * 1.35f; }

std::string upper(std::string_view text) {
  std::string out(text);
  for (char& c : out)
    if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
  return out;
}

float est_text_w(std::string_view text) { return float(text.size()) * kMonoCharWidth; }

float port_rows_height(size_t rows) {
  if (rows == 0) return 0.0f;
  return float(rows) * kPortRowHeight + float(rows - 1) * kPortRowGap;
}

size_t non_choice_params(const ModuleInfo& info) {
  size_t n = 0;
  for (const ParamInfo& p : info.params)
    if (p.unit != Unit::Choice) ++n;
  return n;
}

float module_width(const ModuleInfo& info, ModuleDensity density) {
  if (density == ModuleDensity::Minimal) return float(kTokens.component.module_min_width);
  return std::clamp(140.0f + 24.0f * float(info.params.size()), 176.0f,
                    float(kTokens.component.module_max_width));
}

std::vector<std::string> error_lines(float width, float border, std::string_view error) {
  std::vector<std::string> lines;
  if (error.empty()) return lines;
  const float bar_w = width - 2.0f * border - 20.0f;
  const float text_avail = std::max(1.0f, bar_w - 2.0f * kErrorPadX - kErrorIconSize - kErrorGap);
  const size_t max_chars = size_t(std::max(1, int(std::floor(text_avail / kMonoCharWidth + 1e-4f))));
  std::string line;
  size_t pos = 0;
  while (pos < error.size()) {
    while (pos < error.size() && error[pos] == ' ') ++pos;
    if (pos >= error.size()) break;
    size_t end = pos;
    while (end < error.size() && error[end] != ' ') ++end;
    const std::string_view word = error.substr(pos, end - pos);
    if (!line.empty() && line.size() + 1 + word.size() > max_chars) {
      lines.push_back(line);
      line.clear();
    }
    if (word.size() > max_chars) {
      size_t at = 0;
      while (at < word.size()) {
        const size_t take = std::min(max_chars, word.size() - at);
        lines.push_back(std::string(word.substr(at, take)));
        at += take;
      }
      pos = end;
      continue;
    }
    if (!line.empty()) line.push_back(' ');
    line.append(word);
    pos = end;
  }
  if (!line.empty()) lines.push_back(line);
  if (lines.empty()) lines.push_back(std::string(error));
  return lines;
}

float error_bar_height(float width, float border, std::string_view error) {
  if (error.empty()) return 0.0f;
  const size_t lines = error_lines(width, border, error).size();
  return float(lines) * kLabelLineHeight + 2.0f * kErrorPadY + 2.0f * border;
}

const ParamInfo* find_param_info(const ModuleInfo& info, std::string_view id) {
  for (const ParamInfo& p : info.params)
    if (id == p.id) return &p;
  return nullptr;
}

double engine_value_of(const PatchModule& module, const ParamInfo& p) {
  const auto it = module.params.find(p.id);
  return it == module.params.end() ? double(p.def) : it->second;
}

struct ControlPlacement {
  const ParamInfo* param = nullptr;
  const MainParamSpec* spec = nullptr;
  ParamWidgetKind widget = ParamWidgetKind::Knob;
  Rect row{};
  Rect label{};
  Rect control{};
  Rect value{};
  bool compact = false;
  bool wrapped = false;
};

struct Child {
  float height = 0.0f;
  std::vector<ControlPlacement> controls;
};

struct ModuleBoxLayout {
  float width = 0.0f;
  float height = 0.0f;
  float border = 1.0f;
  float header_h = kCanvasModuleHeaderHeight;
  Rect header{};
  Rect body{};
  Rect error_bar{};
  bool has_error = false;
  std::string error;
  bool show_params = false;
  bool compact = false;
  Rect graphic{};
  Rect params{};
  float ports_top = 0.0f;
  std::vector<ControlPlacement> controls;
};

void pack_flex_row(const std::vector<ControlPlacement>& items, size_t begin, size_t end, float inner_x, float inner_w,
                   float child_y, float item_h, ControlPlacement* out, float* next_y) {
  float used = 0.0f;
  for (size_t i = begin; i < end; ++i) {
    const float w = items[i].row.w();
    used += (i == begin ? 0.0f : kFlexGapX) + w;
  }
  const float leftover = std::max(0.0f, inner_w - used);
  const float extra = leftover / float((end - begin) + 1);
  float x = inner_x + extra;
  for (size_t i = begin; i < end; ++i) {
    const float w = items[i].row.w();
    ControlPlacement c = items[i];
    c.row = {x, child_y, x + w, child_y + item_h};
    c.control = c.row;
    c.label = c.row;
    *out = c;
    ++out;
    x += w + kFlexGapX + extra;
  }
  *next_y = child_y + item_h + kFlexGapY;
}

Child build_flex_child(const std::vector<ControlPlacement>& items, bool fader, float inner_x, float inner_w) {
  Child child;
  if (items.empty()) return child;
  const float item_h = fader ? (kFaderHeight + kFaderLabelGap + kLabelLineHeight)
                             : (kKnobSize + kKnobLabelGap + kLabelLineHeight);
  float y = 0.0f;
  size_t begin = 0;
  while (begin < items.size()) {
    size_t end = begin;
    float used = 0.0f;
    while (end < items.size()) {
      const float w = items[end].row.w();
      const float next = used + (end == begin ? 0.0f : kFlexGapX) + w;
      if (end > begin && next > inner_w + 0.001f) break;
      used = next;
      ++end;
    }
    const size_t max_items = end - begin;
    child.controls.resize(child.controls.size() + max_items);
    pack_flex_row(items, begin, end, inner_x, inner_w, y, item_h,
                  child.controls.data() + (child.controls.size() - max_items), &y);
    begin = end;
  }
  child.height = y > kFlexGapY ? y - kFlexGapY : 0.0f;
  return child;
}

Rect offset_rect(const Rect& r, float dx, float dy) { return {r.x0 + dx, r.y0 + dy, r.x1 + dx, r.y1 + dy}; }

ModuleBoxLayout compute_layout(const PatchModule& module, const ModuleInfo& info, ModuleDensity density, float width,
                               std::string_view error) {
  ModuleBoxLayout lay;
  lay.width = width;
  lay.border = kTokens.stroke.border;
  lay.header_h = float(kTokens.component.module_header_height);
  lay.has_error = !error.empty();
  lay.error = std::string(error);
  lay.compact = density == ModuleDensity::Compact;
  const float b = lay.border;
  const float inner_x = b + kParamsPadX;
  const float inner_w = std::max(0.0f, width - 2.0f * b - 2.0f * kParamsPadX);
  lay.header = {b, b, width - b, b + lay.header_h};
  float cursor = b + lay.header_h + kTokens.space.s;
  if (lay.has_error) {
    const float eh = error_bar_height(width, b, error);
    lay.error_bar = {b + 10.0f, cursor, width - b - 10.0f, cursor + eh};
    cursor += eh + kTokens.space.s;
  }
  lay.ports_top = cursor;
  const size_t left_rows = info.inlets.size() + non_choice_params(info);
  const size_t right_rows = info.outlets.size();
  cursor += std::max(port_rows_height(left_rows), port_rows_height(right_rows));
  if (density == ModuleDensity::Expanded && module_graphic_height(info.type) > 0.0f) {
    cursor += kTokens.space.s;
    lay.graphic = {b + kGraphicMarginX, cursor, width - b - kGraphicMarginX,
                   cursor + module_graphic_height(info.type)};
    cursor = lay.graphic.y1;
  }

  std::vector<Child> children;
  if (density != ModuleDensity::Minimal) {
    struct MainRef {
      const ParamInfo* param;
      const MainParamSpec* spec;
    };
    std::vector<MainRef> faders, knobs, ticks, choices;
    for (const MainParamSpec& spec : main_param_specs()) {
      if (std::string_view(spec.type) != info.type) continue;
      const ParamInfo* p = find_param_info(info, spec.param);
      if (p == nullptr) continue;
      if (!module_main_param_visible(module, info, spec)) continue;
      const MainRef ref{p, &spec};
      switch (spec.widget) {
        case ParamWidgetKind::VerticalSlider: faders.push_back(ref); break;
        case ParamWidgetKind::Knob: knobs.push_back(ref); break;
        case ParamWidgetKind::TickSlider: ticks.push_back(ref); break;
        default: choices.push_back(ref); break;
      }
    }

    if (!lay.compact) {
      const auto make_flex = [&](const std::vector<MainRef>& refs, bool fader) {
        std::vector<ControlPlacement> items;
        for (const MainRef& ref : refs) {
          ControlPlacement c;
          c.param = ref.param;
          c.spec = ref.spec;
          c.widget = ref.spec->widget;
          const std::string label = upper(ref.param->label != nullptr ? ref.param->label : ref.param->id);
          const float lw = est_text_w(label);
          const float w = fader ? std::max(kFaderWidth, lw) : std::max(kKnobSize, lw);
          c.row = {0.0f, 0.0f, w, 0.0f};
          items.push_back(c);
        }
        if (!items.empty()) children.push_back(build_flex_child(items, fader, inner_x, inner_w));
      };
      make_flex(faders, true);
      make_flex(knobs, false);

      for (const MainRef& ref : ticks) {
        ControlPlacement c;
        c.param = ref.param;
        c.spec = ref.spec;
        c.widget = ref.spec->widget;
        c.row = {inner_x, 0.0f, inner_x + inner_w, kTickHeadHeight + kTickGap + kTickTrackHeight};
        c.control = c.row;
        c.label = c.row;
        Child child;
        child.height = c.row.h();
        child.controls.push_back(c);
        children.push_back(std::move(child));
      }

      for (const MainRef& ref : choices) {
        ControlPlacement c;
        c.param = ref.param;
        c.spec = ref.spec;
        c.widget = ref.spec->widget;
        const std::string label = upper(ref.param->label != nullptr ? ref.param->label : ref.param->id);
        const float label_w = est_text_w(label);
        float ctrl_w = kDropdownWidth;
        if (ref.spec->widget == ParamWidgetKind::Stepper) {
          ctrl_w = kStepWidth;
        } else if (ref.spec->widget == ParamWidgetKind::Switcher) {
          float max_opt = 0.0f;
          for (const char* option : ref.param->options)
            max_opt = std::max(max_opt, est_text_w(option != nullptr ? option : ""));
          ctrl_w = float(ref.param->options.size()) * (max_opt + 16.0f);
        }
        ctrl_w = std::min(ctrl_w, inner_w);
        const float gap = 12.0f;
        Child child;
        if (label_w + gap + ctrl_w <= inner_w + 0.001f) {
          c.row = {inner_x, 0.0f, inner_x + inner_w, kChoiceHeight};
          c.label = {inner_x, (kChoiceHeight - kLabelLineHeight) * 0.5f, inner_x + label_w,
                     (kChoiceHeight + kLabelLineHeight) * 0.5f};
          c.control = {inner_x + inner_w - ctrl_w, 0.0f, inner_x + inner_w, kChoiceHeight};
          child.height = kChoiceHeight;
        } else {
          c.wrapped = true;
          const float top = kLabelLineHeight + 4.0f;
          c.row = {inner_x, 0.0f, inner_x + inner_w, top + kChoiceHeight};
          c.label = {inner_x, 0.0f, inner_x + label_w, kLabelLineHeight};
          c.control = {inner_x + inner_w - ctrl_w, top, inner_x + inner_w, top + kChoiceHeight};
          child.height = c.row.h();
        }
        child.controls.push_back(c);
        children.push_back(std::move(child));
      }
    } else {
      std::vector<MainRef> all;
      for (const auto* list : {&faders, &knobs, &ticks, &choices})
        for (const MainRef& ref : *list) all.push_back(ref);
      float label_col_w = 0.0f;
      for (const MainRef& ref : all) {
        const std::string label = upper(ref.param->label != nullptr ? ref.param->label : ref.param->id);
        label_col_w = std::max(label_col_w, est_text_w(label));
      }
      float value_col_w = 0.0f;
      for (const MainRef& ref : all) {
        if (ref.param->unit == Unit::Choice) continue;
        const ValueSpec spec = param_value_spec(info, info.type, *ref.param);
        const double values[] = {double(ref.param->min), double(ref.param->max), double(ref.param->def),
                                 engine_value_of(module, *ref.param)};
        for (double engine : values) {
          const double display = param_engine_to_display(info.type, ref.param->id, engine);
          const std::string text = format_spec_value(display, spec);
          value_col_w = std::max(value_col_w, est_text_w(text));
        }
      }
      value_col_w = std::max(18.0f, value_col_w);
      const float inner_gap = 6.0f;
      const float control_x = inner_x + label_col_w + inner_gap;
      const float control_end = inner_x + inner_w - value_col_w - inner_gap;
      const float control_col_w = std::max(40.0f, control_end - control_x);
      for (const MainRef& ref : all) {
        ControlPlacement c;
        c.param = ref.param;
        c.spec = ref.spec;
        c.compact = true;
        const std::string label = upper(ref.param->label != nullptr ? ref.param->label : ref.param->id);
        Child child;
        if (ref.param->unit == Unit::Choice) {
          ParamWidgetKind widget = ref.spec->widget;
          float ctrl_w = kDropdownWidth;
          if (widget == ParamWidgetKind::Stepper) ctrl_w = kStepWidth;
          else if (widget == ParamWidgetKind::Switcher) {
            float max_opt = 0.0f;
            for (const char* option : ref.param->options)
              max_opt = std::max(max_opt, est_text_w(option != nullptr ? option : ""));
            ctrl_w = float(ref.param->options.size()) * (max_opt + 16.0f);
            if (ctrl_w > control_col_w) {
              widget = ParamWidgetKind::Dropdown;
              ctrl_w = std::min(kDropdownWidth, control_col_w);
            }
          }
          ctrl_w = std::min(ctrl_w, control_col_w);
          c.widget = widget;
          c.row = {inner_x, 0.0f, inner_x + inner_w, kChoiceHeight};
          c.label = {inner_x, (kChoiceHeight - kLabelLineHeight) * 0.5f, inner_x + label_col_w,
                     (kChoiceHeight + kLabelLineHeight) * 0.5f};
          c.control = {control_x, 0.0f, control_x + ctrl_w, kChoiceHeight};
          child.height = kChoiceHeight;
        } else {
          c.widget = ParamWidgetKind::TickSlider;
          c.row = {inner_x, 0.0f, inner_x + inner_w, kCompactRowHeight};
          c.label = {inner_x, (kCompactRowHeight - kLabelLineHeight) * 0.5f, inner_x + label_col_w,
                     (kCompactRowHeight + kLabelLineHeight) * 0.5f};
          c.control = {control_x, 0.0f, control_x + control_col_w, kCompactRowHeight};
          c.value = {inner_x + inner_w - value_col_w, (kCompactRowHeight - kLabelLineHeight) * 0.5f,
                     inner_x + inner_w, (kCompactRowHeight + kLabelLineHeight) * 0.5f};
          child.height = kCompactRowHeight;
        }
        child.controls.push_back(c);
        children.push_back(std::move(child));
      }
    }
  }

  if (!children.empty()) {
    lay.show_params = true;
    const float params_top = cursor + kTokens.space.s;
    lay.params = {b, params_top, width - b, params_top};
    const float border_top = kTokens.stroke.hairline;
    float y = params_top + border_top + kTokens.space.s;
    for (size_t i = 0; i < children.size(); ++i) {
      for (ControlPlacement c : children[i].controls) {
        c.row = offset_rect(c.row, 0.0f, y);
        c.label = offset_rect(c.label, 0.0f, y);
        c.control = offset_rect(c.control, 0.0f, y);
        c.value = offset_rect(c.value, 0.0f, y);
        lay.controls.push_back(c);
      }
      y += children[i].height;
      if (i + 1 < children.size()) y += kParamsGap;
    }
    lay.params.y1 = y;
    cursor = lay.params.y1;
  }
  cursor += kTokens.space.s;
  lay.body = {b, b + lay.header_h, width - b, cursor};
  lay.height = cursor + b;
  return lay;
}

void fill_rect(ImDrawList* dl, float x0, float y0, float x1, float y1, Color c) {
  fill::rect(dl, x0, y0, x1, y1, c);
}

void fill_border(ImDrawList* dl, const Rect& r, Color c, float t) {
  fill::outline(dl, r, c, t);
}

Color fade_color(Color fg, Color bg, float alpha) {
  auto ch = [&](uint8_t f, uint8_t b) {
    return uint8_t(std::clamp(int(std::lround(float(f) * alpha + float(b) * (1.0f - alpha))), 0, 255));
  };
  return {ch(fg.r, bg.r), ch(fg.g, bg.g), ch(fg.b, bg.b), 255};
}

constexpr float kFadedPort = 0.3f;

float fade_alpha(bool bypass) { return bypass ? 0.46f : 1.0f; }

Color fade_to_panel_grey(Color fg, Color panel, float alpha) {
  if (fg.r == panel.r && fg.g == panel.g && fg.b == panel.b) return fg;
  const float luma = 0.2126f * float(fg.r) + 0.7152f * float(fg.g) + 0.0722f * float(fg.b);
  const uint8_t g = uint8_t(std::clamp(int(std::lround(luma)), 0, 255));
  return fade_color({g, g, g, fg.a}, panel, alpha);
}

void fade_body_vertices(ImDrawList* dl, int begin, std::vector<std::pair<int, int>>& kept, Color panel, float alpha) {
  std::sort(kept.begin(), kept.end());
  const int end = dl->VtxBuffer.Size;
  size_t skip = 0;
  for (int i = std::max(0, begin); i < end; ++i) {
    while (skip < kept.size() && kept[skip].second <= i) ++skip;
    if (skip < kept.size() && i >= kept[skip].first && i < kept[skip].second) continue;
    ImU32& c = dl->VtxBuffer[i].col;
    const uint8_t r = uint8_t((c >> IM_COL32_R_SHIFT) & 0xFFu);
    const uint8_t g = uint8_t((c >> IM_COL32_G_SHIFT) & 0xFFu);
    const uint8_t b = uint8_t((c >> IM_COL32_B_SHIFT) & 0xFFu);
    const uint8_t a = uint8_t((c >> IM_COL32_A_SHIFT) & 0xFFu);
    const Color faded = fade_to_panel_grey({r, g, b, a}, panel, alpha);
    c = (ImU32(faded.r) << IM_COL32_R_SHIFT) | (ImU32(faded.g) << IM_COL32_G_SHIFT) |
        (ImU32(faded.b) << IM_COL32_B_SHIFT) | (ImU32(a) << IM_COL32_A_SHIFT);
  }
}

float text_w(ImFont* font, float size, std::string_view text) {
  if (font == nullptr || text.empty()) return 0.0f;
  return font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.data(), text.data() + text.size()).x;
}

ImVec2 text_sz(ImFont* font, float size, std::string_view text) {
  if (font == nullptr || text.empty()) return ImVec2(0.0f, size);
  return font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.data(), text.data() + text.size());
}

Rect to_screen_rect(const Rect& local, const Rect& box_screen, float z) {
  return {box_screen.x0 + local.x0 * z, box_screen.y0 + local.y0 * z, box_screen.x0 + local.x1 * z,
          box_screen.y0 + local.y1 * z};
}

bool point_in(const Rect& r, float x, float y) { return x >= r.x0 && x < r.x1 && y >= r.y0 && y < r.y1; }

int count_cables(const Patch& patch, uint32_t module, PortKind kind, std::string_view port_id) {
  int n = 0;
  for (const PatchCable& c : patch.cables) {
    if (kind == PortKind::Outlet) {
      if (c.from.module == module && c.from.outlet == port_id) ++n;
    } else if (c.to.module == module && c.to.param.empty() && c.to.inlet == port_id) {
      ++n;
    } else if (kind == PortKind::Parameter && c.to.module == module && c.to.param == port_id) {
      ++n;
    }
  }
  return n;
}

void draw_port(ImDrawList* dl, const Theme& theme, const FontSet& fonts, const Rect& viewport, const CanvasView& view,
               float ui_scale, const Patch& patch, uint32_t module, const CanvasPort& port, PortEmphasis emphasis) {
  const ColorTokens& col = theme.colors().color;
  const float z = view.zoom * ui_scale;
  const Rect pin = canvas_rect_to_screen(port.pin, view, viewport, ui_scale);
  const CanvasPoint c = canvas_to_screen(view, viewport, ui_scale, port.center);
  const int attached = count_cables(patch, module, port.kind, port.id);
  const bool connected = attached > 0;
  const ImVec2 mouse = ImGui::GetIO().MousePos;
  const float radius = pin.w() * 0.5f;
  const float dx = mouse.x - c.x;
  const float dy = mouse.y - c.y;
  const bool near = dx * dx + dy * dy <= (radius + 2.0f * z) * (radius + 2.0f * z);
  const bool faded = emphasis == PortEmphasis::Faded;
  const bool lit = emphasis == PortEmphasis::Offered || emphasis == PortEmphasis::Target || (near && !faded);
  const auto tone = [&](Color c) { return faded ? fade_color(c, col.panel, kFadedPort) : c; };
  const Color fill = lit ? col.accent : (connected ? tone(col.ink) : col.panel);
  const Color bd = lit ? col.accent : (connected ? tone(col.ink) : tone(col.border));
  const float thickness = std::max(1.0f, 1.5f * z);
  if (port.kind == PortKind::Parameter) {
    const float half = std::max(1.0f, pin.w() * 0.5f);
    const ImVec2 pts[4] = {{c.x, c.y - half}, {c.x + half, c.y}, {c.x, c.y + half}, {c.x - half, c.y}};
    dl->AddConvexPolyFilled(pts, 4, to_u32(fill));
    dl->AddPolyline(pts, 4, to_u32(bd), ImDrawFlags_Closed, thickness);
  } else {
    const float r = std::max(0.5f, radius);
    dl->AddCircleFilled(ImVec2(c.x, c.y), r, to_u32(fill), 20);
    dl->AddCircle(ImVec2(c.x, c.y), std::max(0.5f, r - thickness * 0.5f), to_u32(bd), 20, thickness);
  }

  std::string label = upper(port.label);
  if (attached > 1 && port.kind != PortKind::Outlet) label += " (" + std::to_string(attached) + ")";
  const float font_size = theme.font_size(FontSize::Micro) * view.zoom;
  ImFont* font = fonts.mono_bold;
  const ImVec2 ts = text_sz(font, font_size, label);
  const float label_y = c.y - ts.y * 0.5f;
  float label_x = 0.0f;
  if (port.kind == PortKind::Outlet) {
    label_x = pin.x0 - 6.0f * z - ts.x;
  } else {
    label_x = pin.x1 + 6.0f * z;
  }
  const bool offered = emphasis == PortEmphasis::Offered || emphasis == PortEmphasis::Target;
  const Color label_col = offered ? col.accent : tone(port.kind == PortKind::Parameter ? col.ink_muted : col.ink);
  if (font != nullptr && !label.empty())
    dl->AddText(font, font_size, ImVec2(label_x, label_y), to_u32(label_col), label.c_str());
  const Rect row = port.kind == PortKind::Outlet
                       ? Rect{std::min(pin.x0, label_x), c.y - 5.0f * z, pin.x1, c.y + 5.0f * z}
                       : Rect{pin.x0, c.y - 5.0f * z, std::max(pin.x1, label_x + ts.x), c.y + 5.0f * z};
  std::string pin_name = "patchbay/box/" + std::to_string(module) + "/port/";
  pin_name += port.kind == PortKind::Inlet ? "inlet/" : port.kind == PortKind::Outlet ? "outlet/" : "param/";
  pin_name += port.id;
  pmo::gui::name_rect(pin_name.c_str(), pin);
  std::string row_name = "patchbay/box/" + std::to_string(module) + "/port_row/";
  row_name += port.kind == PortKind::Inlet ? "inlet/" : port.kind == PortKind::Outlet ? "outlet/" : "param/";
  row_name += port.id;
  pmo::gui::name_rect(row_name.c_str(), row);
}

void draw_error_bar(ImDrawList* dl, const Theme& theme, const FontSet& fonts, const Rect& screen_rect, float z,
                    float box_width, std::string_view error, bool bypass) {
  const ColorTokens& col = theme.colors().color;
  const Color bd = bypass ? col.border_disabled : col.status_error;
  const Color fg = bypass ? col.ink_muted : col.status_error;
  fill_border(dl, screen_rect, bd, std::max(1.0f, kTokens.stroke.border * z));
  const float icon_size = kErrorIconSize * z;
  const float pad_x = kErrorPadX * z;
  const float pad_y = kErrorPadY * z;
  IconAtlas::instance().draw(dl, IconCategory::Ui, "error", ImVec2(screen_rect.x0 + pad_x, screen_rect.y0 + pad_y),
                             icon_size, to_u32(fg), z >= 1.5f ? 2.0f : 1.0f);
  const float font_size = theme.font_size(FontSize::Micro) * (z / std::max(0.0001f, theme.scale()));
  ImFont* font = fonts.mono;
  if (font == nullptr) return;
  const float tx = screen_rect.x0 + pad_x + icon_size + kErrorGap * z;
  const float lh = line_h(font_size);
  float y = screen_rect.y0 + pad_y;
  const std::vector<std::string> lines = error_lines(box_width, kTokens.stroke.border, error);
  dl->PushClipRect(ImVec2(screen_rect.x0, screen_rect.y0), ImVec2(screen_rect.x1, screen_rect.y1), true);
  for (const std::string& line : lines) {
    dl->AddText(font, font_size, ImVec2(tx, y), to_u32(fg), line.c_str());
    y += lh;
  }
  dl->PopClipRect();
}

void draw_param_label(ImDrawList* dl, ImFont* font, float font_size, const Rect& r, std::string_view label, Color c) {
  if (font == nullptr || label.empty()) return;
  const std::string text = upper(label);
  const ImVec2 ts = text_sz(font, font_size, text);
  const float ty = r.y0 + (r.h() - ts.y) * 0.5f;
  dl->PushClipRect(ImVec2(r.x0, r.y0 - 2.0f), ImVec2(r.x1, r.y1 + 2.0f), true);
  dl->AddText(font, font_size, ImVec2(r.x0, ty), to_u32(c), text.c_str());
  dl->PopClipRect();
}

void draw_compact_value(ImDrawList* dl, ImFont* font, float font_size, const Rect& r, std::string_view text, Color c) {
  if (font == nullptr || text.empty()) return;
  const ImVec2 ts = text_sz(font, font_size, text);
  const float tx = r.x1 - ts.x;
  const float ty = r.y0 + (r.h() - ts.y) * 0.5f;
  dl->PushClipRect(ImVec2(r.x0 - 2.0f, r.y0 - 2.0f), ImVec2(r.x1 + 2.0f, r.y1 + 2.0f), true);
  dl->AddText(font, font_size, ImVec2(tx, ty), to_u32(c), std::string(text).c_str());
  dl->PopClipRect();
}

void draw_bracket_box(ImDrawList* dl, const Rect& r, Color c, float t) {
  fill::outline(dl, r, c, t);
}

}

ParamControlState& ParamControlStore::get(uint32_t module, std::string_view param) {
  return states_[{module, std::string(param)}];
}

void ParamControlStore::erase_module(uint32_t module) {
  for (auto it = states_.begin(); it != states_.end();) {
    if (it->first.first == module)
      it = states_.erase(it);
    else
      ++it;
  }
}

bool ParamControlStore::any_open() const {
  for (const auto& [key, st] : states_)
    if (st.dropdown.open) return true;
  return false;
}

CanvasSize module_box_size(const PatchModule& module, const ModuleInfo& info, ModuleDensity density) {
  const float width = module_width(info, density);
  const ModuleBoxLayout lay = compute_layout(module, info, density, width, {});
  return {width, lay.height};
}

CanvasSize module_box_size_with_error(const PatchModule& module, const ModuleInfo& info, ModuleDensity density,
                                      std::string_view error) {
  const float width = module_width(info, density);
  const ModuleBoxLayout lay = compute_layout(module, info, density, width, error);
  return {width, lay.height};
}

float module_box_error_shift(const PatchModule& module, const ModuleInfo& info, ModuleDensity density,
                             std::string_view error, float width) {
  (void)module;
  (void)info;
  (void)density;
  if (error.empty()) return 0.0f;
  return error_bar_height(width, kTokens.stroke.border, error) + kTokens.space.s;
}

void shift_module_box_for_error(CanvasBox& box, float shift) {
  if (shift == 0.0f) return;
  box.world.y1 += shift;
  auto shift_ports = [&](std::vector<CanvasPort>& ports) {
    for (CanvasPort& p : ports) {
      p.center.y += shift;
      p.pin.y0 += shift;
      p.pin.y1 += shift;
    }
  };
  shift_ports(box.inlets);
  shift_ports(box.outlets);
  shift_ports(box.parameters);
}

void draw_module_box(const Theme& theme, const FontSet& fonts, const Rect& viewport, const CanvasView& view,
                     float ui_scale, const CanvasBox& box, const PatchModule& module, const ModuleInfo& info,
                     const Patch& patch, bool selected, std::string_view error, ZoomLevel level,
                     ParamControlStore& states, const ModuleBoxActions& actions, bool* input_consumed,
                     bool input_blocked, bool popup_open, const ModuleGraphic* graphic) {
  const Rect sr = canvas_rect_to_screen(box.world, view, viewport, ui_scale);
  const std::string id = std::to_string(box.module);
  const std::string prefix = "patchbay/box/" + id;
  pmo::gui::name_rect(prefix.c_str(), sr);
  const float margin = 8.0f * ui_scale;
  if (sr.x1 < viewport.x0 - margin || sr.x0 > viewport.x1 + margin || sr.y1 < viewport.y0 - margin ||
      sr.y0 > viewport.y1 + margin)
    return;

  const ColorTokens& col = theme.colors().color;
  const float s = ui_scale;
  const float z = view.zoom * s;
  const float border = kTokens.stroke.border;
  const float bdr = std::max(1.0f, border * z);
  const bool bypass = module.bypass.value_or(false);
  const bool has_error = !error.empty();
  const ModuleBoxLayout lay = compute_layout(module, info, box.density, box.world.w(), error);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  dl->PushClipRect(ImVec2(viewport.x0, viewport.y0), ImVec2(viewport.x1, viewport.y1), true);

  draw_shadow(dl, sr, bypass ? kTokens.shadow.pressed_flat : kTokens.shadow.element_flat, theme, z);
  fill_rect(dl, sr.x0, sr.y0, sr.x1, sr.y1, col.panel);

  const Rect header = to_screen_rect(lay.header, sr, z);
  Color header_bg = col.module_header_bg;
  Color header_fg = col.module_header_text;
  if (has_error) {
    header_bg = col.status_error;
    header_fg = strongest_ink_on(header_bg);
  }
  if (bypass) {
    header_bg = col.border_subtle;
    header_fg = col.ink_muted;
  }
  fill_rect(dl, sr.x0, sr.y0, sr.x1, header.y1, header_bg);
  pmo::gui::name_rect((prefix + "/header").c_str(), header);
  const Rect body = to_screen_rect(lay.body, sr, z);
  pmo::gui::name_rect((prefix + "/body").c_str(), body);

  const ImVec2 mouse = ImGui::GetIO().MousePos;
  const bool block_shell = input_blocked || popup_open;
  bool consumed = block_shell;

  const Rect density_rect{border + kHeaderPadLeft, border + (lay.header_h - 16.0f) * 0.5f,
                          border + kHeaderPadLeft + 16.0f, border + (lay.header_h + 16.0f) * 0.5f};
  const Rect density_screen = to_screen_rect(density_rect, sr, z);
  pmo::gui::name_rect((prefix + "/header/density").c_str(), density_screen);
  if (point_in(density_screen, mouse.x, mouse.y)) consumed = true;
  bool density_pressed = false;
  ImGui::PushID((prefix + "/density").c_str());
  if (block_shell) ImGui::BeginDisabled();
  ImGui::SetCursorScreenPos(ImVec2(density_screen.x0, density_screen.y0));
  density_pressed = ImGui::InvisibleButton("##density", ImVec2(density_screen.w(), density_screen.h()),
                                           ImGuiButtonFlags_EnableNav);
  const bool density_focused = keyboard_focused();
  if (block_shell) ImGui::EndDisabled();
  ImGui::PopID();
  const char* density_icon = box.density == ModuleDensity::Expanded ? "density-exp"
                             : box.density == ModuleDensity::Compact ? "density-cmp"
                                                                     : "density-min";
  const float density_icon_size = 11.0f * z;
  IconAtlas::instance().draw(dl, IconCategory::Ui, density_icon,
                             ImVec2(density_screen.x0 + (density_screen.w() - density_icon_size) * 0.5f,
                                    density_screen.y0 + (density_screen.h() - density_icon_size) * 0.5f),
                             density_icon_size, to_u32(header_fg), z >= 1.5f ? 2.0f : 1.0f);
  if (density_focused) draw_focus_ring(dl, density_screen, theme);
  if (!block_shell && density_pressed && actions.on_density) {
    const ModuleDensity next = box.density == ModuleDensity::Expanded ? ModuleDensity::Compact
                               : box.density == ModuleDensity::Compact ? ModuleDensity::Minimal
                                                                       : ModuleDensity::Expanded;
    actions.on_density(box.module, next);
  }

  const float icon_size = 13.0f * z;
  const float header_cy = header.y0 + header.h() * 0.5f;
  const float icon_x = density_screen.x1 + 5.0f * z;
  const Rect icon_rect{icon_x, header_cy - icon_size * 0.5f, icon_x + icon_size, header_cy + icon_size * 0.5f};
  pmo::gui::name_rect((prefix + "/header/icon").c_str(), icon_rect);
  IconAtlas::instance().draw(dl, IconCategory::Modules, box.type, ImVec2(icon_rect.x0, icon_rect.y0), icon_size,
                             to_u32(header_fg), z >= 1.5f ? 2.0f : 1.0f);

  struct HeaderItem {
    enum Kind { Voice, Bypass, ErrorIcon, Editor, Dot } kind;
    float width = 0.0f;
    std::string text;
  };
  std::vector<HeaderItem> items;
  if (module_is_voice_boundary(box.type)) items.push_back({HeaderItem::Voice, 0.0f, "VOICES>MIX"});
  if (bypass) items.push_back({HeaderItem::Bypass, 0.0f, "BYPASS"});
  if (has_error) {
    items.push_back({HeaderItem::ErrorIcon, 13.0f * z, ""});
  } else if (module_has_editor(box.type)) {
    items.push_back({HeaderItem::Editor, 16.0f * z, ""});
  }
  if (selected && !bypass && !has_error) items.push_back({HeaderItem::Dot, 6.0f * z, ""});
  const float tag_font = theme.font_size(FontSize::Micro) * view.zoom;
  for (HeaderItem& item : items) {
    if (item.kind == HeaderItem::Voice) item.width = text_w(fonts.mono, tag_font, item.text);
    if (item.kind == HeaderItem::Bypass) item.width = text_w(fonts.mono_bold, tag_font, item.text);
  }
  float total_right = 0.0f;
  for (size_t i = 0; i < items.size(); ++i) total_right += items[i].width + (i == 0 ? 0.0f : 5.0f * z);
  const float items_left = header.x1 - kHeaderPadRight * z - total_right;
  float item_x = items_left;
  bool editor_hovered = false;
  Rect editor_rect{};
  for (size_t i = 0; i < items.size(); ++i) {
    HeaderItem& item = items[i];
    const Rect ir{item_x, header_cy - 8.0f * z, item_x + item.width, header_cy + 8.0f * z};
    if (item.kind == HeaderItem::Voice) {
      const float tw = text_w(fonts.mono, tag_font, item.text);
      const float ty = header_cy - text_sz(fonts.mono, tag_font, item.text).y * 0.5f;
      dl->AddText(fonts.mono, tag_font, ImVec2(ir.x0, ty), to_u32(header_fg), item.text.c_str());
      pmo::gui::name_rect((prefix + "/header/voice_tag").c_str(), {ir.x0, ty, ir.x0 + tw, ty + tag_font * 1.35f});
    } else if (item.kind == HeaderItem::Bypass) {
      const ImVec2 ts = text_sz(fonts.mono_bold, tag_font, item.text);
      const float ty = header_cy - ts.y * 0.5f;
      dl->AddText(fonts.mono_bold, tag_font, ImVec2(ir.x0, ty), to_u32(header_fg), item.text.c_str());
      pmo::gui::name_rect((prefix + "/header/bypass_tag").c_str(), {ir.x0, ty, ir.x0 + ts.x, ty + ts.y});
    } else if (item.kind == HeaderItem::ErrorIcon) {
      const float isz = 13.0f * z;
      IconAtlas::instance().draw(dl, IconCategory::Ui, "error", ImVec2(ir.x0, header_cy - isz * 0.5f), isz,
                                 to_u32(header_fg), z >= 1.5f ? 2.0f : 1.0f);
      pmo::gui::name_rect((prefix + "/header/error").c_str(), {ir.x0, header_cy - isz * 0.5f, ir.x0 + isz,
                                                               header_cy + isz * 0.5f});
    } else if (item.kind == HeaderItem::Editor) {
      editor_rect = {ir.x0, header_cy - 8.0f * z, ir.x0 + 16.0f * z, header_cy + 8.0f * z};
      pmo::gui::name_rect((prefix + "/header/editor").c_str(), editor_rect);
      if (point_in(editor_rect, mouse.x, mouse.y)) consumed = true;
      ImGui::PushID((prefix + "/editor").c_str());
      if (block_shell) ImGui::BeginDisabled();
      ImGui::SetCursorScreenPos(ImVec2(editor_rect.x0, editor_rect.y0));
      const bool pressed = ImGui::InvisibleButton("##editor", ImVec2(editor_rect.w(), editor_rect.h()),
                                                  ImGuiButtonFlags_EnableNav);
      editor_hovered = ImGui::IsItemHovered();
      const bool editor_focused = keyboard_focused();
      if (block_shell) ImGui::EndDisabled();
      ImGui::PopID();
      const float esz = 12.0f * z;
      const Color ec = editor_hovered ? col.accent : header_fg;
      IconAtlas::instance().draw(dl, IconCategory::Ui, "editor",
                                 ImVec2(editor_rect.x0 + (editor_rect.w() - esz) * 0.5f,
                                        editor_rect.y0 + (editor_rect.h() - esz) * 0.5f),
                                 esz, to_u32(ec), z >= 1.5f ? 2.0f : 1.0f);
      if (editor_focused) draw_focus_ring(dl, editor_rect, theme);
      if (!block_shell && pressed && actions.on_open_editor) actions.on_open_editor(box.module);
    } else if (item.kind == HeaderItem::Dot) {
      const Rect dot{ir.x0, header_cy - 3.0f * z, ir.x0 + 6.0f * z, header_cy + 3.0f * z};
      dl->AddCircleFilled(ImVec2(dot.cx(), dot.cy()), 3.0f * z, to_u32(col.accent), 16);
      pmo::gui::name_rect((prefix + "/header/selected_dot").c_str(), dot);
    }
    item_x += item.width + 5.0f * z;
  }

  const std::string title = box.title;
  const float title_font = theme.font_size(FontSize::Label) * view.zoom;
  const float title_x = icon_x + icon_size + 5.0f * z;
  const float title_layout_x = icon_x + icon_size + 5.0f * z;
  const float title_limit = items.empty() ? header.x1 - kHeaderPadRight * z : items_left - 5.0f * z;
  if (!title.empty() && title_limit > title_layout_x) {
    const ImVec2 ts = text_sz(fonts.ui_bold, title_font, title);
    const float ty = header_cy - ts.y * 0.5f;
    dl->PushClipRect(ImVec2(title_layout_x, header.y0), ImVec2(title_limit, header.y1), true);
    dl->AddText(fonts.ui_bold, title_font, ImVec2(title_x, ty), to_u32(header_fg), title.c_str());
    dl->PopClipRect();
    const float tw = std::min(ts.x, std::max(0.0f, title_limit - title_x));
    pmo::gui::name_rect((prefix + "/header/title").c_str(), {title_x, ty, title_x + tw, ty + ts.y});
  }
  if (module_is_voice_boundary(box.type)) {
    const float line_t = std::max(1.0f, 2.0f * z);
    fill_rect(dl, sr.x0, header.y1 - line_t, sr.x1, header.y1, col.accent);
  }
  draw_bracket_box(dl, sr, bypass ? col.border_disabled : has_error ? col.status_error : col.border, bdr);

  const int body_vtx_start = dl->VtxBuffer.Size;
  std::vector<std::pair<int, int>> kept_vertices;
  std::optional<fill::KeptColors> keep_guard;
  if (bypass) keep_guard.emplace(dl, &kept_vertices);

  if (lay.has_error) {
    const Rect er = to_screen_rect(lay.error_bar, sr, z);
    draw_error_bar(dl, theme, fonts, er, z, box.world.w(), error, bypass);
    pmo::gui::name_rect((prefix + "/error_bar").c_str(), er);
  }

  for (const std::vector<CanvasPort>* ports : {&box.inlets, &box.outlets, &box.parameters})
    for (const CanvasPort& port : *ports)
      draw_port(dl, theme, fonts, viewport, view, s, patch, box.module, port,
                actions.port_emphasis ? actions.port_emphasis(box.module, port.kind, port.id) : PortEmphasis::Normal);

  const GraphicDetail detail = level == ZoomLevel::Near  ? GraphicDetail::Full
                               : level == ZoomLevel::Mid ? GraphicDetail::Curve
                                                         : GraphicDetail::Outline;
  if (lay.graphic.h() > 0.0f && module_has_meter(info.type)) {
    const Rect frame = to_screen_rect(lay.graphic, sr, z);
    pmo::gui::name_rect((prefix + "/graphic").c_str(), frame);
    draw_level_meter(dl, theme, fonts, frame, z, actions.output_levels, detail);
  }
  if (lay.graphic.h() > 0.0f && module_has_scope(info.type)) {
    const Rect frame = to_screen_rect(lay.graphic, sr, z);
    pmo::gui::name_rect((prefix + "/graphic").c_str(), frame);
    if (actions.taps != nullptr && actions.taps->is_shown(box.module)) {
      actions.taps->draw_scope(dl, theme, fonts, frame, z, module, info, detail);
    } else if (actions.taps == nullptr) {
      TapViewStore empty;
      empty.draw_scope(dl, theme, fonts, frame, z, module, info, detail);
    } else if (detail != GraphicDetail::Outline) {
      fill::rect(dl, frame.x0, frame.y0, frame.x1, frame.y1, col.bg);
      fill::outline(dl, frame, col.border_subtle, z);
    }
  }
  if (lay.graphic.h() > 0.0f && module_has_level_meter(info.type)) {
    const Rect frame = to_screen_rect(lay.graphic, sr, z);
    pmo::gui::name_rect((prefix + "/graphic").c_str(), frame);
    const bool meter_blocked = block_shell || detail != GraphicDetail::Full;
    bool meter_consumed = false;
    if (actions.taps != nullptr && actions.taps->is_shown(box.module)) {
      meter_consumed = actions.taps->draw_meter(dl, theme, fonts, frame, z, module, info, detail,
                                                actions.time_seconds, meter_blocked);
    } else if (actions.taps == nullptr) {
      TapViewStore empty;
      meter_consumed = empty.draw_meter(dl, theme, fonts, frame, z, module, info, detail,
                                        actions.time_seconds, meter_blocked);
    } else if (detail != GraphicDetail::Outline) {
      fill::rect(dl, frame.x0, frame.y0, frame.x1, frame.y1, col.bg);
      fill::outline(dl, frame, col.border_subtle, z);
    }
    if (meter_consumed) consumed = true;
  }
  if (graphic == nullptr && lay.graphic.h() > 0.0f && module_has_graphic(info.type) &&
      !module_has_live_graphic(info.type)) {
    const Rect frame = to_screen_rect(lay.graphic, sr, z);
    pmo::gui::name_rect((prefix + "/graphic").c_str(), frame);
    draw_module_graphic(dl, theme, fonts, frame, z, {}, detail);
  }
  if (graphic != nullptr && lay.graphic.h() > 0.0f) {
    const Rect frame = to_screen_rect(lay.graphic, sr, z);
    pmo::gui::name_rect((prefix + "/graphic").c_str(), frame);
    draw_module_graphic(dl, theme, fonts, frame, z, *graphic, detail);
    if (level == ZoomLevel::Near && !graphic->handles.empty() && actions.graphic_drag != nullptr) {
      GraphicEdit edit;
      edit.info = [&](std::string_view param) { return find_param_info(info, param); };
      edit.value = [&](std::string_view param) { return engine_value_of(module, *find_param_info(info, param)); };
      edit.before = [&](std::string_view param) {
        if (actions.on_param_before) actions.on_param_before(box.module, param);
      };
      edit.change = [&](std::string_view param, double value) {
        if (actions.on_param) actions.on_param(box.module, param, value);
      };
      ImGui::BeginDisabled(block_shell);
      if (drag_graphic_handles(prefix + "/graphic", box.module, frame, z, *graphic, *actions.graphic_drag, edit))
        consumed = true;
      ImGui::EndDisabled();
    }
  }

  const bool draw_params = lay.show_params && level != ZoomLevel::Far;
  if (draw_params) {
    Theme widget_theme = theme;
    widget_theme.set_zoomed_scale(theme.scale() * view.zoom);
    const float label_font = theme.font_size(FontSize::Micro) * view.zoom;
    for (const ControlPlacement& cp : lay.controls) {
      if (cp.param == nullptr || cp.spec == nullptr) continue;
      const ParamInfo& p = *cp.param;
      const Rect row_s = to_screen_rect(cp.row, sr, z);
      const Rect label_s = to_screen_rect(cp.label, sr, z);
      const Rect control_s = to_screen_rect(cp.control, sr, z);
      const Rect value_s = to_screen_rect(cp.value, sr, z);
      const std::string base = prefix + "/param/" + p.id;
      const bool disabled = param_disabled(module, info, p.id);
      bool modulated = false;
      for (const PatchCable& cable : patch.cables)
        if (cable.to.module == box.module && cable.to.param == p.id) {
          modulated = true;
          break;
        }
      const double engine = engine_value_of(module, p);
      double display = param_engine_to_display(info.type, p.id, engine);
      ParamControlState& state = states.get(box.module, p.id);
      const bool was_open = state.dropdown.open || state.value.editing || state.stepper.editing;
      const bool control_blocked = input_blocked || (popup_open && !state.dropdown.open);
      ParamControlRequest req(widget_theme, fonts, p, info, info.type);
      req.viewport = viewport;
      req.rect = control_s;
      req.spec = param_value_spec(info, info.type, p);
      req.widget = cp.widget;
      req.display_value = &display;
      req.disabled = disabled;
      req.modulated = modulated;
      req.show_label = !cp.compact && !(cp.widget == ParamWidgetKind::Dropdown ||
                                        cp.widget == ParamWidgetKind::Switcher ||
                                        cp.widget == ParamWidgetKind::Stepper);
      req.width = cp.control.w();
      req.knob_size = kKnobSize;
      req.slider_height = kFaderHeight;
      req.name = base;
      req.on_before_change = [&] {
        if (actions.on_param_before) actions.on_param_before(box.module, p.id);
      };
      req.on_change = [&](double v) {
        if (actions.on_param)
          actions.on_param(box.module, p.id, param_display_to_engine(info.type, p.id, v));
      };

      const bool is_choice = cp.widget == ParamWidgetKind::Dropdown || cp.widget == ParamWidgetKind::Switcher ||
                             cp.widget == ParamWidgetKind::Stepper;
      if (cp.compact || is_choice) {
        const Color label_col = fade_color(col.ink_muted, col.panel, fade_alpha(disabled));
        draw_param_label(dl, fonts.mono, label_font, label_s, p.label != nullptr ? p.label : p.id, label_col);
        pmo::gui::name_rect((base + "/label").c_str(), label_s);
        if (cp.compact || is_choice) pmo::gui::name_rect((base + "/row").c_str(), row_s);
      }
      if (cp.compact && !is_choice && disabled) state.value_entry.editing = false;
      ImGui::BeginDisabled(control_blocked);
      const ParamControlResult result = draw_param_control(req, state);
      ImGui::EndDisabled();
      if (result.modulation_mark.w() > 0.0f && actions.on_modulation_mark)
        actions.on_modulation_mark(box.module, p.id, result.modulation_mark);
      if (cp.compact && !is_choice) {
        if (state.value_entry.editing) {
          ValueWidgetOptions vopt;
          vopt.name = base;
          vopt.disabled = disabled;
          vopt.modulated = modulated;
          vopt.on_before_change = [&] {
            if (actions.on_param_before) actions.on_param_before(box.module, p.id);
          };
          vopt.on_change = [&](double v) {
            display = v;
            if (actions.on_param)
              actions.on_param(box.module, p.id, param_display_to_engine(info.type, p.id, v));
          };
          ImGui::BeginDisabled(control_blocked);
          draw_value_inline_edit(ValueUi{widget_theme, fonts}, base.c_str(), base, req.spec, display, vopt,
                                 state.value_entry, value_s.x0, value_s.y0, value_s.w());
          ImGui::EndDisabled();
          pmo::gui::name_rect((base + "/row").c_str(), row_s);
          consumed = true;
        } else {
          const std::string value_text = format_spec_value(display, req.spec);
          draw_compact_value(dl, fonts.mono_bold, label_font, value_s, value_text,
                             fade_color(col.ink, col.panel, fade_alpha(disabled)));
          pmo::gui::name_rect((base + "/value").c_str(), value_s);
          if (!disabled && !control_blocked && point_in(value_s, mouse.x, mouse.y) && ImGui::IsMouseClicked(0)) {
            state.value_entry.editing = true;
            state.value_entry.focus_edit = true;
            state.value_entry.invalid = false;
            state.value_entry.edit_was_active = false;
            const std::string text = format_spec_value(display, req.spec);
            std::snprintf(state.value_entry.edit_text, sizeof(state.value_entry.edit_text), "%s", text.c_str());
            consumed = true;
          }
          if (point_in(value_s, mouse.x, mouse.y)) consumed = true;
        }
      }
      if (point_in(control_s, mouse.x, mouse.y) || was_open || result.dropdown_open || result.editing ||
          state.dropdown.open || state.value.editing || state.value_entry.editing || state.stepper.editing)
        consumed = true;
    }
  }

  if (!block_shell && actions.on_open_editor && module_has_editor(box.type) && !consumed &&
      ImGui::IsMouseDoubleClicked(0) && point_in(sr, mouse.x, mouse.y))
    actions.on_open_editor(box.module);

  (void)editor_hovered;
  if (bypass) fade_body_vertices(dl, body_vtx_start, kept_vertices, col.panel, fade_alpha(true));
  dl->PopClipRect();
  if (input_consumed != nullptr) *input_consumed = consumed;
}

}
