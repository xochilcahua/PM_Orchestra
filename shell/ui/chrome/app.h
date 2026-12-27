// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <chrome/alert.h>
#include <chrome/inspector_shell.h>
#include <chrome/switcher.h>
#include <chrome/topbar.h>
#include <file_request.h>
#include <file_state.h>
#include <patchbay/patch_editor.h>
#include <pmo/gui/ui.h>
#include <tad/dialogs.h>
#include <chrome/note_keys.h>
#include <tad/font.h>
#include <tad/shortcut_keys.h>
#include <tad/popups.h>
#include <tad/theme.h>

#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace pmo::ui {
class PatchHistory;
}

namespace pmo::ui::chrome {

struct AppState {
  int bay = int(Bay::Patch);
  bool inspector_open = true;
  AlertState alert;
  std::string toast;
  ToastKind toast_kind = ToastKind::Info;
  float toast_remaining = 0.0f;
  std::array<char, 512> file_path{};
  TooltipState handle_tooltip;
  TooltipState unsaved_tooltip;
  TooltipState keys_tooltip;
};

float file_controls_height(const Theme& theme, const FontSet& fonts, float width);
float file_controls_min_width(const Theme& theme, const FontSet& fonts);

enum class FileCommand { New, Open, Save, SaveAs };

class App {
 public:
  explicit App(PatchEditor& editor);

  AppState& state() { return state_; }
  const AppState& state() const { return state_; }

  void set_file_path(std::string_view path);
  std::string file_path() const;
  void set_on_loaded(std::function<void()> callback) { on_loaded_ = std::move(callback); }
  void set_on_redraw(std::function<void()> callback) { on_redraw_ = std::move(callback); }
  void set_file_panel(FilePanel panel) { file_panel_ = std::move(panel); }
  void set_shortcut_keys(ShortcutKeys keys) { shortcut_keys_ = keys; }
  void set_note_keys(NoteKeys* keys) { note_keys_ = keys; }
  NoteKeys* note_keys() const { return note_keys_; }
  void set_trash(TrashFile trash) { trash_ = std::move(trash); }
  void set_patch_folder(std::function<std::filesystem::path()> folder) { patch_folder_ = std::move(folder); }
  void set_history(PatchHistory* history);
  void set_inspector_content(std::function<InspectorContent()> content) { inspector_content_ = std::move(content); }
  void set_has_unapplied_draft(std::function<bool()> draft) { has_unapplied_draft_ = std::move(draft); }
  void set_draw_editors(std::function<void()> draw) { draw_editors_ = std::move(draw); }

  bool open_file();
  bool save_file();
  void run(FileCommand command) { command_ = command; }
  void request_new();
  void request_open();
  void request_save();
  void request_save_as();
  void request_load(const std::filesystem::path& path);
  void request_load_factory(std::string_view id, std::string_view name, std::string_view text);
  void request_create(const PatchMetadata& metadata, std::function<void()> created);
  bool can_change(const std::filesystem::path& path) const;
  void set_locked(const std::filesystem::path& path, bool locked);
  void request_trash(const std::filesystem::path& path, std::string_view name);
  bool can_trash() const { return bool(trash_); }
  void draw_file_controls(const gui::Rect& rect, const Theme& theme, const FontSet& fonts);
  void start_document();
  FileState file_state() const;
  void restore_file_state(const FileState& state);
  bool ask_panel(FilePurpose purpose, std::string name,
                 std::function<void(const std::filesystem::path&)> chosen);
  const std::filesystem::path& current_file() const { return current_file_; }
  const std::string& factory_preset() const { return factory_preset_; }
  uint64_t file_changes() const { return file_changes_; }
  bool file_question_open() const { return question_ != FileQuestion::None; }
  bool file_busy() const { return panel_open_ || file_question_open(); }
  bool unsaved() const;
  bool patch_unsaved() const;
  void mark_saved();
  uint64_t load_generation() const { return load_generation_; }

  void show_alert(AlertKind kind, std::string_view message);
  void dismiss_alert();
  void show_toast(std::string_view message, ToastKind kind = ToastKind::Info);
  void clear_toast();
  bool update(float seconds);

  void select_bay(Bay bay);
  Bay bay() const { return Bay(state_.bay); }
  bool inspector_open() const { return state_.inspector_open; }
  void toggle_inspector() { state_.inspector_open = !state_.inspector_open; }
  void set_inspector_open(bool open) { state_.inspector_open = open; }

  gui::Rect workspace_rect(float width, float height, const Theme& theme) const;
  gui::Rect stage_rect(float width, float height, const Theme& theme) const;
  void draw(const Theme& theme, const FontSet& fonts, float width, float height,
            const std::function<void(const gui::Rect& stage)>& draw_bay = {});

 private:
  enum class FileQuestion { None, Replace, Trash };

  void fail(std::string message);
  std::filesystem::path patch_folder() const;
  std::filesystem::path resolve(std::string_view typed) const;
  std::string display_path(const std::filesystem::path& path) const;
  void run_file_command();
  void forget_file();
  void return_to(FileState file);
  void adopt_file(const std::filesystem::path& path);
  bool path_typed() const;
  bool load_file(const std::filesystem::path& path);
  bool load_text(std::string_view text, std::string_view name, const std::function<void()>& adopt);
  bool replace_patch(std::string_view text, const std::string& step, const std::string& done,
                     const std::function<void()>& adopt);
  void show_file_controls(std::string_view message);
  bool write_file(const std::filesystem::path& path);
  bool write_file(const std::filesystem::path& path, const std::string& text, const std::function<void()>& written);
  void ask(FileQuestion question, std::string name, std::function<void()> proceed);
  void answer_question(DialogResult result);
  void draw_question(const Theme& theme, const FontSet& fonts, const gui::Rect& viewport);

  PatchEditor& ed_;
  AppState state_;
  std::function<void()> on_loaded_;
  std::function<InspectorContent()> inspector_content_;
  std::function<bool()> has_unapplied_draft_;
  std::function<void()> draw_editors_;
  PatchHistory* history_ = nullptr;
  uint64_t saved_revision_ = 0;
  uint64_t load_generation_ = 0;
  std::string saved_text_;
  bool baseline_set_ = false;
  mutable uint64_t checked_revision_ = UINT64_MAX;
  mutable bool checked_unsaved_ = false;
  float topbar_h_ = 0.0f;
  uint64_t seen_host_loads_ = 0;
  std::shared_ptr<App*> alive_;
  FilePanel file_panel_;
  std::function<std::filesystem::path()> patch_folder_;
  std::function<void()> on_redraw_;
  TrashFile trash_;
  NoteKeys* note_keys_ = nullptr;
  ShortcutKeys shortcut_keys_ = ShortcutKeys::ControlOnly;
  std::filesystem::path current_file_;
  std::string factory_preset_;
  uint64_t document_ = new_document();
  uint64_t content_ = 0;
  uint64_t file_changes_ = 0;
  bool focus_path_ = false;
  std::optional<FileCommand> command_;
  bool typing_ended_ = false;
  std::string shown_file_;
  bool panel_open_ = false;
  FileQuestion question_ = FileQuestion::None;
  std::string question_name_;
  DialogState question_dialog_;
  std::function<void()> proceed_;
};

}
