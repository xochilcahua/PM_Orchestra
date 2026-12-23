// SPDX-License-Identifier: GPL-3.0-or-later
#include <tad/tables.h>

#include <tad/tokens.h>

#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>
#include <vector>

namespace pmo::ui {

namespace {

void enable_nav() {
  ImGuiIO& io = ImGui::GetIO();
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
}

float line_h(float size) { return size * 1.35f; }

ImVec2 text_size(ImFont* font, float size, std::string_view text) {
  if (text.empty()) return ImVec2(0.0f, size);
  return font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.data(), text.data() + text.size());
}

std::string upper(std::string_view s) {
  std::string out(s);
  for (char& c : out)
    if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
  return out;
}

void fill_rect(ImDrawList* dl, float x0, float y0, float x1, float y1, Color c) {
  if (x1 > x0 && y1 > y0) dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), to_u32(c));
}

void fill_border_solid(ImDrawList* dl, const Rect& r, Color c, float t) {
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

std::string cell_text(const TableData& data, int r, int c) {
  if (r < 0 || r >= int(data.rows.size())) return std::string();
  const auto& row = data.rows[size_t(r)];
  if (c < 0 || c >= int(row.size())) return std::string();
  return row[size_t(c)];
}

bool cell_editable(const TableData& data, int r, int c) {
  if (r < 0 || r >= int(data.editable.size())) return false;
  const auto& row = data.editable[size_t(r)];
  if (c < 0 || c >= int(row.size())) return false;
  return row[size_t(c)];
}

std::vector<float> column_bounds(const TableData& data, float x0, float x1) {
  const int n = int(data.columns.size());
  std::vector<float> bounds;
  bounds.reserve(size_t(n + 1));
  bounds.push_back(x0);
  float sum = 0.0f;
  for (const auto& col : data.columns) sum += std::max(0.0f, col.weight);
  if (sum <= 0.0f) sum = float(std::max(1, n));
  float acc = 0.0f;
  for (int i = 0; i < n; ++i) {
    const float w = data.columns[size_t(i)].weight > 0.0f ? data.columns[size_t(i)].weight : 1.0f;
    acc += w;
    const float xb = (i == n - 1) ? x1 : x0 + (x1 - x0) * (acc / sum);
    bounds.push_back(xb);
  }
  return bounds;
}

}

bool draw_table(const char* id, const Rect& rect, TableData& data, const TableEditCallback& callback,
                TableState& state, const Theme& theme, const FontSet& fonts, bool read_only) {
  enable_nav();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ColorTokens& c = theme.colors().color;
  const float s = theme.scale();
  const float border = kTokens.stroke.border * s;
  const float sz_label = theme.font_size(FontSize::Label);
  const float sz_micro = theme.font_size(FontSize::Micro);
  const float header_h = line_h(sz_micro) + 10.0f * s;
  const float row_h = line_h(sz_label) + 14.0f * s;
  const int ncols = int(data.columns.size());
  const int nrows = int(data.rows.size());
  const std::string base(id);
  pmo::gui::name_rect(id, rect);
  fill_rect(dl, rect.x0, rect.y0, rect.x1, rect.y1, c.panel);
  fill_border_solid(dl, rect, c.border, border);
  const float inner_x0 = rect.x0 + border;
  const float inner_x1 = rect.x1 - border;
  const float inner_y0 = rect.y0 + border;
  const float inner_y1 = rect.y1 - border;
  const Rect header_rect{inner_x0, inner_y0, inner_x1, inner_y0 + header_h};
  pmo::gui::name_rect((base + "/header").c_str(), header_rect);
  fill_rect(dl, header_rect.x0, header_rect.y0, header_rect.x1, header_rect.y1, c.module_header_bg);
  const std::vector<float> bounds = column_bounds(data, inner_x0, inner_x1);
  for (int col = 0; col < ncols; ++col) {
    const Rect hr{bounds[size_t(col)], header_rect.y0, bounds[size_t(col + 1)], header_rect.y1};
    pmo::gui::name_rect((base + "/header/" + std::to_string(col)).c_str(), hr);
    if (col > 0) fill_rect(dl, hr.x0, hr.y0, hr.x0 + border, hr.y1, c.border_subtle);
    const std::string text = upper(data.columns[size_t(col)].label);
    const ImVec2 ts = text_size(fonts.mono_bold, sz_micro, text);
    dl->PushClipRect(ImVec2(hr.x0 + 6.0f * s, hr.y0), ImVec2(hr.x1 - 6.0f * s, hr.y1), true);
    dl->AddText(fonts.mono_bold, sz_micro,
                ImVec2(hr.x0 + 8.0f * s, hr.y0 + (hr.h() - ts.y) * 0.5f), to_u32(c.module_header_text), text.c_str());
    dl->PopClipRect();
  }
  const float body_y0 = inner_y0 + header_h;
  const float body_y1 = inner_y1;
  const Rect body{inner_x0, body_y0, inner_x1, inner_y1};
  const float body_h = std::max(0.0f, body.h());
  const float total_h = float(nrows) * row_h;
  const float max_scroll = std::max(0.0f, total_h - body_h);
  const ImVec2 mouse = ImGui::GetIO().MousePos;
  if (mouse.x >= rect.x0 && mouse.x < rect.x1 && mouse.y >= rect.y0 && mouse.y < rect.y1 &&
      ImGui::GetIO().MouseWheel != 0.0f) {
    state.scroll_y -= ImGui::GetIO().MouseWheel * row_h;
  }
  state.scroll_y = std::max(0.0f, std::min(max_scroll, state.scroll_y));
  dl->PushClipRect(ImVec2(inner_x0, body.y0), ImVec2(inner_x1, body.y1), true);
  bool changed = false;
  int editing_row = state.edit_row;
  int editing_col = state.edit_col;
  for (int r = 0; r < nrows; ++r) {
    const float y0 = body_y0 + float(r) * row_h - state.scroll_y;
    const float y1 = y0 + row_h;
    if (y1 <= body_y0 || y0 >= body_y1) continue;
    const Rect row_rect{inner_x0, y0, inner_x1, y1};
    const bool fully_visible = y0 >= body_y0 - 0.001f && y1 <= body_y1 + 0.001f;
    if (fully_visible) pmo::gui::name_rect((base + "/row/" + std::to_string(r)).c_str(), row_rect);
    fill_rect(dl, row_rect.x0, row_rect.y1 - border, row_rect.x1, row_rect.y1, c.border_subtle);
    for (int col = 0; col < ncols; ++col) {
      const Rect cell{bounds[size_t(col)], y0, bounds[size_t(col + 1)], y1};
      if (fully_visible)
        pmo::gui::name_rect((base + "/cell/" + std::to_string(r) + "/" + std::to_string(col)).c_str(), cell);
      if (col > 0) fill_rect(dl, cell.x0, cell.y0, cell.x0 + border, cell.y1, c.border_subtle);
      const bool is_editing = (r == editing_row && col == editing_col && editing_row >= 0);
      const std::string text = cell_text(data, r, col);
      if (!is_editing) {
        const ImVec2 ts = text_size(fonts.mono, sz_label, text);
        dl->PushClipRect(ImVec2(cell.x0 + 4.0f * s, cell.y0), ImVec2(cell.x1 - 4.0f * s, cell.y1 - border), true);
        dl->AddText(fonts.mono, sz_label,
                    ImVec2(cell.x0 + 11.0f * s, cell.y0 + (cell.h() - border - ts.y) * 0.5f), to_u32(c.ink),
                    text.c_str());
        dl->PopClipRect();
      }
    }
  }
  dl->PopClipRect();

  for (int r = 0; r < nrows; ++r) {
    const float y0 = body_y0 + float(r) * row_h - state.scroll_y;
    const float y1 = y0 + row_h;
    if (y1 <= body_y0 || y0 >= body_y1) continue;
    if (!(y0 >= body_y0 - 0.001f && y1 <= body_y1 + 0.001f)) continue;
    for (int col = 0; col < ncols; ++col) {
      const Rect cell{bounds[size_t(col)], y0, bounds[size_t(col + 1)], y1};
      const bool is_editing = (r == state.edit_row && col == state.edit_col && state.edit_row >= 0);
      if (is_editing) {
        const Rect input{cell.x0 + 6.0f * s, cell.y0 + 4.0f * s, cell.x1 - 6.0f * s, cell.y1 - 4.0f * s};
        char buf[256] = {};
        const size_t ncopy = std::min<size_t>(state.buffer.size(), sizeof(buf) - 1);
        std::copy_n(state.buffer.data(), ncopy, buf);
        buf[ncopy] = '\0';
        ImGui::PushID(id);
        ImGui::PushID(r);
        ImGui::PushID(col);
        ImGui::PushFont(fonts.mono, sz_label);
        const float fr = ImGui::GetFontSize();
        const float pad_y = std::max(0.0f, (input.h() - fr) * 0.5f - border);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(5.0f * s, pad_y));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
        ImGui::PushStyleColor(ImGuiCol_FrameBg, to_vec4(c.panel));
        ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, to_vec4(c.surface_elevated));
        ImGui::PushStyleColor(ImGuiCol_FrameBgActive, to_vec4(c.surface_elevated));
        ImGui::PushStyleColor(ImGuiCol_Text, to_vec4(state.invalid ? c.status_error : c.ink));
        ImGui::PushStyleColor(ImGuiCol_TextSelectedBg, to_vec4(c.accent));
        ImGui::SetCursorScreenPos(ImVec2(input.x0, input.y0));
        if (state.request_focus) {
          ImGui::SetKeyboardFocusHere();
          state.request_focus = false;
        }
        ImGui::SetNextItemWidth(input.w());
        const bool enter =
            ImGui::InputText("##input", buf, sizeof buf, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
        state.buffer = buf;
        const bool active = ImGui::IsItemActive();
        const bool hovered = ImGui::IsItemHovered();
        const bool deactivated = ImGui::IsItemDeactivated();
        (void)active;
        (void)hovered;
        ImGui::PopStyleColor(5);
        ImGui::PopStyleVar(2);
        ImGui::PopFont();
        pmo::gui::name_rect((base + "/cell/" + std::to_string(r) + "/" + std::to_string(col) + "/input").c_str(),
                            input);
        const Color bd = state.invalid ? c.status_error : c.accent;
        fill_border_solid(dl, input, bd, border);
        if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
          state.edit_row = -1;
          state.edit_col = -1;
          state.invalid = false;
          state.buffer.clear();
          state.request_focus = false;
          ImGui::PopID();
          ImGui::PopID();
          ImGui::PopID();
          return changed;
        }
        if (enter || deactivated) {
          std::string input_text = state.buffer;
          std::string normalized;
          bool ok = true;
          if (callback.apply) {
            ok = callback.apply(r, col, input_text, normalized);
          } else {
            normalized = input_text;
          }
          if (ok) {
            if (r < int(data.rows.size())) {
              if (col >= int(data.rows[size_t(r)].size())) data.rows[size_t(r)].resize(size_t(col + 1));
              data.rows[size_t(r)][size_t(col)] = normalized;
            }
            changed = true;
            state.edit_row = -1;
            state.edit_col = -1;
            state.invalid = false;
            state.buffer.clear();
            state.request_focus = false;
          } else if (enter) {
            state.invalid = true;
          } else {
            state.edit_row = -1;
            state.edit_col = -1;
            state.invalid = false;
            state.buffer.clear();
            state.request_focus = false;
          }
        }
        ImGui::PopID();
        ImGui::PopID();
        ImGui::PopID();
        if (state.edit_row >= 0) {
          draw_focus_ring(dl, cell, theme);
        }
        if (state.edit_row < 0) {
          editing_row = -1;
          editing_col = -1;
        }
        continue;
      }
      bool pressed = false;
      bool focused = false;
      ImGui::PushID(id);
      ImGui::PushID(r);
      ImGui::PushID(col);
      ImGui::SetCursorScreenPos(ImVec2(cell.x0, cell.y0));
      pressed = ImGui::InvisibleButton("cell", ImVec2(cell.w(), cell.h()), ImGuiButtonFlags_EnableNav);
      focused = ImGui::IsItemFocused();
      ImGui::PopID();
      ImGui::PopID();
      ImGui::PopID();
      if (focused) {
        state.focus_row = r;
        state.focus_col = col;
        draw_focus_ring(dl, cell, theme);
      }
      if (pressed && !read_only && cell_editable(data, r, col)) {
        state.edit_row = r;
        state.edit_col = col;
        state.buffer = cell_text(data, r, col);
        state.invalid = false;
        state.request_focus = true;
        state.focus_row = r;
        state.focus_col = col;
        editing_row = r;
        editing_col = col;
      }
    }
  }
  if (editing_row >= 0 && state.edit_row < 0) state.invalid = false;
  return changed;
}

}
