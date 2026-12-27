// SPDX-License-Identifier: GPL-3.0-or-later
#include <expression/expression_editor.h>

#include <expression/formula.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <patchbay/bypass.h>
#include <patchbay/history.h>
#include <pmo/gui/ui.h>
#include <tad/fill.h>
#include <tad/focus.h>
#include <tad/shadow.h>
#include <tad/shortcut_keys.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace pmo::ui {

namespace {

constexpr float kDefaultWidth = 680.0f;
constexpr float kDefaultHeight = 260.0f;
constexpr float kChipHeight = 20.0f;
constexpr float kChipGap = 4.0f;

std::string format_compile_error(const expression_block::CompileError& err) {
  return "expression at col " + std::to_string(err.column + 1) + ": " + err.message;
}

}

int ExpressionEditor::input_callback(ImGuiInputTextCallbackData* data) {
  auto* self = static_cast<ExpressionEditor*>(data->UserData);
  if (self == nullptr) return 0;
  if (self->want_cursor_ >= 0) {
    const int pos = std::clamp(self->want_cursor_, 0, data->BufTextLen);
    data->CursorPos = pos;
    data->SelectionStart = pos;
    data->SelectionEnd = pos;
    self->want_cursor_ = -1;
  }
  self->cursor_pos_ = std::clamp(data->CursorPos, 0, data->BufTextLen);
  return 0;
}

void ExpressionEditor::set_history(PatchHistory* history) {
  history_ = history;
  seen_restores_ = history_ != nullptr ? history_->restores() : 0;
}

bool ExpressionEditor::has_drafts() const {
  if (drafts_.empty() || drafts_patch_ != ed_.other_patches()) return false;
  const bool restored = history_ != nullptr && seen_restores_ != history_->restores();
  for (const auto& [id, draft] : drafts_) {
    const PatchModule* module = ed_.find_module(id);
    if (module == nullptr || module->type != "expression") continue;
    if (restored && stored_expr_for(id) != draft.base) continue;
    return true;
  }
  return false;
}

void ExpressionEditor::open(uint32_t module, int) {
  module_ = module;
  open_ = true;
  want_cursor_ = -1;
  want_focus_ = false;
  body_scroll_ = {};
  prune_drafts();
  load_expr();
}

void ExpressionEditor::close() {
  open_ = false;
  want_cursor_ = -1;
  want_focus_ = false;
  message_.clear();
}

Json ExpressionEditor::current_data() const {
  const Json* data = ed_.data_of(module_);
  return data != nullptr && data->is_object() ? *data : Json::object();
}

std::string ExpressionEditor::stored_expr_for(uint32_t id) const {
  const Json* data = ed_.data_of(id);
  if (data != nullptr && data->is_object() && data->contains("expr") && data->at("expr").is_string())
    return data->at("expr").get<std::string>();
  return "a";
}

std::string ExpressionEditor::stored_expr_from_data() const { return stored_expr_for(module_); }

bool ExpressionEditor::sync() {
  const PatchModule* module = ed_.find_module(module_);
  if (module == nullptr || module->type != "expression") {
    close();
    return false;
  }
  if (seen_revision_ != ed_.edit_revision()) {
    seen_revision_ = ed_.edit_revision();
    const std::string now = stored_expr_from_data();
    if (now == stored_expr_) return true;
    if (drafts_.count(module_) != 0) {
      stored_expr_ = now;
      keep_draft();
    } else {
      load_expr();
    }
  }
  return true;
}

void ExpressionEditor::load_expr() {
  seen_revision_ = ed_.edit_revision();
  stored_expr_ = stored_expr_from_data();
  show_stored();
  const auto draft = drafts_.find(module_);
  if (draft == drafts_.end()) return;
  buf_.fill('\0');
  draft->second.text.copy(buf_.data(), buf_.size() - 1);
  cursor_pos_ = int(std::strlen(buf_.data()));
  validate();
  keep_draft();
}

void ExpressionEditor::show_stored() {
  buf_.fill('\0');
  stored_expr_.copy(buf_.data(), buf_.size() - 1);
  cursor_pos_ = int(std::strlen(buf_.data()));
  want_cursor_ = -1;
  validate();
}

void ExpressionEditor::keep_draft() {
  if (unapplied())
    drafts_[module_] = {buf_.data(), stored_expr_};
  else
    drafts_.erase(module_);
}

void ExpressionEditor::prune_drafts() {
  if (drafts_patch_ != ed_.other_patches()) {
    drafts_patch_ = ed_.other_patches();
    drafts_.clear();
  }
  const bool restored = history_ != nullptr && seen_restores_ != history_->restores();
  if (history_ != nullptr) seen_restores_ = history_->restores();
  for (auto it = drafts_.begin(); it != drafts_.end();) {
    const PatchModule* module = ed_.find_module(it->first);
    if (module == nullptr || module->type != "expression" ||
        (restored && stored_expr_for(it->first) != it->second.base))
      it = drafts_.erase(it);
    else
      ++it;
  }
}

void ExpressionEditor::validate() {
  const expression_block::CompileResult res = expression_block::compile_formula(buf_.data());
  if (res.ok()) {
    valid_ = true;
    error_col_ = -1;
    message_.clear();
  } else {
    valid_ = false;
    error_col_ = res.error.column;
    message_ = format_compile_error(res.error);
  }
}

bool ExpressionEditor::apply() {
  validate();
  if (!valid_) return false;
  if (ed_.find_module(module_) == nullptr) {
    message_ = "The Expression Module is no longer in the Patch.";
    return false;
  }
  const std::string expr(buf_.data());
  const Json current = current_data();
  Json candidate = current;
  candidate["expr"] = expr;
  if (candidate != current) {
    if (history_ != nullptr) history_->record("EDIT EXPRESSION");
    ed_.set_data(module_, candidate);
  }
  seen_revision_ = ed_.edit_revision();
  stored_expr_ = expr;
  drafts_.erase(module_);
  message_.clear();
  return true;
}

bool ExpressionEditor::reset_expr() {
  if (unapplied()) {
    drafts_.erase(module_);
    show_stored();
    return true;
  }
  buf_.fill('\0');
  buf_[0] = 'a';
  buf_[1] = '\0';
  cursor_pos_ = 1;
  want_cursor_ = 1;
  return apply();
}

void ExpressionEditor::insert_token(std::string_view token) {
  std::string text(buf_.data());
  const size_t pos = size_t(std::clamp(cursor_pos_, 0, int(text.size())));
  if (text.size() + token.size() >= buf_.size()) return;
  text.insert(pos, token);
  buf_.fill('\0');
  std::memcpy(buf_.data(), text.data(), text.size());
  buf_[text.size()] = '\0';
  cursor_pos_ = int(pos + token.size());
  want_cursor_ = cursor_pos_;
  want_focus_ = true;
  validate();
  keep_draft();
}

void ExpressionEditor::draw_input_row(EditorDraw& ui) {
  const float s = ui.s();
  const ColorTokens& c = ui.colors();
  const float apply_w = ui.text_width("APPLY") + 20.0f * s;
  const float reset_w = ui.text_width("RESET") + 20.0f * s;
  const float input_w = std::max(120.0f * s, ui.area().w() - apply_w - reset_w - 2.0f * ui.gap());
  const Rect r = ui.place(input_w);
  const float font_size = ui.theme().font_size(FontSize::Label);
  const float pad = 6.0f * s;

  ImGui::PushFont(ui.fonts().mono, font_size);
  const bool editing = ImGui::GetActiveID() == ImGui::GetID("##expr_input");
  ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(pad, std::max(0.0f, (r.h() - ImGui::GetFontSize()) * 0.5f)));
  ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 0.0f);
  fill::push_input_frame("##expr_input", r, c.panel, c.surface_elevated);
  ImGui::PushStyleColor(ImGuiCol_Text, to_vec4(c.ink));
  ImGui::PushStyleColor(ImGuiCol_TextSelectedBg, to_vec4(c.accent));
  ImGui::PushStyleColor(ImGuiCol_NavCursor, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
  ImGui::SetCursorScreenPos(ImVec2(r.x0, r.y0));
  if (want_focus_) {
    ImGui::SetKeyboardFocusHere();
    want_focus_ = false;
  }
  ImGui::SetNextItemWidth(r.w());
  const std::string before(buf_.data());
  const bool enter_pressed = ImGui::InputText(
      "##expr_input", buf_.data(), buf_.size(),
      ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CallbackAlways, &input_callback, this);
  const bool focused = keyboard_focused() && !editing;
  ImGui::PopStyleColor(6);
  ImGui::PopStyleVar(3);

  if (before != buf_.data()) {
    validate();
    keep_draft();
  }

  ImDrawList* dl = ImGui::GetWindowDrawList();
  const Color outline = !valid_ ? c.status_error : (editing ? c.accent : c.border);
  fill::outline(dl, r, outline, kTokens.stroke.border * s);
  if (focused) draw_focus_ring(dl, r, ui.theme());

  if (!valid_ && error_col_ >= 0) {
    const size_t len = std::strlen(buf_.data());
    const size_t col = std::min<size_t>(size_t(error_col_), len);
    const float x_off =
        ui.fonts().mono->CalcTextSizeA(font_size, FLT_MAX, 0.0f, buf_.data(), buf_.data() + col).x;
    const float char_w = ui.fonts().mono->CalcTextSizeA(font_size, FLT_MAX, 0.0f, "0").x;
    const float hx0 = std::clamp(r.x0 + pad + x_off, r.x0 + 2.0f * s, r.x1 - 2.0f * s);
    const float hx1 = std::min(r.x1 - 2.0f * s, hx0 + std::max(2.0f * s, char_w));
    fill::rect(dl, hx0, r.y1 - 3.0f * s, hx1, r.y1 - 1.0f * s, c.status_error);
  }
  ImGui::PopFont();
  pmo::gui::name_rect("expr/input", r);

  const bool apply_clicked =
      ui.button("expr/apply", "APPLY", valid_ ? ButtonVariant::Primary : ButtonVariant::Disabled);
  const bool reset_clicked = ui.button("expr/reset", "RESET", ButtonVariant::Secondary);
  ui.next_row();

  const ImGuiIO& io = ImGui::GetIO();
  const HeldKeys held = held_keys(io);
  const bool has_keyboard = !keys_blocked_ && (editing || editor_has_keyboard(false));
  const bool chord = has_keyboard && shortcut_held(held, ShortcutKeys::ControlOrCommand) &&
                     (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter));
  if (chord) ImGui::SetKeyOwner(ImGuiKey_Enter, ImGui::GetID("##expr_apply_key"));

  if (reset_clicked)
    reset_expr();
  else if (apply_clicked || enter_pressed || chord)
    apply();
}

void ExpressionEditor::draw_chip_group(EditorDraw& ui, const char* label, const char* group_name,
                                       const std::vector<std::pair<const char*, const char*>>& chips) {
  const float s = ui.s();
  const ColorTokens& c = ui.colors();
  const float micro = ui.theme().font_size(FontSize::Micro);
  const float chip_h = kChipHeight * s;
  const float gap = kChipGap * s;
  const float border = kTokens.stroke.border * s;
  const float label_w = 50.0f * s;
  const float start_x = ui.area().x0 + label_w;
  const float start_y = ui.y();
  ui.text({ui.area().x0, start_y, start_x - gap, start_y + chip_h}, label, c.ink_muted);

  float x = start_x;
  float y = start_y;
  ImDrawList* dl = ImGui::GetWindowDrawList();
  for (const auto& [display, insertion] : chips) {
    const ImVec2 ts = ui.fonts().mono->CalcTextSizeA(micro, FLT_MAX, 0.0f, display);
    const float w = ts.x + 12.0f * s;
    if (x > start_x && x + w > ui.area().x1) {
      x = start_x;
      y += chip_h + gap;
    }
    const Rect r{x, y, std::min(x + w, ui.area().x1), y + chip_h};
    const std::string chip_name = std::string(group_name) + "/" + display;
    ImGui::PushID(chip_name.c_str());
    ImGui::SetCursorScreenPos(ImVec2(r.x0, r.y0));
    const bool pressed = ImGui::InvisibleButton("##chip", ImVec2(r.w(), r.h()), ImGuiButtonFlags_EnableNav);
    const bool hovered = ImGui::IsItemHovered();
    const bool focused = keyboard_focused();
    ImGui::PopID();
    fill::rect(dl, r.x0, r.y0, r.x1, r.y1, hovered ? c.surface_elevated : c.button_secondary_bg);
    fill::outline(dl, r, hovered ? c.border : c.border_subtle, border);
    dl->AddText(ui.fonts().mono, micro, ImVec2(r.cx() - ts.x * 0.5f, r.cy() - ts.y * 0.5f), to_u32(c.ink), display);
    if (focused) draw_focus_ring(dl, r, ui.theme());
    pmo::gui::name_rect(chip_name.c_str(), r);
    if (pressed) insert_token(insertion);
    x = r.x1 + gap;
  }
  const Rect group_rect{start_x, start_y, ui.area().x1, y + chip_h};
  pmo::gui::name_rect(group_name, group_rect);
  ui.set_y(group_rect.y1 + ui.gap());
}

float ExpressionEditor::draw_body(const Rect& view) {
  EditorDraw ui(look_, view);
  draw_input_row(ui);
  if (!message_.empty()) ui.note("expr/message", message_, true);
  if (drafts_.count(module_) != 0) ui.note("expr/draft", "NOT APPLIED. RESET BRINGS BACK THE STORED FORMULA.", false);
  static const std::vector<std::pair<const char*, const char*>> kVars{
      {"a", "a"},     {"b", "b"},     {"c", "c"},     {"d", "d"},     {"x", "x"},
      {"y", "y"},     {"pi", "pi"},   {"tau", "tau"}, {"ln2", "ln2"}, {"e", "e"}};
  static const std::vector<std::pair<const char*, const char*>> kFuncs{
      {"abs", "abs("},       {"sqrt", "sqrt("},         {"floor", "floor("},
      {"exp2", "exp2("},     {"log2", "log2("},         {"sin", "sin("},
      {"cos", "cos("},       {"tan_pi", "tan_pi("},     {"tanh", "tanh("},
      {"atan", "atan("},     {"note_to_freq", "note_to_freq("},
      {"db_to_gain", "db_to_gain("}, {"min", "min("},   {"max", "max("},
      {"select", "select("}};
  draw_chip_group(ui, "VARS", "expr/ref/vars", kVars);
  draw_chip_group(ui, "FUNCS", "expr/ref/funcs", kFuncs);
  return ui.y();
}

void ExpressionEditor::draw(const char* id) {
  prune_drafts();
  if (!open_ || !sync()) return;
  const EditorFrame frame = begin_editor_window(id, "expr", bypass_module_label(ed_, module_) + " / EXPRESSION",
                                                kDefaultWidth, kDefaultHeight, place_, look_);
  if (!frame.visible) {
    end_editor_window();
    return;
  }
  EditorDraw(look_, frame.body).scroll("##expr_body", frame.body, body_scroll_,
                                      [this](const Rect& view) { return draw_body(view); });
  if (frame.close) close();
  end_editor_window();
}

}
