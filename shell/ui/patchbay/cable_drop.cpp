// SPDX-License-Identifier: GPL-3.0-or-later
#include <patchbay/cable_drop.h>

#include <patchbay/bypass.h>

#include <algorithm>
#include <span>
#include <vector>

namespace pmo::ui {

namespace {

const PortInfo* find_port(std::span<const PortInfo> ports, std::string_view id) {
  const auto at = std::ranges::find_if(ports, [&](const PortInfo& p) { return id == p.id; });
  return at == ports.end() ? nullptr : &*at;
}

std::optional<CableEndpoint> free_inlet_for(const PatchEditor& editor, const CableEndpoint& outlet, uint32_t module) {
  const ModuleInfo* info = editor.info_of(module);
  if (info == nullptr) return std::nullopt;
  std::vector<const PortInfo*> free;
  for (const PortInfo& p : info->inlets)
    if (cables_into(editor.patch(), module, p.id, "").empty()) free.push_back(&p);
  if (free.empty()) return std::nullopt;
  const std::string wanted = port_label(editor, outlet);
  auto best = std::ranges::find_if(free, [&](const PortInfo* p) { return outlet.port == p->id || wanted == p->label; });
  if (best == free.end()) best = std::ranges::find_if(free, [](const PortInfo* p) { return p->copies < 0; });
  if (best == free.end()) best = free.begin();
  return CableEndpoint{module, PortKind::Inlet, (*best)->id};
}

std::optional<CableEndpoint> outlet_for(const PatchEditor& editor, const CableEndpoint& inlet, uint32_t module) {
  const ModuleInfo* info = editor.info_of(module);
  if (info == nullptr || info->outlets.empty()) return std::nullopt;
  const PortInfo* same = find_port(info->outlets, inlet.port);
  return CableEndpoint{module, PortKind::Outlet, same != nullptr ? same->id : info->outlets.front().id};
}

CableDrop refused(std::string reason) {
  CableDrop drop;
  drop.kind = CableDrop::Kind::Refused;
  drop.reason = std::move(reason);
  return drop;
}

CableDrop drop_on_port(const PatchEditor& editor, const CableEndpoint& anchor, std::optional<size_t> carried,
                       const CableEndpoint& target) {
  CableConnection connection = resolve_cable_connection(editor, anchor, target);
  if (!connection.ok) return refused(connection.reason);
  CableDrop drop;
  drop.landing = target;
  std::set<size_t> there = cables_into(editor.patch(), connection.to_module, connection.to_inlet, connection.to_param);
  if (carried && there.contains(*carried)) {
    drop.kind = CableDrop::Kind::Unchanged;
    return drop;
  }
  if (there.size() == 1 && !carried) {
    const PatchCable& old = editor.patch().cables[*there.begin()];
    if (old.from.module == connection.from_module && old.from.outlet == connection.from_outlet) {
      drop.kind = CableDrop::Kind::Unchanged;
      drop.reason = "Already connected";
      return drop;
    }
  }
  drop.kind = CableDrop::Kind::Connect;
  drop.connection = std::move(connection);
  drop.replaced = std::move(there);
  return drop;
}

CableDrop drop_on_module(const PatchEditor& editor, const CableEndpoint& anchor, std::optional<size_t> carried,
                         uint32_t module) {
  const std::string name = bypass_module_label(editor, module);
  if (carried && editor.patch().cables[*carried].to.module == module) {
    CableDrop drop;
    drop.kind = CableDrop::Kind::Unchanged;
    return drop;
  }
  if (module == anchor.module) return refused("Drop on an Inlet to connect " + name + " to itself");
  if (anchor.kind == PortKind::Outlet) {
    const std::optional<CableEndpoint> inlet = free_inlet_for(editor, anchor, module);
    return inlet ? drop_on_port(editor, anchor, carried, *inlet) : refused("No free Inlet on " + name);
  }
  const bool parameter = anchor.kind == PortKind::Parameter;
  if (!cables_into(editor.patch(), anchor.module, parameter ? "" : anchor.port, parameter ? anchor.port : "").empty())
    return refused(port_label(editor, anchor) + " has Cables. Drop on an Outlet to replace them");
  const std::optional<CableEndpoint> outlet = outlet_for(editor, anchor, module);
  return outlet ? drop_on_port(editor, anchor, carried, *outlet) : refused("No Outlet on " + name);
}

}

std::string port_label(const PatchEditor& editor, const CableEndpoint& end) {
  const ModuleInfo* info = editor.info_of(end.module);
  if (info == nullptr) return end.port;
  if (end.kind == PortKind::Parameter) {
    for (const ParamInfo& p : info->params)
      if (end.port == p.id) return p.label;
    return end.port;
  }
  const PortInfo* port = find_port(end.kind == PortKind::Outlet ? info->outlets : info->inlets, end.port);
  return port != nullptr ? port->label : end.port;
}

CableDrop plan_cable_drop(const PatchEditor& editor, const CableEndpoint& anchor, std::optional<size_t> carried,
                          const CanvasHit& hit) {
  if (hit.kind == HitKind::Port)
    return drop_on_port(editor, anchor, carried, {hit.module, hit.port_kind, hit.port});
  if (hit.kind == HitKind::Box) return drop_on_module(editor, anchor, carried, hit.module);
  return {};
}

std::set<size_t> cables_into(const Patch& patch, uint32_t module, std::string_view inlet, std::string_view param) {
  std::set<size_t> found;
  for (size_t i = 0; i < patch.cables.size(); ++i) {
    const PatchCable& c = patch.cables[i];
    if (c.to.module == module && c.to.param == param && (!param.empty() || c.to.inlet == inlet)) found.insert(i);
  }
  return found;
}

std::string replaced_cables_text(const PatchEditor& editor, const std::set<size_t>& replaced) {
  if (replaced.size() != 1) return std::to_string(replaced.size()) + " Cables";
  const PatchCable& c = editor.patch().cables[*replaced.begin()];
  return bypass_module_label(editor, c.from.module) + " " +
         port_label(editor, {c.from.module, PortKind::Outlet, c.from.outlet});
}

}
