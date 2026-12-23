// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/gui/ui.h>
#include <tad/font.h>
#include <tad/theme.h>

#include <string>
#include <string_view>

namespace pmo::ui::chrome {

using gui::Rect;

enum class AlertKind { Error, Warning };

struct AlertState {
  bool visible = false;
  AlertKind kind = AlertKind::Error;
  std::string message;
};

void show_alert(AlertState& state, AlertKind kind, std::string_view message);
void clear_alert(AlertState& state);
float alert_banner_height(const Theme& theme);

struct AlertResult {
  bool dismissed = false;
};

AlertResult draw_alert_banner(const char* id, const Rect& rect, const AlertState& state, const Theme& theme,
                              const FontSet& fonts);

}
