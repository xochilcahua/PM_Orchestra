// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <chrome/app.h>
#include <library/preset_library.h>
#include <patchbay/patch_editor.h>
#include <pmo/gui/ui.h>
#include <tad/font.h>
#include <tad/popups.h>
#include <tad/scroll.h>
#include <tad/theme.h>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace pmo::ui {

struct PresetFilter {
  std::set<std::string> categories;
  std::set<std::string> tags;
  bool empty() const { return categories.empty() && tags.empty(); }
  bool operator==(const PresetFilter&) const = default;
};

class PresetBay {
 public:
  PresetBay(PatchEditor& editor, chrome::App& app, const Theme& theme, const FontSet& fonts);

  void set_folder(std::function<std::filesystem::path()> folder) { folder_ = std::move(folder); }
  void set_show_info(std::function<void()> show) { show_info_ = std::move(show); }
  void set_input_blocked(bool blocked) { blocked_ = blocked; }
  bool poll() { return library_.poll(); }
  void left();
  bool popup_open() const { return filter_open_ || category_.open; }
  void close_popups();

  void draw(const gui::Rect& stage);
  float draw_info(const gui::Rect& body);
  float draw_create(const gui::Rect& body);
  void start_draft();

  const PresetLibrary& library() const { return library_; }
  const std::string& selected() const { return selected_; }
  void select(std::string_view id) { selected_ = id; }

 private:
  struct Draft {
    std::string name;
    std::string author;
    std::string category;
    std::string tags;
    std::string notes;
  };

  struct Matches {
    uint64_t revision = 0;
    std::string search;
    PresetFilter filter;
    std::vector<const Preset*> factory;
    std::vector<const Preset*> files;
  };
  struct Counts {
    uint64_t revision = 0;
    int mode = 0;
    std::map<std::string, int> names;
  };

  void rescan_when_needed();
  void draw_filter(const gui::Rect& button);
  void draw_grid(const gui::Rect& area);
  void draw_cards(const std::vector<const Preset*>& cards, float width, int columns, float& y);
  void draw_card(const Preset& preset, const gui::Rect& card);
  void draw_heading(const char* name, const std::string& text, float width, float& y);
  void draw_line(const char* name, std::string_view text, float width, float& y);
  void show(const Preset& preset);
  void follow_open_patch();
  std::string open_preset() const;
  const Matches& matching(Matches& kept, const PresetFilter& filter) const;
  const std::map<std::string, int>& counted();
  std::vector<std::string> categories() const;

  PatchEditor& ed_;
  chrome::App& app_;
  const Theme& theme_;
  const FontSet& fonts_;
  PresetLibrary library_;
  std::function<std::filesystem::path()> folder_;
  std::function<void()> show_info_;
  bool blocked_ = false;
  bool shown_ = false;
  bool focus_lost_ = false;
  std::filesystem::path scanned_folder_;
  uint64_t seen_file_changes_ = 0;
  std::string selected_;
  std::string followed_;
  std::string search_;
  PresetFilter applied_;
  PresetFilter wanted_;
  Matches shown_matches_;
  Matches wanted_matches_;
  Counts counts_;
  bool filter_open_ = false;
  int filter_mode_ = 0;
  float filter_scroll_ = 0.0f;
  ScrollbarDrag filter_scrollbar_;
  ScrollbarDrag scrollbar_;
  float content_height_ = 0.0f;
  OpeningInput filter_opening_;
  TooltipState card_tooltip_;
  TooltipState filter_tooltip_;
  gui::Rect hovered_card_{};
  std::string hovered_text_;
  Draft draft_;
  uint64_t draft_patch_ = UINT64_MAX;
  DropdownState category_;
};

}
