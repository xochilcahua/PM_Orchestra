// SPDX-License-Identifier: GPL-3.0-or-later
#include <controlbay/controlbay.h>

#include <controlbay/envelope.h>
#include <controlbay/lfo.h>
#include <patchbay/history.h>
#include <tad/glyph.h>
#include <tad/popups.h>
#include <tad/tokens.h>
#include <tad/value_widgets.h>

#include <imgui.h>
#include <pmo/gui/ui.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

namespace pmo::ui {

using pmo::gui::name_item;
using pmo::gui::name_rect;

namespace {

float line_h(float size) { return size * 1.35f; }

std::string upper_text(std::string_view text) {
  std::string out(text);
  for (char& c : out)
    if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
  return out;
}

Color blend(Color fg, Color bg, float alpha) {
  auto ch = [alpha](uint8_t f, uint8_t b) {
    return uint8_t(std::clamp(int(std::lround(float(f) * alpha + float(b) * (1.0f - alpha))), 0, 255));
  };
  return {ch(fg.r, bg.r), ch(fg.g, bg.g), ch(fg.b, bg.b), 255};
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

void dashed_line(ImDrawList* dl, float x0, float y0, float x1, float y1, Color c, float width, float dash, float gap) {
  const float dx = x1 - x0, dy = y1 - y0;
  const float len = std::sqrt(dx * dx + dy * dy);
  if (len <= 0.0f) return;
  const float ux = dx / len, uy = dy / len;
  for (float pos = 0.0f; pos < len; pos += dash + gap) {
    const float end = std::min(len, pos + dash);
    dl->AddLine(ImVec2(x0 + ux * pos, y0 + uy * pos), ImVec2(x0 + ux * end, y0 + uy * end), to_u32(c), width);
  }
}

void dashed_border(ImDrawList* dl, const Rect& r, Color c, float width, float dash, float gap) {
  dashed_line(dl, r.x0, r.y0, r.x1, r.y0, c, width, dash, gap);
  dashed_line(dl, r.x0, r.y1, r.x1, r.y1, c, width, dash, gap);
  dashed_line(dl, r.x0, r.y0, r.x0, r.y1, c, width, dash, gap);
  dashed_line(dl, r.x1, r.y0, r.x1, r.y1, c, width, dash, gap);
}

Rect shifted(const Rect& r, float scroll) { return {r.x0, r.y0 - scroll, r.x1, r.y1 - scroll}; }

bool intersects(const Rect& a, const Rect& b) {
  return a.x1 > b.x0 && a.x0 < b.x1 && a.y1 > b.y0 && a.y0 < b.y1;
}

float text_width(ImFont* font, float size, std::string_view text) {
  if (font == nullptr || text.empty()) return 0.0f;
  return font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.data(), text.data() + text.size()).x;
}

double module_value(const PatchEditor& editor, const ControlBayItemLayout& item) {
  const PatchModule* m = editor.find_module(item.module);
  if (m != nullptr) {
    const auto it = m->params.find(item.param);
    if (it != m->params.end()) return it->second;
  }
  const ParamInfo* p = editor.param_info(item.module, item.param);
  return p != nullptr ? double(p->def) : 0.0;
}

}

void ControlBay::draw(float x, float y, float w, float h) {
  ImGui::SetNextWindowPos(ImVec2(x, y));
  ImGui::SetNextWindowSize(ImVec2(w, h));
  constexpr ImGuiWindowFlags kFlags = ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove |
                                      ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoNav |
                                      ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoFocusOnAppearing;
  if (ImGui::Begin("Control Bay", nullptr, kFlags)) {
    std::vector<int> slots;
    for (const auto& e : ed_.patch().exposed) slots.push_back(e.slot);
    std::sort(slots.begin(), slots.end());
    for (int slot : slots) {
      const ExposedControl* e = ed_.exposed_in_slot(slot);
      if (!e) continue;
      const std::string n = std::to_string(slot);
      ImGui::PushID(slot);
      char label[64];
      std::snprintf(label, sizeof label, "%s", e->label.c_str());
      ImGui::SetNextItemWidth(w - 90.0f);
      if (ImGui::InputText("##label", label, sizeof label,
                           ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll))
        ed_.set_label(slot, label);
      name_item(("controlbay/label/" + n).c_str());
      ImGui::SameLine();
      char sl[8];
      std::snprintf(sl, sizeof sl, "%d", slot);
      ImGui::SetNextItemWidth(36.0f);
      if (ImGui::InputText("##slot", sl, sizeof sl,
                           ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll |
                               ImGuiInputTextFlags_CharsDecimal))
        ed_.set_slot(slot, std::atoi(sl));
      name_item(("controlbay/slot/" + n).c_str());
      float s = ed_.slot_value(ed_.exposed_in_slot(slot) ? slot : std::atoi(sl)).value_or(0.0f);
      ImGui::SetNextItemWidth(w - 24.0f);
      const int cur = ed_.exposed_in_slot(slot) ? slot : std::atoi(sl);
      if (ImGui::SliderFloat("##s", &s, 0.0f, 1.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp)) ed_.set_slot_value(cur, s);
      name_item(("controlbay/slider/" + n).c_str());
      ImGui::Spacing();
      ImGui::PopID();
    }
  }
  ImGui::End();
}

struct ControlBayView::Impl {
  PatchEditor& editor;
  const Theme& theme;
  const FontSet& fonts;
  const MeterFeed* meter = nullptr;
  LiveControllers owned_controllers;
  LiveControllers& controllers;
  PatchHistory* history = nullptr;
  bool input_blocked = false;
  bool frame_popup_open = false;
  std::map<std::string, ValueWidgetState> values;
  std::map<std::string, DropdownState> dropdowns;
  std::map<uint32_t, EnvelopeControlState> envelopes;
  std::map<uint32_t, LfoControlState> lfos;

  Impl(PatchEditor& e, const Theme& t, const FontSet& f, const MeterFeed* m, LiveControllers* c)
      : editor(e), theme(t), fonts(f), meter(m), controllers(c != nullptr ? *c : owned_controllers) {}

  static void select_slot(ControlBayViewState& state, int slot) {
    state.selected_slot = slot;
    if (state.on_select) state.on_select(slot);
  }

  bool any_dropdown_open() const {
    for (const auto& [key, st] : dropdowns)
      if (st.open) return true;
    return false;
  }

  void draw_item(const ControlBayItemLayout& item, float scroll, const Rect& viewport, ControlBayViewState& state) {
    const float s = theme.scale();
    const bool popup_open = frame_popup_open;
    const ColorTokens& c = theme.colors().color;
    const Rect cell = shifted(item.cell, scroll);
    const std::string base = "controlbay/control/" + std::to_string(item.slot);
    name_rect(("controlbay/cell/" + std::to_string(item.slot)).c_str(), cell);
    if (item.choice) {
      const Rect wr = shifted(item.widget_rect, scroll);
      const Rect lr = shifted(item.label_rect, scroll);
      const float micro = theme.font_size(FontSize::Micro);
      if (lr.w() > 0.0f && !item.draw_label.empty()) {
        name_rect((base + "/label").c_str(), lr);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->PushClipRect(ImVec2(lr.x0, lr.y0), ImVec2(lr.x1, lr.y1), true);
        const ImVec2 ts = fonts.mono_bold->CalcTextSizeA(micro, FLT_MAX, 0.0f, item.draw_label.c_str());
        dl->AddText(fonts.mono_bold, micro, ImVec2(lr.x0, lr.cy() - ts.y * 0.5f),
                    to_u32(item.disabled ? blend(c.ink_muted, c.panel, 0.42f) : c.ink_muted), item.draw_label.c_str());
        dl->PopClipRect();
      }
      const ImVec2 mouse = ImGui::GetIO().MousePos;
      DropdownState& st = dropdowns[std::to_string(item.module) + "/" + item.param];
      const bool dropdown_blocked = input_blocked || (popup_open && !st.open);
      const bool disabled = item.disabled || dropdown_blocked;
      const bool clicked = !disabled && ImGui::IsMouseClicked(0) && wr.contains(mouse.x, mouse.y);
      int selected = 0;
      if (!item.choices.empty()) {
        const double engine = module_value(editor, item);
        selected = std::clamp(int(std::lround(engine)), 0, int(item.choices.size()) - 1);
      }
      if (item.widget == ControlWidget::Switcher) {
        int active = selected;
        const bool changed =
            draw_switcher(base.c_str(), wr, item.choices, &active, theme, fonts, true, disabled);
        if (changed) {
          if (history) history->record("EDIT " + upper_text(item.label));
          editor.set_param(item.module, item.param, double(active));
          select_slot(state, item.slot);
        } else if (clicked) {
          select_slot(state, item.slot);
        }
      } else {
        const bool was_open = st.open;
        const bool changed = draw_dropdown(base.c_str(), wr, item.choices, &selected, st, theme, fonts, viewport,
                                           disabled, nullptr, IconCategory::Ui);
        if (changed) {
          if (history) history->record("EDIT " + upper_text(item.label));
          editor.set_param(item.module, item.param, double(selected));
          select_slot(state, item.slot);
        } else if (clicked && !was_open) {
          select_slot(state, item.slot);
        }
      }
      return;
    }
    const double engine = module_value(editor, item);
    double display_value = engine * item.to_display;
    const std::string key = std::to_string(item.module) + "/" + item.param;
    ValueWidgetState& widget_state = values[key];
    ValueSpec spec = item.spec;
    ValueWidgetOptions opts;
    opts.label = item.draw_label;
    opts.name = base;
    opts.disabled = item.disabled || input_blocked || popup_open;
    opts.selected = item.slot == state.selected_slot;
    opts.on_select = [&state, slot = item.slot]() { select_slot(state, slot); };
    opts.on_before_change = [this, label = item.label] {
      if (history) history->record("EDIT " + upper_text(label));
    };
    opts.on_change = [&, module = item.module, param = item.param, to_engine = item.to_engine](double v) {
      double eng = v * to_engine;
      if (const ParamInfo* p = editor.param_info(module, param))
        eng = std::clamp(eng, double(p->min), double(p->max));
      eng = std::round(eng * 10000.0) / 10000.0;
      editor.set_param(module, param, eng);
    };
    ImGui::SetCursorScreenPos(ImVec2(cell.x0, cell.y0));
    if (item.widget == ControlWidget::VerticalSlider) {
      opts.height = item.size_logical;
      draw_vslider(ValueUi{theme, fonts}, base.c_str(), spec, display_value, opts, widget_state);
    } else if (item.widget == ControlWidget::TickSlider) {
      opts.width = item.widget_rect.w() / std::max(s, 0.01f);
      draw_tick_slider(ValueUi{theme, fonts}, base.c_str(), spec, display_value, opts, widget_state);
    } else {
      opts.size = item.size_logical;
      draw_knob(ValueUi{theme, fonts}, base.c_str(), spec, display_value, opts, widget_state);
    }
  }

  void draw_slot_text(const ControlBayItemLayout& item, float scroll, Color color) {
    const Rect r = shifted(item.slot_rect, scroll);
    const float micro = theme.font_size(FontSize::Micro);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    name_rect(("controlbay/slot/" + item.slot_text).c_str(), r);
    const ImVec2 ts = fonts.mono_bold->CalcTextSizeA(micro, FLT_MAX, 0.0f, item.slot_text.c_str());
    dl->AddText(fonts.mono_bold, micro, ImVec2(r.x0, r.cy() - ts.y * 0.5f), to_u32(color), item.slot_text.c_str());
  }

  void draw_box(const ControlBayLayout& layout, const ControlBayBoxLayout& box, float scroll, const Rect& viewport,
                ControlBayViewState& state) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ColorTokens& c = theme.colors().color;
    const float s = theme.scale();
    const Rect rect = shifted(box.rect, scroll);
    if (!intersects(rect, layout.content)) return;
    if (box.kind == ControlBayBoxKind::Envelope) {
      EnvelopeControlState& es = envelopes[box.module];
      es.on_before_change = [this](std::string_view label) {
        if (history) history->record(label);
      };
      if (frame_popup_open) ImGui::BeginDisabled();
      draw_envelope("controlbay/envelope", rect, editor, box.module, es, theme, fonts);
      if (frame_popup_open) ImGui::EndDisabled();
      return;
    }
    if (box.kind == ControlBayBoxKind::Lfo) {
      LfoControlState& ls = lfos[box.module];
      ls.on_before_change = [this](std::string_view label) {
        if (history) history->record(label);
      };
      const std::string id = "controlbay/lfo/" + std::to_string(box.module);
      if (frame_popup_open) ImGui::BeginDisabled();
      draw_lfo(id.c_str(), rect, editor, box.module, ls, theme, fonts, viewport, layout.base_knob);
      if (frame_popup_open) ImGui::EndDisabled();
      return;
    }
    const float dx = float(kTokens.shadow.element_flat.dx) * s;
    const float dy = float(kTokens.shadow.element_flat.dy) * s;
    fill_rect(dl, rect.x0 + dx, rect.y0 + dy, rect.x1 + dx, rect.y1 + dy, c.shadow_offset);
    fill_rect(dl, rect.x0, rect.y0, rect.x1, rect.y1, c.panel);
    fill_border(dl, rect, c.border, 1.0f * s);
    const Rect header = shifted(box.header, scroll);
    const Rect body = shifted(box.body, scroll);
    fill_rect(dl, header.x0, header.y0, header.x1, header.y1, c.module_header_bg);
    const std::string base = "controlbay/box/" + std::to_string(&box - layout.boxes.data());
    name_rect(base.c_str(), rect);
    name_rect((base + "/header").c_str(), header);
    name_rect((base + "/body").c_str(), body);
    const Rect title_rect = shifted(box.title_rect, scroll);
    name_rect((base + "/title").c_str(), title_rect);
    const float label_size = theme.font_size(FontSize::Label);
    if (!box.title_draw.empty()) {
      dl->PushClipRect(ImVec2(title_rect.x0, title_rect.y0), ImVec2(title_rect.x1, title_rect.y1), true);
      const ImVec2 ts = fonts.ui_bold->CalcTextSizeA(label_size, FLT_MAX, 0.0f, box.title_draw.c_str());
      dl->AddText(fonts.ui_bold, label_size, ImVec2(title_rect.x0, header.cy() - ts.y * 0.5f),
                  to_u32(c.module_header_text), box.title_draw.c_str());
      dl->PopClipRect();
    }
    const Color slot_color = blend(c.module_header_text, c.module_header_bg, 0.75f);
    for (int idx : box.items) draw_slot_text(layout.items[size_t(idx)], scroll, slot_color);
    for (int idx : box.items) {
      const ControlBayItemLayout& item = layout.items[size_t(idx)];
      const Rect cell = shifted(item.cell, scroll);
      if (!intersects(cell, layout.content)) continue;
      draw_item(item, scroll, viewport, state);
    }
  }

  void draw_glyph_block(const ControlBayLayout& layout, float scroll) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ColorTokens& c = theme.colors().color;
    const float s = theme.scale();
    const Rect glyph = shifted(layout.glyph.glyph, scroll);
    const Rect caption = shifted(layout.glyph.caption, scroll);
    name_rect("controlbay/glyph", glyph);
    name_rect("controlbay/glyph/caption", caption);
    draw_glyph(dl, default_glyph(), glyph.x0, glyph.y0, glyph.x1, glyph.y1, to_u32(c.ink), to_u32(c.accent),
               kTokens.stroke.glyph_default * s);
    const float label_size = theme.font_size(FontSize::Label);
    const float lh = line_h(label_size);
    float y = caption.y0;
    for (const std::string& line : layout.glyph.caption_lines) {
      const float tw = text_width(fonts.ui_bold, label_size, line);
      dl->AddText(fonts.ui_bold, label_size, ImVec2(caption.cx() - tw * 0.5f, y), to_u32(c.ink_muted), line.c_str());
      y += lh;
    }
  }

  void draw(const char* id, const Rect& stage, const Rect& viewport, bool inspector_open, ControlBayViewState& state,
            ControlBayLayout& layout) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ColorTokens& c = theme.colors().color;
    const float s = theme.scale();
    layout = compute_control_bay_layout(editor, stage, viewport, inspector_open, theme, fonts);
    state.inspector_open = inspector_open;
    state.scroll_y = std::clamp(state.scroll_y, 0.0f, layout.max_scroll);
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    if (layout.max_scroll > 0.0f && layout.content.contains(mouse.x, mouse.y) && ImGui::GetIO().MouseWheel != 0.0f) {
      state.scroll_y = std::clamp(state.scroll_y - ImGui::GetIO().MouseWheel * 40.0f * s, 0.0f, layout.max_scroll);
    }
    const float scroll = state.scroll_y;
    frame_popup_open = any_dropdown_open();
    const bool popup_open = frame_popup_open;
    const bool deck_blocked = input_blocked || popup_open;
    fill_rect(dl, stage.x0, stage.y0, stage.x1, stage.y1, c.bg);
    name_rect(id == nullptr ? "controlbay" : id, stage);
    name_rect("controlbay/root", stage);
    name_rect("controlbay/content", layout.content);
    name_rect("controlbay/grid", shifted(layout.grid, scroll));

    dl->PushClipRect(ImVec2(layout.content.x0, layout.content.y0), ImVec2(layout.content.x1, layout.content.y1), true);
    if (input_blocked) ImGui::BeginDisabled();
    if (layout.kind == ControlBayLayoutKind::Empty) {
      const Rect g = shifted(layout.empty_glyph, scroll);
      const Rect m = shifted(layout.empty_message, scroll);
      name_rect("controlbay/empty", shifted(layout.empty_block, scroll));
      name_rect("controlbay/empty/glyph", g);
      name_rect("controlbay/empty/message", m);
      draw_glyph(dl, default_glyph(), g.x0, g.y0, g.x1, g.y1, to_u32(c.ink), to_u32(c.accent),
                 kTokens.stroke.glyph_default * s);
      const float border = 1.0f * s;
      dashed_border(dl, m, c.border_subtle, border, 3.0f * s, 4.0f * s);
      const float label_size = theme.font_size(FontSize::Label);
      const float micro = theme.font_size(FontSize::Micro);
      const float lh_label = line_h(label_size);
      const float lh_micro = line_h(micro);
      float y = m.y0 + 28.0f * s + border;
      for (const std::string& line : layout.empty_primary_lines) {
        const float tw = text_width(fonts.mono, label_size, line);
        dl->AddText(fonts.mono, label_size, ImVec2(m.cx() - tw * 0.5f, y), to_u32(c.ink_muted), line.c_str());
        y += lh_label;
      }
      y += 10.0f * s;
      for (const std::string& line : layout.empty_secondary_lines) {
        const float tw = text_width(fonts.mono, micro, line);
        dl->AddText(fonts.mono, micro, ImVec2(m.cx() - tw * 0.5f, y), to_u32(c.ink_muted), line.c_str());
        y += lh_micro;
      }
    } else if (layout.kind == ControlBayLayoutKind::Minimal) {
      const float body_size = theme.font_size(FontSize::Body);
      for (size_t i = 0; i < layout.minimal_columns.size(); ++i) {
        const ControlBayMinimalColumn& col = layout.minimal_columns[i];
        const Rect cr = shifted(col.rect, scroll);
        const Rect heading = shifted(col.heading, scroll);
        const Rect title_rect = shifted(col.title_rect, scroll);
        const std::string base = "controlbay/column/" + std::to_string(i);
        name_rect(base.c_str(), cr);
        name_rect((base + "/heading").c_str(), heading);
        name_rect((base + "/title").c_str(), title_rect);
        fill_rect(dl, heading.x0, heading.y1 - 1.0f * s, heading.x1, heading.y1, c.border);
        if (!col.title_draw.empty()) {
          dl->PushClipRect(ImVec2(title_rect.x0, title_rect.y0), ImVec2(title_rect.x1, title_rect.y1), true);
          const ImVec2 ts = fonts.ui_bold->CalcTextSizeA(body_size, FLT_MAX, 0.0f, col.title_draw.c_str());
          dl->AddText(fonts.ui_bold, body_size,
                      ImVec2(title_rect.cx() - ts.x * 0.5f, title_rect.cy() - ts.y * 0.5f), to_u32(c.ink),
                      col.title_draw.c_str());
          dl->PopClipRect();
        }
        for (int idx : col.items) draw_slot_text(layout.items[size_t(idx)], scroll, c.ink_muted);
        for (int idx : col.items) {
          const ControlBayItemLayout& item = layout.items[size_t(idx)];
          const Rect cell = shifted(item.cell, scroll);
          if (!intersects(cell, layout.content)) continue;
          draw_item(item, scroll, viewport, state);
        }
      }
      draw_glyph_block(layout, scroll);
    } else {
      for (const ControlBayBoxLayout& box : layout.boxes) draw_box(layout, box, scroll, viewport, state);
      if (layout.kind == ControlBayLayoutKind::Macro) draw_glyph_block(layout, scroll);
    }
    if (input_blocked) ImGui::EndDisabled();
    dl->PopClipRect();

    const PerformanceDeckGeometry deck =
        compute_performance_deck_geometry(layout.deck, layout.deck_boxed, theme);
    draw_performance_deck("controlbay/deck", deck, editor, controllers, meter, state.deck, theme, fonts, history,
                          deck_blocked);

    if (layout.scrollable) {
      const float bar_w = 8.0f * s;
      const Rect track{layout.content.x1 + 4.0f * s, layout.content.y0, layout.content.x1 + 4.0f * s + bar_w,
                       layout.content.y1};
      name_rect("controlbay/scrollbar", track);
      fill_rect(dl, track.x0, track.y0, track.x1, track.y1, c.bg);
      const float thumb_h = std::max(20.0f * s, layout.content.h() * layout.content.h() / layout.content_height);
      const float ratio = layout.max_scroll > 0.0f ? scroll / layout.max_scroll : 0.0f;
      const float thumb_y = layout.content.y0 + (layout.content.h() - thumb_h) * ratio;
      const Rect thumb{track.x0, thumb_y, track.x1, thumb_y + thumb_h};
      name_rect("controlbay/scrollbar/thumb", thumb);
      fill_rect(dl, thumb.x0, thumb.y0, thumb.x1, thumb.y1, c.border_subtle);
      fill_border(dl, thumb, c.border, 1.0f * s);
    }
  }
};

ControlBayView::ControlBayView(PatchEditor& editor, const Theme& theme, const FontSet& fonts, const MeterFeed* meter,
                               LiveControllers* controllers)
    : impl_(std::make_unique<Impl>(editor, theme, fonts, meter, controllers)) {}

ControlBayView::~ControlBayView() {
  if (impl_) cancel_performance_deck_drag(state_.deck, impl_->controllers);
}

void ControlBayView::draw(const char* id, const Rect& stage, const Rect& viewport, bool inspector_open) {
  impl_->draw(id, stage, viewport, inspector_open, state_, layout_);
}

void ControlBayView::cancel_drag() { cancel_performance_deck_drag(state_.deck, impl_->controllers); }

void ControlBayView::set_input_blocked(bool blocked) { impl_->input_blocked = blocked; }

bool ControlBayView::popup_open() const { return impl_ && impl_->any_dropdown_open(); }
void ControlBayView::set_history(PatchHistory* history) { impl_->history = history; }

}
