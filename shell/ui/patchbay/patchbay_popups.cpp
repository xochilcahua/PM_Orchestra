// SPDX-License-Identifier: GPL-3.0-or-later
#include <patchbay/patchbay_impl.h>

#include <patchbay/menus.h>
#include <patchbay/port_help.h>

#include <imgui.h>
#include <tad/popups.h>

#include <functional>
#include <utility>
#include <vector>

namespace pmo::ui {

using detail::point_in;

namespace {

constexpr float kPortTooltipSeconds = 0.35f;

}

void PatchBay::Impl::draw_modulation_tooltip(bool reachable) {
  if (!reachable || drag != Drag::None || hovered_modulation.empty()) {
    hide_tooltip(modulation_tooltip);
    return;
  }
  draw_tooltip("patchbay/modulation_tooltip", modulation_tooltip, hovered_mark, hovered_modulation, theme, fonts,
               viewport);
}

void PatchBay::Impl::draw_port_tooltip(bool reachable) {
  const ImGuiIO& io = ImGui::GetIO();
  const CanvasPoint mouse{io.MousePos.x, io.MousePos.y};
  const bool resting = reachable && drag == Drag::None && !io.MouseDown[0] && point_in(viewport, mouse.x, mouse.y);
  const CanvasHit over =
      resting ? hit_test_canvas(boxes, view, viewport, theme.scale(), mouse, kCanvasPortRadius) : CanvasHit{};
  const bool same = over.kind == HitKind::Port && hovered_port.kind == HitKind::Port &&
                    over.module == hovered_port.module && over.port_kind == hovered_port.port_kind &&
                    over.port == hovered_port.port;
  port_hover_seconds = same ? port_hover_seconds + io.DeltaTime : 0.0f;
  hovered_port = over;
  const ModuleInfo* info = same ? ed.info_of(over.module) : nullptr;
  if (info == nullptr || port_hover_seconds < kPortTooltipSeconds) {
    hide_tooltip(port_tooltip);
    return;
  }
  const Rect target{mouse.x - 1.0f, mouse.y - 1.0f, mouse.x + 1.0f, mouse.y + 1.0f};
  draw_tooltip("patchbay/port_tooltip", port_tooltip, target, port_help(*info, over.port_kind, over.port), theme,
               fonts, viewport);
}

void PatchBay::set_module_menu_extension(std::function<void(std::vector<MenuItem>&, uint32_t)> handler) {
  impl_->module_extension = std::move(handler);
  if (impl_->menus) {
    impl_->menus->set_module_extension([this](std::vector<MenuItem>& items, uint32_t id) {
      if (impl_->module_extension) impl_->module_extension(items, id);
    });
  }
}

void PatchBay::open_add_module_modal(CanvasPoint screen, bool connect, CableDragAnchor anchor) {
  if (impl_->menus) impl_->menus->open_add(screen.x, screen.y, connect, anchor);
}

bool PatchBay::add_module_modal_open() const { return impl_->menus && impl_->menus->add_modal_open(); }

void PatchBay::close_add_module_modal() {
  if (impl_->menus) impl_->menus->close_add();
}

bool PatchBay::context_menu_open() const { return impl_->menus && impl_->menus->context_open(); }
bool PatchBay::popup_open() const { return impl_->controls.any_open(); }

void PatchBay::close_context_menu() {
  if (impl_->menus) impl_->menus->close_context();
}

const std::vector<MenuItem>& PatchBay::context_menu_items() const {
  static const std::vector<MenuItem> empty;
  return impl_->menus ? impl_->menus->items() : empty;
}

}
