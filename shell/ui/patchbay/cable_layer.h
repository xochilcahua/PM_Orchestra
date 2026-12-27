// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <patchbay/cables.h>
#include <patchbay/canvas.h>
#include <tad/font.h>
#include <tad/theme.h>

#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <vector>

namespace pmo::ui {

class CableRouter {
 public:
  void update(const Patch& patch, const std::vector<CanvasBox>& boxes);
  void settle(const Patch& patch, const std::vector<CanvasBox>& boxes);
  void invalidate();
  const CableRouteResult& result() const { return result_; }
  size_t last_routed_cables() const { return last_routed_; }
  uint64_t update_count() const { return update_count_; }

 private:
  struct Signature {
    uint32_t from_module = 0;
    std::string from_outlet;
    uint32_t to_module = 0;
    std::string to_inlet;
    std::string to_param;
    bool feedback = false;
    bool valid = false;
    CanvasPoint p1{};
    CanvasPoint p2{};
  };
  bool same_topology(const Signature& a, const Signature& b) const;
  bool same_route_inputs(const Signature& a, const Signature& b) const;
  CableRouteResult result_;
  std::vector<Signature> signatures_;
  std::vector<CanvasBox> box_snapshot_;
  bool initialized_ = false;
  bool provisional_ = false;
  bool moved_ = false;
  size_t last_routed_ = 0;
  uint64_t update_count_ = 0;
};

void draw_cable_layer(const CableRouteResult& routes, const Theme& theme, const FontSet& fonts, const Rect& viewport,
                      const CanvasView& view, float ui_scale, int selected_cable, const std::set<size_t>& active_cables,
                      const std::set<uint32_t>& selected_modules, bool preview_active,
                      const std::vector<CanvasPoint>& preview_points,
                      const std::set<size_t>& bypassed_cables = {},
                      const std::set<size_t>& leaving_cables = {});
void draw_highlighted_ports(const Theme& theme, const std::vector<CanvasBox>& boxes, const Rect& viewport,
                            const CanvasView& view, float ui_scale, const std::set<CablePortKey>& ports);

}
