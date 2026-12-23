// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/gui/ui.h>
#include <pmo/patch.h>
#include <settings/app_settings.h>
#include "fake_audio_midi_host.h"
#include <settings/patch_settings.h>
#include <tad/font.h>
#include <tad/theme.h>

namespace t8test {

enum class GalleryPage { Compact = 0, Full = 1, Dark = 2 };

struct GalleryScene {
  GalleryPage page = GalleryPage::Compact;
  pmo::ui::Theme theme;
  pmo::ui::FontSet fonts;
  bool fonts_loaded = false;
  pmo::Patch default_patch;
  pmo::Patch low_patch;
  pmo::Patch high_patch;
  pmo::ui::PatchSettingsPanelState patch_default_state;
  pmo::ui::PatchSettingsPanelState patch_low_state;
  pmo::ui::PatchSettingsPanelState patch_high_state;
  pmo::ui::AppSettings app_standalone;
  pmo::ui::AppSettings app_no_device;
  pmo::ui::AppSettings app_plugin;
  FakeAudioMidiHost fake_standalone;
  FakeAudioMidiHost fake_no_device;
  FakeAudioMidiHost fake_plugin;
  pmo::ui::AppSettingsPanelState standalone_state;
  pmo::ui::AppSettingsPanelState no_device_state;
  pmo::ui::AppSettingsPanelState plugin_state;
};

bool init_gallery(GalleryScene& scene, GalleryPage page);
void draw_gallery(GalleryScene& scene, int width, int height);

}
