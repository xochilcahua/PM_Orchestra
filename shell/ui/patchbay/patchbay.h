// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <patchbay/cable_layer.h>
#include <patchbay/cables.h>
#include <patchbay/canvas.h>
#include <patchbay/patch_editor.h>
#include <pmo/gui/patchbay_canvas.h>
#include <tad/popups.h>

#include <functional>
#include <map>
#include <memory>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace pmo {
class TapHub;
}

namespace pmo::ui {

class MeterFeed;
class PatchHistory;
class PatchCommands;
class PatchMenuController;

enum class StarterPatch { Synthesizer, AudioEffect, MidiTool };

class PatchBay {
 public:
  PatchBay(PatchEditor& editor, const Theme& theme, const FontSet& fonts);
  ~PatchBay();
  PatchBay(const PatchBay&) = delete;
  PatchBay& operator=(const PatchBay&) = delete;

  void draw(const char* id, const Rect& viewport);
  void set_input_blocked(bool blocked);
  void set_on_load_starter(std::function<void(StarterPatch)> f);
  void set_on_toast(std::function<void(std::string_view)> f);
  void set_on_open_editor(std::function<void(uint32_t)> f);
  void set_on_select_cable(std::function<void(int)> f);
  void set_on_add_module_and_connect(std::function<void(CanvasPoint, CableDragAnchor)> f);
  void set_graphics_budget(double ms);
  bool take_graphics_pending();
  size_t graphic_builds() const;
  void set_meter(const MeterFeed* meter);
  void set_taps(std::shared_ptr<TapHub> taps);
  void clear_watched();
  void set_history(PatchHistory* history);
  void set_snap_to_grid(bool on);
  bool snap_to_grid() const;
  void set_commands(PatchCommands* commands);
  void set_module_menu_extension(std::function<void(std::vector<MenuItem>&, uint32_t)> handler);
  const ModuleInfo* module_info(uint32_t module) const;
  void open_add_module_modal(CanvasPoint screen, bool connect = false, CableDragAnchor anchor = {});
  bool add_module_modal_open() const;
  void close_add_module_modal();
  bool context_menu_open() const;
  bool popup_open() const;
  void close_context_menu();
  const std::vector<MenuItem>& context_menu_items() const;
  void set_module_error(uint32_t module, std::string error);
  void clear_module_error(uint32_t module);
  std::string_view module_error(uint32_t module) const;

  CanvasView view() const;
  void set_view(CanvasView view);
  ZoomLevel zoom_level() const;
  const Rect& viewport() const;
  const std::vector<CanvasBox>& boxes() const;
  const std::vector<CanvasBox>& current_boxes();
  void set_arranging(bool on);
  bool arranging() const;
  void keep_modules_in_view();
  const CanvasBox* find_box(uint32_t module) const;
  Rect box_rect_screen(uint32_t module) const;
  Rect port_rect_screen(uint32_t module, PortKind kind, std::string_view port) const;
  CanvasPoint port_center_screen(uint32_t module, PortKind kind, std::string_view port) const;
  CanvasHit hit_test(CanvasPoint screen) const;
  CanvasPoint client_to_world(CanvasPoint screen) const;
  CanvasPoint world_to_client(CanvasPoint world) const;

  void set_uncovered_area(const Rect& area);
  Rect uncovered_area() const;
  void zoom_at(CanvasPoint screen, float factor);
  CanvasPoint place_in_view(CanvasPoint world, std::string_view type) const;
  Rect visible_world() const;
  void reveal_module(uint32_t module);
  void fit_view();
  void fit_on_next_draw();
  void reset_view();
  void select_all();
  void clear_selection();
  const std::set<uint32_t>& selected_modules() const;
  void set_selected_modules(std::set<uint32_t> selected);
  void start_grab_selected(CanvasPoint screen);
  void load_starter(StarterPatch kind);

  int selected_cable() const;
  void set_selected_cable(int index);
  const CableRouteResult& cable_routes() const;
  int hit_test_cable(CanvasPoint screen) const;
  std::vector<CanvasPoint> cable_points_screen(size_t index) const;
  bool cable_drag_active() const;
  bool drag_active() const;
  std::vector<CanvasPoint> cable_preview_points() const;
  std::string cable_drop_text() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

struct PaletteEntry {
  const char* type;
  const char* group;
};
const std::vector<const char*>& palette_group_order();
const char* palette_group_of(std::string_view type);
std::span<const PaletteEntry> palette_entries();

class Patchbay {
 public:
  explicit Patchbay(PatchEditor& editor);
  ~Patchbay();

  void set_on_save(std::function<void(const std::string&)> f) { on_save_ = std::move(f); }
  void set_on_open_modetable(std::function<void(uint32_t)> f) { on_open_modetable_ = std::move(f); }
  void set_on_open_modetable_b(std::function<void(uint32_t)> f) { on_open_modetable_b_ = std::move(f); }
  void set_on_open_wavetable(std::function<void(uint32_t)> f) { on_open_wavetable_ = std::move(f); }
  void set_on_open_curve(std::function<void(uint32_t)> f) { on_open_curve_ = std::move(f); }
  void set_on_open_sequencer(std::function<void(uint32_t)> f) { on_open_sequencer_ = std::move(f); }
  void set_on_open_segments(std::function<void(uint32_t)> f) { on_open_segments_ = std::move(f); }
  void set_on_open_expression(std::function<void(uint32_t)> f) { on_open_expression_ = std::move(f); }

  void draw(const char* id);

 private:
  struct PortRef {
    uint32_t module;
    std::string id;
    bool param;
  };
  void rebuild();
  static float row_width_needed(const ParamInfo&);
  void param_widget(uint32_t id, const std::string& title, const ParamInfo& p);
  void draw_chrome();

  PatchEditor& ed_;
  pmo::gui::PatchbayCanvas canvas_;
  std::function<void(const std::string&)> on_save_;
  std::function<void(uint32_t)> on_open_modetable_;
  std::function<void(uint32_t)> on_open_modetable_b_;
  std::function<void(uint32_t)> on_open_wavetable_;
  std::function<void(uint32_t)> on_open_curve_;
  std::function<void(uint32_t)> on_open_sequencer_;
  std::function<void(uint32_t)> on_open_segments_;
  std::function<void(uint32_t)> on_open_expression_;
  uint64_t synced_ = 0;
  bool palette_open_ = false;
  std::string typing_;
  int typing_grace_ = 0;
  std::map<pmo::gui::PortId, PortRef> outlets_, inlets_;
  std::map<pmo::gui::BoxId, uint32_t> boxes_;
  std::vector<pmo::gui::CableId> cable_ids_;
};

}
