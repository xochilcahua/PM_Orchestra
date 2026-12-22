// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>

namespace pmo::gui {

void ensure_gl_loader();
void install_gl_tracker();
uint32_t live_gl_objects();

}
