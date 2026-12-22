// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/modetable.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace pmo::modetable {
namespace {

constexpr double kPi = 3.14159265358979323846;

struct RatioOrder {
  double ratio;
  double k;
};

constexpr RatioOrder kMembrane[] = {
    {1, 1}, {1.5933405056951118, 2}, {2.1355487866494038, 4}, {2.2954172674276943, 3},
    {2.6530664045492149, 6}, {2.9172954551172237, 4}, {3.1554648154083624, 8},
    {3.5001474903090197, 6}, {3.598484673958096, 5}, {3.6474511791052775, 10},
    {4.0589318833314456, 8}, {4.131738159726722, 12}, {4.2304391279053135, 6},
    {4.6010445344330666, 10}, {4.6100516454373013, 14}, {4.831885262930582, 8},
    {4.9032805732121849, 7}, {5.0835671738777926, 16}, {5.1307689067017748, 12},
    {5.4121184299827227, 10}, {5.5403985098527535, 8}, {5.5531264771781839, 18},
    {5.6508423769253593, 14}, {5.9765402216479542, 12}, {6.0193558074230582, 20},
    {6.1526091715868541, 10}, {6.1631367313033483, 16}, {6.2087321305755578, 9},
    {6.4827354460559574, 22}, {6.5286124515236539, 14}, {6.6689969006581249, 18},
    {6.7462132995096304, 12}, {6.848991602865885, 10}, {6.9436429101521213, 24},
    {7.0707081490271184, 16}, {7.1694266252745136, 20}, {7.3252573325939547, 14},
    {7.4682421090744056, 12}, {7.5145009624403043, 11}, {7.6045361269697622, 18},
    {7.6651978385634116, 22}, {7.8925200271877118, 16}, {8.0710283397175271, 14},
    {8.1313741732811131, 20}, {8.1568737696713036, 12}, {8.156918842286311, 24},
    {8.4500055093467825, 18}, {8.6450787639722719, 26}, {8.6522066947460328, 22},
    {8.6604755567077909, 16}, {8.7810930721030296, 14}, {8.8204471019039712, 13},
    {8.9992144944273953, 20}, {9.1678106518495266, 24}, {9.2388405562932441, 18},
    {9.3905894919197888, 16}, {9.4643390422105895, 14}, {9.5413045907108085, 22},
    {9.6788116919652829, 26}, {9.8078151046272399, 20}, {9.9878428045362195, 18},
    {10.077190494384563, 24}, {10.092254727235487, 16}, {10.126502399486283, 15}};

[[noreturn]] void reject(const std::string& message) { throw std::invalid_argument("modetable: " + message); }

double number(const Json& object, const char* key, double fallback) {
  if (!object.contains(key)) return fallback;
  const Json& value = object.at(key);
  if (!value.is_number()) reject(std::string(key) + " must be a number");
  const double x = value.get<double>();
  if (!std::isfinite(x)) reject(std::string(key) + " must be finite");
  return x;
}

std::string text(const Json& object, const char* key, const std::string& fallback) {
  if (!object.contains(key)) return fallback;
  if (!object.at(key).is_string()) reject(std::string(key) + " must be text");
  return object.at(key).get<std::string>();
}

int formula_count(const Json& formula) {
  const double count = number(formula, "count", 32.0);
  if (count < 1.0 || count > 64.0 || count != std::floor(count)) reject("formula count must be 1 to 64");
  return int(count);
}

void append(std::vector<Mode>& modes, double ratio, double k) {
  if (!std::isfinite(ratio) || !(ratio > 0.0)) reject("formula produced a non-finite ratio");
  Mode mode;
  mode.ratio = ratio;
  mode.k = k;
  modes.push_back(mode);
}

std::vector<Mode> series_modes(const Json& formula) {
  const int count = formula_count(formula);
  const double step = number(formula, "step", 1.0);
  const double power = number(formula, "power", 1.0);
  const double stiffness = number(formula, "B", 0.0);
  if (!(step > 0.0) || !(power > 0.0) || stiffness < 0.0) reject("series step and power must be positive and B nonnegative");
  std::vector<Mode> modes;
  modes.reserve(size_t(count));
  for (int n = 1; n <= count; ++n) {
    const double base = 1.0 + step * double(n - 1);
    const double ratio = std::pow(base, power) * std::sqrt((1.0 + stiffness * double(n * n)) / (1.0 + stiffness));
    append(modes, ratio, double(n));
  }
  return modes;
}

std::vector<Mode> bar_modes(const Json& formula) {
  const int count = formula_count(formula);
  const std::string ends = text(formula, "ends", "free");
  const bool free = ends == "free";
  if (!free && ends != "clamped") reject("bar ends must be free or clamped");
  constexpr double free_beta[] = {4.730040780862, 7.853204624095, 10.995607838002,
                                  14.137165491257, 17.278759657399, 20.420352245626};
  constexpr double clamped_beta[] = {1.875104068711, 4.694091132974, 7.854757438237,
                                     10.995540734875, 14.137168391046};
  std::vector<Mode> modes;
  modes.reserve(size_t(count));
  const double first = free ? free_beta[0] : clamped_beta[0];
  for (int n = 1; n <= count; ++n) {
    double beta = (double(n) + 0.5) * kPi;
    if (!free) beta = (double(n) - 0.5) * kPi;
    if (free && n <= 6) beta = free_beta[n - 1];
    if (!free && n <= 5) beta = clamped_beta[n - 1];
    const double ratio = (beta * beta) / (first * first);
    append(modes, ratio, free ? double(n + 1) : double(n) - 0.5);
  }
  return modes;
}

std::vector<Mode> membrane_modes(const Json& formula) {
  const int count = formula_count(formula);
  std::vector<Mode> modes;
  modes.reserve(size_t(count));
  for (int i = 0; i < count; ++i) append(modes, kMembrane[i].ratio, kMembrane[i].k);
  return modes;
}

std::vector<Mode> rect_modes(const Json& formula) {
  const int count = formula_count(formula);
  const double aspect = number(formula, "aspect", 1.0);
  const double power = number(formula, "power", 0.5);
  if (!(aspect > 0.0) || !(power > 0.0)) reject("rect aspect and power must be positive");
  std::vector<RatioOrder> candidates;
  candidates.reserve(size_t(count * count));
  const double norm = 1.0 + 1.0 / (aspect * aspect);
  for (int m = 1; m <= count; ++m) {
    for (int n = 1; n <= count; ++n) {
      const double value = (double(m * m) + double(n * n) / (aspect * aspect)) / norm;
      candidates.push_back({std::pow(value, power), double(m + n - 1)});
    }
  }
  std::stable_sort(candidates.begin(), candidates.end(), [](const RatioOrder& a, const RatioOrder& b) {
    return a.ratio != b.ratio ? a.ratio < b.ratio : a.k < b.k;
  });
  candidates.resize(size_t(count));
  std::vector<Mode> modes;
  modes.reserve(size_t(count));
  for (const RatioOrder& candidate : candidates) append(modes, candidate.ratio, candidate.k);
  return modes;
}

std::vector<Mode> chladni_modes(const Json& formula) {
  const int count = formula_count(formula);
  const double power = number(formula, "power", 2.0);
  const double b = number(formula, "b", 2.1);
  if (!(power > 0.0) || !(b > 0.0)) reject("chladni power and b must be positive");
  std::vector<RatioOrder> candidates;
  candidates.reserve(size_t(count * count));
  for (int m = 2; m < count + 2; ++m) {
    for (int n = 0; n < count; ++n)
      candidates.push_back({std::pow((double(m) + b * double(n)) * 0.5, power), double(n)});
  }
  std::stable_sort(candidates.begin(), candidates.end(), [](const RatioOrder& a, const RatioOrder& b) {
    return a.ratio != b.ratio ? a.ratio < b.ratio : a.k < b.k;
  });
  candidates.resize(size_t(count));
  std::vector<Mode> modes;
  modes.reserve(size_t(count));
  for (const RatioOrder& candidate : candidates) append(modes, candidate.ratio, candidate.k);
  return modes;
}

std::shared_ptr<Table> parse_formula(const Json& data) {
  const Json& formula = data.at("formula");
  if (!formula.is_object()) reject("formula must be an object");
  const std::string name = text(formula, "name", "");
  auto table = std::make_shared<Table>();
  table->source = data;
  table->name = text(data, "name", "");
  if (name == "series") {
    table->modes = series_modes(formula);
    table->shape = "sin";
  } else if (name == "bar") {
    table->modes = bar_modes(formula);
    table->shape = text(formula, "ends", "free") == "clamped" ? "sin" : "cos";
  } else if (name == "membrane") {
    table->modes = membrane_modes(formula);
    table->shape = "sin";
  } else if (name == "rect") {
    table->modes = rect_modes(formula);
    table->shape = "sin";
  } else if (name == "chladni") {
    table->modes = chladni_modes(formula);
    table->shape = "cos";
  } else {
    reject("unknown formula " + name);
  }
  return table;
}

std::shared_ptr<Table> parse_list(const Json& data) {
  const Json& list = data.at("modes");
  if (!list.is_array() || list.empty() || list.size() > 64) reject("modes must hold 1 to 64 Modes");
  auto table = std::make_shared<Table>();
  table->source = data;
  table->name = text(data, "name", "");
  table->shape = text(data, "shape", "sin");
  if (table->shape != "sin" && table->shape != "cos" && table->shape != "none") reject("shape must be sin, cos or none");
  table->modes.reserve(list.size());
  for (size_t i = 0; i < list.size(); ++i) {
    const Json& item = list[i];
    if (!item.is_object()) reject("each Mode must be an object");
    const bool has_ratio = item.contains("ratio");
    const bool has_hz = item.contains("hz");
    if (has_ratio == has_hz) reject("each Mode needs exactly one of ratio or hz");
    Mode mode;
    mode.fixed = has_hz;
    mode.k = number(item, "k", double(i + 1));
    mode.gain = number(item, "gain", 1.0);
    if (!std::isfinite(mode.k)) reject("Mode k must be finite");
    if (has_ratio) {
      mode.ratio = number(item, "ratio", 0.0);
      if (mode.ratio < 0.01 || mode.ratio > 1000.0) reject("Mode ratio is outside 0.01 to 1000");
      mode.t60 = number(item, "t60", 1.0);
    } else {
      mode.hz = number(item, "hz", 0.0);
      if (mode.hz < 10.0 || mode.hz > 20000.0) reject("Fixed Mode hz is outside 10 to 20000");
      if (!item.contains("t60")) reject("Fixed Mode is missing t60");
      mode.t60 = number(item, "t60", 0.0);
    }
    if (!(mode.t60 > 0.0)) reject("Mode t60 must be above zero");
    table->modes.push_back(mode);
  }
  return table;
}

}

std::shared_ptr<const Table> parse(const Json& data) {
  if (!data.is_object()) reject("table must be an object");
  if (data.contains("format")) {
    const double format = number(data, "format", 1.0);
    if (format != 1.0) reject("format must be 1");
  }
  if (data.contains("modes") == data.contains("formula")) reject("table needs exactly one of modes or formula");
  return data.contains("formula") ? parse_formula(data) : parse_list(data);
}

Json save(const Table& table) { return table.source; }

std::shared_ptr<const Table> to_list(const Table& table) {
  auto listed = std::make_shared<Table>();
  listed->format = table.format;
  listed->name = table.name;
  listed->shape = table.shape;
  listed->modes = table.modes;
  listed->source = table.source;
  listed->source.erase("formula");
  listed->source["format"] = 1;
  listed->source["shape"] = table.shape;
  listed->source["modes"] = Json::array();
  for (const Mode& mode : table.modes) {
    Json item{{"gain", mode.gain}, {"t60", mode.t60}, {"k", mode.k}};
    if (mode.fixed) item["hz"] = mode.hz;
    else item["ratio"] = mode.ratio;
    listed->source["modes"].push_back(std::move(item));
  }
  return listed;
}

double position_weight(std::string_view shape, double k, double x) {
  if (shape == "none") return 1.0;
  if (shape == "cos") return std::cos(kPi * k * x);
  return std::sin(kPi * k * x);
}

}
