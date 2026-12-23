// SPDX-License-Identifier: GPL-3.0-or-later
#include <controlbay/lfo.h>

#include <tad/format.h>
#include <tad/icons.h>
#include <tad/tokens.h>

#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>
#include <string_view>
#include <vector>

namespace pmo::ui {

namespace {

float line_height(float size) { return size * 1.35f; }

std::string upper(std::string s) {
  for (char& c : s)
    if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
  return s;
}

std::string lower(std::string s) {
  for (char& c : s)
    if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
  return s;
}

void fill_rect(ImDrawList* dl, float x0, float y0, float x1, float y1, Color c) {
  if (x1 > x0 && y1 > y0) dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), to_u32(c));
}

void fill_border(ImDrawList* dl, const Rect& r, Color c, float t) {
  fill_rect(dl, r.x0, r.y0, r.x1, r.y0 + t, c);
  fill_rect(dl, r.x0, r.y1 - t, r.x1, r.y1, c);
  fill_rect(dl, r.x0, r.y0 + t, r.x0 + t, r.y1 - t, c);
  fill_rect(dl, r.x1 - t, r.y0 + t, r.x1, r.y1 - t, c);
}

ImVec2 text_size(ImFont* font, float size, std::string_view text) {
  if (font == nullptr || text.empty()) return ImVec2(0.0f, size);
  return font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.data(), text.data() + text.size());
}

float text_width(ImFont* font, float size, std::string_view text) {
  if (font == nullptr || text.empty()) return 0.0f;
  return font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.data(), text.data() + text.size()).x;
}

ImFont* font_of(ImFont* f) { return f != nullptr ? f : ImGui::GetFont(); }

double param_value(const PatchEditor& ed, uint32_t module_id, const char* name, double fallback) {
  const PatchModule* m = ed.find_module(module_id);
  if (m != nullptr) {
    const auto it = m->params.find(name);
    if (it != m->params.end()) return it->second;
  }
  const ParamInfo* p = ed.param_info(module_id, name);
  return p != nullptr ? double(p->def) : fallback;
}

std::vector<std::string> option_labels(const ParamInfo& p) {
  std::vector<std::string> out;
  out.reserve(p.options.size());
  for (const char* label : p.options) out.emplace_back(label != nullptr ? label : "");
  return out;
}

std::string icon_name(std::string_view label) {
  std::string s = lower(std::string(label));
  std::string out;
  bool dash = false;
  for (char c : s) {
    const bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
    if (ok) {
      if (dash && !out.empty()) out.push_back('-');
      out.push_back(c);
      dash = false;
    } else {
      dash = true;
    }
  }
  return out;
}

}

LfoGeometry compute_lfo_geometry(const Rect& box, float scale, float knob_size, bool tempo,
                                 float division_label_h) {
  (void)knob_size;
  const float s = std::max(scale, 0.01f);
  const float border = kTokens.stroke.border * s;
  LfoGeometry g;
  g.box = box;
  g.header = {box.x0 + border, box.y0 + border, box.x1 - border, box.y0 + border + 30.0f * s};
  g.body = {box.x0 + border, g.header.y1, box.x1 - border, box.y1 - border};
  const float pad_y = 12.0f * s;
  const float pad_x = 14.0f * s;
  const float control_h = 24.0f * s;
  const float gap = 10.0f * s;
  const float content_x0 = g.body.x0 + pad_x;
  const float content_x1 = g.body.x1 - pad_x;
  const float content_y0 = g.body.y0 + pad_y;
  const float content_y1 = g.body.y1 - pad_y;
  const float content_h = std::max(0.0f, content_y1 - content_y0);
  const float row_h = std::max(0.0f, content_h - 2.0f * control_h - 2.0f * gap);
  g.row = {content_x0, content_y0, content_x1, content_y0 + row_h};
  g.shape = {content_x0, g.row.y1 + gap, content_x1, g.row.y1 + gap + control_h};
  g.switcher = {content_x0, g.shape.y1 + gap, content_x1, g.shape.y1 + gap + control_h};
  if (tempo) {
    const float block_h = division_label_h + 4.0f * s + control_h;
    const float block_y = g.row.y0 + (g.row.h() - block_h) * 0.5f;
    g.division_label = {content_x0, block_y, content_x1, block_y + division_label_h};
    g.division = {content_x0, g.division_label.y1 + 4.0f * s, content_x1,
                  g.division_label.y1 + 4.0f * s + control_h};
  }
  return g;
}

LfoValues read_lfo_values(const PatchEditor& editor, uint32_t module_id) {
  LfoValues v;
  v.shape = param_value(editor, module_id, "shape", 0.0);
  v.rate = param_value(editor, module_id, "rate", 1.0);
  v.sync = param_value(editor, module_id, "sync", 0.0);
  v.division = param_value(editor, module_id, "division", 10.0);
  return v;
}

bool draw_lfo(const char* id, const Rect& rect, PatchEditor& editor, uint32_t module_id, LfoControlState& state,
              const Theme& theme, const FontSet& fonts, const Rect& viewport, float knob_size) {
  const PatchModule* mod = editor.find_module(module_id);
  const ModuleInfo* info = editor.info_of(module_id);
  if (mod == nullptr || info == nullptr || std::string_view(info->type) != "lfo") return false;
  const ParamInfo* p_shape = editor.param_info(module_id, "shape");
  const ParamInfo* p_rate = editor.param_info(module_id, "rate");
  const ParamInfo* p_sync = editor.param_info(module_id, "sync");
  const ParamInfo* p_division = editor.param_info(module_id, "division");
  if (p_shape == nullptr || p_rate == nullptr || p_sync == nullptr || p_division == nullptr) return false;

  const float s = theme.scale();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ColorTokens& col = theme.colors().color;
  const float border = kTokens.stroke.border * s;
  const LfoValues values = read_lfo_values(editor, module_id);
  auto before = [&](std::string_view label) {
    if (state.on_before_change) state.on_before_change(label);
  };
  const std::vector<std::string> shape_opts = option_labels(*p_shape);
  const std::vector<std::string> sync_opts = option_labels(*p_sync);
  const std::vector<std::string> div_opts = option_labels(*p_division);
  int tempo_index = 1;
  for (size_t i = 0; i < sync_opts.size(); ++i)
    if (lower(sync_opts[i]) == "tempo") tempo_index = int(i);
  const bool tempo = std::lround(values.sync) == tempo_index;
  const float div_label_h = line_height(theme.font_size(FontSize::Label));
  LfoGeometry g = compute_lfo_geometry(rect, s, knob_size, tempo, div_label_h);

  ImGui::PushID(id);
  pmo::gui::name_rect(id, rect);
  pmo::gui::name_rect((std::string(id) + "/header").c_str(), g.header);
  pmo::gui::name_rect((std::string(id) + "/body").c_str(), g.body);
  pmo::gui::name_rect((std::string(id) + "/row").c_str(), g.row);
  if (tempo) pmo::gui::name_rect((std::string(id) + "/division_label").c_str(), g.division_label);

  fill_rect(dl, rect.x0 + float(kTokens.shadow.element_flat.dx) * s,
            rect.y0 + float(kTokens.shadow.element_flat.dy) * s,
            rect.x1 + float(kTokens.shadow.element_flat.dx) * s,
            rect.y1 + float(kTokens.shadow.element_flat.dy) * s, col.shadow_offset);
  fill_rect(dl, rect.x0, rect.y0, rect.x1, rect.y1, col.panel);
  fill_border(dl, rect, col.border, border);
  fill_rect(dl, g.header.x0, g.header.y0, g.header.x1, g.header.y1, col.module_header_bg);

  const std::string label = mod->label.has_value() && !mod->label->empty() ? *mod->label : std::string(info->label);
  const std::string title = upper(label);
  const float label_size = theme.font_size(FontSize::Label);
  const ImVec2 ts = text_size(font_of(fonts.ui_bold), label_size, title);
  dl->PushClipRect(ImVec2(g.header.x0, g.header.y0), ImVec2(g.header.x1, g.header.y1), true);
  dl->AddText(font_of(fonts.ui_bold), label_size,
              ImVec2(g.header.x0 + 12.0f * s, g.header.cy() - ts.y * 0.5f), to_u32(col.module_header_text),
              title.c_str());
  dl->PopClipRect();

  bool changed = false;
  int sync_index = std::clamp(int(std::lround(values.sync)), 0, std::max(0, int(sync_opts.size()) - 1));
  if (draw_switcher((std::string(id) + "/switcher").c_str(), g.switcher, sync_opts, &sync_index, theme, fonts, true,
                    false)) {
    before("LFO SYNC");
    if (editor.set_param(module_id, "sync", double(sync_index))) changed = true;
  }

  int shape_index = std::clamp(int(std::lround(values.shape)), 0, std::max(0, int(shape_opts.size()) - 1));
  std::vector<std::string> shape_icons;
  shape_icons.reserve(shape_opts.size());
  for (const auto& opt : shape_opts) shape_icons.push_back(icon_name(opt));
  if (draw_dropdown((std::string(id) + "/shape").c_str(), g.shape, shape_opts, &shape_index, state.shape, theme, fonts,
                    viewport, false, &shape_icons, IconCategory::Lfo)) {
    before("LFO SHAPE");
    if (editor.set_param(module_id, "shape", double(shape_index))) changed = true;
  }

  if (tempo) {
    const float sz = theme.font_size(FontSize::Label);
    const ImVec2 lts = text_size(font_of(fonts.mono_bold), sz, "DIVISION");
    dl->AddText(font_of(fonts.mono_bold), sz,
                ImVec2(g.division_label.x0, g.division_label.cy() - lts.y * 0.5f), to_u32(col.ink_muted),
                "DIVISION");
    int div_index = std::clamp(int(std::lround(values.division)), 0, std::max(0, int(div_opts.size()) - 1));
    const bool was_open = state.division.open;
    const std::string div_id = std::string(id) + "/division";
    if (draw_dropdown(div_id.c_str(), g.division, div_opts, &div_index, state.division, theme, fonts, viewport, false,
                      nullptr)) {
      before("LFO DIVISION");
      if (editor.set_param(module_id, "division", double(div_index))) changed = true;
    }
    if (!was_open && state.division.open) {
      const float micro = theme.font_size(FontSize::Micro);
      const float row_h = std::ceil(line_height(micro)) + 10.0f * s;
      const float max_h = 220.0f * s;
      const int visible_rows = std::max(1, int(std::floor((max_h - 2.0f * border) / row_h + 1e-4f)));
      const int max_scroll = std::max(0, int(div_opts.size()) - visible_rows);
      state.division.scroll_first =
          std::clamp(state.division.active - visible_rows + 1, 0, max_scroll);
    }
  } else {
    ValueSpec spec;
    spec.id = "rate";
    spec.min = double(p_rate->min);
    spec.max = double(p_rate->max);
    spec.default_value = double(p_rate->def);
    spec.unit = "Hertz";
    spec.display_unit = "Hz";
    spec.type = "float";
    spec.taper = p_rate->taper == pmo::Taper::Fine ? Taper::Fine : Taper::Linear;
    spec.centred = false;
    double rate = values.rate;
    ValueWidgetOptions opts;
    opts.label = "RATE";
    opts.size = knob_size;
    const std::string rate_id = std::string(id) + "/rate";
    opts.name = rate_id;
    opts.on_before_change = [&] { before("EDIT RATE"); };
    opts.on_change = [&](double v) {
      const double nv = std::round(v * 1000.0) / 1000.0;
      if (editor.set_param(module_id, "rate", nv)) {
        changed = true;
        rate = nv;
      }
    };
    const float micro = theme.font_size(FontSize::Micro);
    const float lh = line_height(micro);
    const float gap = 3.0f * s;
    const float logical = knob_size;
    const float size = logical * s;
    const bool show_readout = logical >= 40.0f;
    const float label_w = text_width(font_of(fonts.mono_bold), micro, "RATE");
    const std::string readout = format_spec_value(rate, spec);
    const float ro_text_w = text_width(font_of(fonts.mono), micro, readout);
    const float ro_box_w = show_readout ? std::max(44.0f * s, ro_text_w) : 0.0f;
    const float edit_w = 62.0f * s;
    float wrap_w = std::max(size, label_w);
    if (show_readout) wrap_w = std::max(wrap_w, state.rate.editing ? std::max(ro_box_w, edit_w) : ro_box_w);
    const float wrap_h = size + gap + lh + (show_readout ? gap + lh : 0.0f);
    const float x0 = g.row.cx() - wrap_w * 0.5f;
    const float y0 = g.row.cy() - wrap_h * 0.5f;
    ImGui::SetCursorScreenPos(ImVec2(x0, y0));
    draw_knob(ValueUi{theme, fonts}, rate_id.c_str(), spec, rate, opts, state.rate);
  }
  ImGui::PopID();
  (void)changed;
  return true;
}

}
