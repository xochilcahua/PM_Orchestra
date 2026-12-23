// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <patchbay/history.h>
#include <patchbay/patch_editor.h>
#include <settings/patch_settings.h>

namespace pmo::ui {

class PatchSettingsBinding {
 public:
  PatchSettingsBinding(PatchEditor& editor, PatchHistory* history = nullptr) : editor_(editor), history_(history) {}

  void set_history(PatchHistory* history) { history_ = history; }
  PatchHistory* history() const { return history_; }

  PatchSettingsPanelResult draw(const char* id, const Rect& rect, const Rect& viewport, PatchSettingsPanelState& state,
                                const Theme& theme, const FontSet& fonts) {
    PatchSettings settings = editor_.patch().settings;
    PatchSettingsCallbacks callbacks;
    callbacks.on_before_change = [this] {
      if (history_ != nullptr) history_->record("EDIT PATCH SETTINGS");
    };
    callbacks.on_change = [this, &settings] {
      Patch patch = editor_.patch();
      patch.settings = settings;
      editor_.replace_patch(patch, false);
    };
    return draw_patch_settings(id, rect, viewport, settings, state, theme, fonts, callbacks);
  }

 private:
  PatchEditor& editor_;
  PatchHistory* history_ = nullptr;
};

}
