// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <controlbay/deck.h>
#include <controlbay/layouts.h>
#include <patchbay/patch_editor.h>
#include <tad/scroll.h>

#include <functional>
#include <memory>
#include <string_view>

namespace pmo {
class LiveControllers;
}

namespace pmo::ui {

class MeterFeed;
class PatchHistory;

class ControlBay {
 public:
  explicit ControlBay(PatchEditor& editor) : ed_(editor) {}
  void draw(float x, float y, float w, float h);

 private:
  PatchEditor& ed_;
};

struct ControlBayViewState {
  bool inspector_open = true;
  int selected_slot = -1;
  float scroll_y = 0.0f;
  ScrollbarDrag scrollbar;
  PerformanceDeckState deck;
  std::function<void(int)> on_select;
};

class ControlBayView {
 public:
  ControlBayView(PatchEditor& editor, const Theme& theme, const FontSet& fonts, const MeterFeed* meter = nullptr,
                 pmo::LiveControllers* controllers = nullptr);
  ~ControlBayView();
  ControlBayView(const ControlBayView&) = delete;
  ControlBayView& operator=(const ControlBayView&) = delete;

  void draw(const char* id, const Rect& stage, const Rect& viewport, bool inspector_open);
  void set_history(PatchHistory* history);
  void draw(const char* id, const Rect& stage, const Rect& viewport) {
    draw(id, stage, viewport, state_.inspector_open);
  }
  void cancel_drag();
  void set_input_blocked(bool blocked);
  bool popup_open() const;

  ControlBayViewState& state() { return state_; }
  const ControlBayViewState& state() const { return state_; }
  const ControlBayLayout& layout() const { return layout_; }

 private:
  ControlBayViewState state_;
  ControlBayLayout layout_;
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}
