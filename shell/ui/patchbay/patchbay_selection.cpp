// SPDX-License-Identifier: GPL-3.0-or-later
#include <patchbay/patchbay_impl.h>

#include <set>
#include <utility>
#include <vector>

namespace pmo::ui {

void PatchBay::Impl::select_clicked(uint32_t module, bool shift) {
  clear_cable_selection();
  if (shift) {
    if (selected.contains(module))
      selected.erase(module);
    else
      selected.insert(module);
    return;
  }
  if (!selected.contains(module)) {
    selected.clear();
    selected.insert(module);
  }
}

void PatchBay::Impl::clear_cable_selection() {
  if (selected_cable == -1) return;
  selected_cable = -1;
  if (on_select_cable) on_select_cable(-1);
}

void PatchBay::Impl::select_cable(int index) {
  if (index < -1 || (index >= 0 && size_t(index) >= ed.patch().cables.size())) index = -1;
  if (selected_cable == index) return;
  selected_cable = index;
  if (index >= 0) selected.clear();
  if (on_select_cable) on_select_cable(selected_cable);
}

void PatchBay::select_all() {
  impl_->selected.clear();
  for (const CanvasBox& b : impl_->boxes) impl_->selected.insert(b.module);
}

void PatchBay::clear_selection() { impl_->selected.clear(); }

const std::set<uint32_t>& PatchBay::selected_modules() const { return impl_->selected; }

void PatchBay::set_selected_modules(std::set<uint32_t> selected) { impl_->selected = std::move(selected); }

int PatchBay::selected_cable() const { return impl_->selected_cable; }

void PatchBay::set_selected_cable(int index) {
  if (index < -1 || (index >= 0 && size_t(index) >= impl_->ed.patch().cables.size())) index = -1;
  impl_->selected_cable = index;
  if (index >= 0) impl_->selected.clear();
}

const CableRouteResult& PatchBay::cable_routes() const { return impl_->cable_router.result(); }

int PatchBay::hit_test_cable(CanvasPoint screen) const {
  const CanvasPoint world = canvas_to_world(impl_->view, impl_->viewport, impl_->theme.scale(), screen);
  return hit_test_cables(impl_->cable_router.result(), world);
}

std::vector<CanvasPoint> PatchBay::cable_points_screen(size_t index) const {
  std::vector<CanvasPoint> out;
  const auto& routes = impl_->cable_router.result().routes;
  if (index >= routes.size()) return out;
  out.reserve(routes[index].points.size());
  for (const CanvasPoint& p : routes[index].points)
    out.push_back(canvas_to_screen(impl_->view, impl_->viewport, impl_->theme.scale(), p));
  return out;
}

}
