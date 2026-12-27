// SPDX-License-Identifier: GPL-3.0-or-later
#include <graphics/graphic.h>

#include <algorithm>

namespace pmo::ui {

namespace {

constexpr float kGrabRadius = 7.0f;
constexpr float kFineFactor = 0.1f;

}

bool drag_graphic_handles(const std::string& name, uint32_t module, const Rect& frame, float scale,
                          const ModuleGraphic& graphic, GraphicDrag& drag, const GraphicEdit& edit) {
  const Rect plot = graphic_plot_area(frame, scale);
  const float grab = kGrabRadius * scale;
  bool taken = false;
  for (size_t i = graphic.handles.size(); i-- > 0;) {
    const GraphicHandle& handle = graphic.handles[i];
    const ParamInfo* x_info = edit.info(handle.x_param);
    const ParamInfo* y_info = edit.info(handle.y_param);
    if (x_info == nullptr || y_info == nullptr) continue;
    const ImVec2 at{plot.x0 + handle.at.x * plot.w(), plot.y1 - handle.at.y * plot.h()};
    const std::string id = name + "/handle/" + handle.x_param;
    pmo::gui::name_rect(id.c_str(), {at.x - grab, at.y - grab, at.x + grab, at.y + grab});
    ImGui::SetCursorScreenPos({at.x - grab, at.y - grab});
    ImGui::PushID(id.c_str());
    ImGui::InvisibleButton("##handle", {2.0f * grab, 2.0f * grab});
    ImGui::PopID();
    const bool mine = drag.module == module && drag.handle == int(i);
    if (ImGui::IsItemHovered() || ImGui::IsItemActive()) {
      taken = true;
      ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
    }
    if (ImGui::IsItemActivated()) {
      drag = {module, int(i), false, edit.value(handle.x_param), edit.value(handle.y_param)};
      continue;
    }
    if (!mine) continue;
    if (!ImGui::IsItemActive()) {
      drag = {};
      continue;
    }
    const ImGuiIO& io = ImGui::GetIO();
    if ((io.MouseDelta.x == 0.0f && io.MouseDelta.y == 0.0f) || plot.w() < 1.0f || plot.h() < 1.0f) continue;
    const float speed = io.KeyShift ? kFineFactor : 1.0f;
    const auto moved = [&](double& value, const ParamInfo& info, float share) {
      const double next = std::clamp(value + double(share * speed), double(info.min), double(info.max));
      const bool changed = next != value;
      value = next;
      return changed;
    };
    const bool x_moved = moved(drag.x_value, *x_info, io.MouseDelta.x / plot.w() * handle.x_span);
    const bool y_moved = moved(drag.y_value, *y_info, -io.MouseDelta.y / plot.h() * handle.y_span);
    if (!x_moved && !y_moved) continue;
    if (!drag.recorded) edit.before(x_moved ? handle.x_param : handle.y_param);
    drag.recorded = true;
    if (x_moved) edit.change(handle.x_param, drag.x_value);
    if (y_moved) edit.change(handle.y_param, drag.y_value);
  }
  return taken;
}

}
