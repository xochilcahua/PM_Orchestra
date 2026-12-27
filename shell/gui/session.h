// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <file_state.h>

#include <string_view>

namespace pmo::gui {

bool save_session(std::string_view state, const ui::FileState& file, bool unsaved);
ui::FileState load_session(std::string_view state, std::string_view current_text, bool empty_patch);

}
