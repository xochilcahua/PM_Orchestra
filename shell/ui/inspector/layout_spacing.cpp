// SPDX-License-Identifier: GPL-3.0-or-later
#include <inspector/layout_spacing.h>

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace pmo::ui {

namespace {

constexpr float kSliderHeight = 36.0f;
constexpr const char* kName = "inspector/layout_spacing";

ValueSpec percent_spec() {
  ValueSpec spec;
  spec.id = "layout_spacing";
  spec.min = 0.0;
  spec.max = 100.0;
  spec.default_value = 50.0;
  spec.display_unit = "%";
  spec.type = "float";
  return spec;
}

}

float LayoutSpacing::height(const Theme& theme) const { return kSliderHeight * theme.scale(); }

bool LayoutSpacing::layout_changed_elsewhere() const { return editor_.layout_revision() != layout_seen_; }

void LayoutSpacing::stop() {
  close();
  slider_.dragging = false;
  slider_.drag_moved = false;
  slider_.drag_before = false;
  bay_.set_arranging(false);
  if (active_id_ != 0 && ImGui::GetActiveID() == active_id_) ImGui::ClearActiveID();
  active_id_ = 0;
}

void LayoutSpacing::after_frame(bool mouse_held) {
  if (!mouse_held || !drawn_) stop();
  if (!drawn_) slider_.editing = false;
  drawn_ = false;
}

bool LayoutSpacing::take_change() { return std::exchange(changed_, false); }

void LayoutSpacing::begin(int percent) {
  close();
  open_ = true;
  moved_ = false;
  percent_before_ = percent;
  places_before_ = module_places(editor_.patch());
  layout_seen_ = editor_.layout_revision();
}

void LayoutSpacing::apply(int& percent, int wanted) {
  percent = std::clamp(wanted, 0, 100);
  commands_.set_layout_spacing(percent);
  if (!commands_.respace(!moved_)) return;
  if (!moved_) bay_.keep_modules_in_view();
  moved_ = true;
  layout_seen_ = editor_.layout_revision();
}

void LayoutSpacing::close() {
  if (!open_) return;
  open_ = false;
  const bool same_percent = commands_.layout_spacing() == percent_before_;
  if (!same_percent) changed_ = true;
  const bool nothing_new = same_percent || module_places(editor_.patch()) == places_before_;
  if (moved_ && nothing_new && !layout_changed_elsewhere()) {
    editor_.move_modules(places_before_);
    history_.take_back();
  }
  history_.keep();
}

void LayoutSpacing::cancel(int& percent) {
  if (open_) {
    percent = percent_before_;
    commands_.set_layout_spacing(percent);
  }
  stop();
}

void LayoutSpacing::draw(const gui::Rect& rect, int& percent, const Theme& theme, const FontSet& fonts) {
  drawn_ = true;
  if (open_ && layout_changed_elsewhere()) stop();
  if (slider_.dragging) {
    ImGui::SetKeyOwner(ImGuiKey_Escape, ImGui::GetID(kName));
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) cancel(percent);
  }
  double value = percent;
  ValueWidgetOptions options;
  options.label = "LAYOUT SPACING";
  options.name = kName;
  options.width = rect.w() / theme.scale();
  options.ticks = 11;
  options.step = 1.0f;
  options.on_before_change = [&] { begin(percent); };
  options.on_change = [&](double wanted) { apply(percent, int(std::lround(wanted))); };
  options.on_commit = [&](double) { close(); };
  const ImVec2 cursor = ImGui::GetCursorScreenPos();
  ImGui::SetCursorScreenPos(ImVec2(rect.x0, rect.y0));
  draw_tick_slider(ValueUi{theme, fonts}, kName, percent_spec(), value, options, slider_);
  ImGui::SetCursorScreenPos(cursor);
  if (slider_.dragging) active_id_ = ImGui::GetActiveID();
  bay_.set_arranging(slider_.dragging);
}

}
