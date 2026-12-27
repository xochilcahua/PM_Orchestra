// SPDX-License-Identifier: GPL-3.0-or-later
#include "patch_compare.h"

#include <pmo/registry.h>

#include <cmath>
#include <set>
#include <sstream>
#include <string>

namespace pmo::random_changes {

namespace {

bool fail(std::string& diff, const std::string& message) {
  diff = message;
  return false;
}

bool same_double(double a, double b) {
  if (a == b) return true;
  if (std::isnan(a) && std::isnan(b)) return true;
  return false;
}

bool same_double_tol(double a, double b, double tol) {
  if (same_double(a, b)) return true;
  return std::isfinite(a) && std::isfinite(b) && std::fabs(a - b) <= tol;
}

std::string json_text(const pmo::Json& j) { return j.dump(-1, ' ', false, pmo::Json::error_handler_t::replace); }

bool same_unknown(const pmo::Json& a, const pmo::Json& b, bool ignore_clap_slots,
                  const std::string& where, std::string& diff) {
  if (!ignore_clap_slots) {
    if (a != b) return fail(diff, where + " differs: " + json_text(a) + " vs " + json_text(b));
    return true;
  }
  if (!a.is_object() || !b.is_object()) {
    if (a != b) return fail(diff, where + " differs: " + json_text(a) + " vs " + json_text(b));
    return true;
  }
  for (const auto& [k, v] : a.items()) {
    if (k == "clap_slots") continue;
    const auto it = b.find(k);
    if (it == b.end()) return fail(diff, where + " missing key \"" + k + "\"");
    if (*it != v)
      return fail(diff, where + "." + k + " differs: " + json_text(v) + " vs " + json_text(*it));
  }
  for (const auto& [k, v] : b.items()) {
    (void)v;
    if (k == "clap_slots") continue;
    if (!a.contains(k)) return fail(diff, where + " extra key \"" + k + "\"");
  }
  return true;
}

bool compare_settings(const pmo::PatchSettings& a, const pmo::PatchSettings& b, std::string& diff) {
  if (a.polyphony != b.polyphony)
    return fail(diff, "settings.polyphony: " + std::to_string(a.polyphony) + " vs " + std::to_string(b.polyphony));
  if (a.mono != b.mono) return fail(diff, "settings.mono differs");
  if (a.legato != b.legato) return fail(diff, "settings.legato differs");
  if (!same_double_tol(a.glide_time, b.glide_time, 1e-12))
    return fail(diff, "settings.glide_time: " + std::to_string(a.glide_time) + " vs " + std::to_string(b.glide_time));
  if (a.note_priority != b.note_priority) return fail(diff, "settings.note_priority differs");
  if (a.rate_class != b.rate_class) return fail(diff, "settings.rate_class differs");
  if (a.block_size != b.block_size)
    return fail(diff, "settings.block_size: " + std::to_string(a.block_size) + " vs " + std::to_string(b.block_size));
  if (a.seed != b.seed)
    return fail(diff, "settings.seed: " + std::to_string(a.seed) + " vs " + std::to_string(b.seed));
  if (a.safety_limiter != b.safety_limiter) return fail(diff, "settings.safety_limiter differs");
  return same_unknown(a.unknown, b.unknown, false, "settings.unknown", diff);
}

bool compare_module(const pmo::PatchModule& a, const pmo::PatchModule& b, size_t index,
                    const CompareOptions& options,
                    const std::set<std::pair<uint32_t, std::string>>& exposed_keys,
                    std::string& diff) {
  const std::string where = "modules[" + std::to_string(index) + "] id=" + std::to_string(a.id);
  if (a.id != b.id)
    return fail(diff, where + " id mismatch: " + std::to_string(a.id) + " vs " + std::to_string(b.id));
  if (a.type != b.type) return fail(diff, where + " type: " + a.type + " vs " + b.type);
  if (a.label != b.label) return fail(diff, where + " label differs");
  if (a.bypass != b.bypass) return fail(diff, where + " bypass differs");
  if (a.density != b.density || a.density_raw != b.density_raw)
    return fail(diff, where + " density differs");
  if (!same_double_tol(a.pos[0], b.pos[0], 1e-9) || !same_double_tol(a.pos[1], b.pos[1], 1e-9))
    return fail(diff, where + " pos differs");
  if (a.data != b.data) return fail(diff, where + " embedded data differs");
  if (a.unknown_params != b.unknown_params) return fail(diff, where + " unknown_params differs");
  if (!same_unknown(a.unknown, b.unknown, false, where + ".unknown", diff)) return false;
  if (a.params.size() != b.params.size())
    return fail(diff, where + " params count: " + std::to_string(a.params.size()) + " vs " +
                          std::to_string(b.params.size()));
  for (const auto& [k, v] : a.params) {
    const auto it = b.params.find(k);
    if (it == b.params.end()) return fail(diff, where + " missing param \"" + k + "\"");
    const std::pair<uint32_t, std::string> key{a.id, k};
    if (options.ignore_all_exposed_params && exposed_keys.contains(key)) continue;
    if (!same_double_tol(v, it->second, 1e-9)) {
      std::ostringstream out;
      out << where << " param \"" << k << "\": " << v << " vs " << it->second;
      return fail(diff, out.str());
    }
  }
  return true;
}

bool compare_cable(const pmo::PatchCable& a, const pmo::PatchCable& b, size_t index, std::string& diff) {
  const std::string where = "cables[" + std::to_string(index) + "]";
  if (a.from.module != b.from.module || a.from.outlet != b.from.outlet || a.from.unknown != b.from.unknown)
    return fail(diff, where + ".from differs");
  if (a.to.module != b.to.module || a.to.inlet != b.to.inlet || a.to.param != b.to.param ||
      a.to.unknown != b.to.unknown)
    return fail(diff, where + ".to differs");
  if (!same_double_tol(a.amount, b.amount, 1e-9)) {
    std::ostringstream out;
    out << where << ".amount: " << a.amount << " vs " << b.amount;
    return fail(diff, out.str());
  }
  return same_unknown(a.unknown, b.unknown, false, where + ".unknown", diff);
}

bool compare_exposed(const pmo::ExposedControl& a, const pmo::ExposedControl& b, size_t index,
                     std::string& diff) {
  const std::string where = "exposed[" + std::to_string(index) + "]";
  if (a.module != b.module) return fail(diff, where + ".module differs");
  if (a.param != b.param) return fail(diff, where + ".param differs");
  if (a.label != b.label) return fail(diff, where + ".label: \"" + a.label + "\" vs \"" + b.label + "\"");
  if (a.slot != b.slot)
    return fail(diff, where + ".slot: " + std::to_string(a.slot) + " vs " + std::to_string(b.slot));
  if (a.group != b.group) return fail(diff, where + ".group differs");
  if (a.widget != b.widget || a.widget_raw != b.widget_raw) return fail(diff, where + ".widget differs");
  if (a.curve != b.curve || a.curve_raw != b.curve_raw) return fail(diff, where + ".curve differs");
  if (a.visible != b.visible) return fail(diff, where + ".visible differs");
  return same_unknown(a.unknown, b.unknown, false, where + ".unknown", diff);
}

}

bool patches_equal(const pmo::Patch& expected, const pmo::Patch& actual, const CompareOptions& options,
                   std::string& diff) {
  if (expected.name != actual.name) return fail(diff, "name differs");
  if (expected.author != actual.author) return fail(diff, "author differs");
  if (expected.tags != actual.tags) return fail(diff, "tags differ");
  if (expected.notes != actual.notes) return fail(diff, "notes differ");
  if (!compare_settings(expected.settings, actual.settings, diff)) return false;
  if (expected.exposed.size() != actual.exposed.size())
    return fail(diff, "exposed count: " + std::to_string(expected.exposed.size()) + " vs " +
                          std::to_string(actual.exposed.size()));
  std::set<std::pair<uint32_t, std::string>> exposed_keys;
  for (size_t i = 0; i < expected.exposed.size(); ++i) {
    if (!compare_exposed(expected.exposed[i], actual.exposed[i], i, diff)) return false;
    exposed_keys.emplace(expected.exposed[i].module, expected.exposed[i].param);
  }
  if (expected.modules.size() != actual.modules.size())
    return fail(diff, "modules count: " + std::to_string(expected.modules.size()) + " vs " +
                          std::to_string(actual.modules.size()));
  for (size_t i = 0; i < expected.modules.size(); ++i)
    if (!compare_module(expected.modules[i], actual.modules[i], i, options, exposed_keys, diff))
      return false;
  if (expected.cables.size() != actual.cables.size())
    return fail(diff, "cables count: " + std::to_string(expected.cables.size()) + " vs " +
                          std::to_string(actual.cables.size()));
  for (size_t i = 0; i < expected.cables.size(); ++i)
    if (!compare_cable(expected.cables[i], actual.cables[i], i, diff)) return false;
  return same_unknown(expected.unknown, actual.unknown, options.ignore_clap_slots, "patch.unknown", diff);
}

bool patch_texts_equal(const std::string& expected_text, const std::string& actual_text,
                       const CompareOptions& options, std::string& diff) {
  pmo::Patch expected;
  pmo::Patch actual;
  const pmo::LoadResult re = pmo::load_patch(expected_text, pmo::Registry::global(), expected);
  if (!re.ok) return fail(diff, "expected Patch invalid: " + re.error);
  const pmo::LoadResult ra = pmo::load_patch(actual_text, pmo::Registry::global(), actual);
  if (!ra.ok) return fail(diff, "actual Patch invalid: " + ra.error);
  return patches_equal(expected, actual, options, diff);
}

}
