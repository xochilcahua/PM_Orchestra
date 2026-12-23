// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <patchbay/commands.h>
#include <patchbay/patchbay.h>
#include <tad/dialogs.h>
#include <tad/font.h>
#include <tad/popups.h>
#include <tad/theme.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace pmo::ui {

class PatchMenuController {
 public:
  PatchMenuController(PatchEditor& editor, PatchBay& bay);

  void set_history(PatchHistory* history) { history_ = history; }
  void set_commands(PatchCommands* commands) { commands_ = commands; }

  void set_on_status(std::function<void(std::string_view)> handler) { on_status_ = std::move(handler); }
  void set_on_open_editor(std::function<void(uint32_t)> handler) { on_open_editor_ = std::move(handler); }
  void set_module_extension(std::function<void(std::vector<MenuItem>&, uint32_t)> handler) {
    module_extension_ = std::move(handler);
  }

  bool context_open() const { return context_.open; }
  bool add_modal_open() const { return add_modal_.open; }
  const std::vector<MenuItem>& items() const { return items_; }

  void open_canvas(float x, float y);
  void open_module(uint32_t module, float x, float y);
  void open_port(uint32_t module, PortKind kind, std::string_view port, float x, float y);
  void open_cable(size_t index, float x, float y);
  void open_add(float x, float y, bool connect = false, CableDragAnchor anchor = {});

  void close_context();
  void close_add();
  void draw(const Rect& viewport, const Theme& theme, const FontSet& fonts);

  std::vector<AddModuleItem> add_items(bool connect, CableDragAnchor anchor) const;

 private:
  void execute_pick(std::string_view type);
  void select_module(uint32_t module);
  bool connect_new_module(uint32_t id, CableDragAnchor anchor, bool& connected);

  PatchEditor& editor_;
  PatchHistory* history_ = nullptr;
  PatchCommands* commands_ = nullptr;
  PatchBay& bay_;
  std::function<void(std::string_view)> on_status_;
  std::function<void(uint32_t)> on_open_editor_;
  std::function<void(std::vector<MenuItem>&, uint32_t)> module_extension_;
  ContextMenuState context_;
  AddModuleModalState add_modal_;
  std::vector<MenuItem> items_;
  std::vector<AddModuleItem> add_items_;
  CanvasPoint add_screen_{};
  bool add_connect_ = false;
  CableDragAnchor add_anchor_{};
};

}
