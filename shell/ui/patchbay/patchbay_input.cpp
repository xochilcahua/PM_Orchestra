// SPDX-License-Identifier: GPL-3.0-or-later
#include <patchbay/patchbay_impl.h>

#include <patchbay/cable_drop.h>
#include <patchbay/commands.h>
#include <patchbay/history.h>
#include <patchbay/menus.h>
#include <patchbay/placement.h>

#include <imgui.h>
#include <pmo/gui/ui.h>

#include <algorithm>
#include <cmath>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace pmo::ui {

using detail::upper_text;
using pmo::gui::name_rect;

namespace {

void translate_box(CanvasBox& box, float dx, float dy) {
  box.world.x0 += dx;
  box.world.x1 += dx;
  box.world.y0 += dy;
  box.world.y1 += dy;
  auto shift = [&](std::vector<CanvasPort>& ports) {
    for (CanvasPort& p : ports) {
      p.center.x += dx;
      p.center.y += dy;
      p.pin.x0 += dx;
      p.pin.x1 += dx;
      p.pin.y0 += dy;
      p.pin.y1 += dy;
    }
  };
  shift(box.inlets);
  shift(box.outlets);
  shift(box.parameters);
}

}

void PatchBay::Impl::clone_for_drag() {
  clone_armed = false;
  const std::set<uint32_t> sources = selected;
  if (commands == nullptr || commands->alt_clone_selected().clones.empty()) return;
  sync();
  begin_moving(drag_start);
  drag_moved = true;
  grab_recorded = true;
  cloned = true;
  clone_sources = sources;
}

void PatchBay::Impl::begin_moving(CanvasPoint screen) {
  moving.clear();
  drag_start = screen;
  drag_moved = false;
  for (const CanvasBox& b : boxes) {
    if (!selected.contains(b.module)) continue;
    const PatchModule* m = find_patch_module(b.module);
    if (m == nullptr) continue;
    Moving mv;
    mv.id = b.module;
    mv.orig_x = m->pos[0];
    mv.orig_y = m->pos[1];
    mv.orig_box = b.world;
    mv.target_x = mv.orig_x;
    mv.target_y = mv.orig_y;
    moving.push_back(mv);
  }
}

void PatchBay::Impl::apply_moving(CanvasPoint mouse) {
  const float denom = view.zoom * theme.scale();
  if (denom <= 0.0f) return;
  const float dxw = (mouse.x - drag_start.x) / denom;
  const float dyw = (mouse.y - drag_start.y) / denom;
  if (!drag_moved && (std::abs(dxw) > 3.0f || std::abs(dyw) > 3.0f)) drag_moved = true;
  if (!drag_moved) return;
  if (clone_armed) clone_for_drag();
  bool changed = false;
  raw_offset = {dxw, dyw};
  for (Moving& mv : moving) {
    const double nx = std::round(mv.orig_x + double(dxw));
    const double ny = std::round(mv.orig_y + double(dyw));
    const float shift_x = float(nx - mv.orig_x);
    const float shift_y = float(ny - mv.orig_y);
    const float ddx = shift_x - mv.applied_x;
    const float ddy = shift_y - mv.applied_y;
    if (ddx != 0.0f || ddy != 0.0f) {
      if (CanvasBox* b = find_box_mut(mv.id)) {
        translate_box(*b, ddx, ddy);
        changed = true;
      }
    }
    mv.applied_x = shift_x;
    mv.applied_y = shift_y;
  }
  land();
  if (changed) cable_router.update(ed.patch(), boxes);
}

float PatchBay::Impl::grid_step() const { return snap ? kCanvasGridMinor : 1.0f; }

void PatchBay::Impl::land() {
  if (moving.empty()) return;
  std::vector<Rect> block;
  std::vector<Rect> others;
  const Moving* anchor = &moving.front();
  for (const Moving& mv : moving) {
    block.push_back(mv.orig_box);
    if (mv.id == grabbed) anchor = &mv;
  }
  for (const CanvasBox& b : boxes)
    if (std::none_of(moving.begin(), moving.end(), [&](const Moving& mv) { return mv.id == b.module; }))
      others.push_back(b.world);
  const bool stays_put = !snap && std::ranges::none_of(block, [&](const Rect& b) {
    const Rect there{b.x0 + raw_offset.x, b.y0 + raw_offset.y, b.x1 + raw_offset.x, b.y1 + raw_offset.y};
    return std::ranges::any_of(others, [&](const Rect& o) { return there.x1 > o.x0 && there.x0 < o.x1 && there.y1 > o.y0 && there.y0 < o.y1; });
  });
  const CanvasPoint offset =
      stays_put ? raw_offset
                : nearest_free_offset(block, others, raw_offset, {float(anchor->orig_x), float(anchor->orig_y)},
                                      grid_step());
  for (Moving& mv : moving) {
    mv.target_x = std::round(mv.orig_x + double(offset.x));
    mv.target_y = std::round(mv.orig_y + double(offset.y));
  }
}

bool PatchBay::Impl::carried(uint32_t module) const {
  return drag_moved && std::any_of(moving.begin(), moving.end(), [&](const Moving& mv) { return mv.id == module; });
}

Rect PatchBay::Impl::landing_box(const Moving& mv) const {
  const float dx = float(mv.target_x - mv.orig_x);
  const float dy = float(mv.target_y - mv.orig_y);
  return {mv.orig_box.x0 + dx, mv.orig_box.y0 + dy, mv.orig_box.x1 + dx, mv.orig_box.y1 + dy};
}

void PatchBay::Impl::cancel_moving() {
  grab_recorded = false;
  bool changed = false;
  for (Moving& mv : moving)
    if (mv.applied_x != 0.0f || mv.applied_y != 0.0f)
      if (CanvasBox* b = find_box_mut(mv.id)) {
        translate_box(*b, -mv.applied_x, -mv.applied_y);
        changed = true;
      }
  if (changed) cable_router.update(ed.patch(), boxes);
  moving.clear();
  drag = Drag::None;
  drag_moved = false;
  clone_armed = false;
  if (cloned && history != nullptr && history->undo()) {
    sync();
    selected = clone_sources;
  }
  cloned = false;
}

void PatchBay::Impl::commit_moving() {
  bool changed = false;
  bool will_change = false;
  for (const Moving& mv : moving)
    if (mv.target_x != mv.orig_x || mv.target_y != mv.orig_y) will_change = true;
  if (will_change && history != nullptr && !grab_recorded) history->record("MOVE MODULE(S)");
  grab_recorded = false;
  clone_armed = false;
  cloned = false;
  for (const Moving& mv : moving) {
    if (mv.target_x != mv.orig_x || mv.target_y != mv.orig_y) {
      ed.move_module(mv.id, mv.target_x, mv.target_y);
      changed = true;
    }
  }
  moving.clear();
  drag = Drag::None;
  drag_moved = false;
  if (changed) synced = false;
}

int PatchBay::Impl::attached_cable_count(const CableEndpoint& endpoint) const {
  int count = 0;
  for (const PatchCable& c : ed.patch().cables) {
    if (c.to.module != endpoint.module) continue;
    if (endpoint.kind == PortKind::Inlet && c.to.param.empty() && c.to.inlet == endpoint.port) ++count;
    if (endpoint.kind == PortKind::Parameter && c.to.param == endpoint.port) ++count;
  }
  return count;
}

int PatchBay::Impl::single_attached_cable(const CableEndpoint& endpoint) const {
  int found = -1;
  for (size_t i = 0; i < ed.patch().cables.size(); ++i) {
    const PatchCable& c = ed.patch().cables[i];
    if (c.to.module != endpoint.module) continue;
    const bool matches = endpoint.kind == PortKind::Inlet
                             ? (c.to.param.empty() && c.to.inlet == endpoint.port)
                             : (endpoint.kind == PortKind::Parameter && c.to.param == endpoint.port);
    if (!matches) continue;
    if (found >= 0) return -1;
    found = int(i);
  }
  return found;
}

void PatchBay::Impl::update_wire_preview(CanvasPoint mouse) {
  if (!wire.active) return;
  const CanvasPoint world_mouse = canvas_to_world(view, viewport, theme.scale(), mouse);
  const CanvasPoint outlet = wire.anchor.kind == PortKind::Outlet ? wire.anchor_world : world_mouse;
  const CanvasPoint target = wire.anchor.kind == PortKind::Outlet ? world_mouse : wire.anchor_world;
  wire.preview = route_preview_points(outlet, target);
  if (!wire.preview.empty() && viewport.w() > 0.0f && viewport.h() > 0.0f) {
    const CanvasPoint first = canvas_to_screen(view, viewport, theme.scale(), wire.preview.front());
    Rect bounds{first.x, first.y, first.x, first.y};
    for (const CanvasPoint& p : wire.preview) {
      const CanvasPoint s = canvas_to_screen(view, viewport, theme.scale(), p);
      bounds.x0 = std::min(bounds.x0, s.x);
      bounds.y0 = std::min(bounds.y0, s.y);
      bounds.x1 = std::max(bounds.x1, s.x);
      bounds.y1 = std::max(bounds.y1, s.y);
    }
    name_rect("patchbay/cable_preview", bounds);
  }
}

PatchBay::Impl::WireDrag PatchBay::Impl::end_wire() {
  hovered = {};
  drop = {};
  return std::exchange(wire, WireDrag{});
}

void PatchBay::Impl::plan_drop(CanvasPoint mouse) {
  hovered = {};
  drop = {};
  if (drag != Drag::Wire || !wire.active || (wire.was_detached && !find_attached_cable())) return;
  hovered = hit_test_canvas(boxes, view, viewport, theme.scale(), mouse, kCanvasPortRadius);
  if (hovered.kind == HitKind::Box && !wire.moved) return;
  drop = plan_cable_drop(ed, wire.anchor, wire.carried(), hovered);
}

std::string PatchBay::Impl::drop_text() const {
  if (drop.kind != CableDrop::Kind::Connect && drop.kind != CableDrop::Kind::Unchanged) return {};
  const auto box = std::ranges::find(boxes, drop.landing.module, &CanvasBox::module);
  const CanvasPort* port =
      box == boxes.end() ? nullptr : find_canvas_port(*box, drop.landing.kind, drop.landing.port);
  if (port == nullptr) return {};
  if (drop.replaced.empty()) return upper_text(port->label);
  return upper_text(port->label + " / replaces " + replaced_cables_text(ed, drop.replaced));
}

PortEmphasis PatchBay::Impl::wire_emphasis(uint32_t module, PortKind kind, std::string_view port) const {
  const CableEndpoint here{module, kind, std::string(port)};
  if (module == wire.anchor.module && kind == wire.anchor.kind && port == wire.anchor.port)
    return PortEmphasis::Offered;
  if ((kind == PortKind::Outlet) == (wire.anchor.kind == PortKind::Outlet)) return PortEmphasis::Faded;
  if (module != hovered.module) return PortEmphasis::Normal;
  if (!resolve_cable_connection(ed, wire.anchor, here).ok) return PortEmphasis::Faded;
  const bool target = drop.landing.module == module && drop.landing.kind == kind && drop.landing.port == port;
  return target ? PortEmphasis::Target : PortEmphasis::Offered;
}

void PatchBay::Impl::begin_wire(const CanvasHit& hit, CanvasPoint mouse) {
  end_wire();
  const CableEndpoint hit_endpoint{hit.module, hit.port_kind, hit.port};
  if (hit.port_kind != PortKind::Outlet && attached_cable_count(hit_endpoint) == 1) {
    const int index = single_attached_cable(hit_endpoint);
    if (index >= 0) {
      const PatchCable& c = ed.patch().cables[size_t(index)];
      const CableEndpoint source{c.from.module, PortKind::Outlet, c.from.outlet};
      bool found = false;
      const CanvasPoint source_world = port_world_center(boxes, source, &found);
      if (found) {
        wire.anchor = source;
        wire.anchor_world = source_world;
        wire.was_detached = true;
        wire.attached_index = index;
        wire.attached = c;
      }
    }
  }
  if (!wire.was_detached) {
    bool found = false;
    const CanvasPoint world = port_world_center(boxes, hit_endpoint, &found);
    if (!found) return;
    wire.anchor = hit_endpoint;
    wire.anchor_world = world;
  }
  wire.active = true;
  drag = Drag::Wire;
  button = 0;
  drag_start = mouse;
  update_wire_preview(mouse);
}

bool PatchBay::Impl::same_ends(const PatchCable& a, const PatchCable& b) const {
  return a.from.module == b.from.module && a.from.outlet == b.from.outlet && a.to.module == b.to.module &&
         a.to.inlet == b.to.inlet && a.to.param == b.to.param;
}

bool PatchBay::Impl::find_attached_cable() {
  const std::vector<PatchCable>& cables = ed.patch().cables;
  if (wire.attached_index >= 0 && size_t(wire.attached_index) < cables.size() &&
      same_ends(cables[size_t(wire.attached_index)], wire.attached))
    return true;
  const auto at = std::ranges::find_if(cables, [&](const PatchCable& c) { return same_ends(c, wire.attached); });
  if (at == cables.end()) return false;
  wire.attached_index = int(at - cables.begin());
  return true;
}

void PatchBay::Impl::cancel_wire() {
  end_wire();
  drag = Drag::None;
  drag_moved = false;
}

bool PatchBay::Impl::cancel_lost_wire() {
  if (!wire.was_detached || find_attached_cable()) return false;
  cancel_wire();
  return true;
}

void PatchBay::Impl::finish_wire(CanvasPoint mouse) {
  if (!wire.active) {
    drag = Drag::None;
    return;
  }
  const WireDrag done = end_wire();
  drag = Drag::None;
  drag_moved = false;
  const CanvasHit hit = hit_test_canvas(boxes, view, viewport, theme.scale(), mouse, kCanvasPortRadius);
  const bool on_anchor = hit.kind == HitKind::Port && hit.module == done.anchor.module &&
                         hit.port_kind == done.anchor.kind && hit.port == done.anchor.port;
  if (!done.moved && (done.was_detached || on_anchor || hit.kind != HitKind::Port)) return;
  const CableDrop drop = plan_cable_drop(ed, done.anchor, done.carried(), hit);
  switch (drop.kind) {
    case CableDrop::Kind::Unchanged:
      if (on_toast && !drop.reason.empty()) on_toast(upper_text(drop.reason));
      break;
    case CableDrop::Kind::Refused:
      ed.set_message(drop.reason);
      if (on_toast) on_toast(upper_text(drop.reason));
      break;
    case CableDrop::Kind::Connect: connect(drop, done); break;
    case CableDrop::Kind::Nowhere: drop_on_background(done, mouse); break;
  }
}

void PatchBay::Impl::connect(const CableDrop& drop, const WireDrag& done) {
  PatchCable cable;
  cable.from = {drop.connection.from_module, drop.connection.from_outlet};
  cable.to.module = drop.connection.to_module;
  cable.to.inlet = drop.connection.to_inlet;
  cable.to.param = drop.connection.to_param;
  std::set<size_t> gone = drop.replaced;
  if (const std::optional<size_t> carried = done.carried()) {
    cable.amount = ed.patch().cables[*carried].amount;
    gone.insert(*carried);
  }
  const std::string replaced =
      drop.replaced.empty() ? std::string() : "REPLACED " + upper_text(replaced_cables_text(ed, drop.replaced));
  if (history != nullptr)
    history->record(!replaced.empty() ? "REPLACE CABLE" : done.was_detached ? "RE-PATCH CABLE" : "CONNECT CABLE");
  if (!ed.replace_cables(gone, std::move(cable))) return;
  synced = false;
  selected.clear();
  selected_cable = int(ed.patch().cables.size()) - 1;
  if (on_select_cable) on_select_cable(selected_cable);
  if (!on_toast) return;
  const bool feedback = cable_feedback_flags(ed.patch()).back();
  if (replaced.empty())
    on_toast(feedback ? "CONNECTED FEEDBACK LOOP" : "CONNECTED CABLE");
  else
    on_toast(feedback ? replaced + ", FEEDBACK LOOP" : replaced);
}

void PatchBay::Impl::drop_on_background(const WireDrag& done, CanvasPoint mouse) {
  if (done.was_detached) {
    if (history != nullptr) history->record("RE-PATCH CABLE");
    ed.remove_cable(size_t(done.attached_index));
    synced = false;
    selected_cable = -1;
    if (on_select_cable) on_select_cable(-1);
    if (on_toast) on_toast("DISCONNECTED CABLE");
    return;
  }
  const CableDragAnchor anchor{done.anchor.kind, done.anchor.module, done.anchor.port};
  if (on_add_module_and_connect)
    on_add_module_and_connect(mouse, anchor);
  else if (menus && history != nullptr && commands != nullptr)
    menus->open_add(mouse.x, mouse.y, true, anchor);
}

void PatchBay::Impl::handle_cable_click(int cable, CanvasPoint mouse) {
  const double now = ImGui::GetTime();
  const ImGuiIO& io = ImGui::GetIO();
  const bool near = last_cable_click_valid && (now - last_cable_click_time) <= io.MouseDoubleClickTime &&
                    std::pow(mouse.x - last_cable_click_x, 2.0f) + std::pow(mouse.y - last_cable_click_y, 2.0f) <=
                        io.MouseDoubleClickMaxDist * io.MouseDoubleClickMaxDist;
  last_cable_click_valid = false;
  if (near && last_cable_click_index == cable) {
    if (history != nullptr) history->record("DISCONNECT CABLE");
    if (ed.remove_cable(size_t(cable))) {
      synced = false;
      if (selected_cable != -1) {
        selected_cable = -1;
        if (on_select_cable) on_select_cable(-1);
      }
      if (on_toast) on_toast("DISCONNECTED CABLE");
    }
    return;
  }
  select_cable(cable);
  last_cable_click_valid = true;
  last_cable_click_time = now;
  last_cable_click_x = mouse.x;
  last_cable_click_y = mouse.y;
  last_cable_click_index = cable;
}

void PatchBay::set_input_blocked(bool blocked) {
  Impl& m = *impl_;
  m.input_blocked = blocked;
  if (!blocked) return;
  if (m.drag == Impl::Drag::Wire) {
    m.end_wire();
    m.drag = Impl::Drag::None;
    m.drag_moved = false;
  } else if (m.drag == Impl::Drag::MoveSelected || m.drag == Impl::Drag::GrabArmed) {
    m.cancel_moving();
  } else if (m.drag == Impl::Drag::Marquee || m.drag == Impl::Drag::Pan) {
    m.marquee_active = false;
    m.drag = Impl::Drag::None;
  }
}

void PatchBay::start_grab_selected(CanvasPoint screen) {
  if (impl_->selected.empty()) return;
  impl_->begin_moving(screen);
  impl_->grabbed = 0;
  impl_->grab_recorded = impl_->history != nullptr;
  impl_->drag = Impl::Drag::GrabArmed;
}

bool PatchBay::cable_drag_active() const { return impl_->drag == Impl::Drag::Wire && impl_->wire.active; }

bool PatchBay::drag_active() const { return impl_->drag != Impl::Drag::None; }

std::string PatchBay::cable_drop_text() const { return impl_->drop_text(); }

std::vector<CanvasPoint> PatchBay::cable_preview_points() const {
  if (impl_->drag != Impl::Drag::Wire || !impl_->wire.active) return {};
  return impl_->wire.preview;
}

}
