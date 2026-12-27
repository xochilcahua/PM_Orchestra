// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/gui/ui.h>

struct ImDrawList;

namespace pmo::ui {

enum class PopupKeys { StayWithOpener, Take };

class PopupLayer {
 public:
  PopupLayer(const char* id, const gui::Rect& area, PopupKeys keys);
  ~PopupLayer();
  PopupLayer(const PopupLayer&) = delete;
  PopupLayer& operator=(const PopupLayer&) = delete;

  ImDrawList* draw_list() const { return draw_list_; }

 private:
  ImDrawList* draw_list_ = nullptr;
};

void bring_window_to_front();
void drop_focus();

}
