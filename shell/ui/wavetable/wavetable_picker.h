// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <file_request.h>
#include <graphics/graphic.h>
#include <patchbay/patch_editor.h>
#include <tad/editor_window.h>

#include <array>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace pmo::ui {

class PatchHistory;

class WavetablePicker {
 public:
  explicit WavetablePicker(PatchEditor& editor) : ed_(editor) {}

  void open(uint32_t module);
  void set_history(PatchHistory* history) { history_ = history; }
  void close();
  bool is_open() const { return open_; }
  uint32_t module() const { return module_; }
  const std::string& message() const { return message_; }
  void set_ask_file(AskFile ask) { ask_file_ = std::move(ask); }
  void set_look(EditorLook look) { look_ = look; }
  void set_area(const Rect& area) { place_.area = area; }
  void set_blocked(bool blocked) { place_.blocked = blocked; }
  void draw(const char* id = "Wavetable");

 private:
  void pick(const std::string& name);
  bool import_file(const std::filesystem::path& file);
  void ask_file();
  std::string picked() const;
  bool sync();
  void refresh();
  void scrub(float frame);
  void draw_wave(const Rect& frame);
  void draw_strip(EditorDraw& ui);
  float draw_body(const Rect& view);
  float draw_categories(const Rect& view);
  float draw_tables(const Rect& view);
  void draw_import(EditorDraw& ui);
  PatchEditor& ed_;
  bool open_ = false;
  uint32_t module_ = 0;
  uint64_t seen_revision_ = 0;
  std::optional<Json> seen_data_;
  std::shared_ptr<const void> loaded_;
  int frames_ = 0;
  float frame_ = 0.0f;
  float scrubbed_ = 0.0f;
  bool recorded_ = false;
  bool reveal_ = false;
  float footer_height_ = 0.0f;
  float import_height_ = 0.0f;
  ModuleGraphic graphic_;
  std::string category_ = "all";
  std::array<char, 512> import_path_{};
  std::string message_;
  PatchHistory* history_ = nullptr;
  AskFile ask_file_;
  EditorPlace place_;
  EditorLook look_;
  EditorScroll scroll_;
  EditorScroll body_scroll_;
};

}
