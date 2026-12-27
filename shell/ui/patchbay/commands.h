// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <patchbay/history.h>
#include <patchbay/patchbay.h>

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace pmo::ui {

struct CloneResult {
  std::vector<uint32_t> clones;
  std::vector<uint32_t> originals;
};

class PatchCommands {
 public:
  explicit PatchCommands(PatchEditor& editor, PatchHistory& history, PatchBay* bay = nullptr);

  void set_bay(PatchBay* bay);
  void set_on_starter_loaded(std::function<void()> handler) { on_starter_loaded_ = std::move(handler); }
  void set_on_toast(std::function<void(std::string_view)> handler);
  const std::string& message() const { return message_; }
  void set_command_key(std::string name) { command_key_ = std::move(name); }
  const std::string& command_key() const { return command_key_; }

  uint32_t add_module(std::string_view type, double x, double y);
  CloneResult duplicate(const std::vector<uint32_t>& ids, double dx = 32.0, double dy = 32.0);
  CloneResult duplicate_selected();
  CloneResult alt_clone(const std::vector<uint32_t>& ids);
  CloneResult alt_clone_selected();
  bool copy(const std::vector<uint32_t>& ids);
  bool copy_selected();
  CloneResult paste();
  bool has_clipboard() const { return !clipboard_.modules.empty(); }
  bool delete_modules(const std::vector<uint32_t>& ids);
  bool delete_selected();
  void set_layout_spacing(int percent) { layout_spacing_ = percent; }
  int layout_spacing() const { return layout_spacing_; }
  bool auto_arrange_all();
  bool auto_arrange(const std::vector<uint32_t>& ids);
  bool auto_arrange_selected();
  bool respace(bool new_step);
  void set_on_new_patch(std::function<void()> handler) { on_new_patch_ = std::move(handler); }
  bool can_start_new_patch() const { return bool(on_new_patch_); }
  void new_patch();
  bool grab_selected(CanvasPoint screen);
  void load_starter(StarterPatch kind);
  bool undo();
  bool redo();

 private:
  struct Clip {
    std::vector<pmo::PatchModule> modules;
    std::vector<pmo::PatchCable> cables;
  };

  Clip extract(const std::vector<uint32_t>& ids) const;
  CloneResult append_clone(const Clip& source, double dx, double dy, bool beside);
  std::vector<uint32_t> bay_selection() const;
  void emit(std::string text);
  bool snap_to_grid() const;
  std::map<uint32_t, CanvasSize> box_sizes() const;
  std::vector<ModulePlace> arranged() const;

  PatchEditor& editor_;
  PatchHistory& history_;
  PatchBay* bay_ = nullptr;
  std::string command_key_ = "CTRL";
  std::function<void(std::string_view)> on_toast_;
  std::function<void()> on_starter_loaded_;
  std::function<void()> on_new_patch_;
  int layout_spacing_ = 50;
  std::string message_;
  Clip clipboard_;
  bool suppress_bay_toast_ = false;
};

}
