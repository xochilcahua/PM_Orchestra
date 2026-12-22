// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <imgui.h>
#include <pugl/pugl.h>

namespace pmo::gui {

void pugl_event_to_imgui(PuglView* view, const PuglEvent* event, ImGuiIO& io, float scale);

}
