// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/gui/ui.h>
#include <pmo/patch.h>
#include <pmo/registry.h>
#include <tad/font.h>
#include <tad/theme.h>

#include <imgui.h>

#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace pmo::ui {

using pmo::gui::Rect;

enum class GraphicInk { Accent, Ink, Muted };
enum class GraphicDetail { Full, Curve, Outline };

struct GraphicLine {
  std::vector<ImVec2> points;
  GraphicInk ink = GraphicInk::Accent;
  bool dashed = false;
};

struct GraphicBar {
  float x = 0.0f;
  float from = 0.0f;
  float to = 0.0f;
  float width = 0.0f;
  GraphicInk ink = GraphicInk::Ink;
  bool knob = false;
};

struct GraphicHandle {
  std::string x_param;
  std::string y_param;
  ImVec2 at{};
  float x_span = 0.0f;
  float y_span = 0.0f;
};

struct ModuleGraphic {
  std::vector<GraphicLine> lines;
  std::vector<GraphicBar> bars;
  std::vector<GraphicHandle> handles;
  std::vector<float> columns;
  std::optional<float> axis;
  std::optional<float> fill_to;
  std::string caption;
};

struct GraphicSource {
  const PatchModule& module;
  const RegistryEntry& entry;
  uint64_t seed = 0;
  const void* data = nullptr;

  float value(std::string_view param) const;
  int choice(std::string_view param) const { return int(value(param)); }
};

inline constexpr float kGraphicSampleRate = 48000.0f;

std::string time_caption(double seconds);
bool module_has_meter(std::string_view type);
bool module_has_scope(std::string_view type);
bool module_has_level_meter(std::string_view type);
bool module_has_live_graphic(std::string_view type);
bool module_has_graphic(std::string_view type);
float module_graphic_height(std::string_view type);
std::shared_ptr<const void> load_graphic_data(const PatchModule& module, const RegistryEntry& entry);
ModuleGraphic build_module_graphic(const GraphicSource& source);

Rect graphic_plot_area(const Rect& frame, float scale);
void draw_module_graphic(ImDrawList* dl, const Theme& theme, const FontSet& fonts, const Rect& frame, float scale,
                         const ModuleGraphic& graphic, GraphicDetail detail);

struct GraphicDrag {
  uint32_t module = 0;
  int handle = -1;
  bool recorded = false;
  double x_value = 0.0;
  double y_value = 0.0;
};

struct GraphicEdit {
  std::function<double(std::string_view param)> value;
  std::function<const ParamInfo*(std::string_view param)> info;
  std::function<void(std::string_view param)> before;
  std::function<void(std::string_view param, double value)> change;
};

bool drag_graphic_handles(const std::string& name, uint32_t module, const Rect& frame, float scale,
                          const ModuleGraphic& graphic, GraphicDrag& drag, const GraphicEdit& edit);

class GraphicJob;

class GraphicCache {
 public:
  explicit GraphicCache(double budget_ms = 3.0);
  ~GraphicCache();
  GraphicCache(const GraphicCache&) = delete;
  GraphicCache& operator=(const GraphicCache&) = delete;

  void update(const Patch& patch, uint64_t revision, const std::vector<const PatchModule*>& shown,
              const Registry& registry);
  void set_budget(double ms) { budget_ms_ = ms; }
  const ModuleGraphic* find(uint32_t module) const;
  bool pending() const { return pending_; }
  size_t builds() const { return builds_; }

 private:
  struct Content {
    std::string type;
    uint64_t seed = 0;
    std::map<std::string, double> params;
    std::optional<Json> data;
    bool same_as(const PatchModule& module, uint64_t patch_seed) const;
    void take(const PatchModule& module, uint64_t patch_seed);
  };
  struct Entry {
    std::optional<uint64_t> revision;
    uint64_t served = 0;
    double cost_ms = 0.0;
    Content drawn;
    Content wanted;
    std::unique_ptr<GraphicJob> job;
    std::unique_ptr<GraphicJob> finished;
    std::shared_ptr<const void> job_data;
    std::optional<ModuleGraphic> graphic;
  };
  struct Loaded {
    std::string type;
    Json source;
    std::shared_ptr<const void> data;
  };
  std::shared_ptr<const void> loaded(const PatchModule& module, const RegistryEntry& entry);
  bool advance(Entry& entry, const PatchModule& module, uint64_t seed, const RegistryEntry& registered,
               double budget_ms);

  double budget_ms_;
  std::map<uint32_t, Entry> entries_;
  std::deque<Loaded> loaded_;
  uint64_t revision_ = 0;
  uint64_t served_ = 0;
  size_t builds_ = 0;
  bool pending_ = false;
};

}
