// SPDX-License-Identifier: GPL-3.0-or-later
#include <chrome/alert.h>

#include <tad/icons.h>
#include <tad/tokens.h>

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <string>

namespace pmo::ui::chrome {

namespace {

float line_h(float size) { return size * 1.35f; }

float text_w(ImFont* font, float size, const std::string& text) {
  if (font == nullptr || text.empty()) return 0.0f;
  return font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.data(), text.data() + text.size()).x;
}

std::string upper(const char* s) {
  std::string out(s == nullptr ? "" : s);
  for (char& c : out)
    if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
  return out;
}

std::string ellipsize(ImFont* font, float size, const std::string& text, float max_w) {
  if (max_w <= 0.0f || text.empty()) return "";
  if (text_w(font, size, text) <= max_w) return text;
  const std::string dots = "...";
  const float dots_w = text_w(font, size, dots);
  if (max_w <= dots_w) return "";
  std::string out = text;
  while (!out.empty() && text_w(font, size, out + dots) > max_w) out.pop_back();
  return out + dots;
}

void fill_rect(ImDrawList* dl, float x0, float y0, float x1, float y1, Color c) {
  if (x1 > x0 && y1 > y0) dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), to_u32(c));
}

void outline(ImDrawList* dl, const Rect& r, Color c, float t) {
  fill_rect(dl, r.x0, r.y0, r.x1, r.y0 + t, c);
  fill_rect(dl, r.x0, r.y1 - t, r.x1, r.y1, c);
  fill_rect(dl, r.x0, r.y0 + t, r.x0 + t, r.y1 - t, c);
  fill_rect(dl, r.x1 - t, r.y0 + t, r.x1, r.y1 - t, c);
}

void draw_focus_ring(ImDrawList* dl, const Rect& r, const Theme& theme) {
  const float s = theme.scale();
  const float off = 1.0f * s;
  const float t = 2.0f * s;
  const Color c = theme.colors().color.accent;
  fill_rect(dl, r.x0 - off - t, r.y0 - off - t, r.x1 + off + t, r.y0 - off, c);
  fill_rect(dl, r.x0 - off - t, r.y1 + off, r.x1 + off + t, r.y1 + off + t, c);
  fill_rect(dl, r.x0 - off - t, r.y0 - off, r.x0 - off, r.y1 + off, c);
  fill_rect(dl, r.x1 + off, r.y0 - off, r.x1 + off + t, r.y1 + off, c);
}

}

void show_alert(AlertState& state, AlertKind kind, std::string_view message) {
  state.visible = true;
  state.kind = kind;
  state.message = std::string(message);
}

void clear_alert(AlertState& state) {
  state.visible = false;
  state.kind = AlertKind::Error;
  state.message.clear();
}

float alert_banner_height(const Theme& theme) {
  const float s = theme.scale();
  const float micro = theme.font_size(FontSize::Micro);
  return std::ceil(line_h(micro)) + 4.0f * s + 2.0f * kTokens.stroke.border * s + 14.0f * s +
         kTokens.stroke.border * s;
}

AlertResult draw_alert_banner(const char* id, const Rect& rect, const AlertState& state, const Theme& theme,
                              const FontSet& fonts) {
  AlertResult result;
  if (!state.visible) return result;
  ImGuiIO& io = ImGui::GetIO();
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ColorTokens& c = theme.colors().color;
  const float s = theme.scale();
  const float border = kTokens.stroke.border * s;
  const std::string base(id == nullptr ? "alert" : id);
  const Color fg = state.kind == AlertKind::Error ? c.status_error : c.status_warning;
  pmo::gui::name_rect(base.c_str(), rect);
  fill_rect(dl, rect.x0, rect.y0, rect.x1, rect.y1, c.panel);
  fill_rect(dl, rect.x0, rect.y1 - border, rect.x1, rect.y1, fg);

  const float micro = theme.font_size(FontSize::Micro);
  const float label = theme.font_size(FontSize::Label);
  const float dismiss_h = std::ceil(line_h(micro)) + 4.0f * s + 2.0f * border;
  const float dismiss_w = text_w(fonts.mono_bold, micro, "DISMISS") + 12.0f * s + 2.0f * border;
  const float content_y0 = rect.y0 + 7.0f * s;
  const Rect dismiss{rect.x1 - 16.0f * s - dismiss_w, content_y0, rect.x1 - 16.0f * s, content_y0 + dismiss_h};

  const float icon_sz = 14.0f * s;
  const Rect icon{rect.x0 + 16.0f * s, content_y0 + (dismiss_h - icon_sz) * 0.5f,
                  rect.x0 + 16.0f * s + icon_sz, content_y0 + (dismiss_h + icon_sz) * 0.5f};
  pmo::gui::name_rect((base + "/icon").c_str(), icon);
  const float density = io.DisplayFramebufferScale.x >= 1.5f ? 2.0f : 1.0f;
  IconAtlas::instance().draw(dl, IconCategory::Ui, state.kind == AlertKind::Error ? "error" : "warning",
                             ImVec2(icon.x0, icon.y0), icon_sz, to_u32(fg), density);

  const float msg_x = icon.x1 + 8.0f * s;
  const float msg_max = std::max(0.0f, dismiss.x0 - 12.0f * s - msg_x);
  const std::string msg = ellipsize(fonts.mono, label, state.message, msg_max);
  const float line = line_h(label);
  const float msg_w = std::min(msg_max, text_w(fonts.mono, label, msg));
  const Rect msg_rect{msg_x, content_y0 + (dismiss_h - line) * 0.5f, msg_x + msg_w,
                      content_y0 + (dismiss_h + line) * 0.5f};
  pmo::gui::name_rect((base + "/message").c_str(), msg_rect);
  if (!msg.empty()) {
    dl->PushClipRect(ImVec2(msg_x, rect.y0), ImVec2(msg_x + msg_max, rect.y1), true);
    const float th = fonts.mono != nullptr ? fonts.mono->CalcTextSizeA(label, FLT_MAX, 0.0f, msg.data(), msg.data() + msg.size()).y : line;
    dl->AddText(fonts.mono, label, ImVec2(msg_x, content_y0 + (dismiss_h - th) * 0.5f), to_u32(fg), msg.c_str());
    dl->PopClipRect();
  }

  pmo::gui::name_rect((base + "/dismiss").c_str(), dismiss);
  fill_rect(dl, dismiss.x0, dismiss.y0, dismiss.x1, dismiss.y1, c.panel);
  outline(dl, dismiss, fg, border);
  const std::string dtext = upper("DISMISS");
  const float tw = text_w(fonts.mono_bold, micro, dtext);
  const float th = fonts.mono_bold != nullptr
                       ? fonts.mono_bold->CalcTextSizeA(micro, FLT_MAX, 0.0f, dtext.data(), dtext.data() + dtext.size()).y
                       : line_h(micro);
  dl->AddText(fonts.mono_bold, micro, ImVec2(dismiss.x0 + (dismiss.w() - tw) * 0.5f, dismiss.y0 + (dismiss.h() - th) * 0.5f),
              to_u32(fg), dtext.c_str());

  ImGui::PushID(id == nullptr ? "alert" : id);
  ImGui::SetCursorScreenPos(ImVec2(dismiss.x0, dismiss.y0));
  const bool pressed = ImGui::InvisibleButton("##dismiss", ImVec2(dismiss.w(), dismiss.h()), ImGuiButtonFlags_EnableNav);
  const bool focused = ImGui::IsItemFocused();
  ImGui::PopID();
  if (focused) draw_focus_ring(dl, dismiss, theme);
  result.dismissed = pressed;
  return result;
}

}
