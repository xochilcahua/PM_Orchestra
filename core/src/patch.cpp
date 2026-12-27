// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/patch.h>

#include "engine/bypass.h"

#include <cmath>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <unordered_set>
#include <utility>

namespace pmo {

namespace {

using OrderedJson = nlohmann::ordered_json;

constexpr const char* kNotePriorities[] = {"last", "low", "high"};
constexpr const char* kRateClasses[] = {"eco", "normal", "high"};
constexpr const char* kModuleDensities[] = {"exp", "cmp", "min"};
constexpr const char* kControlWidgets[] = {"knob", "vslider", "tick", "dropdown", "switcher"};
constexpr const char* kControlCurves[] = {"LINEAR", "LOG", "EXP"};

struct PatchError : std::runtime_error {
  using std::runtime_error::runtime_error;
};
[[noreturn]] void fail(const std::string& where, const std::string& what) { throw PatchError(where + ": " + what); }

std::string in_quotes(std::string_view s) { return "\"" + std::string(s) + "\""; }

std::string show(const Json& v) {
  if (v.is_structured()) return v.is_array() ? "an array" : "an object";
  std::string s = v.dump(-1, ' ', false, Json::error_handler_t::replace);
  if (s.size() > 60) s = s.substr(0, 60) + "...";
  return s;
}

std::optional<Json> take(Json& object, const char* key) {
  const auto it = object.find(key);
  if (it == object.end()) return std::nullopt;
  std::optional<Json> value(std::in_place, std::move(*it));
  object.erase(it);
  return value;
}

Json need(Json& object, const char* key, const std::string& where) {
  std::optional<Json> v = take(object, key);
  if (!v) fail(where, "the key " + in_quotes(key) + " is missing");
  return std::move(*v);
}

void check_object(const Json& v, const std::string& where) {
  if (!v.is_object()) fail(where, "must be an object, not " + show(v));
}

int64_t to_int(const Json& v, int64_t lo, int64_t hi, const std::string& where) {
  if (!v.is_number_integer()) fail(where, "must be a whole number, not " + show(v));
  const bool too_big = v.is_number_unsigned() && v.get<uint64_t>() > uint64_t(hi);
  if (too_big || v.get<int64_t>() < lo || v.get<int64_t>() > hi)
    fail(where, show(v) + " is outside " + std::to_string(lo) + " to " + std::to_string(hi));
  return v.get<int64_t>();
}

uint32_t to_id(const Json& v, const std::string& where) {
  return uint32_t(to_int(v, 0, std::numeric_limits<uint32_t>::max(), where));
}

double to_number(const Json& v, const std::string& where) {
  if (!v.is_number()) fail(where, "must be a number, not " + show(v));
  return v.get<double>();
}

bool to_bool(const Json& v, const std::string& where) {
  if (!v.is_boolean()) fail(where, "must be true or false, not " + show(v));
  return v.get<bool>();
}

std::string to_string(const Json& v, const std::string& where) {
  if (!v.is_string()) fail(where, "must be a string, not " + show(v));
  return v.get<std::string>();
}

template <class Enum, size_t N>
Enum to_enum(const Json& v, const char* const (&names)[N], const std::string& where) {
  std::string options;
  for (size_t i = 0; i < N; ++i) {
    if (v == names[i]) return Enum(i);
    options += (i > 0 ? ", " : "") + in_quotes(names[i]);
  }
  fail(where, show(v) + " is not one of " + options);
}

template <class Enum, size_t N>
std::optional<Enum> match_enum(const Json& v, const char* const (&names)[N]) {
  for (size_t i = 0; i < N; ++i)
    if (v == names[i]) return Enum(i);
  return std::nullopt;
}

std::optional<std::vector<std::string>> read_tags(const Json& v) {
  if (!v.is_array()) return std::nullopt;
  std::vector<std::string> tags;
  tags.reserve(v.size());
  for (const Json& item : v) {
    if (!item.is_string()) return std::nullopt;
    tags.push_back(item.get<std::string>());
  }
  return tags;
}

PatchSettings read_settings(Json j) {
  const std::string where = "settings";
  check_object(j, where);
  PatchSettings s;
  if (const auto v = take(j, "polyphony")) s.polyphony = int(to_int(*v, 1, kMaxPolyphony, where + ".polyphony"));
  if (const auto v = take(j, "mono")) s.mono = to_bool(*v, where + ".mono");
  if (const auto v = take(j, "legato")) s.legato = to_bool(*v, where + ".legato");
  if (const auto v = take(j, "glide_time")) {
    s.glide_time = to_number(*v, where + ".glide_time");
    if (s.glide_time < 0.0) fail(where + ".glide_time", show(*v) + " is less than 0");
  }
  if (const auto v = take(j, "note_priority"))
    s.note_priority = to_enum<NotePriority>(*v, kNotePriorities, where + ".note_priority");
  if (const auto v = take(j, "rate_class")) s.rate_class = to_enum<RateClass>(*v, kRateClasses, where + ".rate_class");
  if (const auto v = take(j, "block_size")) {
    s.block_size = int(to_int(*v, 1, kMaxFrames, where + ".block_size"));
    if ((s.block_size & (s.block_size - 1)) != 0) fail(where + ".block_size", show(*v) + " is not a power of two");
  }
  if (const auto v = take(j, "seed")) {
    if (!v->is_number_unsigned()) fail(where + ".seed", "must be a whole number from 0 to 2^64 - 1, not " + show(*v));
    s.seed = v->get<uint64_t>();
  }
  if (const auto v = take(j, "safety_limiter")) s.safety_limiter = to_bool(*v, where + ".safety_limiter");
  s.unknown = std::move(j);
  return s;
}

double clamp_to_range(double v, const ParamInfo& p) {
  constexpr double kFloatMax = std::numeric_limits<float>::max();
  if (v > p.max && (v > kFloatMax || float(v) > p.max)) return p.max;
  if (v < p.min && (v < -kFloatMax || float(v) < p.min)) return p.min;
  return v;
}

double read_param(const Json& v, const ParamInfo& p, const std::string& where) {
  const double x = to_number(v, where);
  if (p.unit != Unit::Choice) return clamp_to_range(x, p);
  if (x != std::floor(x)) fail(where, "a Choice must be a whole number, not " + show(v));
  if (x < p.min || x > p.max)
    fail(where, show(v) + " is outside the Choice's options 0 to " + std::to_string(int(p.max)));
  return x;
}

void check_depth(std::string_view text) {
  int depth = 0;
  bool in_string = false;
  for (size_t i = 0; i < text.size(); ++i) {
    const char c = text[i];
    if (in_string) {
      if (c == '\\')
        ++i;
      else if (c == '"')
        in_string = false;
    } else if (c == '"') {
      in_string = true;
    } else if (c == '[' || c == '{') {
      if (++depth > kMaxPatchDepth)
        fail("the JSON document", "is nested more than " + std::to_string(kMaxPatchDepth) + " levels deep");
    } else if (c == ']' || c == '}') {
      --depth;
    }
  }
}

struct Reader {
  const Registry& registry;
  float sample_rate;
  Patch patch;
  std::map<uint32_t, const RegistryEntry*> modules{};

  const ModuleInfo& module_info(uint32_t id, const std::string& where) const {
    const auto it = modules.find(id);
    if (it == modules.end()) fail(where, "there is no Module with id " + std::to_string(id));
    return *it->second->info;
  }

  const ParamInfo& param_info(uint32_t id, const std::string& param, const std::string& where) const {
    const ModuleInfo& info = module_info(id, where);
    const int i = index_of(info.params, param);
    if (i < 0) fail(where, "Module " + name(id) + " has no Parameter " + in_quotes(param));
    return info.params[size_t(i)];
  }

  std::string name(uint32_t id) const {
    return std::to_string(id) + " (" + modules.at(id)->info->type + ")";
  }

  void read_module(Json j, const std::string& where) {
    check_object(j, where);
    PatchModule m;
    m.id = to_id(need(j, "id", where), where + ".id");
    m.type = to_string(need(j, "type", where), where + ".type");
    const RegistryEntry* entry = registry.find(m.type);
    if (entry == nullptr) fail(where + ".type", "unknown Module type " + in_quotes(m.type));
    if (!modules.emplace(m.id, entry).second)
      fail(where + ".id", std::to_string(m.id) + " is already used by another Module; ids must be unique");
    if (const auto v = take(j, "label")) m.label = to_string(*v, where + ".label");
    if (const auto v = take(j, "bypass")) {
      m.bypass = to_bool(*v, where + ".bypass");
      if (*m.bypass && bypass_rule_for(m.type).kind == BypassKind::Forbidden)
        fail(where + ".bypass", "Module " + name(m.id) + " cannot be bypassed");
    }
    if (const auto v = take(j, "density")) {
      const std::string text = to_string(*v, where + ".density");
      if (const auto e = match_enum<ModuleDensity>(*v, kModuleDensities)) m.density = *e;
      else m.density_raw = text;
    }

    Json params = take(j, "params").value_or(Json::object());
    check_object(params, where + ".params");
    const bool envelope = std::string_view(entry->info->type) == "envelope";
    std::optional<double> legacy_curve;
    if (envelope) {
      const auto it = params.find("curve");
      if (it != params.end()) {
        const ParamInfo legacy{"curve", "Curve", -1.0f, 1.0f, 0.0f, Unit::Plain};
        legacy_curve = read_param(*it, legacy, where + ".params.curve");
      }
    }
    std::unordered_set<std::string> provided;
    for (const ParamInfo& p : entry->info->params) {
      const auto v = take(params, p.id);
      if (v) provided.insert(p.id);
      m.params[p.id] = v ? read_param(*v, p, where + ".params." + p.id) : double(p.def);
    }
    if (legacy_curve) {
      for (const char* id : {"attack_curve", "decay_curve", "release_curve"})
        if (!provided.contains(id)) m.params[id] = *legacy_curve;
      params.erase("curve");
    }
    m.unknown_params = std::move(params);

    if (const auto v = take(j, "pos")) {
      if (!v->is_array() || v->size() != 2) fail(where + ".pos", "must be [x, y]");
      for (size_t i = 0; i < 2; ++i) m.pos[i] = to_number((*v)[i], where + ".pos");
    }
    m.data = take(j, "data");
    if (m.data && entry->load != nullptr) {
      std::string error;
      if (!load_data(*entry, *m.data, Setup{sample_rate, patch.settings.block_size}, error))
        fail(where + ".data", "Module " + name(m.id) + " cannot use it: " + error);
    }
    m.unknown = std::move(j);
    patch.modules.push_back(std::move(m));
  }

  CableSource read_source(Json j, const std::string& where) const {
    check_object(j, where);
    CableSource s;
    s.module = to_id(need(j, "module", where), where + ".module");
    s.outlet = to_string(need(j, "outlet", where), where + ".outlet");
    const ModuleInfo& info = module_info(s.module, where);
    if (index_of(info.outlets, s.outlet) < 0) {
      const std::string missing = "Module " + name(s.module) + " has no Outlet " + in_quotes(s.outlet);
      const bool is_inlet = index_of(info.inlets, s.outlet) >= 0;
      fail(where, missing + (is_inlet ? "; that is an Inlet, and a Cable starts at an Outlet" : ""));
    }
    s.unknown = std::move(j);
    return s;
  }

  CableTarget read_target(Json j, const std::string& where) const {
    check_object(j, where);
    CableTarget t;
    t.module = to_id(need(j, "module", where), where + ".module");
    const ModuleInfo& info = module_info(t.module, where);
    const auto inlet = take(j, "inlet"), param = take(j, "param");
    if (inlet.has_value() == param.has_value()) fail(where, "needs either \"inlet\" or \"param\"");
    if (inlet) {
      t.inlet = to_string(*inlet, where + ".inlet");
      if (index_of(info.inlets, t.inlet) < 0)
        fail(where, "Module " + name(t.module) + " has no Inlet " + in_quotes(t.inlet));
    } else {
      t.param = to_string(*param, where + ".param");
      if (param_info(t.module, t.param, where).unit == Unit::Choice)
        fail(where, "Parameter " + in_quotes(t.param) + " of Module " + name(t.module) +
                        " is a Choice, and a Choice takes no Cables");
    }
    t.unknown = std::move(j);
    return t;
  }

  void read_cable(Json j, const std::string& where) {
    check_object(j, where);
    PatchCable c;
    c.from = read_source(need(j, "from", where), where + ".from");
    c.to = read_target(need(j, "to", where), where + ".to");
    if (const auto v = take(j, "amount")) {
      c.amount = to_number(*v, where + ".amount");
      if (std::abs(c.amount) > std::numeric_limits<float>::max())
        fail(where + ".amount", show(*v) + " is too large; it must be finite as a 32-bit float");
    }
    c.unknown = std::move(j);
    patch.cables.push_back(std::move(c));
  }

  void read_exposed(Json j, const std::string& where) {
    check_object(j, where);
    ExposedControl e;
    e.module = to_id(need(j, "module", where), where + ".module");
    e.param = to_string(need(j, "param", where), where + ".param");
    e.label = param_info(e.module, e.param, where).label;
    if (const auto v = take(j, "label")) e.label = to_string(*v, where + ".label");
    e.slot = int(to_int(need(j, "slot", where), 0, kControlSlots - 1, where + ".slot"));
    for (const ExposedControl& other : patch.exposed)
      if (other.slot == e.slot)
        fail(where + ".slot", "Control Slot " + std::to_string(e.slot) + " is already used by Exposed Control \"" +
                                  other.param + "\" of Module " + std::to_string(other.module));
    if (const auto v = take(j, "group")) e.group = to_string(*v, where + ".group");
    if (const auto v = take(j, "widget")) {
      const std::string text = to_string(*v, where + ".widget");
      if (const auto w = match_enum<ControlWidget>(*v, kControlWidgets)) e.widget = *w;
      else e.widget_raw = text;
    }
    if (const auto v = take(j, "curve")) {
      const std::string text = to_string(*v, where + ".curve");
      if (const auto c = match_enum<ControlCurve>(*v, kControlCurves)) e.curve = *c;
      else e.curve_raw = text;
    }
    if (const auto v = take(j, "visible")) e.visible = to_bool(*v, where + ".visible");
    e.unknown = std::move(j);
    patch.exposed.push_back(std::move(e));
  }

  void read_list(Json& document, const char* key, void (Reader::*read_item)(Json, const std::string&)) {
    std::optional<Json> list = take(document, key);
    if (!list) return;
    if (!list->is_array()) fail(key, "must be an array, not " + show(*list));
    for (size_t i = 0; i < list->size(); ++i)
      (this->*read_item)(std::move((*list)[i]), std::string(key) + "[" + std::to_string(i) + "]");
  }

  void read_metadata(Json& j) {
    const auto read_string = [&](const char* key, std::optional<std::string>& field) {
      if (const auto v = take(j, key)) {
        if (v->is_string()) field = v->get<std::string>();
        else j[key] = std::move(*v);
      }
    };
    read_string("name", patch.name);
    read_string("author", patch.author);
    if (const auto v = take(j, "tags")) {
      if (const auto tags = read_tags(*v)) patch.tags = *tags;
      else j["tags"] = std::move(*v);
    }
    read_string("notes", patch.notes);
  }

  void read(Json j) {
    check_object(j, "the JSON document");
    const Json format = need(j, "format", "the JSON document");
    if (format != 1) fail("format", "this version reads Patch format 1, not " + show(format));
    read_metadata(j);
    if (auto v = take(j, "settings")) patch.settings = read_settings(std::move(*v));
    read_list(j, "modules", &Reader::read_module);
    read_list(j, "cables", &Reader::read_cable);
    read_list(j, "exposed", &Reader::read_exposed);
    patch.unknown = std::move(j);
  }
};

Json number(double v) {
  constexpr double kExact = 9007199254740992.0;
  if (v == std::floor(v) && std::abs(v) <= kExact && !(v == 0.0 && std::signbit(v))) return int64_t(v);
  return v;
}

void add_unknown(OrderedJson& object, const Json& unknown) {
  if (!unknown.is_object()) return;
  std::unordered_set<std::string> known;
  known.reserve(object.size());
  for (const auto& [key, value] : object.items()) known.insert(key);
  auto& members = object.get_ref<OrderedJson::object_t&>();
  for (const auto& [key, value] : unknown.items())
    if (!known.contains(key)) members.emplace_new_key(key, OrderedJson(value));
}

OrderedJson write_settings(const PatchSettings& s) {
  OrderedJson j = OrderedJson::object();
  j["polyphony"] = s.polyphony;
  j["mono"] = s.mono;
  j["legato"] = s.legato;
  j["glide_time"] = OrderedJson(number(s.glide_time));
  j["note_priority"] = kNotePriorities[size_t(s.note_priority)];
  j["rate_class"] = kRateClasses[size_t(s.rate_class)];
  j["block_size"] = s.block_size;
  j["seed"] = s.seed;
  j["safety_limiter"] = s.safety_limiter;
  add_unknown(j, s.unknown);
  return j;
}

OrderedJson write_module(const PatchModule& m) {
  OrderedJson j = OrderedJson::object();
  j["id"] = m.id;
  j["type"] = m.type;
  if (m.label) j["label"] = *m.label;
  if (m.bypass) j["bypass"] = *m.bypass;
  if (m.density) j["density"] = kModuleDensities[size_t(*m.density)];
  else if (m.density_raw) j["density"] = *m.density_raw;
  Json params = m.unknown_params.is_object() ? m.unknown_params : Json::object();
  for (const auto& [id, value] : m.params) params[id] = number(value);
  j["params"] = OrderedJson(params);
  if (m.data) j["data"] = OrderedJson(*m.data);
  OrderedJson pos = OrderedJson::array();
  for (const double v : m.pos) pos.push_back(OrderedJson(number(v)));
  j["pos"] = std::move(pos);
  add_unknown(j, m.unknown);
  return j;
}

OrderedJson write_cable(const PatchCable& c) {
  OrderedJson from = OrderedJson::object();
  from["module"] = c.from.module;
  from["outlet"] = c.from.outlet;
  add_unknown(from, c.from.unknown);
  OrderedJson to = OrderedJson::object();
  to["module"] = c.to.module;
  if (c.to.param.empty())
    to["inlet"] = c.to.inlet;
  else
    to["param"] = c.to.param;
  add_unknown(to, c.to.unknown);
  OrderedJson j = OrderedJson::object();
  j["from"] = std::move(from);
  j["to"] = std::move(to);
  j["amount"] = OrderedJson(number(c.amount));
  add_unknown(j, c.unknown);
  return j;
}

OrderedJson write_exposed(const ExposedControl& e) {
  OrderedJson j = OrderedJson::object();
  j["module"] = e.module;
  j["param"] = e.param;
  j["label"] = e.label;
  j["slot"] = e.slot;
  if (e.group) j["group"] = *e.group;
  if (e.widget) j["widget"] = kControlWidgets[size_t(*e.widget)];
  else if (e.widget_raw) j["widget"] = *e.widget_raw;
  if (e.curve) j["curve"] = kControlCurves[size_t(*e.curve)];
  else if (e.curve_raw) j["curve"] = *e.curve_raw;
  if (e.visible) j["visible"] = *e.visible;
  add_unknown(j, e.unknown);
  return j;
}

template <class T>
OrderedJson write_list(const std::vector<T>& items, OrderedJson (*write_item)(const T&)) {
  OrderedJson j = OrderedJson::array();
  for (const T& item : items) j.push_back(write_item(item));
  return j;
}

}

LoadResult load_patch(std::string_view text, const Registry& registry, Patch& patch, float sample_rate) {
  try {
    Reader reader{registry, sample_rate, {}};
    check_depth(text);
    reader.read(Json::parse(text));
    patch = std::move(reader.patch);
    return {true, {}};
  } catch (const Json::parse_error& e) {
    return {false, std::string("this is not valid JSON: ") + e.what()};
  } catch (const Json::out_of_range& e) {
    return {false, std::string("every number in the JSON must be finite: ") + e.what()};
  } catch (const std::exception& e) {
    return {false, e.what()};
  } catch (...) {
    return {false, "the Patch could not be loaded"};
  }
}

std::string save_patch(const Patch& patch) {
  OrderedJson j = OrderedJson::object();
  j["format"] = 1;
  if (patch.name) j["name"] = *patch.name;
  if (patch.author) j["author"] = *patch.author;
  if (patch.tags) {
    OrderedJson tags = OrderedJson::array();
    for (const std::string& tag : *patch.tags) tags.push_back(tag);
    j["tags"] = std::move(tags);
  }
  if (patch.notes) j["notes"] = *patch.notes;
  j["settings"] = write_settings(patch.settings);
  j["modules"] = write_list(patch.modules, write_module);
  j["cables"] = write_list(patch.cables, write_cable);
  j["exposed"] = write_list(patch.exposed, write_exposed);
  add_unknown(j, patch.unknown);
  return j.dump(2, ' ', false, OrderedJson::error_handler_t::replace) + "\n";
}

}
