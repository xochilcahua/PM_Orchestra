// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <graphics/graphic.h>
#include <output_meter/output_meter.h>
#include <patchbay/canvas.h>
#include <patchbay/param_controls.h>
#include <pmo/patch.h>

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <utility>

namespace pmo::ui {

class TapViewStore;

class ParamControlStore {
 public:
  ParamControlState& get(uint32_t module, std::string_view param);
  void erase_module(uint32_t module);
  bool any_open() const;

 private:
  std::map<std::pair<uint32_t, std::string>, ParamControlState> states_;
};

enum class PortEmphasis { Normal, Faded, Offered, Target };

struct ModuleBoxActions {
  std::function<PortEmphasis(uint32_t, PortKind, std::string_view)> port_emphasis;
  std::function<void(uint32_t, ModuleDensity)> on_density;
  std::function<void(uint32_t, std::string_view)> on_param_before;
  std::function<void(uint32_t, std::string_view, double)> on_param;
  std::function<void(uint32_t)> on_open_editor;
  std::function<void(uint32_t, std::string_view, const Rect&)> on_modulation_mark;
  GraphicDrag* graphic_drag = nullptr;
  MeterLevels output_levels;
  TapViewStore* taps = nullptr;
  double time_seconds = 0.0;
};

CanvasSize module_box_size(const PatchModule& module, const ModuleInfo& info, ModuleDensity density);
CanvasSize module_box_size_with_error(const PatchModule& module, const ModuleInfo& info, ModuleDensity density,
                                      std::string_view error);
float module_box_error_shift(const PatchModule& module, const ModuleInfo& info, ModuleDensity density,
                             std::string_view error, float width);
void shift_module_box_for_error(CanvasBox& box, float shift);

void draw_module_box(const Theme& theme, const FontSet& fonts, const Rect& viewport, const CanvasView& view,
                     float ui_scale, const CanvasBox& box, const PatchModule& module, const ModuleInfo& info,
                     const Patch& patch, bool selected, std::string_view error, ZoomLevel level,
                     ParamControlStore& states, const ModuleBoxActions& actions, bool* input_consumed,
                     bool input_blocked = false, bool popup_open = false, const ModuleGraphic* graphic = nullptr);

}
