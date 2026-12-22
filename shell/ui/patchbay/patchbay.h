// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <patchbay/patch_editor.h>
#include <pmo/gui/patchbay_canvas.h>

#include <functional>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace pmo::ui {

struct PaletteEntry {
  const char* type;
  const char* group;
};
const std::vector<const char*>& palette_group_order();
const char* palette_group_of(std::string_view type);
std::span<const PaletteEntry> palette_entries();

class Patchbay {
 public:
  explicit Patchbay(PatchEditor& editor);
  ~Patchbay();

  void set_on_save(std::function<void(const std::string&)> f) { on_save_ = std::move(f); }
  void set_on_open_modetable(std::function<void(uint32_t)> f) { on_open_modetable_ = std::move(f); }
  void set_on_open_modetable_b(std::function<void(uint32_t)> f) { on_open_modetable_b_ = std::move(f); }
  void set_on_open_wavetable(std::function<void(uint32_t)> f) { on_open_wavetable_ = std::move(f); }

  void draw(const char* id);

 private:
  struct PortRef {
    uint32_t module;
    std::string id;
    bool param;
  };
  void rebuild();
  static float row_width_needed(const ParamInfo&);
  void param_widget(uint32_t id, const std::string& title, const ParamInfo& p);
  void draw_chrome();

  PatchEditor& ed_;
  pmo::gui::PatchbayCanvas canvas_;
  std::function<void(const std::string&)> on_save_;
  std::function<void(uint32_t)> on_open_modetable_;
  std::function<void(uint32_t)> on_open_modetable_b_;
  std::function<void(uint32_t)> on_open_wavetable_;
  uint64_t synced_ = 0;
  bool palette_open_ = false;
  std::string typing_;
  int typing_grace_ = 0;
  std::map<pmo::gui::PortId, PortRef> outlets_, inlets_;
  std::map<pmo::gui::BoxId, uint32_t> boxes_;
  std::vector<pmo::gui::CableId> cable_ids_;
};

}
