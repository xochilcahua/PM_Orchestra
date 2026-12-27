// SPDX-License-Identifier: GPL-3.0-or-later
#include <tad/editor_window.h>

#include <imgui.h>
#include <imgui_internal.h>
#include <tad/fill.h>
#include <tad/focus.h>
#include <tad/shadow.h>

#include <algorithm>
#include <cmath>

namespace pmo::ui {

namespace {

constexpr float kTopbar = 44.0f;
constexpr float kNarrowestBeside = 460.0f;
constexpr float kRounding = 0.5f;
constexpr float kMargin = 12.0f;
constexpr float kHeader = 32.0f;
constexpr float kPadding = 14.0f;
constexpr float kScrollbar = 8.0f;
constexpr float kRingRoom = 3.0f;

std::string upper(std::string text) {
  for (char& c : text)
    if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
  return text;
}

ImVec2 measure(ImFont* font, float size, const std::string& text) {
  return font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.c_str());
}

std::string ellipsized(ImFont* font, float size, std::string text, float width) {
  if (measure(font, size, text).x <= width + kRounding) return text;
  while (!text.empty() && measure(font, size, text + "...").x > width) {
    while (!text.empty() && (static_cast<unsigned char>(text.back()) & 0xc0u) == 0x80u) text.pop_back();
    if (!text.empty()) text.pop_back();
  }
  text += "...";
  pmo::gui::name_rect(("editor/cut/" + text).c_str(), {0.0f, 0.0f, width, size});
  return text;
}

std::vector<std::string> wrapped(ImFont* font, float size, const std::string& text, float width) {
  std::vector<std::string> lines;
  const char* at = text.c_str();
  const char* end = at + text.size();
  while (at < end) {
    const char* stop = font->CalcWordWrapPosition(size, at, end, width);
    if (stop <= at) stop = at + 1;
    lines.emplace_back(at, stop);
    at = stop;
    while (at < end && (*at == ' ' || *at == '\n')) ++at;
  }
  if (lines.empty()) lines.emplace_back();
  return lines;
}

}

const Theme& EditorLook::tokens() const {
  static const Theme plain;
  return theme != nullptr ? *theme : plain;
}

const FontSet& EditorLook::type() const {
  static FontSet plain;
  if (fonts != nullptr && fonts->complete()) return *fonts;
  ImFont* font = ImGui::GetFont();
  plain = {font, font, font, font};
  return plain;
}

EditorFrame begin_editor_window(const char* id, const std::string& prefix, const std::string& title, float width,
                                float height, const EditorPlace& place, const EditorLook& look) {
  const Theme& theme = look.tokens();
  const FontSet& fonts = look.type();
  const ColorTokens& c = theme.colors().color;
  const ImVec2 display = ImGui::GetIO().DisplaySize;
  const float s = theme.scale();
  const float margin = kMargin * s;
  Rect room = place.area.h() > 0.0f ? place.area : Rect{0.0f, kTopbar * s, display.x, display.y};
  if (room.w() < kNarrowestBeside * s) room.x1 = display.x;
  room = {room.x0 + margin, room.y0 + margin, std::max(room.x0 + margin + 1.0f, room.x1 - margin),
          std::max(room.y0 + margin + 1.0f, room.y1 - margin)};
  const ImVec2 size(std::floor(std::min(width * s, room.w())), std::floor(std::min(height * s, room.h())));
  ImGui::SetNextWindowSize(size);
  ImGui::SetNextWindowPos(ImVec2(std::round(room.x0 + (room.w() - size.x) * 0.5f),
                                 std::round(room.y0 + (room.h() - size.y) * 0.5f)));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
  ImGui::PushStyleColor(ImGuiCol_WindowBg, to_vec4(c.bg));
  EditorFrame frame;
  ImGuiWindowFlags flags = ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse |
                           ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
                           ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
  if (place.blocked) flags |= ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoFocusOnAppearing;
  frame.visible = ImGui::Begin(id, nullptr, flags);
  ImGui::PopStyleColor();
  ImGui::PopStyleVar(3);
  if (!frame.visible) return frame;

  const ImVec2 at = ImGui::GetWindowPos();
  const ImVec2 now = ImGui::GetWindowSize();
  const Rect window{at.x, at.y, at.x + now.x, at.y + now.y};
  const float border = kTokens.stroke.border * s;
  const Rect header{window.x0, window.y0, window.x1, window.y0 + kHeader * s};
  const Rect inner{window.x0 + kPadding * s, header.y1 + kPadding * s, window.x1 - kPadding * s,
                   window.y1 - kPadding * s};
  ImDrawList* dl = ImGui::GetWindowDrawList();
  pmo::gui::name_rect((prefix + "/window").c_str(), window);
  pmo::gui::name_rect((prefix + "/header").c_str(), header);
  fill::rect(dl, header.x0, header.y0, header.x1, header.y1, c.module_header_bg);

  const std::string label = "BACK TO PATCH (U)";
  const float button_w = measure(fonts.mono_bold, theme.font_size(FontSize::Micro), label).x + 38.0f * s;
  const Rect back{header.x1 - 8.0f * s - button_w, header.y0 + 5.0f * s, header.x1 - 8.0f * s, header.y1 - 6.0f * s};
  frame.close = draw_button((prefix + "/close").c_str(), back, label.c_str(), ButtonVariant::Secondary, theme, fonts,
                            IconCategory::Ui, "arrow-left", true);

  const float size_title = theme.font_size(FontSize::Body);
  const float title_x = header.x0 + 12.0f * s;
  const std::string shown = ellipsized(fonts.ui_bold, size_title, upper(title), back.x0 - 12.0f * s - title_x);
  const ImVec2 ts = measure(fonts.ui_bold, size_title, shown);
  const ImVec2 title_at(title_x, header.y0 + (header.h() - ts.y) * 0.5f);
  dl->AddText(fonts.ui_bold, size_title, title_at, to_u32(c.module_header_text), shown.c_str());
  pmo::gui::name_rect((prefix + "/title").c_str(), {title_at.x, title_at.y, title_at.x + ts.x, title_at.y + ts.y});
  fill::outline(dl, window, c.border, border);
  frame.body = inner;
  return frame;
}

void end_editor_window() { ImGui::End(); }

EditorDraw::EditorDraw(const EditorLook& look, const Rect& area) : look_(look), s_(look.tokens().scale()) {
  set_area(area);
}

void EditorDraw::set_area(const Rect& area) {
  area_ = area;
  x_ = area.x0;
  right_ = area.x1;
  y_ = area.y0;
}

Rect EditorDraw::rest_or_whole(float smallest, float whole) const {
  if (area_.y1 - y_ >= smallest * s_) return rest();
  return {area_.x0, y_, area_.x1, y_ + std::max(smallest * s_, whole)};
}

void EditorDraw::next_row() {
  if (x_ == area_.x0 && right_ == area_.x1) return;
  x_ = area_.x0;
  right_ = area_.x1;
  y_ += row_height() + gap();
}

Rect EditorDraw::place(float width) {
  if ((x_ > area_.x0 || right_ < area_.x1) && x_ + width > right_) next_row();
  const float w = std::min(width, area_.w());
  const Rect r{x_, y_, x_ + w, y_ + row_height()};
  x_ += w + gap();
  return r;
}

Rect EditorDraw::place_right(float width) {
  if ((x_ > area_.x0 || right_ < area_.x1) && right_ - width < x_) next_row();
  const float w = std::min(width, area_.w());
  const Rect r{right_ - w, y_, right_, y_ + row_height()};
  right_ -= w + gap();
  return r;
}

float EditorDraw::text_width(const std::string& text, bool bold) const {
  return measure(bold ? fonts().mono_bold : fonts().mono, theme().font_size(FontSize::Micro), text).x;
}

void EditorDraw::text(const Rect& r, const std::string& text, Color color, bool bold) const {
  ImFont* font = bold ? fonts().mono_bold : fonts().mono;
  const float size = theme().font_size(FontSize::Micro);
  const std::string shown = ellipsized(font, size, text, r.w());
  ImGui::GetWindowDrawList()->AddText(font, size, ImVec2(r.x0, r.y0 + (r.h() - measure(font, size, shown).y) * 0.5f),
                                      to_u32(color), shown.c_str());
}

void EditorDraw::label(const std::string& text) {
  this->text(place(text_width(text)), text, colors().ink_muted);
}

void EditorDraw::heading(const std::string& text, const char* name) {
  const float size = theme().font_size(FontSize::Body);
  const std::string whole = upper(text);
  const Rect r = place(measure(fonts().ui_bold, size, whole).x + 1.0f * s_);
  const std::string shown = ellipsized(fonts().ui_bold, size, whole, r.w());
  ImGui::GetWindowDrawList()->AddText(fonts().ui_bold, size, ImVec2(r.x0, r.y0 + (r.h() - size) * 0.5f),
                                      to_u32(colors().ink), shown.c_str());
  pmo::gui::name_rect(name, r);
}

bool EditorDraw::button(const char* name, const char* text, ButtonVariant variant, const char* icon) {
  const float width = text_width(text) + (icon != nullptr ? 38.0f : 20.0f) * s_;
  return draw_button(name, place(width), text, variant, theme(), fonts(), IconCategory::Ui, icon, true);
}

float EditorDraw::choice_width(const std::vector<std::string>& options) const {
  float widest = 0.0f;
  for (const std::string& option : options) widest = std::max(widest, text_width(option));
  return (widest + 20.0f * s_) * float(options.size());
}

int EditorDraw::choice(const char* id, const std::vector<std::string>& options, const std::vector<std::string>& names,
                       int active, bool right) {
  const float cell = choice_width(options) / float(options.size());
  const size_t fit = size_t(std::max(1.0f, std::floor(area_.w() / cell)));
  const size_t rows = (options.size() + fit - 1) / fit;
  const size_t per_row = (options.size() + rows - 1) / rows;
  int picked = -1;
  for (size_t row = 0; row < rows; ++row) {
    const size_t first = row * per_row;
    const size_t last = std::min(options.size(), first + per_row);
    if (first >= last) break;
    const float width = cell * float(last - first);
    const Rect r = right && rows == 1 ? place_right(width) : place(width);
    int chosen = active >= int(first) && active < int(last) ? active - int(first) : -1;
    const std::string row_id = std::string(id) + (rows > 1 ? "/" + std::to_string(row) : std::string());
    if (draw_switcher(row_id.c_str(), r, {options.begin() + long(first), options.begin() + long(last)}, &chosen,
                      theme(), fonts(), true))
      picked = int(first) + chosen;
    const float w = r.w() / float(last - first);
    for (size_t i = first; i < last; ++i) {
      const float x = r.x0 + w * float(i - first);
      pmo::gui::name_rect(names[i].c_str(), {x, r.y0, x + w, r.y1});
    }
    if (row + 1 < rows) next_row();
  }
  return picked;
}

bool EditorDraw::item(const Rect& r, const char* name, const std::string& text, bool active) const {
  const ColorTokens& c = colors();
  ImGui::PushID(name);
  ImGui::SetCursorScreenPos(ImVec2(r.x0, r.y0));
  const bool pressed = ImGui::InvisibleButton("##item", ImVec2(r.w(), r.h()), ImGuiButtonFlags_EnableNav);
  const bool hovered = ImGui::IsItemHovered();
  const bool focused = keyboard_focused();
  ImGui::PopID();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  draw_shadow(dl, r, kTokens.shadow.element_flat, look_.tokens(), s_);
  fill::rect(dl, r.x0, r.y0, r.x1, r.y1, active ? c.button_primary_bg : hovered ? c.surface_elevated : c.bg);
  fill::outline(dl, r, c.border, kTokens.stroke.border * s_);
  this->text({r.x0 + 10.0f * s_, r.y0, r.x1 - 8.0f * s_, r.y1}, upper(text),
             active ? c.button_primary_text : c.ink);
  if (focused) draw_focus_ring(dl, r, theme());
  pmo::gui::name_rect(name, r);
  return pressed;
}

bool EditorDraw::row(const Rect& r, const char* name, const std::string& text, bool active, float text_width) const {
  const ColorTokens& c = colors();
  ImGui::PushID(name);
  ImGui::SetCursorScreenPos(ImVec2(r.x0, r.y0));
  const bool pressed = ImGui::InvisibleButton("##row", ImVec2(r.w(), r.h()), ImGuiButtonFlags_EnableNav);
  const bool hovered = ImGui::IsItemHovered();
  const ImGuiContext& g = *ImGui::GetCurrentContext();
  const bool arrived = g.NavJustMovedToId == ImGui::GetItemID() && !g.NavJustMovedToIsTabbing;
  const bool focused = keyboard_focused();
  ImGui::PopID();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  if (active || hovered)
    fill::rect(dl, r.x0, r.y0, r.x1, r.y1, active ? c.button_primary_bg : c.surface_elevated);
  const float width = text_width > 0.0f ? text_width : r.w() - 12.0f * s_;
  this->text({r.x0 + 8.0f * s_, r.y0, r.x0 + 8.0f * s_ + width, r.y1}, upper(text), active ? c.button_primary_text : c.ink,
             active);
  if (focused && !active) draw_focus_ring(dl, r, theme());
  pmo::gui::name_rect(name, r);
  return pressed || (arrived && !active);
}

void EditorDraw::section(const std::string& text) {
  this->text({area_.x0 + 8.0f * s_, y_, area_.x1, y_ + row_height()}, text, colors().ink_muted, false);
  y_ += row_height();
}

float EditorDraw::hint_height(const std::string& text) const {
  const float size = theme().font_size(FontSize::Micro);
  return size * 1.4f * float(wrapped(fonts().mono, size, text, area_.w()).size());
}

void EditorDraw::hint(const char* name, const std::string& text) {
  next_row();
  const float size = theme().font_size(FontSize::Micro);
  const std::vector<std::string> lines = wrapped(fonts().mono, size, text, area_.w());
  const Rect r{area_.x0, y_, area_.x1, y_ + size * 1.4f * float(lines.size())};
  for (size_t i = 0; i < lines.size(); ++i)
    ImGui::GetWindowDrawList()->AddText(fonts().mono, size, ImVec2(r.x0, r.y0 + size * 1.4f * float(i)),
                                        to_u32(colors().ink_muted), lines[i].c_str());
  pmo::gui::name_rect(name, r);
  y_ = r.y1 + gap();
}

bool EditorDraw::input(const Rect& r, const char* id, const char* name, char* buf, size_t size, bool framed,
                       const std::function<std::string(const std::string&, float)>& shorten) const {
  const ColorTokens& c = colors();
  const float font_size = theme().font_size(FontSize::Label);
  const float pad = 6.0f * s_;
  const std::string full = buf;
  ImGui::PushFont(fonts().mono, font_size);
  const bool editing = ImGui::GetActiveID() == ImGui::GetID(id);
  ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(pad, std::max(0.0f, (r.h() - ImGui::GetFontSize()) * 0.5f)));
  ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 0.0f);
  const ImVec4 clear(0.0f, 0.0f, 0.0f, 0.0f);
  fill::push_input_frame(id, r, framed ? c.panel : Color{0, 0, 0, 0}, c.surface_elevated);
  ImGui::PushStyleColor(ImGuiCol_Text, editing || !shorten ? to_vec4(c.ink) : clear);
  ImGui::PushStyleColor(ImGuiCol_TextSelectedBg, to_vec4(c.accent));
  ImGui::PushStyleColor(ImGuiCol_NavCursor, clear);
  ImGui::SetCursorScreenPos(ImVec2(r.x0, r.y0));
  ImGui::SetNextItemWidth(r.w());
  ImGui::InputText(id, buf, size, ImGuiInputTextFlags_AutoSelectAll);
  const bool committed = ImGui::IsItemDeactivatedAfterEdit();
  const bool hovered = ImGui::IsItemHovered();
  const bool focused = keyboard_focused() && !editing;
  ImGui::PopStyleColor(6);
  ImGui::PopStyleVar(3);
  pmo::gui::name_rect(name, r);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  if (editing) fill::outline(dl, r, c.accent, kTokens.stroke.border * s_);
  else if (framed) fill::outline(dl, r, c.border, kTokens.stroke.border * s_);
  else if (hovered) fill::outline(dl, r, c.border_subtle, kTokens.stroke.border * s_);
  if (focused) draw_focus_ring(dl, r, theme());
  if (!editing && shorten) {
    const std::string shown = shorten(full, r.w() - 2.0f * pad);
    const ImVec2 ts = ImGui::CalcTextSize(shown.c_str());
    const ImVec2 at(r.x0 + pad, r.y0 + (r.h() - ts.y) * 0.5f);
    dl->AddText(at, to_u32(c.ink), shown.c_str());
    pmo::gui::name_rect((std::string(name) + "/text").c_str(), {at.x, at.y, at.x + ts.x, at.y + ts.y});
    if (shown != full && hovered) {
      TooltipState tip;
      const Rect all{0.0f, 0.0f, ImGui::GetIO().DisplaySize.x, ImGui::GetIO().DisplaySize.y};
      place_tooltip(tip, full, r.x0, r.y1 + 4.0f * s_, theme(), fonts(), all);
      draw_tooltip_box((std::string(name) + "/tooltip").c_str(), tip, theme(), fonts());
    }
  }
  ImGui::PopFont();
  return committed;
}

void EditorDraw::note(const char* name, const std::string& text, bool error) {
  next_row();
  const float size = theme().font_size(FontSize::Micro);
  const float line = size * 1.4f;
  const float pad = 8.0f * s_;
  const float icon = 13.0f * s_;
  const Color ink = error ? colors().status_error : colors().ink_muted;
  const std::vector<std::string> lines = wrapped(fonts().mono, size, text, area_.w() - 3.0f * pad - icon);
  const Rect r{area_.x0, y_, area_.x1, y_ + std::max(icon, line * float(lines.size())) + 1.5f * pad};
  ImDrawList* dl = ImGui::GetWindowDrawList();
  fill::rect(dl, r.x0, r.y0, r.x1, r.y1, colors().bg);
  fill::outline(dl, r, error ? ink : colors().border_subtle, kTokens.stroke.border * s_);
  const float density = ImGui::GetIO().DisplayFramebufferScale.x >= 1.5f ? 2.0f : 1.0f;
  IconAtlas::instance().draw(dl, IconCategory::Ui, error ? "error" : "info",
                             ImVec2(r.x0 + pad, r.y0 + 0.75f * pad), icon, to_u32(ink), density);
  for (size_t i = 0; i < lines.size(); ++i)
    dl->AddText(fonts().mono, size, ImVec2(r.x0 + 2.0f * pad + icon, r.y0 + 0.75f * pad + line * float(i)),
                to_u32(ink), lines[i].c_str());
  pmo::gui::name_rect(name, r);
  y_ = r.y1 + gap();
}

Rect EditorDraw::panel(const char* name, float height) {
  next_row();
  const Rect r{area_.x0, y_, area_.x1, y_ + height};
  ImDrawList* dl = ImGui::GetWindowDrawList();
  draw_shadow(dl, r, kTokens.shadow.element_flat, look_.tokens(), s_);
  fill::rect(dl, r.x0, r.y0, r.x1, r.y1, colors().panel);
  fill::outline(dl, r, colors().border, kTokens.stroke.border * s_);
  pmo::gui::name_rect(name, r);
  y_ = r.y1 + gap();
  return r;
}

void EditorDraw::scroll(const char* id, const Rect& r, EditorScroll& state,
                        const std::function<float(const Rect& view)>& content) const {
  if (r.w() <= 1.0f || r.h() <= 1.0f) return;
  const float ring = kRingRoom * s_;
  const bool overflows = state.height > r.h() + 0.5f;
  const Rect view{r.x0, r.y0, r.x1 - (overflows ? (kScrollbar + 6.0f) * s_ : 0.0f), r.y1};
  if (state.wanted >= 0.0f) ImGui::SetNextWindowScroll(ImVec2(0.0f, state.wanted));
  state.wanted = -1.0f;
  ImGui::SetCursorScreenPos(ImVec2(view.x0 - ring, view.y0));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
  ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
  ImGui::BeginChild(id, ImVec2(view.w() + 2.0f * ring, view.h()), ImGuiChildFlags_None,
                    ImGuiWindowFlags_NoScrollbar);
  ImGui::PopStyleColor();
  ImGui::PopStyleVar();
  float at = ImGui::GetScrollY();
  const float bottom = content({view.x0, view.y0 - at, view.x1, view.y1 - at});
  state.height = bottom - (view.y0 - at);
  ImGui::SetCursorScreenPos(ImVec2(view.x0 - ring, bottom));
  ImGui::Dummy(ImVec2(1.0f, 0.0f));
  ImGui::EndChild();
  const float most = state.height - r.h();
  if (!overflows || most <= 0.5f) return;
  const Rect track{r.x1 - kScrollbar * s_, r.y0, r.x1, r.y1};
  if (draw_scrollbar((std::string(id) + "/scrollbar").c_str(), track, r.h(), state.height, most, at, state.drag,
                     theme()))
    state.wanted = at;
}

}
