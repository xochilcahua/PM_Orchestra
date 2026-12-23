// SPDX-License-Identifier: GPL-3.0-or-later
#include <settings/patch_settings.h>

#include <tad/icons.h>
#include <tad/tokens.h>

#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <string>
#include <system_error>
#include <vector>

namespace pmo::ui {

namespace {

void enable_nav() {
  ImGuiIO& io = ImGui::GetIO();
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
}

float line_h(float size, float mult = 1.35f) { return size * mult; }

ImVec2 text_size(ImFont* font, float size, std::string_view text) {
  if (text.empty()) return ImVec2(0.0f, size);
  return font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.data(), text.data() + text.size());
}

float text_w(ImFont* font, float size, std::string_view text) { return text_size(font, size, text).x; }

std::string upper(std::string_view s) {
  std::string out(s);
  for (char& c : out)
    if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
  return out;
}

std::string trim(std::string_view s) {
  size_t a = 0, b = s.size();
  while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
  while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
  return std::string(s.substr(a, b - a));
}

std::vector<std::string> wrap_lines(ImFont* font, float size, std::string_view text, float max_w) {
  std::vector<std::string> lines;
  size_t i = 0;
  std::string line;
  while (i < text.size()) {
    while (i < text.size() && text[i] == ' ') ++i;
    if (i >= text.size()) break;
    size_t j = i;
    while (j < text.size() && text[j] != ' ') ++j;
    const std::string word(text.substr(i, j - i));
    const std::string candidate = line.empty() ? word : line + " " + word;
    if (!line.empty() && text_w(font, size, candidate) > max_w) {
      lines.push_back(line);
      line = word;
    } else {
      line = candidate;
    }
    i = j;
  }
  if (!line.empty()) lines.push_back(line);
  if (lines.empty()) lines.push_back("");
  return lines;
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

void draw_shadow(ImDrawList* dl, const Rect& r, const Theme& theme) {
  const float s = theme.scale();
  const float dx = float(kTokens.shadow.element_flat.dx) * s;
  const float dy = float(kTokens.shadow.element_flat.dy) * s;
  fill_rect(dl, r.x0 + dx, r.y0 + dy, r.x1 + dx, r.y1 + dy, theme.colors().color.shadow_offset);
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

void draw_icon(ImDrawList* dl, const char* name, float x, float y, float size, Color c) {
  const float density = ImGui::GetIO().DisplayFramebufferScale.x >= 1.5f ? 2.0f : 1.0f;
  IconAtlas::instance().draw(dl, IconCategory::Ui, name, ImVec2(x, y), size, to_u32(c), density);
}

float label_column(const Theme& theme) { return 84.0f * theme.scale(); }
float label_gap(const Theme& theme) { return 8.0f * theme.scale(); }
float control_h(const Theme& theme) { return 24.0f * theme.scale(); }

float draw_heading(ImDrawList* dl, const std::string& prefix, const char* key, std::string_view title, float x0,
                   float y, float width, const Theme& theme, const FontSet& fonts) {
  const ColorTokens& c = theme.colors().color;
  const float s = theme.scale();
  const float border = kTokens.stroke.border * s;
  const float sz = theme.font_size(FontSize::Label);
  const float text_h = line_h(sz);
  const float total = text_h + 4.0f * s + border;
  const std::string text = upper(title);
  const ImVec2 ts = text_size(fonts.ui_bold, sz, text);
  dl->AddText(fonts.ui_bold, sz, ImVec2(x0, y + (text_h - ts.y) * 0.5f), to_u32(c.ink), text.c_str());
  fill_rect(dl, x0, y + text_h + 4.0f * s, x0 + width, y + total, c.border);
  pmo::gui::name_rect((prefix + "/heading/" + key).c_str(), {x0, y, x0 + width, y + total});
  return total;
}

void draw_row_label(ImDrawList* dl, const std::string& prefix, const char* key, std::string_view label, float x0,
                    float row_y, float row_h, const Theme& theme, const FontSet& fonts) {
  const ColorTokens& c = theme.colors().color;
  const float sz = theme.font_size(FontSize::Micro);
  const std::string text = upper(label);
  const ImVec2 ts = text_size(fonts.mono_bold, sz, text);
  const float tx = x0 + label_column(theme) - ts.x;
  const float ty = row_y + (row_h - ts.y) * 0.5f;
  dl->AddText(fonts.mono_bold, sz, ImVec2(tx, ty), to_u32(c.ink_muted), text.c_str());
  pmo::gui::name_rect((prefix + "/label/" + key).c_str(), {tx, ty, tx + ts.x, ty + ts.y});
}

float draw_note_box(ImDrawList* dl, const std::string& id, std::string_view text, float x0, float y, float width,
                    bool warning, const Theme& theme, const FontSet& fonts) {
  const ColorTokens& c = theme.colors().color;
  const float s = theme.scale();
  const float border = kTokens.stroke.border * s;
  const float pad_x = 8.0f * s;
  const float pad_y = 6.0f * s;
  const float icon_sz = 13.0f * s;
  const float gap = 6.0f * s;
  const float sz = theme.font_size(FontSize::Micro);
  const float lh = line_h(sz, 1.4f);
  const float text_max = std::max(1.0f, width - 2.0f * pad_x - 2.0f * border - icon_sz - gap);
  const std::vector<std::string> lines = wrap_lines(fonts.mono, sz, text, text_max);
  const float text_h = float(lines.size()) * lh;
  const float height = std::max(icon_sz, text_h) + 2.0f * pad_y + 2.0f * border;
  const Rect box{x0, y, x0 + width, y + height};
  pmo::gui::name_rect(id.c_str(), box);
  const Color fg = warning ? c.status_warning : c.ink_muted;
  const Color bd = warning ? c.status_warning : c.border_subtle;
  fill_rect(dl, box.x0, box.y0, box.x1, box.y1, c.bg);
  fill_border(dl, box, bd, border);
  const Rect icon{box.x0 + border + pad_x, box.y0 + border + pad_y, box.x0 + border + pad_x + icon_sz,
                  box.y0 + border + pad_y + icon_sz};
  pmo::gui::name_rect((id + "/icon").c_str(), icon);
  draw_icon(dl, warning ? "warning" : "info", icon.x0, box.y0 + border + pad_y, icon_sz, fg);
  float ty = box.y0 + border + pad_y;
  const Rect text_rect{icon.x1 + gap, ty, box.x1 - border - pad_x, ty + text_h};
  pmo::gui::name_rect((id + "/text").c_str(), text_rect);
  dl->PushClipRect(ImVec2(text_rect.x0, box.y0 + border), ImVec2(text_rect.x1, box.y1 - border), true);
  for (const auto& line : lines) {
    dl->AddText(fonts.mono, sz, ImVec2(text_rect.x0, ty), to_u32(fg), line.c_str());
    ty += lh;
  }
  dl->PopClipRect();
  return height;
}

bool parse_u64(std::string_view raw, uint64_t& out) {
  const std::string s = trim(raw);
  if (s.empty()) return false;
  uint64_t v = 0;
  const char* first = s.data();
  const char* last = s.data() + s.size();
  const auto res = std::from_chars(first, last, v, 10);
  if (res.ec != std::errc{} || res.ptr != last) return false;
  out = v;
  return true;
}

struct SeedDrawResult {
  bool changed = false;
  bool before = false;
  bool after = false;
  uint64_t value = 0;
};

SeedDrawResult draw_seed_stepper(const std::string& base, const Rect& rect, uint64_t& value,
                                 PatchSettingsPanelState::SeedState& state, const Theme& theme, const FontSet& fonts) {
  enable_nav();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ColorTokens& c = theme.colors().color;
  const float s = theme.scale();
  const float border = kTokens.stroke.border * s;
  const float btn_w = 24.0f * s;
  const Rect minus_rect{rect.x0, rect.y0, rect.x0 + btn_w, rect.y1};
  const Rect plus_rect{rect.x1 - btn_w, rect.y0, rect.x1, rect.y1};
  const Rect val_rect{minus_rect.x1, rect.y0, plus_rect.x0, rect.y1};
  pmo::gui::name_rect(base.c_str(), rect);
  pmo::gui::name_rect((base + "/minus").c_str(), minus_rect);
  pmo::gui::name_rect((base + "/val").c_str(), val_rect);
  pmo::gui::name_rect((base + "/plus").c_str(), plus_rect);

  SeedDrawResult out;
  out.value = value;
  const bool editing_now = state.editing;

  draw_shadow(dl, rect, theme);
  fill_rect(dl, rect.x0, rect.y0, rect.x1, rect.y1, c.panel);
  fill_rect(dl, minus_rect.x0, minus_rect.y0, minus_rect.x1, minus_rect.y1, c.button_secondary_bg);
  fill_rect(dl, plus_rect.x0, plus_rect.y0, plus_rect.x1, plus_rect.y1, c.button_secondary_bg);
  fill_border(dl, rect, c.border, border);
  const float arm = 4.0f * s;
  const float line_t = std::max(1.0f, 1.5f * s);
  fill_rect(dl, minus_rect.cx() - arm, minus_rect.cy() - line_t * 0.5f, minus_rect.cx() + arm,
            minus_rect.cy() + line_t * 0.5f, c.ink);
  fill_rect(dl, plus_rect.cx() - arm, plus_rect.cy() - line_t * 0.5f, plus_rect.cx() + arm,
            plus_rect.cy() + line_t * 0.5f, c.ink);
  fill_rect(dl, plus_rect.cx() - line_t * 0.5f, plus_rect.cy() - arm, plus_rect.cx() + line_t * 0.5f,
            plus_rect.cy() + arm, c.ink);

  if (!editing_now) {
    const std::string text = std::to_string(value);
    const float sz = theme.font_size(FontSize::Label);
    const ImVec2 ts = text_size(fonts.mono_bold, sz, text);
    dl->PushClipRect(ImVec2(val_rect.x0 + 2.0f * s, val_rect.y0), ImVec2(val_rect.x1 - 2.0f * s, val_rect.y1), true);
    dl->AddText(fonts.mono_bold, sz,
                ImVec2(val_rect.x0 + std::max(2.0f * s, (val_rect.w() - ts.x) * 0.5f),
                       val_rect.y0 + (val_rect.h() - ts.y) * 0.5f),
                to_u32(c.ink), text.c_str());
    dl->PopClipRect();
    if (state.invalid) fill_border(dl, val_rect, c.status_error, border);
  }

  bool minus_pressed = false, val_pressed = false, plus_pressed = false;
  bool minus_focused = false, val_focused = false, plus_focused = false;
  bool input_return = false, input_deactivated = false;
  ImGui::PushID(base.c_str());
  ImGui::SetCursorScreenPos(ImVec2(minus_rect.x0, minus_rect.y0));
  minus_pressed = ImGui::InvisibleButton("minus", ImVec2(minus_rect.w(), minus_rect.h()), ImGuiButtonFlags_EnableNav);
  minus_focused = ImGui::IsItemFocused();
  if (editing_now) {
    char buf[64] = {};
    const size_t n = std::min<size_t>(state.buffer.size(), sizeof(buf) - 1);
    std::copy_n(state.buffer.data(), n, buf);
    buf[n] = '\0';
    ImGui::PushFont(fonts.mono_bold, theme.font_size(FontSize::Label));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(2.0f * s, 1.0f * s));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, border);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, to_vec4(c.panel));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, to_vec4(c.panel));
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, to_vec4(c.panel));
    ImGui::PushStyleColor(ImGuiCol_Border, to_vec4(state.invalid ? c.status_error : c.accent));
    ImGui::PushStyleColor(ImGuiCol_Text, to_vec4(state.invalid ? c.status_error : c.ink));
    ImGui::PushStyleColor(ImGuiCol_TextSelectedBg, to_vec4(c.accent));
    ImGui::SetCursorScreenPos(ImVec2(val_rect.x0, val_rect.y0));
    if (state.request_focus) {
      ImGui::SetKeyboardFocusHere();
      state.request_focus = false;
    }
    ImGui::SetNextItemWidth(val_rect.w());
    input_return = ImGui::InputText("##seed_input", buf, sizeof buf,
                                    ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
    state.buffer = buf;
    val_focused = ImGui::IsItemFocused();
    input_deactivated = ImGui::IsItemDeactivated();
    ImGui::PopStyleColor(6);
    ImGui::PopStyleVar(2);
    ImGui::PopFont();
    pmo::gui::name_rect((base + "/input").c_str(), val_rect);
  } else {
    ImGui::SetCursorScreenPos(ImVec2(val_rect.x0, val_rect.y0));
    val_pressed = ImGui::InvisibleButton("val", ImVec2(val_rect.w(), val_rect.h()), ImGuiButtonFlags_EnableNav);
    val_focused = ImGui::IsItemFocused();
  }
  ImGui::SetCursorScreenPos(ImVec2(plus_rect.x0, plus_rect.y0));
  plus_pressed = ImGui::InvisibleButton("plus", ImVec2(plus_rect.w(), plus_rect.h()), ImGuiButtonFlags_EnableNav);
  plus_focused = ImGui::IsItemFocused();
  ImGui::PopID();
  if (minus_focused) draw_focus_ring(dl, minus_rect, theme);
  if (val_focused && !editing_now) draw_focus_ring(dl, val_rect, theme);
  if (plus_focused) draw_focus_ring(dl, plus_rect, theme);

  if (editing_now) {
    if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
      state.editing = false;
      state.invalid = false;
      state.buffer.clear();
      state.request_focus = false;
      return out;
    }
    if (input_return || input_deactivated) {
      uint64_t parsed = 0;
      const bool valid = parse_u64(state.buffer, parsed);
      state.editing = false;
      state.buffer.clear();
      state.request_focus = false;
      if (valid) {
        state.invalid = false;
        if (parsed != value) {
          out.before = true;
          value = parsed;
          out.value = parsed;
          out.after = true;
          out.changed = true;
        }
      } else {
        state.invalid = true;
      }
      return out;
    }
    return out;
  }
  if (val_pressed) {
    state.editing = true;
    state.invalid = false;
    state.buffer = std::to_string(value);
    state.request_focus = true;
  }
  if (minus_pressed && value > 0) {
    out.before = true;
    --value;
    out.value = value;
    out.after = true;
    out.changed = true;
    state.invalid = false;
  }
  if (plus_pressed && value < std::numeric_limits<uint64_t>::max()) {
    out.before = true;
    ++value;
    out.value = value;
    out.after = true;
    out.changed = true;
    state.invalid = false;
  }
  return out;
}

}

PatchSettingsPanelResult draw_patch_settings(const char* id, const Rect& rect, const Rect& viewport,
                                             PatchSettings& settings, PatchSettingsPanelState& state,
                                             const Theme& theme, const FontSet& fonts,
                                             const PatchSettingsCallbacks& callbacks) {
  enable_nav();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float s = theme.scale();
  const float group_gap = 8.0f * s;
  const float section_gap = 12.0f * s;
  const float x0 = rect.x0;
  const float width = rect.w();
  const std::string prefix(id);
  const float ctrl_x = x0 + label_column(theme) + label_gap(theme);
  const float ctrl_w = x0 + width - ctrl_x;
  const float rh = control_h(theme);
  const float label_h = line_h(theme.font_size(FontSize::Micro));
  const float checkbox_h = std::max(13.0f * s, label_h);
  const float slider_h = 36.0f * s;
  float y = rect.y0;
  bool changed = false;

  auto before = [&] {
    if (callbacks.on_before_change) callbacks.on_before_change();
  };
  auto after = [&] {
    changed = true;
    if (callbacks.on_change) callbacks.on_change();
  };

  const float heading_h = draw_heading(dl, prefix, "voices", "VOICES & PLAYBACK", x0, y, width, theme, fonts);
  y += heading_h + group_gap;

  {
    const Rect row{x0, y, x0 + width, y + rh};
    pmo::gui::name_rect((prefix + "/row/polyphony").c_str(), row);
    draw_row_label(dl, prefix, "polyphony", "POLYPHONY:", x0, y, rh, theme, fonts);
    int poly = settings.polyphony;
    const Rect ctrl{ctrl_x, y, ctrl_x + ctrl_w, y + rh};
    if (draw_stepper((prefix + "/polyphony").c_str(), ctrl, &poly, 1, kMaxPolyphony, state.polyphony, theme, fonts)) {
      before();
      settings.polyphony = poly;
      state.restart_warning = true;
      after();
    }
    y += rh + group_gap;
  }
  {
    const Rect row{x0, y, x0 + width, y + rh};
    pmo::gui::name_rect((prefix + "/row/mono").c_str(), row);
    draw_row_label(dl, prefix, "mono", "MONO:", x0, y, rh, theme, fonts);
    int mono_idx = settings.mono ? 1 : 0;
    const std::vector<std::string> opts{"POLY", "MONO"};
    const Rect ctrl{ctrl_x, y, ctrl_x + ctrl_w, y + rh};
    if (draw_switcher((prefix + "/mono").c_str(), ctrl, opts, &mono_idx, theme, fonts, true)) {
      before();
      settings.mono = mono_idx == 1;
      after();
    }
    y += rh + group_gap;
  }
  {
    const Rect row{x0, y, x0 + width, y + checkbox_h};
    pmo::gui::name_rect((prefix + "/row/legato").c_str(), row);
    draw_row_label(dl, prefix, "legato", "LEGATO:", x0, y, checkbox_h, theme, fonts);
    bool legato = settings.legato;
    const Rect ctrl{ctrl_x, y, ctrl_x + ctrl_w, y + checkbox_h};
    if (draw_checkbox((prefix + "/legato").c_str(), ctrl, "LEGATO (MONO ONLY)", &legato, theme, fonts,
                      !settings.mono)) {
      before();
      settings.legato = legato;
      after();
    }
    y += checkbox_h + group_gap;
  }
  {
    const Rect row{x0, y, x0 + width, y + rh};
    pmo::gui::name_rect((prefix + "/row/priority").c_str(), row);
    draw_row_label(dl, prefix, "priority", "PRIORITY:", x0, y, rh, theme, fonts);
    int priority = int(settings.note_priority);
    const std::vector<std::string> opts{"LAST", "LOW", "HIGH"};
    const Rect ctrl{ctrl_x, y, ctrl_x + ctrl_w, y + rh};
    if (draw_switcher((prefix + "/priority").c_str(), ctrl, opts, &priority, theme, fonts, true, !settings.mono)) {
      before();
      settings.note_priority = static_cast<NotePriority>(priority);
      after();
    }
    y += rh + group_gap;
  }
  {
    const Rect row{x0, y, x0 + width, y + slider_h};
    pmo::gui::name_rect((prefix + "/row/glide").c_str(), row);
    ValueSpec spec;
    spec.min = 0.0;
    spec.max = 30.0;
    spec.default_value = 0.0;
    spec.unit = "Seconds";
    spec.display_unit = "s / ms";
    spec.type = "float";
    spec.taper = Taper::Fine;
    ValueWidgetOptions opts;
    opts.label = "GLIDE TIME";
    opts.name = prefix + "/glide";
    opts.width = width / s;
    opts.step = 0.005f;
    opts.ticks = 11;
    opts.on_before_change = callbacks.on_before_change;
    opts.on_change = [&](double v) {
      settings.glide_time = v;
      after();
    };
    opts.on_commit = [&](double) {
      if (callbacks.on_commit) callbacks.on_commit();
    };
    double value = settings.glide_time;
    ImGui::SetCursorScreenPos(ImVec2(x0, y));
    const ValueUi vui{theme, fonts};
    draw_tick_slider(vui, (prefix + "/glide").c_str(), spec, value, opts, state.glide);
    if (value != settings.glide_time) settings.glide_time = value;
    y += slider_h + section_gap;
  }

  const float engine_h = draw_heading(dl, prefix, "engine", "ENGINE & SAFETY", x0, y, width, theme, fonts);
  y += engine_h + group_gap;
  {
    const Rect row{x0, y, x0 + width, y + rh};
    pmo::gui::name_rect((prefix + "/row/rate").c_str(), row);
    draw_row_label(dl, prefix, "rate", "SAMPLE RATE:", x0, y, rh, theme, fonts);
    int rate = int(settings.rate_class);
    const std::vector<std::string> opts{"ECO", "NORMAL", "HIGH"};
    const Rect ctrl{ctrl_x, y, ctrl_x + ctrl_w, y + rh};
    if (draw_switcher((prefix + "/rate").c_str(), ctrl, opts, &rate, theme, fonts, true)) {
      before();
      settings.rate_class = static_cast<RateClass>(rate);
      state.restart_warning = true;
      after();
    }
    y += rh + group_gap;
  }
  {
    const Rect row{x0, y, x0 + width, y + rh};
    pmo::gui::name_rect((prefix + "/row/block").c_str(), row);
    draw_row_label(dl, prefix, "block", "BLOCK SIZE:", x0, y, rh, theme, fonts);
    static constexpr int sizes[] = {1, 2, 4, 8, 16, 32, 64};
    const std::vector<std::string> opts{"1 SAMPLES", "2 SAMPLES", "4 SAMPLES", "8 SAMPLES",
                                        "16 SAMPLES", "32 SAMPLES", "64 SAMPLES"};
    int block_idx = 4;
    for (int i = 0; i < 7; ++i)
      if (sizes[i] == settings.block_size) block_idx = i;
    const Rect ctrl{ctrl_x, y, ctrl_x + ctrl_w, y + rh};
    if (draw_dropdown((prefix + "/block").c_str(), ctrl, opts, &block_idx, state.block_size, theme, fonts, viewport)) {
      if (block_idx >= 0 && block_idx < 7 && sizes[block_idx] != settings.block_size) {
        before();
        settings.block_size = sizes[block_idx];
        state.restart_warning = true;
        after();
      }
    }
    y += rh + group_gap;
  }
  {
    const Rect row{x0, y, x0 + width, y + rh};
    pmo::gui::name_rect((prefix + "/row/seed").c_str(), row);
    draw_row_label(dl, prefix, "seed", "SEED:", x0, y, rh, theme, fonts);
    const Rect ctrl{ctrl_x, y, ctrl_x + ctrl_w, y + rh};
    uint64_t seed = settings.seed;
    const SeedDrawResult res = draw_seed_stepper(prefix + "/seed", ctrl, seed, state.seed, theme, fonts);
    if (res.changed) {
      if (res.before) before();
      settings.seed = res.value;
      if (res.after) after();
    }
    y += rh + group_gap;
  }
  {
    const Rect row{x0, y, x0 + width, y + checkbox_h};
    pmo::gui::name_rect((prefix + "/row/limiter").c_str(), row);
    draw_row_label(dl, prefix, "limiter", "SAFETY:", x0, y, checkbox_h, theme, fonts);
    bool limiter = settings.safety_limiter;
    const Rect ctrl{ctrl_x, y, ctrl_x + ctrl_w, y + checkbox_h};
    if (draw_checkbox((prefix + "/limiter").c_str(), ctrl, "SAFETY LIMITER", &limiter, theme, fonts)) {
      before();
      settings.safety_limiter = limiter;
      after();
    }
    y += checkbox_h + group_gap;
  }
  y += draw_note_box(dl, prefix + "/warning",
                     "Changing Polyphony, Block Size, or Internal Sample Rate briefly restarts audio playback.", x0, y,
                     width, state.restart_warning, theme, fonts);

  pmo::gui::name_rect(id, {x0, rect.y0, x0 + width, y});
  PatchSettingsPanelResult out;
  out.changed = changed;
  out.height = y - rect.y0;
  return out;
}

}
