// SPDX-License-Identifier: GPL-3.0-or-later
#include <patchbay/patchbay_impl.h>

#include <patchbay/bypass.h>
#include <patchbay/cable_drop.h>
#include <patchbay/history.h>
#include <patchbay/menus.h>
#include <patchbay/module_box.h>
#include <patchbay/port_help.h>

#include <imgui.h>
#include <imgui_internal.h>
#include <pmo/gui/ui.h>

#include <tad/fill.h>
#include <tad/focus.h>
#include <tad/popups.h>
#include <tad/scroll.h>
#include <tad/shadow.h>
#include <tad/tokens.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace pmo::ui {

using detail::point_in;
using detail::upper_text;
using pmo::gui::name_rect;

namespace {

void fill_rect(ImDrawList* dl, float x0, float y0, float x1, float y1, Color c) {
  fill::rect(dl, x0, y0, x1, y1, c);
}

void fill_border(ImDrawList* dl, const Rect& r, Color c, float t) {
  fill::outline(dl, r, c, t);
}

float font_width(ImFont* font, float size, std::string_view text) {
  if (font == nullptr || text.empty()) return 0.0f;
  return font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.data(), text.data() + text.size()).x;
}

}

void PatchBay::Impl::update_graphics(const Rect& viewport, float scale) {
  std::vector<const PatchModule*> shown;
  for (const CanvasBox& b : boxes) {
    if (b.density != ModuleDensity::Expanded) continue;
    const Rect r = canvas_rect_to_screen(b.world, view, viewport, scale);
    if (r.x1 < viewport.x0 || r.x0 > viewport.x1 || r.y1 < viewport.y0 || r.y0 > viewport.y1) continue;
    if (const PatchModule* module = find_patch_module(b.module)) shown.push_back(module);
  }
  graphics.update(ed.patch(), ed.edit_revision(), shown, ed.registry());
  graphics_pending = graphics.pending();
}

void PatchBay::Impl::update_taps(const Rect& area, float scale) {
  std::vector<WatchedTap> visible;
  for (const CanvasBox& b : boxes) {
    const bool is_scope = module_has_scope(b.type);
    const bool is_meter = module_has_level_meter(b.type);
    if (!is_scope && !is_meter) continue;
    if (b.density != ModuleDensity::Expanded) continue;
    const Rect r = canvas_rect_to_screen(b.world, view, viewport, scale);
    if (r.x1 <= area.x0 || r.x0 >= area.x1 || r.y1 <= area.y0 || r.y0 >= area.y1) continue;
    const PatchModule* module = find_patch_module(b.module);
    if (module == nullptr) continue;
    bool held = false;
    if (is_scope) {
      const auto it = module->params.find("hold");
      held = it != module->params.end() && int(std::lround(it->second)) != 0;
    }
    visible.push_back({b.module, is_scope ? TapKind::Scope : TapKind::Meter,
                       module->bypass.value_or(false), held});
  }
  taps.sync_watched(visible);
}

bool PatchBay::Impl::only_audio_out() const {
  const auto& modules = ed.patch().modules;
  return std::count_if(modules.begin(), modules.end(),
                       [](const PatchModule& p) { return module_has_meter(p.type); }) == 1;
}

void PatchBay::Impl::draw_landing(ImDrawList* dl) const {
  if (!drag_moved || (drag != Drag::MoveSelected && drag != Drag::GrabArmed)) return;
  const float s = theme.scale();
  dl->PushClipRect(ImVec2(viewport.x0, viewport.y0), ImVec2(viewport.x1, viewport.y1), true);
  for (const Moving& mv : moving) {
    const Rect r = canvas_rect_to_screen(landing_box(mv), view, viewport, s);
    name_rect(("patchbay/landing/" + std::to_string(mv.id)).c_str(), r);
    fill_rect(dl, r.x0, r.y0, r.x1, r.y1, theme.colors().color.shadow_offset);
    fill_border(dl, r, theme.colors().color.accent, std::max(1.0f, kTokens.stroke.selection_bracket * s));
  }
  dl->PopClipRect();
}

void PatchBay::Impl::draw_target_label(ImDrawList* dl) const {
  const std::string text = drop_text();
  if (text.empty()) return;
  const CableEndpoint& over = drop.landing;
  const CanvasPort* port =
      find_canvas_port(*std::ranges::find(boxes, over.module, &CanvasBox::module), over.kind, over.port);
  const float s = theme.scale();
  const float size = theme.font_size(FontSize::Micro) * std::max(1.0f, view.zoom);
  const ImVec2 ts = fonts.mono_bold->CalcTextSizeA(size, FLT_MAX, 0.0f, text.c_str());
  const CanvasPoint c = canvas_to_screen(view, viewport, s, port->center);
  const float pad = 4.0f * s;
  const float gap = 0.5f * kCanvasPortSize * view.zoom * s + 6.0f * view.zoom * s - pad;
  const float width = ts.x + 2.0f * pad;
  const float wanted = over.kind == PortKind::Outlet ? c.x - gap - width : c.x + gap;
  const float x0 = std::max(viewport.x0, std::min(wanted, viewport.x1 - width));
  const Rect tag{x0, c.y - ts.y * 0.5f - 2.0f * s, x0 + width, c.y + ts.y * 0.5f + 2.0f * s};
  name_rect("patchbay/cable_target", tag);
  const Color accent = theme.colors().color.accent;
  dl->PushClipRect(ImVec2(viewport.x0, viewport.y0), ImVec2(viewport.x1, viewport.y1), true);
  dl->AddCircleFilled(ImVec2(c.x, c.y), std::max(4.0f * s, 0.75f * kCanvasPortSize * view.zoom * s),
                      to_u32(accent), 24);
  fill_rect(dl, tag.x0, tag.y0, tag.x1, tag.y1, accent);
  dl->AddText(fonts.mono_bold, size, ImVec2(tag.x0 + pad, c.y - ts.y * 0.5f), to_u32(strongest_ink_on(accent)),
              text.c_str());
  dl->PopClipRect();
}

void PatchBay::draw(const char* id, const Rect& viewport) {
  (void)id;
  Impl& m = *impl_;
  m.viewport = viewport;
  if (!m.synced || m.revision != m.ed.layout_revision()) m.sync();
  if (m.selected_cable >= int(m.ed.patch().cables.size())) m.selected_cable = -1;
  if (m.drag == Impl::Drag::None && (m.fit_wanted || m.window_changed_since_fit())) m.fit();
  m.fit_wanted = false;
  m.cable_router.update(m.ed.patch(), m.boxes);
  if (!m.drag_moved && !m.arranging) m.cable_router.settle(m.ed.patch(), m.boxes);
  const CableHighlight highlight = m.selected_cable >= 0 ? selected_cable_highlight(m.ed.patch(), m.selected_cable)
                                                         : trace_cable_highlight(m.ed.patch(), m.selected);
  const Theme& theme = m.theme;
  const FontSet& fonts = m.fonts;
  const float s = theme.scale();
  const ColorTokens& col = theme.colors().color;
  ImDrawList* dl = ImGui::GetWindowDrawList();
  m.plan_drop({ImGui::GetIO().MousePos.x, ImGui::GetIO().MousePos.y});
  pmo::gui::name_rect("patchbay/canvas", viewport);
  pmo::gui::name_rect("patchbay/grid", viewport);
  draw_canvas_grid(theme, viewport, m.view, s);
  draw_cable_layer(m.cable_router.result(), theme, fonts, viewport, m.view, s, m.selected_cable, highlight.cables,
                   m.selected, m.drag == Impl::Drag::Wire && m.wire.active, m.wire.preview,
                   bypassed_cables(m.ed.patch()), m.drop.replaced);

  m.hovered_modulation.clear();
  const ZoomLevel level = ::pmo::ui::zoom_level(m.view.zoom);
  bool clicked_starter = false;
  bool has_card = false;
  Rect card_rect{};
  if (m.boxes.empty()) {
    has_card = true;
    const char* title_text = "EMPTY PATCH BAY";
    const float border = kTokens.stroke.border * s;
    const float pad_x = 20.0f * s;
    const float pad_y = 18.0f * s;
    const Rect area = m.open_area();
    const float card_w = std::min(460.0f * s, std::max(0.0f, 0.92f * (area.w() - 48.0f * s)));
    const float content_w = std::max(0.0f, card_w - 2.0f * border - 2.0f * pad_x);
    const float title_font = theme.font_size(FontSize::Nav);
    const float title_line = title_font * 1.35f;
    const float body_font = theme.font_size(FontSize::Body);
    const float body_line = body_font * 1.35f;
    const float button_h = 23.5f * s;
    const float gap = kTokens.space.m * s;
    struct Word {
      std::string text;
      bool bold = false;
      float width = 0.0f;
    };
    struct Line {
      std::vector<Word> words;
      float width = 0.0f;
    };
    const std::string desc = canvas_empty_description();
    const float space_w = font_width(fonts.ui, body_font, " ");
    std::vector<Line> lines;
    Line current;
    size_t pos = 0;
    while (pos < desc.size()) {
      while (pos < desc.size() && desc[pos] == ' ') ++pos;
      if (pos >= desc.size()) break;
      size_t end = pos;
      while (end < desc.size() && desc[end] != ' ') ++end;
      Word w;
      w.text = desc.substr(pos, end - pos);
      w.bold = w.text == "TAB";
      w.width = font_width(w.bold ? fonts.ui_bold : fonts.ui, body_font, w.text);
      const float candidate = current.width + (current.words.empty() ? 0.0f : space_w) + w.width;
      if (!current.words.empty() && candidate > content_w) {
        lines.push_back(current);
        current = Line{};
      }
      if (!current.words.empty()) current.width += space_w;
      current.width += w.width;
      current.words.push_back(std::move(w));
      pos = end;
    }
    if (!current.words.empty()) lines.push_back(std::move(current));
    const float desc_h = float(lines.size()) * body_line;
    const float card_h = 2.0f * border + 2.0f * pad_y + title_line + gap + desc_h + gap + button_h;
    card_rect = {area.x0 + (area.w() - card_w) * 0.5f, area.y0 + (area.h() - card_h) * 0.5f,
                 area.x0 + (area.w() + card_w) * 0.5f, area.y0 + (area.h() + card_h) * 0.5f};
    const float content_x0 = card_rect.x0 + border + pad_x;
    const float content_x1 = content_x0 + content_w;
    Rect title_rect{content_x0, card_rect.y0 + border + pad_y, content_x1,
                    card_rect.y0 + border + pad_y + title_line};
    Rect desc_rect{content_x0, title_rect.y1 + gap, content_x1, title_rect.y1 + gap + desc_h};
    Rect starters_rect{content_x0, desc_rect.y1 + gap, content_x1, desc_rect.y1 + gap + button_h};
    pmo::gui::name_rect("patchbay/empty/card", card_rect);
    pmo::gui::name_rect("patchbay/empty/title", title_rect);
    pmo::gui::name_rect("patchbay/empty/desc", desc_rect);
    pmo::gui::name_rect("patchbay/empty/starters", starters_rect);
    draw_shadow(dl, card_rect, kTokens.shadow.popover_flat, theme);
    fill_rect(dl, card_rect.x0, card_rect.y0, card_rect.x1, card_rect.y1, col.panel);
    fill_border(dl, card_rect, col.border, border);
    if (fonts.ui_bold != nullptr) {
      const ImVec2 ts = fonts.ui_bold->CalcTextSizeA(title_font, FLT_MAX, 0.0f, title_text);
      const float ty = title_rect.y0 + (title_rect.h() - ts.y) * 0.5f;
      dl->AddText(fonts.ui_bold, title_font, ImVec2(title_rect.x0, ty), to_u32(col.ink), title_text);
    }
    float line_y = desc_rect.y0;
    for (const Line& line : lines) {
      float x = desc_rect.x0;
      for (const Word& w : line.words) {
        ImFont* font = w.bold ? fonts.ui_bold : fonts.ui;
        if (font != nullptr) {
          const ImVec2 ts = font->CalcTextSizeA(body_font, FLT_MAX, 0.0f, w.text.c_str());
          const float ty = line_y + (body_line - ts.y) * 0.5f;
          dl->AddText(font, body_font, ImVec2(x, ty), to_u32(col.ink_muted), w.text.c_str());
        }
        x += w.width + space_w;
      }
      line_y += body_line;
    }
    const float btn_gap = 8.0f * s;
    const float btn_w = (content_w - 2.0f * btn_gap) / 3.0f;
    const Rect b0{content_x0, starters_rect.y0, content_x0 + btn_w, starters_rect.y1};
    const Rect b1{b0.x1 + btn_gap, starters_rect.y0, b0.x1 + btn_gap + btn_w, starters_rect.y1};
    const Rect b2{b1.x1 + btn_gap, starters_rect.y0, content_x1, starters_rect.y1};
    ImGui::PushItemFlag(ImGuiItemFlags_NoNavDefaultFocus, true);
    if (!m.input_blocked &&
        draw_button("patchbay/starter/synth", b0, "SYNTHESIZER", ButtonVariant::Primary, theme, fonts,
                    IconCategory::Ui, "keyboard", true)) {
      m.load_starter(StarterPatch::Synthesizer);
      clicked_starter = true;
    }
    if (!m.input_blocked &&
        draw_button("patchbay/starter/effect", b1, "AUDIO EFFECT", ButtonVariant::Secondary, theme, fonts,
                    IconCategory::Ui, "audio", true)) {
      m.load_starter(StarterPatch::AudioEffect);
      clicked_starter = true;
    }
    if (!m.input_blocked &&
        draw_button("patchbay/starter/midi", b2, "MIDI TOOL", ButtonVariant::Secondary, theme, fonts,
                    IconCategory::Ui, "midi", true)) {
      m.load_starter(StarterPatch::MidiTool);
      clicked_starter = true;
    }
    ImGui::PopItemFlag();
  } else {
    bool consumed = false;
    auto module_label = [&](uint32_t module) {
      const PatchModule* mm = m.ed.find_module(module);
      if (mm != nullptr && mm->label && !mm->label->empty()) return *mm->label;
      const ModuleInfo* inf = m.ed.info_of(module);
      if (inf != nullptr && inf->label != nullptr) return std::string(inf->label);
      return mm != nullptr ? mm->type : std::to_string(module);
    };
    ModuleBoxActions actions;
    actions.graphic_drag = &m.graphic_drag;
    actions.taps = &m.taps;
    actions.time_seconds = ImGui::GetTime();
    if (m.meter != nullptr && m.only_audio_out()) actions.output_levels = m.meter->read();
    actions.on_density = [&](uint32_t module, ModuleDensity density) {
      if (m.history != nullptr) m.history->record("TOGGLE VIEW " + upper_text(module_label(module)));
      m.ed.set_density(module, density);
    };
    actions.on_param_before = [&](uint32_t module, std::string_view param) {
      if (m.history == nullptr) return;
      const ParamInfo* info = m.ed.param_info(module, param);
      const std::string name =
          info != nullptr && info->label != nullptr ? std::string(info->label) : std::string(param);
      m.history->record("EDIT " + upper_text(name));
    };
    actions.on_param = [&](uint32_t module, std::string_view param, double value) {
      m.ed.set_param(module, param, value);
    };
    actions.on_open_editor = [&](uint32_t module) {
      if (m.on_open_editor) m.on_open_editor(module);
    };
    actions.on_modulation_mark = [&](uint32_t module, std::string_view param, const Rect& mark) {
      const Rect target = modulation_target(mark);
      const ImVec2 mouse = ImGui::GetIO().MousePos;
      if (!point_in(target, mouse.x, mouse.y)) return;
      if (hit_test_canvas(m.boxes, m.view, viewport, s, {mouse.x, mouse.y}, kCanvasPortRadius).module != module) return;
      m.hovered_mark = target;
      m.hovered_modulation = modulation_help(m.ed, module, param);
    };
    const bool wiring = m.drag == Impl::Drag::Wire && m.wire.active;
    if (wiring)
      actions.port_emphasis = [&](uint32_t module, PortKind kind, std::string_view port) {
        return m.wire_emphasis(module, kind, port);
      };
    const bool frame_popup_open = m.controls.any_open();
    const bool panning = m.drag == Impl::Drag::Pan ||
                         (ImGui::IsKeyDown(ImGuiKey_Space) && !ImGui::GetIO().WantTextInput);
    m.draw_landing(dl);
    std::vector<const CanvasBox*> back_to_front;
    for (const CanvasBox& b : m.boxes) back_to_front.push_back(&b);
    std::stable_partition(back_to_front.begin(), back_to_front.end(),
                          [&](const CanvasBox* b) { return !m.carried(b->module); });
    m.update_graphics(viewport, s);
    m.update_taps(m.open_area(), s);
    for (const CanvasBox* drawn : back_to_front) {
      const CanvasBox& b = *drawn;
      const PatchModule* mod = m.find_patch_module(b.module);
      const ModuleInfo* info = m.ed.info_of(b.module);
      if (mod == nullptr || info == nullptr) continue;
      const auto eit = m.errors.find(b.module);
      const std::string error = eit == m.errors.end() ? std::string() : eit->second;
      bool box_consumed = false;
      draw_module_box(theme, fonts, viewport, m.view, s, b, *mod, *info, m.ed.patch(), m.selected.contains(b.module),
                      error, level, m.controls, actions, &box_consumed,
                      m.input_blocked || panning || (m.menus && (m.menus->add_modal_open() || m.menus->context_open())),
                      frame_popup_open, m.graphics.find(b.module));
      consumed = consumed || box_consumed;
    }
    m.ui_consumed = consumed;
    for (const CanvasBox& b : m.boxes)
      if (m.selected.contains(b.module))
        draw_selection_brackets(theme, canvas_rect_to_screen(b.world, m.view, viewport, s), m.view.zoom * s);
    if (wiring)
      m.draw_target_label(dl);
    else
      draw_highlighted_ports(theme, m.boxes, viewport, m.view, s, highlight.ports);
  }

  if (m.boxes.empty()) {
    m.taps.clear_watched();
    m.ui_consumed = false;
  }

  if (m.drag == Impl::Drag::Marquee && m.marquee_active) {
    draw_canvas_marquee(theme, m.marquee);
    pmo::gui::name_rect("patchbay/marquee", m.marquee);
  }

  const float pill_border = kTokens.stroke.border * s;
  const float pill_pad_x = 8.0f * s;
  const float pill_pad_y = 3.0f * s;
  const float pill_gap = 8.0f * s;
  const float pill_font = theme.font_size(FontSize::Micro);
  const float pill_line = pill_font * 1.35f;
  char zoom_label[32];
  std::snprintf(zoom_label, sizeof zoom_label, "%d%%", int(std::lround(m.view.zoom * 100.0f)));
  const float zoom_w = font_width(fonts.mono, pill_font, zoom_label);
  const float reset_w = font_width(fonts.mono_bold, pill_font, "1:1");
  const float pill_w = 2.0f * pill_border + 2.0f * pill_pad_x + zoom_w + pill_gap + reset_w;
  const float pill_h = 2.0f * pill_border + 2.0f * pill_pad_y + pill_line;
  const Rect pill{viewport.x0 + 14.0f * s, viewport.y1 - 12.0f * s - pill_h, viewport.x0 + 14.0f * s + pill_w,
                  viewport.y1 - 12.0f * s};
  const Rect zoom_text_rect{pill.x0 + pill_border + pill_pad_x, pill.y0 + pill_border + pill_pad_y,
                            pill.x0 + pill_border + pill_pad_x + zoom_w,
                            pill.y0 + pill_border + pill_pad_y + pill_line};
  const Rect reset_rect{zoom_text_rect.x1 + pill_gap, zoom_text_rect.y0, zoom_text_rect.x1 + pill_gap + reset_w,
                        zoom_text_rect.y1};
  pmo::gui::name_rect("patchbay/zoom_pill", pill);
  pmo::gui::name_rect("patchbay/zoom_text", zoom_text_rect);
  pmo::gui::name_rect("patchbay/zoom_reset", reset_rect);
  draw_shadow(dl, pill, kTokens.shadow.element_flat, theme);
  fill_rect(dl, pill.x0, pill.y0, pill.x1, pill.y1, col.panel);
  fill_border(dl, pill, col.border, pill_border);
  if (fonts.mono != nullptr)
    dl->AddText(fonts.mono, pill_font, ImVec2(zoom_text_rect.x0, zoom_text_rect.y0), to_u32(col.ink_muted),
                zoom_label);
  ImGui::PushID("patchbay_zoom_reset");
  ImGui::PushItemFlag(ImGuiItemFlags_NoNavDefaultFocus, true);
  ImGui::SetCursorScreenPos(ImVec2(reset_rect.x0, reset_rect.y0));
  const bool reset_pressed =
      ImGui::InvisibleButton("##reset", ImVec2(reset_rect.w(), reset_rect.h()), ImGuiButtonFlags_EnableNav);
  ImGui::PopItemFlag();
  const bool reset_hovered = ImGui::IsItemHovered();
  const bool reset_focused = keyboard_focused();
  ImGui::PopID();
  if (fonts.mono_bold != nullptr)
    dl->AddText(fonts.mono_bold, pill_font, ImVec2(reset_rect.x0, reset_rect.y0),
                to_u32(reset_hovered ? col.accent : col.ink), "1:1");
  if (reset_focused) draw_focus_ring(dl, reset_rect, theme);
  if (!m.input_blocked && reset_pressed) m.view = {0.0f, 0.0f, 1.0f};

  draw_tooltip("patchbay/zoom_tooltip", m.tooltip, pill, canvas_zoom_tooltip(), theme, fonts, viewport);
  const bool reachable = ImGui::IsWindowHovered() && !m.input_blocked &&
                         !point_in(pill, ImGui::GetIO().MousePos.x, ImGui::GetIO().MousePos.y);
  m.draw_modulation_tooltip(reachable);
  m.draw_port_tooltip(reachable && m.hovered_modulation.empty());

  const bool modal_block = m.menus && m.menus->add_modal_open();
  const bool menu_block = m.menus && m.menus->context_open();
  if (!clicked_starter && !modal_block && !menu_block && !m.input_blocked) {
    ImGuiIO& io = ImGui::GetIO();
    const CanvasPoint mouse{io.MousePos.x, io.MousePos.y};
    const bool hovered = ImGui::IsWindowHovered();
    const bool in_view = point_in(viewport, mouse.x, mouse.y);
    const bool ui_block = point_in(pill, mouse.x, mouse.y) || (has_card && point_in(card_rect, mouse.x, mouse.y));
    const bool click_block = ui_block || m.ui_consumed;
    if (m.drag == Impl::Drag::None) {
      if (hovered && !io.WantTextInput && !m.ui_consumed &&
          ImGui::IsKeyPressed(ImGuiKey_Home, ImGuiInputFlags_None, ImGuiKeyOwner_NoOwner)) {
        fit_view();
      }
      if (hovered && in_view && !ui_block && !io.WantTextInput &&
          (io.MouseWheel != 0.0f || io.MouseWheelH != 0.0f)) {
        if (io.KeyCtrl || io.KeySuper) {
          const float delta = std::clamp(wheel_pixels(), -40.0f, 40.0f);
          m.zoom_at(mouse, std::exp(delta * 0.0035f));
        } else {
          m.view.pan_x += io.MouseWheelH * kWheelLinePixels;
          m.view.pan_y += wheel_pixels();
        }
      }
      if (hovered && in_view && !ui_block) {
        if (ImGui::IsMouseClicked(1) && !io.WantTextInput && m.menus) {
          const CanvasHit hit = hit_test_canvas(m.boxes, m.view, viewport, s, mouse, kCanvasPortRadius);
          if (hit.kind == HitKind::Port) {
            m.menus->open_port(hit.module, hit.port_kind, hit.port, mouse.x, mouse.y);
          } else if (hit.kind == HitKind::Box) {
            m.menus->open_module(hit.module, mouse.x, mouse.y);
          } else if (hit.kind == HitKind::Background) {
            const CanvasPoint world = canvas_to_world(m.view, viewport, s, mouse);
            const int cable = hit_test_cables(m.cable_router.result(), world);
            if (cable >= 0) m.menus->open_cable(size_t(cable), mouse.x, mouse.y);
            else m.menus->open_canvas(mouse.x, mouse.y);
          }
        }
        const bool space_down = ImGui::IsKeyDown(ImGuiKey_Space) && !io.WantTextInput;
        if (ImGui::IsMouseClicked(2)) {
          m.drag = Impl::Drag::Pan;
          m.button = 2;
          m.pan_start_x = m.view.pan_x;
          m.pan_start_y = m.view.pan_y;
          m.drag_start = mouse;
        } else if (ImGui::IsMouseClicked(0)) {
          if (space_down) {
            m.drag = Impl::Drag::Pan;
            m.button = 0;
            m.pan_start_x = m.view.pan_x;
            m.pan_start_y = m.view.pan_y;
            m.drag_start = mouse;
          } else if (!click_block) {
            const CanvasHit hit =
                hit_test_canvas(m.boxes, m.view, viewport, s, mouse, kCanvasPortRadius);
            if (hit.kind == HitKind::Port) {
              m.last_cable_click_valid = false;
              m.begin_wire(hit, mouse);
            } else if (hit.kind == HitKind::Box) {
              m.last_cable_click_valid = false;
              const CanvasBox* b = find_box(hit.module);
              if (b != nullptr) {
                if (io.KeyShift) {
                  m.select_clicked(hit.module, true);
                } else {
                  m.select_clicked(hit.module, false);
                  const Rect sr = canvas_rect_to_screen(b->world, m.view, viewport, s);
                  const float header_bottom =
                      sr.y0 + (1.0f + b->header_height) * m.view.zoom * s;
                  if (mouse.y <= header_bottom) {
                    m.begin_moving(mouse);
                    m.grabbed = hit.module;
                    m.clone_armed = io.KeyAlt && m.commands != nullptr;
                    m.drag = Impl::Drag::MoveSelected;
                  }
                }
              }
            } else if (hit.kind == HitKind::Background) {
              const CanvasPoint world = canvas_to_world(m.view, viewport, s, mouse);
              const int cable = hit_test_cables(m.cable_router.result(), world);
              if (cable >= 0) {
                m.handle_cable_click(cable, mouse);
              } else {
                m.last_cable_click_valid = false;
                m.drag = Impl::Drag::Marquee;
                m.button = 0;
                m.drag_start = mouse;
                m.marquee_active = false;
                m.marquee = {mouse.x, mouse.y, mouse.x, mouse.y};
              }
            }
          }
        }
      }
    } else if (m.drag == Impl::Drag::Wire) {
      const bool lost = m.cancel_lost_wire();
      if (!lost && ImGui::IsKeyPressed(ImGuiKey_Escape)) {
        m.cancel_wire();
      } else if (!lost && ImGui::IsMouseDown(0)) {
        if (!m.wire.moved &&
            (std::abs(mouse.x - m.drag_start.x) > 6.0f || std::abs(mouse.y - m.drag_start.y) > 6.0f))
          m.wire.moved = true;
        m.update_wire_preview(mouse);
      } else if (!lost) {
        if (std::abs(mouse.x - m.drag_start.x) > 6.0f || std::abs(mouse.y - m.drag_start.y) > 6.0f)
          m.wire.moved = true;
        m.finish_wire(mouse);
      }
    } else if (m.drag == Impl::Drag::Pan) {
      const bool down = ImGui::IsMouseDown(m.button);
      if (down) {
        m.view.pan_x = m.pan_start_x + (mouse.x - m.drag_start.x);
        m.view.pan_y = m.pan_start_y + (mouse.y - m.drag_start.y);
      } else {
        m.drag = Impl::Drag::None;
      }
    } else if (m.drag == Impl::Drag::Marquee) {
      if (ImGui::IsMouseDown(0)) {
        if (!m.marquee_active &&
            (std::abs(mouse.x - m.drag_start.x) > 5.0f || std::abs(mouse.y - m.drag_start.y) > 5.0f))
          m.marquee_active = true;
        if (m.marquee_active)
          m.marquee = {std::min(mouse.x, m.drag_start.x), std::min(mouse.y, m.drag_start.y),
                       std::max(mouse.x, m.drag_start.x), std::max(mouse.y, m.drag_start.y)};
      } else {
        if (m.marquee_active) {
          if (!io.KeyShift) {
            m.selected.clear();
            m.clear_cable_selection();
          }
          for (const CanvasBox& b : m.boxes) {
            const Rect br = canvas_rect_to_screen(b.world, m.view, viewport, s);
            if (br.x1 >= m.marquee.x0 && br.x0 <= m.marquee.x1 && br.y1 >= m.marquee.y0 &&
                br.y0 <= m.marquee.y1)
              m.selected.insert(b.module);
          }
        } else {
          m.selected.clear();
          m.clear_cable_selection();
        }
        m.marquee_active = false;
        m.drag = Impl::Drag::None;
      }
    } else if (m.drag == Impl::Drag::MoveSelected) {
      if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
        m.cancel_moving();
      } else if (ImGui::IsMouseDown(0)) {
        m.apply_moving(mouse);
      } else {
        if (m.drag_moved)
          m.commit_moving();
        else {
          m.moving.clear();
          m.clone_armed = false;
          m.drag = Impl::Drag::None;
        }
      }
    } else if (m.drag == Impl::Drag::GrabArmed) {
      if (ImGui::IsKeyPressed(ImGuiKey_Escape) || ImGui::IsMouseClicked(1)) {
        m.cancel_moving();
      } else if (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsMouseClicked(0)) {
        if (m.drag_moved)
          m.commit_moving();
        else {
          m.moving.clear();
          m.drag = Impl::Drag::None;
        }
      } else {
        m.apply_moving(mouse);
      }
    }
  }
  if (m.menus) {
    const ImVec2 ds = ImGui::GetIO().DisplaySize;
    m.menus->draw(Rect{0.0f, 0.0f, ds.x, ds.y}, theme, fonts);
  }
}

}
