// SPDX-License-Identifier: GPL-3.0-or-later
#include <library/preset_bay.h>

#include <inspector/inspector.h>
#include <library/preset_spacing.h>
#include <tad/shadow.h>
#include <patchbay/canvas.h>
#include <tad/focus.h>
#include <tad/icons.h>
#include <tad/popup_layer.h>
#include <tad/text_field.h>
#include <tad/tokens.h>

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace pmo::ui {

using gui::Rect;

namespace {

constexpr float kFieldHeight = 30.0f;
constexpr float kCardHeight = 36.0f;
constexpr float kScrollbarMargin = 40.0f;
constexpr float kNarrowestCard = 124.0f;
constexpr float kSearchWidth = 230.0f;
constexpr float kPopoverWidth = 264.0f;
constexpr float kFilterRow = 23.0f;

void draw_box(ImDrawList* dl, const Rect& r, Color fill, Color border, const Theme& theme, const FlatShadow& shadow) {
  const float s = theme.scale();
  draw_shadow(dl, r, shadow, theme);
  inspector_fill_rect(dl, r.x0, r.y0, r.x1, r.y1, fill);
  inspector_outline(dl, r, border, kTokens.stroke.border * s);
}

std::string preset_tooltip(const Preset& preset) {
  if (preset.broken()) return preset.path.filename().string() + "\nThis file cannot be opened. See INFO.";
  std::string text = preset.name + (preset.factory() ? " [FACTORY]" : "") + "\n" + std::to_string(preset.modules) +
                     " Modules";
  if (!preset.author.empty()) text += " \xC2\xB7 By " + preset.author;
  return text + " \xC2\xB7 Click to load";
}

std::vector<std::string> words_of(std::string_view search) {
  const std::string wanted = inspector_upper(search);
  std::vector<std::string> words;
  for (size_t at = 0; (at = wanted.find_first_not_of(' ', at)) != std::string::npos;) {
    const size_t end = std::min(wanted.find(' ', at), wanted.size());
    words.push_back(wanted.substr(at, end - at));
    at = end;
  }
  return words;
}

bool preset_matches(const Preset& preset, const std::vector<std::string>& words, const PresetFilter& filter) {
  if (!filter.categories.empty() && !filter.categories.contains(preset.category)) return false;
  if (!filter.tags.empty() &&
      std::ranges::none_of(preset.tags, [&](const std::string& tag) { return filter.tags.contains(tag); }))
    return false;
  return std::ranges::all_of(
      words, [&](const std::string& word) { return preset.search_text.find(word) != std::string::npos; });
}

}

PresetBay::PresetBay(PatchEditor& editor, chrome::App& app, const Theme& theme, const FontSet& fonts)
    : ed_(editor), app_(app), theme_(theme), fonts_(fonts), library_(editor.registry()) {}

void PresetBay::close_popups() {
  filter_open_ = false;
  category_.open = false;
}

void PresetBay::left() {
  shown_ = false;
  close_popups();
}

std::string PresetBay::open_preset() const {
  if (!app_.factory_preset().empty()) return app_.factory_preset();
  if (app_.current_file().empty()) return {};
  const std::u8string name = app_.current_file().lexically_relative(scanned_folder_).u8string();
  return "file/" + std::string(name.begin(), name.end());
}

void PresetBay::follow_open_patch() {
  const std::string open = std::to_string(app_.load_generation()) + open_preset();
  if (open == followed_) return;
  followed_ = open;
  selected_ = open_preset();
}

void PresetBay::show(const Preset& preset) {
  selected_ = preset.id;
  if (show_info_) show_info_();
  if (preset.broken() || (preset.id == open_preset() && !app_.unsaved())) return;
  if (preset.factory())
    app_.request_load_factory(preset.id, preset.name, preset.factory_text);
  else
    app_.request_load(preset.path);
}

const PresetBay::Matches& PresetBay::matching(Matches& kept, const PresetFilter& filter) const {
  if (kept.revision == library_.revision() && kept.search == search_ && kept.filter == filter) return kept;
  kept = {library_.revision(), search_, filter, {}, {}};
  const std::vector<std::string> words = words_of(search_);
  for (const Preset& preset : library_.factory())
    if (preset_matches(preset, words, filter)) kept.factory.push_back(&preset);
  for (const Preset& preset : library_.files())
    if (preset_matches(preset, words, filter)) kept.files.push_back(&preset);
  return kept;
}

const std::map<std::string, int>& PresetBay::counted() {
  if (counts_.revision == library_.revision() && counts_.mode == filter_mode_) return counts_.names;
  counts_ = {library_.revision(), filter_mode_, {}};
  for (const std::vector<Preset>* list : {&library_.factory(), &library_.files()})
    for (const Preset& preset : *list) {
      if (filter_mode_ == 0) ++counts_.names[preset.category];
      else
        for (const std::string& tag : preset.tags) ++counts_.names[tag];
    }
  return counts_.names;
}

std::vector<std::string> PresetBay::categories() const {
  std::set<std::string> names{kNoCategory};
  for (const std::vector<Preset>* list : {&library_.factory(), &library_.files()})
    for (const Preset& preset : *list) names.insert(preset.category);
  return {names.begin(), names.end()};
}

void PresetBay::rescan_when_needed() {
  const std::filesystem::path folder = folder_ ? folder_() : std::filesystem::path();
  const bool lost = ImGui::GetIO().AppFocusLost;
  const bool came_back = focus_lost_ && !lost;
  focus_lost_ = lost;
  if (shown_ && !came_back && folder == scanned_folder_ && app_.file_changes() == seen_file_changes_) return;
  shown_ = true;
  scanned_folder_ = folder;
  seen_file_changes_ = app_.file_changes();
  library_.scan(folder);
}

void PresetBay::draw(const Rect& stage) {
  rescan_when_needed();
  follow_open_patch();
  const float s = theme_.scale();
  const PresetSpacing gaps = preset_spacing(theme_);
  const float gap = gaps.toolbar;
  const ColorTokens& c = theme_.colors().color;
  ImDrawList* dl = ImGui::GetWindowDrawList();
  inspector_fill_rect(dl, stage.x0, stage.y0, stage.x1, stage.y1, c.bg);
  pmo::gui::name_rect("preset", stage);
  const Rect area{stage.x0 + gaps.bay_side, stage.y0 + gaps.bay_top, stage.x1 - kScrollbarMargin * s, stage.y1};
  const float files_w = chrome::file_controls_min_width(theme_, fonts_);
  const float files_h = chrome::file_controls_height(theme_, fonts_, area.w());
  const float filter_w = 44.0f * s;
  const bool wrapped = area.w() < 140.0f * s + filter_w + files_w + 2.0f * gap;
  const float row_h = kFieldHeight * s;
  const bool stacked = area.w() < 60.0f * s + filter_w + gap;
  const float search_room = stacked   ? area.w()
                            : wrapped ? area.w() - filter_w - gap
                                      : area.w() - filter_w - files_w - 2.0f * gap;
  const Rect search{area.x0, area.y0, area.x0 + std::min(kSearchWidth * s, search_room), area.y0 + row_h};
  const Rect filter = stacked ? Rect{area.x0, search.y1 + gap, area.x0 + filter_w, search.y1 + gap + row_h}
                              : Rect{search.x1 + gap, area.y0, search.x1 + gap + filter_w, area.y0 + row_h};
  Rect files{filter.x1 + gap, area.y0, area.x1, area.y0 + row_h};
  if (wrapped) files = {area.x0, filter.y1 + gap, area.x1, filter.y1 + gap + files_h};

  const bool behind_filter = blocked_ || filter_open_;
  ImGui::BeginDisabled(behind_filter);
  ImGui::PushStyleVar(ImGuiStyleVar_DisabledAlpha, 1.0f);
  draw_text_field("preset/search", search, search_, "SEARCH...", theme_, fonts_);
  ImGui::PopStyleVar();
  ImGui::EndDisabled();

  ImGui::BeginDisabled(blocked_);
  ImGui::PushStyleVar(ImGuiStyleVar_DisabledAlpha, 1.0f);
  if (draw_button("preset/filter", filter, "", applied_.empty() ? ButtonVariant::Secondary : ButtonVariant::Accent,
                  theme_, fonts_, IconCategory::Ui, "filter")) {
    filter_open_ = !filter_open_;
    wanted_ = applied_;
    filter_scroll_ = 0.0f;
    filter_opening_.arm();
  }
  ImGui::PopStyleVar();
  ImGui::EndDisabled();

  ImGui::BeginDisabled(blocked_ || filter_open_);
  ImGui::PushStyleVar(ImGuiStyleVar_DisabledAlpha, 1.0f);
  app_.draw_file_controls(files, theme_, fonts_);
  hovered_text_.clear();
  draw_grid({stage.x0, files.y1 + gap, stage.x1, stage.y1});
  ImGui::PopStyleVar();
  ImGui::EndDisabled();

  const ImVec2 display = ImGui::GetIO().DisplaySize;
  const Rect viewport{0.0f, 0.0f, display.x, display.y};
  if (hovered_text_.empty() || blocked_ || filter_open_)
    hide_tooltip(card_tooltip_);
  else
    draw_tooltip("preset/card_tooltip", card_tooltip_, hovered_card_, hovered_text_, theme_, fonts_, viewport);
  if (filter_open_ || blocked_)
    hide_tooltip(filter_tooltip_);
  else
    draw_tooltip("preset/filter_tooltip", filter_tooltip_, filter, "Filter presets by Category or Tag", theme_, fonts_,
                 viewport);
  if (filter_open_) draw_filter(filter);
}

void PresetBay::draw_heading(const char* name, const std::string& text, float width, float& y) {
  const ImVec2 origin = ImGui::GetCursorScreenPos();
  const float h = inspector_heading_height(theme_);
  inspector_draw_heading(name, {origin.x, y, origin.x + width, y + h}, text, "", theme_, fonts_);
  y += h + preset_spacing(theme_).card_y;
}

void PresetBay::draw_line(const char* name, std::string_view text, float width, float& y) {
  const ImVec2 origin = ImGui::GetCursorScreenPos();
  const float h = inspector_note_height(theme_, fonts_, text, width);
  inspector_draw_note(name, {origin.x, y, origin.x + width, y + h}, text, theme_, fonts_);
  y += h + preset_spacing(theme_).card_y;
}

void PresetBay::draw_card(const Preset& preset, const Rect& card) {
  const ColorTokens& c = theme_.colors().color;
  const float s = theme_.scale();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  ImGui::PushID(preset.id.c_str());
  ImGui::SetCursorScreenPos(ImVec2(card.x0, card.y0));
  const bool pressed = ImGui::InvisibleButton("##card", ImVec2(card.w(), card.h()), ImGuiButtonFlags_EnableNav);
  const bool visible = ImGui::IsItemVisible();
  const bool hovered = ImGui::IsItemHovered();
  const bool focused = keyboard_focused();
  const bool entered = ImGui::IsItemFocused() &&
                       (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false));
  const bool reached = GImGui->NavJustMovedToId == ImGui::GetItemID() && !GImGui->NavJustMovedToIsTabbing;
  ImGui::PopID();
  if (!blocked_ && !filter_open_ && (pressed || entered || reached)) show(preset);
  if (!visible) return;

  const bool chosen = selected_ == preset.id;
  pmo::gui::name_rect(("preset/card/" + preset.id).c_str(), card);
  draw_box(dl, card, hovered ? c.surface_elevated : c.panel, c.border, theme_, kTokens.shadow.element_flat);
  if (chosen) draw_selection_brackets(theme_, card, s);
  const bool open = preset.id == open_preset();
  const float mark = open ? 10.0f * s : 0.0f;
  const float size = theme_.font_size(FontSize::Label);
  ImFont* font = chosen ? fonts_.mono_bold : fonts_.mono;
  const std::string shown =
      inspector_ellipsize(font, size, inspector_upper(preset.name), card.w() - 20.0f * s - 2.0f * mark);
  const ImVec2 text = font->CalcTextSizeA(size, FLT_MAX, 0.0f, shown.c_str());
  dl->AddText(font, size, ImVec2(card.cx() - text.x * 0.5f, card.cy() - text.y * 0.5f),
              to_u32(preset.broken() ? c.status_error : c.ink), shown.c_str());
  if (open) {
    const Rect dot{card.x0 + 9.0f * s, card.cy() - 3.0f * s, card.x0 + 15.0f * s, card.cy() + 3.0f * s};
    dl->AddCircleFilled(ImVec2(dot.cx(), dot.cy()), dot.w() * 0.5f, to_u32(c.accent));
    pmo::gui::name_rect("preset/open_mark", dot);
  }
  if (focused) draw_focus_ring(dl, card, theme_);
  if (hovered) {
    hovered_card_ = card;
    hovered_text_ = preset_tooltip(preset);
  }
}

void PresetBay::draw_cards(const std::vector<const Preset*>& cards, float width, int columns, float& y) {
  const float s = theme_.scale();
  const float left = ImGui::GetCursorScreenPos().x;
  const PresetSpacing gaps = preset_spacing(theme_);
  const float gap = gaps.card_x;
  const float w = (width - gap * float(columns - 1)) / float(columns);
  const float step = kCardHeight * s + gaps.card_y;
  const ImVec2 origin = ImGui::GetCursorScreenPos();
  for (size_t i = 0; i < cards.size(); ++i) {
    const float x = left + float(i % size_t(columns)) * (w + gap);
    const float top = y + float(i / size_t(columns)) * step;
    draw_card(*cards[i], {x, top, x + w, top + kCardHeight * s});
    ImGui::SetCursorScreenPos(origin);
  }
  y += float((cards.size() + size_t(columns) - 1) / size_t(columns)) * step;
}

void PresetBay::draw_grid(const Rect& area) {
  const float s = theme_.scale();
  const PresetSpacing gaps = preset_spacing(theme_);
  const float pad = gaps.group;
  const float view_h = area.h();
  ImGui::SetCursorScreenPos(ImVec2(area.x0, area.y0));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 0.0f);
  ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(0, 0, 0, 0));
  ImGui::BeginChild("##preset_grid", ImVec2(area.w(), view_h), ImGuiChildFlags_NavFlattened,
                    ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBackground);
  const float most = std::max(0.0f, content_height_ - view_h);
  float scroll = std::min(ImGui::GetScrollY(), most);
  const ImVec2 mouse = ImGui::GetIO().MousePos;
  if (!blocked_ && !filter_open_ && ImGui::GetIO().MouseWheel != 0.0f && area.contains(mouse.x, mouse.y) &&
      ImGui::IsWindowHovered())
    ImGui::SetScrollY(std::clamp(scroll - wheel_pixels(), 0.0f, most));

  const float width = area.w() - gaps.bay_side - kScrollbarMargin * s;
  const int fits = int((width + gaps.card_x) / (kNarrowestCard * s + gaps.card_x));
  const int columns = std::clamp(fits, 1, app_.inspector_open() ? 4 : 5);
  const Matches& matches = matching(shown_matches_, applied_);
  const std::vector<const Preset*>& factory = matches.factory;
  const std::vector<const Preset*>& files = matches.files;
  const float top = area.y0 - scroll;
  float y = top + pad;
  ImGui::SetCursorScreenPos(ImVec2(area.x0 + gaps.bay_side, y));
  if (factory.empty() && files.empty()) {
    draw_line("preset/no_match", "NO PRESETS MATCH THE CURRENT SEARCH OR FILTER", width, y);
  } else {
    if (!factory.empty()) {
      draw_heading("preset/heading/factory", "FACTORY (" + std::to_string(factory.size()) + ")", width, y);
      draw_cards(factory, width, columns, y);
      y += pad;
    }
    draw_heading("preset/heading/files", "YOUR PATCHES (" + std::to_string(files.size()) + ")", width, y);
    if (!files.empty())
      draw_cards(files, width, columns, y);
    else if (library_.files().empty())
      draw_line("preset/no_files",
                library_.scanning() ? "LOOKING IN THE PATCH FOLDER..." : "PATCHES IN YOUR PATCH FOLDER APPEAR HERE",
                width, y);
    if (library_.incomplete()) draw_line("preset/incomplete", "THE PATCH FOLDER HAS MORE FILES THAN ARE SHOWN", width, y);
  }
  ImGui::NavMoveRequestTryWrapping(ImGui::GetCurrentWindow(), ImGuiNavMoveFlags_WrapX);
  y += pad;
  content_height_ = y - top;
  ImGui::SetCursorScreenPos(ImVec2(area.x0, y - 1.0f));
  ImGui::Dummy(ImVec2(1.0f, 1.0f));
  if (content_height_ > view_h) {
    const Rect track{area.x1 - 34.0f * s, area.y0 + pad, area.x1 - 26.0f * s, area.y1 - pad};
    if (draw_scrollbar("preset/scrollbar", track, view_h, content_height_, content_height_ - view_h, scroll, scrollbar_,
                       theme_))
      ImGui::SetScrollY(scroll);
  }
  ImGui::EndChild();
  ImGui::PopStyleColor();
  ImGui::PopStyleVar(2);
}

void PresetBay::draw_filter(const Rect& button) {
  filter_opening_.update();
  const float s = theme_.scale();
  const ColorTokens& c = theme_.colors().color;
  const PresetSpacing gaps = preset_spacing(theme_);
  const float pad = gaps.filter_edge, gap = gaps.filter_rows;
  const float control = 24.0f * s, row = kFilterRow * s;
  const std::map<std::string, int>& counts = counted();
  const float content = float(counts.size()) * row;
  const ImVec2 display = ImGui::GetIO().DisplaySize;
  const float margin = 6.0f * s;
  const float around_list = 2.0f * pad + 3.0f * control + 3.0f * gap;
  const float room = display.y - 2.0f * margin - around_list;
  const float below = display.y - margin - (button.y1 + margin) - around_list;
  const float list_h = std::max(0.0f, std::min({content, 9.0f * row, std::max(below, std::min(3.0f * row, room))}));
  const float height = around_list + list_h;
  const float left = std::max(margin, std::min(button.x0, display.x - margin - kPopoverWidth * s));
  const float top = std::max(margin, std::min(button.y1 + margin, display.y - margin - height));
  const Rect box{left, top, left + kPopoverWidth * s, top + height};
  const PopupLayer layer("preset/filter", box, PopupKeys::Take);
  ImDrawList* dl = layer.draw_list();
  draw_box(dl, box, c.panel, c.border, theme_, kTokens.shadow.popover_flat);
  pmo::gui::name_rect("preset/filter_popover", box);
  const Rect inner{box.x0 + pad, box.y0 + pad, box.x1 - pad, box.y1 - pad};
  float y = inner.y0;
  int mode = filter_mode_;
  if (draw_switcher("preset/filter_mode", {inner.x0, y, inner.x1, y + control}, {"CATEGORIES", "TAGS"}, &mode, theme_,
                    fonts_, true)) {
    filter_mode_ = mode;
    filter_scroll_ = 0.0f;
  }
  y += control + gap;
  std::set<std::string>& wanted = filter_mode_ == 0 ? wanted_.categories : wanted_.tags;
  const float half = (inner.w() - gap) * 0.5f;
  if (draw_button("preset/filter_all", {inner.x0, y, inner.x0 + half, y + control}, "SELECT ALL", ButtonVariant::Primary,
                  theme_, fonts_, IconCategory::Ui, nullptr, true))
    for (const auto& [name, count] : counts) wanted.insert(name);
  if (draw_button("preset/filter_clear", {inner.x1 - half, y, inner.x1, y + control}, "CLEAR", ButtonVariant::Secondary,
                  theme_, fonts_, IconCategory::Ui, nullptr, true))
    wanted.clear();
  y += control + gap;

  const Rect list{inner.x0, y, inner.x1, y + list_h};
  const float most = std::max(0.0f, content - list_h);
  const ImVec2 mouse = ImGui::GetIO().MousePos;
  if (list.contains(mouse.x, mouse.y)) filter_scroll_ -= wheel_pixels();
  filter_scroll_ = std::clamp(filter_scroll_, 0.0f, most);
  ImGui::PushClipRect(ImVec2(list.x0 - gap, list.y0), ImVec2(list.x1 + gap, list.y1), true);
  float row_y = list.y0 - filter_scroll_;
  const float micro = theme_.font_size(FontSize::Micro);
  for (const auto& [name, count] : counts) {
    const Rect line{list.x0, row_y, list.x1 - (most > 0.0f ? 12.0f * s : 0.0f), row_y + row};
    row_y += row;
    if (line.y1 <= list.y0 || line.y0 >= list.y1) continue;
    bool checked = wanted.contains(name);
    const std::string number = "(" + std::to_string(count) + ")";
    const float number_w = inspector_text_w(fonts_.mono, micro, number);
    if (draw_checkbox(("preset/filter_item/" + name).c_str(), {line.x0, line.y0, line.x1 - number_w - gap, line.y1},
                      inspector_upper(name).c_str(), &checked, theme_, fonts_)) {
      if (checked) wanted.insert(name);
      else wanted.erase(name);
    }
    dl->AddText(fonts_.mono, micro, ImVec2(line.x1 - number_w, line.cy() - micro * 0.6f), to_u32(c.ink_muted),
                number.c_str());
  }
  ImGui::PopClipRect();
  if (most > 0.0f)
    draw_scrollbar("preset/filter_scrollbar", {list.x1 - 8.0f * s, list.y0, list.x1, list.y1}, list_h, content, most,
                   filter_scroll_, filter_scrollbar_, theme_);
  y += list_h + gap;
  const Matches& wanted_now = matching(wanted_matches_, wanted_);
  const size_t matches = wanted_now.factory.size() + wanted_now.files.size();
  const std::string apply = "APPLY (" + std::to_string(matches) + ")";
  if (draw_button("preset/filter_apply", {inner.x0, y, inner.x1, y + control}, apply.c_str(), ButtonVariant::Accent,
                  theme_, fonts_, IconCategory::Ui, nullptr, true)) {
    applied_ = wanted_;
    filter_open_ = false;
  }
  const bool outside = filter_opening_.clicked() && !box.contains(mouse.x, mouse.y) && !button.contains(mouse.x, mouse.y);
  if (outside || filter_opening_.pressed(ImGuiKey_Escape)) filter_open_ = false;
}

}
