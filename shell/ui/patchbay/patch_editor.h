// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/patch.h>
#include <pmo/registry.h>

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace pmo::ui {

std::string format_param(const ParamInfo&, double value);

struct Edit {
  enum Kind { Structure, Parameter, Data, PatchOnly, Exposed, Loaded } kind = Structure;
  uint32_t module = 0;
  std::string param;
  double value = 0.0;
  bool restored = false;
};

struct CableCheck {
  bool ok = false;
  std::string reason;
};

class PatchEditor {
 public:
  explicit PatchEditor(const Registry& registry) : registry_(&registry) {}

  const Registry& registry() const { return *registry_; }
  const Patch& patch() const { return patch_; }
  const Json* data_of(uint32_t id) const;
  std::function<void(const Edit&)> on_edit;

  LoadResult load(std::string_view json);
  void replace_patch(const Patch& patch, bool restored = true);
  void replace_patch_silently(const Patch& patch);
  void set_restoring(bool on) { restoring_ = on; }
  std::string save() const { return save_patch(patch_); }

  const std::string& message() const { return message_; }
  void clear_message() { message_.clear(); }

  uint64_t structure_revision() const { return structure_; }
  uint64_t edit_revision() const { return edit_; }
  uint64_t layout_revision() const { return layout_; }

  uint32_t add_module(std::string_view type, double x, double y);
  bool delete_module(uint32_t id);
  void move_module(uint32_t id, double x, double y);
  bool set_density(uint32_t id, ModuleDensity density);
  bool set_param(uint32_t id, std::string_view param, double value);
  bool set_bypass(uint32_t id, bool bypass);
  bool set_data(uint32_t id, const Json& data);

  CableCheck check_cable(uint32_t from, std::string_view outlet, uint32_t to, std::string_view inlet,
                         std::string_view param) const;
  bool add_cable(uint32_t from, std::string_view outlet, uint32_t to, std::string_view inlet,
                 std::string_view param);
  bool remove_cable(size_t index);
  bool set_cable_amount(size_t index, double amount);

  int expose(uint32_t id, std::string_view param);
  bool unexpose(uint32_t id, std::string_view param);
  bool is_exposed(uint32_t id, std::string_view param) const;
  bool set_label(int slot, std::string_view label);
  bool set_exposed_group(int slot, std::string_view group);
  bool set_exposed_widget(int slot, ControlWidget widget);
  bool set_exposed_curve(int slot, ControlCurve curve);
  bool set_exposed_visible(int slot, bool visible);
  bool set_slot(int from, int to);
  std::optional<float> slot_value(int slot) const;
  bool set_slot_value(int slot, float value);
  bool set_safety_limiter(bool on);

  const PatchModule* find_module(uint32_t id) const;
  const ModuleInfo* info_of(uint32_t id) const;
  const ParamInfo* param_info(uint32_t id, std::string_view param) const;
  const ExposedControl* exposed_in_slot(int slot) const;

  void set_message(std::string m) { message_ = std::move(m); }

 private:
  PatchModule* module(uint32_t id);
  void notify(Edit edit);
  const Registry* registry_;
  Patch patch_;
  std::string message_;
  uint64_t structure_ = 1;
  uint64_t edit_ = 0;
  uint64_t layout_ = 1;
  bool restoring_ = false;
};

}
