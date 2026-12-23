// SPDX-License-Identifier: GPL-3.0-or-later
#include <inspector/bypass.h>

#include <inspector/inspector.h>
#include <patchbay/bypass.h>
#include <patchbay/history.h>

#include <tad/popups.h>
#include <tad/tokens.h>

#include <imgui.h>

#include <utility>

namespace pmo::ui {

std::function<float(uint32_t, float, float, float, const Theme&, const FontSet&)> make_bypass_row(
    PatchEditor& editor, PatchHistory* history, std::function<void(std::string_view)> toast) {
  return [&editor, history, toast = std::move(toast)](uint32_t module, float x, float y, float width,
                                                       const Theme& theme, const FontSet& fonts) -> float {
    const PatchModule* module_state = editor.find_module(module);
    if (module_state == nullptr) return 0.0f;
    const float control_h = inspector_line_h(theme.font_size(FontSize::Micro));
    const float height = inspector_row_height(theme, control_h);
    const gui::Rect row{x, y, x + width, y + height};
    const bool allowed = module_can_bypass(editor, module);
    const bool bypassed = module_state->bypass.value_or(false);
    InspectorRowSpec spec;
    spec.base = "inspector/bypass";
    spec.key = "STATE:";
    spec.control_height = control_h;
    spec.draw_value = [&editor, history, toast, module, allowed, bypassed, &theme,
                       &fonts](const gui::Rect& value) {
      bool checked = bypassed;
      if (draw_checkbox("inspector/bypass/check", value, "BYPASS (D)", &checked, theme, fonts, !allowed)) {
        const BypassToggle result = toggle_bypass(editor, history, {module});
        if (result.changed && toast) toast(result.message);
      }
    };
    ImDrawList* dl = ImGui::GetWindowDrawList();
    inspector_draw_row(row, spec, theme, fonts, dl);
    return height;
  };
}

}
