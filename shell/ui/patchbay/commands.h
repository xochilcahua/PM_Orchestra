// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <patchbay/history.h>
#include <patchbay/patchbay.h>

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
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
  void set_on_toast(std::function<void(std::string_view)> handler);
  const std::string& message() const { return message_; }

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
  bool auto_arrange_all(double spacing = 50.0);
  bool auto_arrange(const std::vector<uint32_t>& ids, double spacing = 50.0);
  bool auto_arrange_selected(double spacing = 50.0);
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
  CloneResult append_clone(const Clip& source, double dx, double dy);
  std::vector<uint32_t> bay_selection() const;
  void emit(std::string text);

  PatchEditor& editor_;
  PatchHistory& history_;
  PatchBay* bay_ = nullptr;
  std::function<void(std::string_view)> on_toast_;
  std::string message_;
  Clip clipboard_;
  bool suppress_bay_toast_ = false;
};

}
