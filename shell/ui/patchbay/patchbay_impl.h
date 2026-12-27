// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <graphics/tap_views.h>
#include <patchbay/cable_drop.h>
#include <patchbay/menus.h>
#include <patchbay/module_box.h>
#include <patchbay/patchbay.h>

#include <imgui.h>

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace pmo::ui {

namespace detail {

inline bool point_in(const Rect& r, float x, float y) { return x >= r.x0 && x < r.x1 && y >= r.y0 && y < r.y1; }

inline std::string upper_text(std::string_view text) {
  std::string out(text);
  for (char& c : out)
    if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
  return out;
}

}

struct PatchBay::Impl {
  enum class Drag { None, Pan, Marquee, MoveSelected, GrabArmed, Wire };

  struct WireDrag {
    bool active = false;
    CableEndpoint anchor;
    CanvasPoint anchor_world{};
    bool was_detached = false;
    int attached_index = -1;
    PatchCable attached;
    bool moved = false;
    std::vector<CanvasPoint> preview;

    std::optional<size_t> carried() const {
      return was_detached ? std::optional<size_t>(size_t(attached_index)) : std::nullopt;
    }
  };

  struct Moving {
    uint32_t id = 0;
    double orig_x = 0.0;
    double orig_y = 0.0;
    Rect orig_box{};
    float applied_x = 0.0f;
    float applied_y = 0.0f;
    double target_x = 0.0;
    double target_y = 0.0;
  };

  PatchEditor& ed;
  const Theme& theme;
  const FontSet& fonts;
  std::vector<CanvasBox> boxes;
  CanvasView view;
  Rect viewport{};
  Rect uncovered{};
  uint64_t revision = 0;
  bool synced = false;
  std::set<uint32_t> selected;
  TooltipState tooltip;
  TooltipState port_tooltip;
  TooltipState modulation_tooltip;
  std::string hovered_modulation;
  Rect hovered_mark{};
  CanvasHit hovered_port;
  float port_hover_seconds = 0.0f;
  std::function<void(StarterPatch)> on_starter;
  std::function<void(std::string_view)> on_toast;
  std::function<void(uint32_t)> on_open_editor;
  std::function<void(int)> on_select_cable;
  std::function<void(CanvasPoint, CableDragAnchor)> on_add_module_and_connect;
  PatchHistory* history = nullptr;
  PatchCommands* commands = nullptr;
  std::unique_ptr<PatchMenuController> menus;
  std::function<void(std::vector<MenuItem>&, uint32_t)> module_extension;
  bool grab_recorded = false;
  bool input_blocked = false;
  std::map<uint32_t, std::string> errors;
  ParamControlStore controls;
  GraphicCache graphics;
  GraphicDrag graphic_drag;
  TapViewStore taps;
  bool graphics_pending = false;
  const MeterFeed* meter = nullptr;
  bool ui_consumed = false;
  Drag drag = Drag::None;
  int button = 0;
  CanvasPoint drag_start{};
  float pan_start_x = 0.0f;
  float pan_start_y = 0.0f;
  bool marquee_active = false;
  Rect marquee{};
  bool drag_moved = false;
  bool snap = true;
  bool arranging = false;
  uint32_t grabbed = 0;
  bool clone_armed = false;
  bool cloned = false;
  std::set<uint32_t> clone_sources;
  std::vector<Moving> moving;
  CanvasPoint raw_offset{};
  CableRouter cable_router;
  int selected_cable = -1;
  WireDrag wire;
  CableDrop drop;
  CanvasHit hovered;
  double last_cable_click_time = -1.0e9;
  float last_cable_click_x = 0.0f;
  float last_cable_click_y = 0.0f;
  int last_cable_click_index = -1;
  bool last_cable_click_valid = false;
  CanvasView fitted_view{};
  Rect fitted_viewport{};
  float fitted_scale = 0.0f;
  bool fit_wanted = false;

  Impl(PatchEditor& e, const Theme& t, const FontSet& f);

  void update_graphics(const Rect& viewport, float scale);
  void update_taps(const Rect& area, float scale);
  bool only_audio_out() const;
  CanvasBox* find_box_mut(uint32_t module);
  const PatchModule* find_patch_module(uint32_t module) const;
  void sync();
  Rect open_area() const;
  void fit();
  bool window_changed_since_fit() const;
  void zoom_at(CanvasPoint screen, float factor);
  void clone_for_drag();
  void begin_moving(CanvasPoint screen);
  void apply_moving(CanvasPoint mouse);
  float grid_step() const;
  void land();
  bool carried(uint32_t module) const;
  Rect landing_box(const Moving& mv) const;
  void draw_landing(ImDrawList* dl) const;
  void cancel_moving();
  void commit_moving();
  void load_starter(StarterPatch kind);
  void select_clicked(uint32_t module, bool shift);
  void clear_cable_selection();
  void select_cable(int index);
  int attached_cable_count(const CableEndpoint& endpoint) const;
  int single_attached_cable(const CableEndpoint& endpoint) const;
  void update_wire_preview(CanvasPoint mouse);
  void draw_modulation_tooltip(bool reachable);
  void draw_port_tooltip(bool reachable);
  WireDrag end_wire();
  void plan_drop(CanvasPoint mouse);
  std::string drop_text() const;
  PortEmphasis wire_emphasis(uint32_t module, PortKind kind, std::string_view port) const;
  void draw_target_label(ImDrawList* dl) const;
  void begin_wire(const CanvasHit& hit, CanvasPoint mouse);
  bool same_ends(const PatchCable& a, const PatchCable& b) const;
  bool find_attached_cable();
  void cancel_wire();
  bool cancel_lost_wire();
  void finish_wire(CanvasPoint mouse);
  void connect(const CableDrop& drop, const WireDrag& done);
  void drop_on_background(const WireDrag& done, CanvasPoint mouse);
  void handle_cable_click(int cable, CanvasPoint mouse);
};

}
