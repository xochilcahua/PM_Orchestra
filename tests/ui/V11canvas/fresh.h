// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "rig.h"

#include <settings/app_settings.h>

namespace t18test {

struct StoredSettings {
  StoredSettings(ThemeMode mode, const char* accent) {
    AppSettings settings;
    settings.theme_mode = mode;
    (mode == ThemeMode::Dark ? settings.accent_dark : settings.accent_light) = accent;
    save_user_settings(settings);
  }
};

struct FreshRig : StoredSettings, WindowRig {
  FreshRig(int w, int h, float scale = 1.0f, ThemeMode mode = ThemeMode::Light, const char* accent = "#C93B2B")
      : StoredSettings(mode, accent), WindowRig(w, h, scale, mode, accent) {}
};

}

inline void picture(t17test::WindowRig& rig, const std::string& name) {
  if (const char* folder = std::getenv("PMO_V11_PICTURES")) rig.h().write_png(std::string(folder) + "/" + name + ".png");
}
