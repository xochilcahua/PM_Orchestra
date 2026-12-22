// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <patchbay/patch_editor.h>

namespace pmo::ui {

class ControlBay {
 public:
  explicit ControlBay(PatchEditor& editor) : ed_(editor) {}
  void draw(float x, float y, float w, float h);

 private:
  PatchEditor& ed_;
};

}
