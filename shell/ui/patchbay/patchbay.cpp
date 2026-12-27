// SPDX-License-Identifier: GPL-3.0-or-later
#include <patchbay/patchbay_impl.h>

#include <patchbay/menus.h>
#include <patchbay/module_box.h>
#include <patchbay/placement.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace pmo::ui {

using detail::point_in;

namespace {

uint32_t add_starter_module(Patch& patch, const Registry& registry, const char* type, ModuleDensity density) {
  const RegistryEntry* entry = registry.find(type);
  if (entry == nullptr || entry->info == nullptr) return 0;
  uint32_t id = 1;
  for (const PatchModule& m : patch.modules) id = std::max(id, m.id + 1);
  PatchModule m;
  m.id = id;
  m.type = type;
  m.density = density;
  for (const ParamInfo& p : entry->info->params) m.params[p.id] = double(p.def);
  patch.modules.push_back(std::move(m));
  return id;
}

void add_starter_cable(Patch& patch, uint32_t from, const char* outlet, uint32_t to, const char* inlet,
                       const char* param = nullptr) {
  PatchCable c;
  c.from.module = from;
  c.from.outlet = outlet != nullptr ? outlet : "";
  c.to.module = to;
  c.to.inlet = inlet != nullptr ? inlet : "";
  c.to.param = param != nullptr ? param : "";
  c.amount = 1.0;
  patch.cables.push_back(std::move(c));
}

Patch make_starter_patch(StarterPatch kind, const Registry& registry) {
  Patch p;
  if (kind == StarterPatch::Synthesizer) {
    p.name = "NEW SYNTHESIZER";
    const uint32_t ni = add_starter_module(p, registry, "note_in", ModuleDensity::Minimal);
    const uint32_t osc = add_starter_module(p, registry, "analog_osc", ModuleDensity::Compact);
    const uint32_t env = add_starter_module(p, registry, "envelope", ModuleDensity::Compact);
    const uint32_t vca = add_starter_module(p, registry, "vca", ModuleDensity::Compact);
    const uint32_t mix = add_starter_module(p, registry, "voice_mix", ModuleDensity::Minimal);
    const uint32_t out = add_starter_module(p, registry, "audio_out", ModuleDensity::Minimal);
    place_columns(p, {{ni}, {osc, env}, {vca}, {mix}, {out}}, registry);
    add_starter_cable(p, ni, "pitch", osc, "pitch");
    add_starter_cable(p, ni, "gate", env, "gate");
    add_starter_cable(p, osc, "out", vca, "in");
    add_starter_cable(p, env, "out", vca, nullptr, "gain");
    add_starter_cable(p, vca, "out", mix, "left");
    add_starter_cable(p, mix, "left", out, "left");
    add_starter_cable(p, mix, "right", out, "right");
  } else if (kind == StarterPatch::AudioEffect) {
    p.name = "NEW AUDIO EFFECT";
    const uint32_t in = add_starter_module(p, registry, "audio_in", ModuleDensity::Minimal);
    const uint32_t eq = add_starter_module(p, registry, "eq", ModuleDensity::Compact);
    const uint32_t rev = add_starter_module(p, registry, "reverb", ModuleDensity::Compact);
    const uint32_t out = add_starter_module(p, registry, "audio_out", ModuleDensity::Minimal);
    place_columns(p, {{in}, {eq}, {rev}, {out}}, registry);
    add_starter_cable(p, in, "left", eq, "left");
    add_starter_cable(p, in, "right", eq, "right");
    add_starter_cable(p, eq, "left", rev, "left");
    add_starter_cable(p, eq, "right", rev, "right");
    add_starter_cable(p, rev, "left", out, "left");
    add_starter_cable(p, rev, "right", out, "right");
  } else {
    p.name = "NEW MIDI TOOL";
    const uint32_t ni = add_starter_module(p, registry, "note_in", ModuleDensity::Minimal);
    const uint32_t lfo = add_starter_module(p, registry, "lfo", ModuleDensity::Compact);
    const uint32_t osc = add_starter_module(p, registry, "analog_osc", ModuleDensity::Compact);
    const uint32_t env = add_starter_module(p, registry, "envelope", ModuleDensity::Compact);
    const uint32_t filt = add_starter_module(p, registry, "filter", ModuleDensity::Compact);
    const uint32_t vca = add_starter_module(p, registry, "vca", ModuleDensity::Compact);
    const uint32_t mix = add_starter_module(p, registry, "voice_mix", ModuleDensity::Minimal);
    const uint32_t out = add_starter_module(p, registry, "audio_out", ModuleDensity::Minimal);
    place_columns(p, {{ni, lfo}, {osc, env}, {filt}, {vca}, {mix}, {out}}, registry);
    add_starter_cable(p, ni, "pitch", osc, "pitch");
    add_starter_cable(p, ni, "gate", env, "gate");
    add_starter_cable(p, ni, "velocity", env, "velocity");
    add_starter_cable(p, env, "out", vca, nullptr, "gain");
    add_starter_cable(p, osc, "out", filt, "in");
    add_starter_cable(p, lfo, "out", filt, nullptr, "cutoff");
    add_starter_cable(p, filt, "out", vca, "in");
    add_starter_cable(p, vca, "out", mix, "left");
    add_starter_cable(p, mix, "left", out, "left");
    add_starter_cable(p, mix, "right", out, "right");
  }
  return p;
}

constexpr float kRevealMargin = 12.0f;

}

PatchBay::Impl::Impl(PatchEditor& e, const Theme& t, const FontSet& f) : ed(e), theme(t), fonts(f) {}

CanvasBox* PatchBay::Impl::find_box_mut(uint32_t module) {
  for (CanvasBox& b : boxes)
    if (b.module == module) return &b;
  return nullptr;
}

const PatchModule* PatchBay::Impl::find_patch_module(uint32_t module) const {
  for (const PatchModule& m : ed.patch().modules)
    if (m.id == module) return &m;
  return nullptr;
}

void PatchBay::Impl::sync() {
  boxes = layout_canvas_boxes(ed.patch(), ed.registry());
  for (CanvasBox& b : boxes) {
    const auto eit = errors.find(b.module);
    if (eit == errors.end() || eit->second.empty()) continue;
    const PatchModule* m = find_patch_module(b.module);
    const ModuleInfo* info = ed.info_of(b.module);
    if (m == nullptr || info == nullptr) continue;
    const float shift = module_box_error_shift(*m, *info, b.density, eit->second, b.world.w());
    shift_module_box_for_error(b, shift);
  }
  revision = ed.layout_revision();
  synced = true;
  std::erase_if(selected, [&](uint32_t id) {
    return std::none_of(boxes.begin(), boxes.end(), [&](const CanvasBox& b) { return b.module == id; });
  });
  if (selected_cable >= int(ed.patch().cables.size())) selected_cable = -1;
}

Rect PatchBay::Impl::open_area() const { return uncovered.w() > 0.0f && uncovered.h() > 0.0f ? uncovered : viewport; }

void PatchBay::Impl::fit() {
  const Rect area = open_area();
  if (area.w() <= 0.0f || area.h() <= 0.0f) return;
  view = fit_canvas_view(boxes, area, theme.scale());
  if (boxes.empty()) return;
  view.pan_x += area.x0 - viewport.x0;
  view.pan_y += area.y0 - viewport.y0;
  fitted_view = view;
  fitted_viewport = viewport;
  fitted_scale = theme.scale();
}

bool PatchBay::Impl::window_changed_since_fit() const {
  return fitted_scale > 0.0f && view.zoom == fitted_view.zoom && view.pan_x == fitted_view.pan_x &&
         view.pan_y == fitted_view.pan_y &&
         (viewport.w() != fitted_viewport.w() || viewport.h() != fitted_viewport.h() ||
          theme.scale() != fitted_scale);
}

void PatchBay::Impl::zoom_at(CanvasPoint screen, float factor) {
  const CanvasPoint world = canvas_to_world(view, viewport, theme.scale(), screen);
  view.zoom = std::clamp(view.zoom * factor, kCanvasZoomMin, kCanvasZoomMax);
  view.pan_x = screen.x - viewport.x0 - world.x * view.zoom * theme.scale();
  view.pan_y = screen.y - viewport.y0 - world.y * view.zoom * theme.scale();
}

void PatchBay::Impl::load_starter(StarterPatch kind) {
  if (on_starter) {
    on_starter(kind);
    return;
  }
  ed.replace_patch(make_starter_patch(kind, ed.registry()));
  selected.clear();
  selected_cable = -1;
  end_wire();
  tooltip.visible = false;
  drag = Drag::None;
  moving.clear();
  sync();
  fit();
  if (on_toast) on_toast("LOADED PATCH");
}

PatchBay::PatchBay(PatchEditor& editor, const Theme& theme, const FontSet& fonts)
    : impl_(std::make_unique<Impl>(editor, theme, fonts)) {
  impl_->menus = std::make_unique<PatchMenuController>(editor, *this);
  impl_->menus->set_on_status([this](std::string_view text) {
    if (impl_->on_toast) impl_->on_toast(text);
  });
  impl_->menus->set_on_open_editor([this](uint32_t id) {
    if (impl_->on_open_editor) impl_->on_open_editor(id);
  });
}

PatchBay::~PatchBay() = default;

void PatchBay::set_on_load_starter(std::function<void(StarterPatch)> f) { impl_->on_starter = std::move(f); }
void PatchBay::set_on_toast(std::function<void(std::string_view)> f) { impl_->on_toast = std::move(f); }
void PatchBay::set_on_open_editor(std::function<void(uint32_t)> f) { impl_->on_open_editor = std::move(f); }
void PatchBay::set_on_select_cable(std::function<void(int)> f) { impl_->on_select_cable = std::move(f); }
void PatchBay::set_on_add_module_and_connect(std::function<void(CanvasPoint, CableDragAnchor)> f) {
  impl_->on_add_module_and_connect = std::move(f);
}

void PatchBay::set_graphics_budget(double ms) { impl_->graphics.set_budget(ms); }
bool PatchBay::take_graphics_pending() {
  const bool pending = std::exchange(impl_->graphics_pending, false);
  return pending || impl_->taps.has_pending();
}
size_t PatchBay::graphic_builds() const { return impl_->graphics.builds(); }
void PatchBay::set_meter(const MeterFeed* meter) { impl_->meter = meter; }
void PatchBay::set_taps(std::shared_ptr<TapHub> taps) { impl_->taps.set_hub(std::move(taps)); }
void PatchBay::clear_watched() { impl_->taps.clear_watched(); }
void PatchBay::set_history(PatchHistory* history) {
  impl_->history = history;
  if (impl_->menus) impl_->menus->set_history(history);
}

void PatchBay::set_snap_to_grid(bool on) { impl_->snap = on; }
bool PatchBay::snap_to_grid() const { return impl_->snap; }

void PatchBay::set_commands(PatchCommands* commands) {
  impl_->commands = commands;
  if (impl_->menus) impl_->menus->set_commands(commands);
}

const ModuleInfo* PatchBay::module_info(uint32_t module) const { return impl_->ed.info_of(module); }

void PatchBay::set_module_error(uint32_t module, std::string error) {
  impl_->errors[module] = std::move(error);
  impl_->synced = false;
}

void PatchBay::clear_module_error(uint32_t module) {
  impl_->errors.erase(module);
  impl_->synced = false;
}

std::string_view PatchBay::module_error(uint32_t module) const {
  const auto it = impl_->errors.find(module);
  return it == impl_->errors.end() ? std::string_view() : std::string_view(it->second);
}

CanvasView PatchBay::view() const { return impl_->view; }
void PatchBay::set_view(CanvasView view) { impl_->view = clamp_canvas_view(view); }
ZoomLevel PatchBay::zoom_level() const { return ::pmo::ui::zoom_level(impl_->view.zoom); }
const Rect& PatchBay::viewport() const { return impl_->viewport; }
const std::vector<CanvasBox>& PatchBay::boxes() const { return impl_->boxes; }

const std::vector<CanvasBox>& PatchBay::current_boxes() {
  if (!impl_->synced || impl_->revision != impl_->ed.layout_revision()) impl_->sync();
  return impl_->boxes;
}

void PatchBay::set_arranging(bool on) { impl_->arranging = on; }

bool PatchBay::arranging() const { return impl_->arranging; }

void PatchBay::keep_modules_in_view() {
  const Rect shown = visible_world();
  const auto in_view = [&](const CanvasBox& box) {
    const Rect& r = box.world;
    return r.x1 > shown.x0 && r.x0 < shown.x1 && r.y1 > shown.y0 && r.y0 < shown.y1;
  };
  if (std::ranges::none_of(current_boxes(), in_view)) fit_on_next_draw();
}

const CanvasBox* PatchBay::find_box(uint32_t module) const {
  for (const CanvasBox& b : impl_->boxes)
    if (b.module == module) return &b;
  return nullptr;
}

Rect PatchBay::box_rect_screen(uint32_t module) const {
  const CanvasBox* b = find_box(module);
  if (b == nullptr) return {};
  return canvas_rect_to_screen(b->world, impl_->view, impl_->viewport, impl_->theme.scale());
}

Rect PatchBay::port_rect_screen(uint32_t module, PortKind kind, std::string_view port) const {
  const CanvasBox* b = find_box(module);
  if (b == nullptr) return {};
  const std::vector<CanvasPort>* list = kind == PortKind::Inlet    ? &b->inlets
                                        : kind == PortKind::Outlet ? &b->outlets
                                                                   : &b->parameters;
  for (const CanvasPort& p : *list)
    if (p.id == port)
      return canvas_rect_to_screen(p.pin, impl_->view, impl_->viewport, impl_->theme.scale());
  return {};
}

CanvasPoint PatchBay::port_center_screen(uint32_t module, PortKind kind, std::string_view port) const {
  const CanvasBox* b = find_box(module);
  if (b == nullptr) return {};
  const std::vector<CanvasPort>* list = kind == PortKind::Inlet    ? &b->inlets
                                        : kind == PortKind::Outlet ? &b->outlets
                                                                   : &b->parameters;
  for (const CanvasPort& p : *list)
    if (p.id == port) return canvas_to_screen(impl_->view, impl_->viewport, impl_->theme.scale(), p.center);
  return {};
}

CanvasHit PatchBay::hit_test(CanvasPoint screen) const {
  return hit_test_canvas(impl_->boxes, impl_->view, impl_->viewport, impl_->theme.scale(), screen);
}

CanvasPoint PatchBay::client_to_world(CanvasPoint screen) const {
  return canvas_to_world(impl_->view, impl_->viewport, impl_->theme.scale(), screen);
}

CanvasPoint PatchBay::world_to_client(CanvasPoint world) const {
  return canvas_to_screen(impl_->view, impl_->viewport, impl_->theme.scale(), world);
}

void PatchBay::fit_view() {
  if (!impl_->synced || impl_->revision != impl_->ed.layout_revision()) impl_->sync();
  impl_->fit();
}

void PatchBay::fit_on_next_draw() { impl_->fit_wanted = true; }

void PatchBay::set_uncovered_area(const Rect& area) { impl_->uncovered = area; }

Rect PatchBay::uncovered_area() const { return impl_->open_area(); }

void PatchBay::zoom_at(CanvasPoint screen, float factor) {
  if (!(factor > 0.0f) || !std::isfinite(factor)) return;
  impl_->zoom_at(screen, factor);
}

CanvasPoint PatchBay::place_in_view(CanvasPoint world, std::string_view type) const {
  const RegistryEntry* entry = impl_->ed.registry().find(type);
  const Rect area = impl_->open_area();
  if (entry == nullptr || entry->info == nullptr || area.w() <= 0.0f || area.h() <= 0.0f) return world;
  PatchModule probe;
  probe.type = std::string(type);
  const CanvasSize size = module_reserved_size(probe, impl_->ed.registry());
  const Rect free = visible_world();
  const Rect shown = canvas_rect_to_world(area, impl_->view, impl_->viewport, impl_->theme.scale());
  CanvasPoint wanted = world;
  if (!point_in(shown, world.x + kPointerInset.x, world.y + kPointerInset.y))
    wanted = {std::max(free.x0, std::min(world.x, free.x1 - size.width)),
              std::max(free.y0, std::min(world.y, free.y1 - size.height))};
  return nearest_free_place(impl_->ed.patch(), impl_->ed.registry(), type, wanted, impl_->grid_step());
}

Rect PatchBay::visible_world() const {
  const Rect area = impl_->open_area();
  const float s = impl_->theme.scale();
  const float margin = kRevealMargin * s;
  return canvas_rect_to_world({area.x0 + margin, area.y0 + margin, area.x1 - margin, area.y1 - margin}, impl_->view,
                              impl_->viewport, s);
}

void PatchBay::reveal_module(uint32_t module) {
  Impl& m = *impl_;
  if (!m.synced || m.revision != m.ed.layout_revision()) m.sync();
  const CanvasBox* box = find_box(module);
  const Rect area = m.open_area();
  if (box == nullptr || area.w() <= 0.0f || area.h() <= 0.0f) return;
  const Rect r = canvas_rect_to_screen(box->world, m.view, m.viewport, m.theme.scale());
  const float margin = kRevealMargin * m.theme.scale();
  auto shift = [margin](float lo, float hi, float area_lo, float area_hi) {
    const float d = std::min(0.0f, area_hi - margin - hi);
    return lo + d < area_lo + margin ? area_lo + margin - lo : d;
  };
  m.view.pan_x += shift(r.x0, r.x1, area.x0, area.x1);
  m.view.pan_y += shift(r.y0, r.y1, area.y0, area.y1);
}

void PatchBay::reset_view() { impl_->view = {0.0f, 0.0f, 1.0f}; }

void PatchBay::load_starter(StarterPatch kind) { impl_->load_starter(kind); }

}
