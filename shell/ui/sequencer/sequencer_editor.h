// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <file_request.h>
#include <patchbay/patch_editor.h>
#include <tad/editor_keys.h>
#include <tad/editor_window.h>

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

namespace pmo::ui {

class PatchHistory;

class SequencerEditor {
 public:
  explicit SequencerEditor(PatchEditor& editor) : ed_(editor) {}

  void open(uint32_t module, int = 0);
  void set_history(PatchHistory* history) { history_ = history; }
  void close();
  bool is_open() const { return open_; }
  uint32_t module() const { return module_; }
  const std::string& message() const { return message_; }
  void set_ask_file(AskFile ask) { ask_file_ = std::move(ask); }
  void set_look(EditorLook look) { look_ = look; }
  void set_area(const Rect& area) { place_.area = area; }
  void set_blocked(bool blocked) { place_.blocked = blocked; }
  void set_keys_blocked(bool blocked) { keys_blocked_ = blocked; }
  void draw(const char* id = "Sequencer");

 private:
  static constexpr int kStepCount = 16;

  struct Step {
    float value = 0.0f;
    bool gate = true;
    int length = 1;
  };

  struct ValueDrag {
    int step = -1;
    bool recorded = false;
    double start_value = 0.0;
    float start_height = 0.0f;
    float moved_y = 0.0f;
  };

  struct LengthDrag {
    int step = -1;
    bool recorded = false;
    int start_length = 1;
    float moved_y = 0.0f;
  };

  bool sync();
  void load_steps();
  Json current_data() const;
  Json whole_data() const;
  bool commit_data(const Json& candidate, bool new_step = true);
  bool edit_step(int index, const char* key, const Json& value, bool new_step = true);
  void edit_step_held(ImGuiKey key, const char* field, const Json& value);
  double param_value(std::string_view param) const;
  void set_param_value(const std::string& param, double wanted);
  void clear_steps();
  void claim_keys();
  void handle_keyboard(bool button_activated);
  float draw_body(const Rect& view);
  bool draw_controls(EditorDraw& ui);
  bool draw_columns(EditorDraw& ui);
  bool draw_column(int index, const Rect& col, bool active_step);
  void draw_footer(EditorDraw& ui);

  PatchEditor& ed_;
  bool open_ = false;
  uint32_t module_ = 0;
  uint64_t seen_revision_ = 0;
  Json source_ = Json::object();
  int selected_step_ = 0;
  std::array<Step, kStepCount> steps_{};
  ValueDrag value_drag_;
  LengthDrag length_drag_;
  int wheel_step_ = -1;
  double wheel_time_ = 0.0;
  uint64_t wheel_revision_ = 0;
  StepperState steps_stepper_;
  std::array<char, 48> gate_len_buf_{};
  std::array<char, 48> offset_buf_{};
  std::array<char, 48> field_val_buf_{};
  std::array<char, 48> field_len_buf_{};
  std::string message_;
  bool keys_blocked_ = false;
  HeldKeyEdit held_key_;
  PatchHistory* history_ = nullptr;
  AskFile ask_file_;
  EditorPlace place_;
  EditorLook look_;
  EditorScroll body_scroll_;
};

}
