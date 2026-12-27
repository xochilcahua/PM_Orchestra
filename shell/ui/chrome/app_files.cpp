// SPDX-License-Identifier: GPL-3.0-or-later
#include <chrome/app.h>

#include <file_read.h>
#include <file_write.h>
#include <patchbay/history.h>

#include <algorithm>
#include <string>
#include <system_error>
#include <utility>

namespace pmo::ui::chrome {

namespace {

std::string upper(std::string_view s) {
  std::string out(s);
  for (char& c : out)
    if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
  return out;
}

std::string file_name_for(std::string name) {
  for (char& c : name)
    if (c == '/' || c == '\\' || c == ':' || static_cast<unsigned char>(c) < 32) c = '-';
  while (!name.empty() && (name.front() == '.' || name.front() == ' ')) name.erase(name.begin());
  return (name.empty() ? std::string("Patch") : name) + ".json";
}

}

void App::set_file_path(std::string_view path) {
  state_.file_path.fill('\0');
  const size_t n = std::min(path.size(), state_.file_path.size() - 1);
  std::copy_n(path.data(), n, state_.file_path.begin());
}

std::string App::file_path() const { return std::string(state_.file_path.data()); }

void App::set_history(PatchHistory* history) {
  history_ = history;
  if (history_ == nullptr) return;
  history_->set_file([this] { return file_state(); }, [this](const FileState& file) { return_to(file); });
}

void App::fail(std::string message) {
  ed_.set_message(message);
  show_alert(AlertKind::Error, message);
  show_toast(message, ToastKind::Error);
}

std::filesystem::path App::patch_folder() const { return patch_folder_ ? patch_folder_() : std::filesystem::path(); }

std::filesystem::path App::resolve(std::string_view typed) const {
  const std::filesystem::path path = expand_home(typed);
  const std::filesystem::path folder = patch_folder();
  return path.is_absolute() || folder.empty() ? path : folder / path;
}

std::string App::display_path(const std::filesystem::path& path) const {
  const std::filesystem::path folder = patch_folder();
  if (!folder.empty() && path.parent_path() == folder) return path.filename().string();
  return shorten_home(path);
}

void App::adopt_file(const std::filesystem::path& path) {
  factory_preset_.clear();
  current_file_ = path;
  shown_file_ = display_path(path);
  if (shown_file_.size() >= state_.file_path.size()) shown_file_ = path.filename().string();
  set_file_path(shown_file_);
}

void App::forget_file() {
  factory_preset_.clear();
  current_file_.clear();
  shown_file_.clear();
  set_file_path({});
}

void App::start_document() {
  forget_file();
  document_ = new_document();
}

void App::return_to(FileState file) {
  file.compare_with_disk();
  restore_file_state(file);
  ++load_generation_;
  if (on_loaded_) on_loaded_();
}

FileState App::file_state() const {
  FileState state;
  state.factory = factory_preset_;
  state.document = document_;
  state.content = content_;
  state.known = baseline_set_;
  state.saved_text = saved_text_;
  state.path = current_file_;
  if (state.known && ed_.host_loads() != seen_host_loads_) state.host_loaded(ed_.save(), ed_.patch().modules.empty());
  return state;
}

void App::restore_file_state(const FileState& state) {
  if (!state.known) return;
  if (state.path.empty())
    forget_file();
  else
    adopt_file(state.path);
  factory_preset_ = state.factory;
  document_ = state.document;
  content_ = state.content;
  seen_host_loads_ = ed_.host_loads();
  saved_text_ = state.saved_text;
  saved_revision_ = ed_.saved_json() == saved_text_ ? ed_.edit_revision() : UINT64_MAX;
  checked_revision_ = UINT64_MAX;
  baseline_set_ = true;
  if (!state.notice.empty()) show_alert(AlertKind::Warning, state.notice);
}

bool App::path_typed() const {
  const std::string text = file_path();
  return !text.empty() && text != shown_file_;
}

bool App::load_file(const std::filesystem::path& path) {
  const FileText file = read_patch_file(path);
  if (!file.ok()) {
    fail("Cannot open " + path.string() + (file.error == kCannotOpenFile ? "" : ". " + file.error));
    return false;
  }
  return load_text(file.text, path.filename().string(), [&] {
    adopt_file(path);
    content_ = content_mark(file.text);
  });
}

bool App::load_text(std::string_view text, std::string_view title, const std::function<void()>& adopt) {
  const std::string name = upper(title);
  return replace_patch(text, "OPEN " + name, "OPENED " + name, adopt);
}

bool App::replace_patch(std::string_view text, const std::string& step, const std::string& done,
                        const std::function<void()>& adopt) {
  LoadResult loaded;
  const bool changed = patch_unsaved();
  const auto load = [&] {
    loaded = ed_.load(text);
    if (!loaded.ok) return false;
    start_document();
    adopt();
    return true;
  };
  if (history_ != nullptr)
    history_->load(step, load);
  else
    load();
  if (!loaded.ok) {
    fail(loaded.error);
    return false;
  }
  mark_saved();
  ++load_generation_;
  if (on_loaded_) on_loaded_();
  show_toast(done + (changed && history_ != nullptr ? ". UNDO BRINGS YOUR CHANGES BACK" : ""),
             ToastKind::Info);
  return true;
}

bool App::write_file(const std::filesystem::path& path) { return write_file(path, ed_.save(), {}); }

bool App::write_file(const std::filesystem::path& path, const std::string& text, const std::function<void()>& written) {
  if (!can_change(path)) {
    fail(path.filename().string() + " is locked. Unlock it in the Preset Bay or save under another name.");
    return false;
  }
  const std::filesystem::path folder = patch_folder();
  if (!folder.empty() && path.parent_path() == folder) ensure_folder(folder);
  std::string error;
  if (!write_file_atomic(path, text, error)) {
    std::error_code ec;
    const bool parent_ok = !path.has_parent_path() || std::filesystem::is_directory(path.parent_path(), ec);
    fail(parent_ok ? error : ("Cannot write " + path.string()));
    return false;
  }
  if (written) written();
  ed_.clear_message();
  ++file_changes_;
  adopt_file(path);
  content_ = content_mark(text);
  mark_saved();
  show_toast("SAVED " + upper(path.filename().string()), ToastKind::Info);
  return true;
}

bool App::open_file() { return load_file(resolve(file_path())); }

bool App::save_file() { return write_file(resolve(file_path())); }

bool App::ask_panel(FilePurpose purpose, std::string name, std::function<void(const std::filesystem::path&)> chosen) {
  if (!file_panel_) return false;
  FileRequest request;
  request.purpose = purpose;
  request.folder = patch_folder();
  request.name = std::move(name);
  const bool saves = purpose == FilePurpose::SavePatch || purpose == FilePurpose::SaveModeTable;
  if (saves && !request.folder.empty()) ensure_folder(request.folder);
  panel_open_ = true;
  const std::weak_ptr<App*> weak = alive_;
  const bool opened = file_panel_(request, [weak, chosen = std::move(chosen)](std::optional<std::filesystem::path> path) {
    const auto self = weak.lock();
    if (!self) return;
    App& app = **self;
    app.panel_open_ = false;
    if (path && !path->empty()) chosen(*path);
    if (app.on_redraw_) app.on_redraw_();
  });
  if (!opened) panel_open_ = false;
  return opened;
}

void App::ask(FileQuestion question, std::string name, std::function<void()> proceed) {
  question_ = question;
  question_name_ = std::move(name);
  proceed_ = std::move(proceed);
  open_dialog(question_dialog_);
}

void App::request_load(const std::filesystem::path& path) {
  if (!file_busy()) load_file(path);
}

void App::request_load_factory(std::string_view id, std::string_view name, std::string_view text) {
  if (!file_busy()) load_text(text, name, [&] { factory_preset_ = id; });
}

bool App::can_change(const std::filesystem::path& path) const { return !file_locked(path); }

void App::set_locked(const std::filesystem::path& path, bool locked) {
  std::string error;
  if (!lock_file(path, locked, error)) {
    fail(error);
    return;
  }
  ++file_changes_;
  show_toast((locked ? "LOCKED " : "UNLOCKED ") + upper(path.filename().string()), ToastKind::Info);
}

void App::request_create(const PatchMetadata& metadata, std::function<void()> created) {
  if (file_busy()) return;
  const std::filesystem::path target = resolve(file_name_for(metadata.name));
  if (!can_change(target)) {
    write_file(target);
    return;
  }
  auto create = [this, metadata, target, created = std::move(created)] {
    const bool wrote = write_file(target, ed_.save_with(metadata), [&] {
      if (history_ != nullptr) history_->record("CREATE PRESET");
      ed_.set_metadata(metadata);
    });
    if (wrote && created) created();
  };
  std::error_code ec;
  if (std::filesystem::exists(target, ec))
    ask(FileQuestion::Replace, target.filename().string(), std::move(create));
  else
    create();
}

void App::request_trash(const std::filesystem::path& path, std::string_view name) {
  if (file_busy() || !trash_ || !can_change(path)) return;
  ask(FileQuestion::Trash, std::string(name), [this, path] {
    if (!can_change(path)) {
      fail(path.filename().string() + " is locked. Unlock it in the Preset Bay to delete it.");
      return;
    }
    std::string error;
    if (!trash_(path, error)) {
      fail(error);
      return;
    }
    ++file_changes_;
    if (path == current_file_) {
      forget_file();
      saved_text_.clear();
      saved_revision_ = UINT64_MAX;
      checked_revision_ = UINT64_MAX;
    }
    show_toast("MOVED TO TRASH", ToastKind::Info);
  });
}

void App::show_file_controls(std::string_view message) {
  select_bay(Bay::Preset);
  focus_path_ = true;
  show_toast(message, ToastKind::Warning);
}

void App::request_new() {
  if (file_busy()) return;
  if (!replace_patch(save_patch(Patch{}), "NEW PATCH", "NEW PATCH", [] {})) return;
  select_bay(Bay::Patch);
}

void App::request_open() {
  if (file_busy()) return;
  if (path_typed()) {
    open_file();
    return;
  }
  if (ask_panel(FilePurpose::OpenPatch, {}, [this](const std::filesystem::path& path) { load_file(path); })) return;
  if (!file_path().empty()) {
    open_file();
    return;
  }
  show_file_controls("TYPE A PATCH FILE PATH, THEN OPEN");
}

void App::request_save() {
  if (file_busy()) return;
  if (!path_typed()) {
    if (current_file_.empty() || file_path().empty() || !can_change(current_file_))
      request_save_as();
    else
      write_file(current_file_);
    return;
  }
  const std::filesystem::path target = resolve(file_path());
  std::error_code ec;
  if (target != current_file_ && std::filesystem::exists(target, ec) && can_change(target))
    ask(FileQuestion::Replace, target.filename().string(), [this, target] { write_file(target); });
  else
    write_file(target);
}

void App::request_save_as() {
  if (file_busy()) return;
  const bool locked = !current_file_.empty() && !can_change(current_file_);
  const std::string name = current_file_.empty() ? file_name_for(ed_.patch().name.value_or(""))
                           : locked              ? current_file_.stem().string() + " copy.json"
                                                 : current_file_.filename().string();
  const bool asked =
      ask_panel(FilePurpose::SavePatch, name, [this](const std::filesystem::path& path) { write_file(path); });
  if (!asked)
    show_file_controls(locked ? "THIS PATCH IS LOCKED. TYPE A NEW FILE PATH, THEN SAVE"
                              : "TYPE A NEW FILE PATH, THEN SAVE");
}

void App::answer_question(DialogResult result) {
  if (result == DialogResult::None) return;
  const std::function<void()> proceed = std::move(proceed_);
  question_ = FileQuestion::None;
  proceed_ = {};
  if (result != DialogResult::Cancel && proceed) proceed();
}

void App::draw_question(const Theme& theme, const FontSet& fonts, const gui::Rect& viewport) {
  if (question_ == FileQuestion::None) return;
  DialogSpec spec;
  if (question_ == FileQuestion::Trash) {
    spec.title = "DELETE PRESET";
    spec.message = "Move " + question_name_ + " to the Trash?";
    spec.confirm_label = "MOVE TO TRASH";
    spec.danger = true;
  } else {
    spec.title = "REPLACE FILE";
    spec.message = question_name_ + " already exists. Replace it with this Patch?";
    spec.confirm_label = "REPLACE";
    spec.danger = true;
  }
  answer_question(draw_dialog("file/question", question_dialog_, spec, theme, fonts, viewport));
}

}
