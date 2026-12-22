// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/registry.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <exception>

namespace pmo {

namespace {

std::string_view text(const char* s) { return s != nullptr ? std::string_view(s) : std::string_view(); }

template <class Info>
void check_ids(std::span<const Info> infos, const std::string& who, const char* kind, std::vector<std::string>& out) {
  for (size_t i = 0; i < infos.size(); ++i) {
    const std::string_view id = text(infos[i].id);
    if (id.empty() || infos[i].label == nullptr) {
      out.push_back(who + kind + " " + std::to_string(i) + " has no id or no label");
      continue;
    }
    for (size_t k = 0; k < i; ++k)
      if (text(infos[k].id) == id) {
        out.push_back(who + "two " + kind + "s have the id \"" + std::string(id) + "\"");
        break;
      }
  }
}

void check_range(const ParamInfo& p, const std::string& who, std::vector<std::string>& out) {
  const std::string name = who + "Parameter \"" + std::string(text(p.id)) + "\"";
  if (!std::isfinite(p.min) || !std::isfinite(p.max) || !(p.min <= p.def && p.def <= p.max))
    out.push_back(name + " needs finite min <= def <= max");
  else if (p.unit == Unit::Choice && (p.min != 0.0f || p.max != std::floor(p.max) || p.def != std::floor(p.def)))
    out.push_back(name + " is a Choice, so min must be 0, and max and def whole numbers");
  if (p.unit == Unit::Choice) {
    if (std::isfinite(p.max) && p.options.size() != size_t(std::max(p.max, 0.0f)) + 1)
      out.push_back(name + " is a Choice with " + std::to_string(p.options.size()) +
                    " option labels; it needs max + 1 of them");
  } else {
    if (!p.options.empty()) out.push_back(name + " is not a Choice, so it must have no option labels");
    if (p.structural) out.push_back(name + " is not a Choice, so it cannot be structural");
  }
}

}

Registry& Registry::global() {
  static Registry registry;
  return registry;
}

void Registry::add(const RegistryEntry& entry) {
  const auto at = std::upper_bound(
      entries_.begin(), entries_.end(), entry,
      [](const RegistryEntry& a, const RegistryEntry& b) { return text(a.info->type) < text(b.info->type); });
  entries_.insert(at, entry);
}

const RegistryEntry* Registry::find(std::string_view type) const {
  for (const RegistryEntry& e : entries_)
    if (text(e.info->type) == type) return &e;
  return nullptr;
}

std::vector<std::string> Registry::check() const {
  std::vector<std::string> out;
  for (size_t i = 0; i < entries_.size(); ++i) {
    const ModuleInfo& info = *entries_[i].info;
    const std::string_view type = text(info.type);
    const std::string who = "Module type \"" + std::string(type) + "\" (" + std::string(text(info.label)) + "): ";
    if (type.empty() || info.label == nullptr) out.push_back(who + "has no type string or no label");
    const auto same = [&](size_t k) { return text(entries_[k].info->type) == type; };
    if (i > 0 && same(i - 1) && !(i > 1 && same(i - 2)))
      out.push_back(who + "the type string is also used by \"" + std::string(text(entries_[i - 1].info->label)) +
                    "\"; type strings must be unique");
    check_ids(info.inlets, who, "Inlet", out);
    for (size_t k = 0; k < info.inlets.size(); ++k) {
      const int copies = info.inlets[k].copies;
      if (copies == -1) continue;
      const std::string name =
          who + "Inlet \"" + std::string(text(info.inlets[k].id)) + "\" copies ";
      if (copies < -1 || copies >= int(info.inlets.size()))
        out.push_back(name + std::to_string(copies) + ", which is out of range");
      else if (copies == int(k))
        out.push_back(name + "itself");
      else if (info.inlets[size_t(copies)].copies != -1)
        out.push_back(name + "Inlet \"" + std::string(text(info.inlets[size_t(copies)].id)) +
                      "\", which also copies");
    }
    check_ids(info.outlets, who, "Outlet", out);
    for (const PortInfo& outlet : info.outlets)
      if (outlet.copies != -1)
        out.push_back(who + "Outlet \"" + std::string(text(outlet.id)) +
                      "\" sets copies, which is for Inlets only");
    check_ids(info.params, who, "Parameter", out);
    for (const ParamInfo& p : info.params) check_range(p, who, out);
  }
  return out;
}

std::shared_ptr<const void> load_data(const RegistryEntry& entry, const Json& data, const Setup& setup,
                                      std::string& error) {
  try {
    if (std::shared_ptr<const void> loaded = entry.load(data, setup)) return loaded;
    error = "the Module rejected its data";
  } catch (const std::exception& e) {
    error = e.what();
  } catch (...) {
    error = "the Module rejected its data";
  }
  return nullptr;
}

bool detail::register_module(const RegistryEntry& entry) {
  Registry::global().add(entry);
  return true;
}

}
