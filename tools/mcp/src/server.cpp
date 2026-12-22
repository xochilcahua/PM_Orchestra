// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/mcp/server.h>

#include <pmo/analyze/report.h>
#include <pmo/analyze/wav.h>
#include <pmo/patch.h>
#include <pmo/registry.h>
#include <pmo/render/render.h>
#include <pmo/sha256.h>

#include <nlohmann/json.hpp>

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <istream>
#include <iterator>
#include <optional>
#include <ostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace pmo::mcp {

namespace {

using Json = nlohmann::json;

constexpr size_t kMaxLineBytes = 16u * 1024u * 1024u;

using InvalidParams = InvalidParamsError;

struct ToolError : std::runtime_error {
  using std::runtime_error::runtime_error;
};

enum class LineStatus { Line, TooLong, Eof };

LineStatus read_line(std::istream& in, std::string& line) {
  line.clear();
  bool saw_any = false;
  bool too_long = false;
  char c = 0;
  while (in.get(c)) {
    saw_any = true;
    if (c == '\n') {
      if (!line.empty() && line.back() == '\r') line.pop_back();
      return too_long ? LineStatus::TooLong : LineStatus::Line;
    }
    if (line.size() >= kMaxLineBytes) {
      too_long = true;
    } else if (!too_long) {
      line.push_back(c);
    }
  }
  if (!saw_any) return LineStatus::Eof;
  if (!line.empty() && line.back() == '\r') line.pop_back();
  return too_long ? LineStatus::TooLong : LineStatus::Line;
}

Json error_response(const Json& id, int code, const std::string& message) {
  return Json{{"jsonrpc", "2.0"}, {"id", id}, {"error", {{"code", code}, {"message", message}}}};
}

Json result_response(const Json& id, Json result) {
  return Json{{"jsonrpc", "2.0"}, {"id", id}, {"result", std::move(result)}};
}

std::string field_string(const Json& object, const char* key) {
  if (!object.contains(key) || !object[key].is_string())
    throw InvalidParams(std::string("missing string argument: ") + key);
  return object[key].get<std::string>();
}

std::optional<std::string> optional_string(const Json& object, const char* key) {
  if (!object.contains(key)) return std::nullopt;
  if (!object[key].is_string()) throw InvalidParams(std::string("argument must be a string: ") + key);
  return object[key].get<std::string>();
}

std::optional<double> optional_bounded_number(const Json& object, const char* key, double lo, double hi,
                                              bool open_lo) {
  if (!object.contains(key)) return std::nullopt;
  if (!object[key].is_number()) throw InvalidParams(std::string("argument must be a number: ") + key);
  const double value = object[key].get<double>();
  if (!std::isfinite(value) || (open_lo ? value <= lo : value < lo) || value > hi) {
    std::ostringstream message;
    message << key << " must be finite, " << (open_lo ? "above " : "at least ") << lo
            << ", and at most " << hi;
    throw InvalidParams(message.str());
  }
  return value;
}

bool optional_bool(const Json& object, const char* key, bool fallback) {
  if (!object.contains(key)) return fallback;
  if (!object[key].is_boolean()) throw InvalidParams(std::string("argument must be a boolean: ") + key);
  return object[key].get<bool>();
}

using Path = std::filesystem::path;

bool path_within(const Path& root, const Path& candidate) {
  auto root_it = root.begin();
  auto candidate_it = candidate.begin();
  for (; root_it != root.end(); ++root_it, ++candidate_it) {
    if (candidate_it == candidate.end() || *root_it != *candidate_it) return false;
  }
  return true;
}

Path resolve_write_path(const Path& root, const std::string& raw, const char* extension, bool overwrite) {
  if (raw.empty()) throw InvalidParams("write path must not be empty");
  if (raw.find('\0') != std::string::npos) throw InvalidParams("write path must not contain a NUL byte");
  std::error_code ec;
  const Path requested(raw);
  const Path candidate = requested.is_absolute() ? requested : root / requested;
  Path resolved = std::filesystem::weakly_canonical(candidate, ec);
  if (ec) throw InvalidParams("cannot resolve write path " + raw + ": " + ec.message());
  if (!path_within(root, resolved)) throw InvalidParams("write path is outside the write root: " + raw);
  Path current = candidate;
  for (int depth = 0;; ++depth) {
    if (depth >= 40) throw InvalidParams("too many symbolic links in write path: " + raw);
    ec.clear();
    const std::filesystem::file_status status = std::filesystem::symlink_status(current, ec);
    if (ec) {
      if (ec == std::errc::no_such_file_or_directory) break;
      throw InvalidParams("cannot resolve write path " + raw + ": " + ec.message());
    }
    if (!std::filesystem::is_symlink(status)) break;
    const Path link = std::filesystem::read_symlink(current, ec);
    if (ec) throw InvalidParams("cannot resolve write path " + raw + ": " + ec.message());
    const Path target = link.is_absolute() ? link : current.parent_path() / link;
    resolved = std::filesystem::weakly_canonical(target, ec);
    if (ec) throw InvalidParams("cannot resolve write path " + raw + ": " + ec.message());
    if (!path_within(root, resolved)) throw InvalidParams("write path is outside the write root: " + raw);
    current = resolved;
  }
  if (resolved.extension() != extension)
    throw InvalidParams("write path must end in " + std::string(extension) + ": " + raw);
  const bool exists = std::filesystem::exists(resolved, ec);
  if (ec) throw InvalidParams("cannot inspect write path " + raw + ": " + ec.message());
  if (exists && !overwrite)
    throw InvalidParams("refusing to overwrite existing file without overwrite true: " + raw);
  return resolved;
}

Path resolve_root(const std::string& configured) {
  std::error_code ec;
  Path base;
  if (configured.empty()) {
    base = std::filesystem::current_path(ec);
    if (ec) throw ToolError("cannot determine write root: " + ec.message());
  } else {
    base = Path(configured);
  }
  const Path resolved = std::filesystem::weakly_canonical(base, ec);
  if (ec) throw ToolError("cannot resolve write root " + base.string() + ": " + ec.message());
  return resolved;
}

std::optional<uint64_t> optional_seed(const Json& object, const char* key) {
  if (!object.contains(key)) return std::nullopt;
  const Json& value = object[key];
  if (value.is_number_unsigned()) return value.get<uint64_t>();
  if (value.is_number_integer()) {
    const int64_t signed_value = value.get<int64_t>();
    if (signed_value < 0) throw InvalidParams("seed must be a non-negative integer");
    return uint64_t(signed_value);
  }
  throw InvalidParams("seed must be a non-negative integer");
}

std::string read_file(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  if (!file.is_open()) throw ToolError("cannot read " + path);
  std::string data{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
  if (file.bad()) throw ToolError("cannot read " + path);
  return data;
}

bool looks_like_json_text(std::string_view text) {
  size_t i = 0;
  while (i < text.size() && (text[i] == ' ' || text[i] == '\t' || text[i] == '\n' || text[i] == '\r')) ++i;
  return i < text.size() && (text[i] == '{' || text[i] == '[');
}

std::string patch_argument_text(const Json& args, const char* key) {
  const std::string value = field_string(args, key);
  if (looks_like_json_text(value)) return value;
  return read_file(value);
}

std::string unit_name(Unit unit) {
  switch (unit) {
    case Unit::Plain: return "Plain";
    case Unit::Semitones: return "Semitones";
    case Unit::Decibels: return "Decibels";
    case Unit::Seconds: return "Seconds";
    case Unit::Hertz: return "Hertz";
    case Unit::Choice: return "Choice";
  }
  return "Plain";
}

std::string taper_name(Taper taper) {
  switch (taper) {
    case Taper::Linear: return "Linear";
    case Taper::Fine: return "Fine";
  }
  return "Linear";
}

Json list_modules_payload() {
  Json modules = Json::array();
  for (const RegistryEntry& entry : Registry::global().entries()) {
    const ModuleInfo& info = *entry.info;
    Json inlets = Json::array();
    for (const PortInfo& port : info.inlets) {
      inlets.push_back({{"id", port.id}, {"label", port.label}, {"copies", port.copies}});
    }
    Json outlets = Json::array();
    for (const PortInfo& port : info.outlets) {
      outlets.push_back({{"id", port.id}, {"label", port.label}});
    }
    Json parameters = Json::array();
    for (const ParamInfo& param : info.params) {
      Json options = Json::array();
      for (const char* option : param.options) options.push_back(option);
      parameters.push_back({{"id", param.id},
                            {"label", param.label},
                            {"unit", unit_name(param.unit)},
                            {"min", double(param.min)},
                            {"max", double(param.max)},
                            {"default", double(param.def)},
                            {"taper", taper_name(param.taper)},
                            {"options", std::move(options)}});
    }
    modules.push_back({{"type", info.type},
                       {"label", info.label},
                       {"inlets", std::move(inlets)},
                       {"outlets", std::move(outlets)},
                       {"parameters", std::move(parameters)}});
  }
  return Json{{"modules", std::move(modules)}};
}

Json validate_patch_payload(const Json& args) {
  const std::optional<std::string> path = optional_string(args, "path");
  const std::optional<std::string> patch = optional_string(args, "patch");
  if (!path && !patch) throw InvalidParams("validate_patch needs patch or path");
  std::string text;
  try {
    if (path) {
      text = read_file(*path);
    } else if (looks_like_json_text(*patch)) {
      text = *patch;
    } else {
      text = read_file(*patch);
    }
  } catch (const std::exception& error) {
    return Json{{"ok", false}, {"error", error.what()}};
  }
  Patch parsed;
  const LoadResult loaded = load_patch(text, Registry::global(), parsed, 48000.0f);
  if (!loaded.ok) return Json{{"ok", false}, {"error", loaded.error}};
  return Json{{"ok", true}};
}

Json save_patch_payload(const Json& args, const Path& root) {
  const std::string path = field_string(args, "path");
  const bool overwrite = optional_bool(args, "overwrite", false);
  if (!args.contains("patch")) throw InvalidParams("save_patch needs patch");
  std::string text;
  if (args["patch"].is_string()) {
    const std::string value = args["patch"].get<std::string>();
    if (looks_like_json_text(value)) {
      text = value;
    } else {
      std::ifstream file(value, std::ios::binary);
      if (!file.is_open()) return Json{{"ok", false}, {"error", "cannot read " + value}};
      text.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
      if (file.bad()) return Json{{"ok", false}, {"error", "cannot read " + value}};
    }
  } else if (args["patch"].is_object()) {
    text = args["patch"].dump();
  } else {
    throw InvalidParams("patch must be a string or an object");
  }
  Patch parsed;
  const LoadResult loaded = load_patch(text, Registry::global(), parsed, 48000.0f);
  if (!loaded.ok) return Json{{"ok", false}, {"error", loaded.error}};
  const std::string canonical = save_patch(parsed);
  const Path target = resolve_write_path(root, path, ".json", overwrite);
  std::ofstream file(target, std::ios::binary);
  if (!file.is_open()) throw ToolError("cannot write " + path);
  file.write(canonical.data(), std::streamsize(canonical.size()));
  if (!file.good()) throw ToolError("cannot write " + path);
  return Json{{"ok", true}, {"path", path}};
}

Json load_patch_payload(const Json& args) {
  const std::string path = field_string(args, "path");
  std::string text;
  try {
    text = read_file(path);
  } catch (const std::exception& error) {
    return Json{{"ok", false}, {"error", error.what()}};
  }
  Patch parsed;
  const LoadResult loaded = load_patch(text, Registry::global(), parsed, 48000.0f);
  if (!loaded.ok) return Json{{"ok", false}, {"error", loaded.error}};
  return Json{{"ok", true}, {"patch", Json::parse(save_patch(parsed))}};
}

Json render_patch_payload(const Json& args, const Path& root) {
  render::Request request;
  request.patch_text = patch_argument_text(args, "patch");
  request.patch_label = "";
  const std::optional<std::string> notes = optional_string(args, "notes");
  const std::optional<std::string> notes_path = optional_string(args, "notes_path");
  if (notes_path) request.notes_path = *notes_path;
  else if (notes) request.notes_text = *notes;
  const std::string output_path = field_string(args, "out");
  const bool overwrite = optional_bool(args, "overwrite", false);
  request.seconds = optional_bounded_number(args, "seconds", 0.0, 600.0, true);
  request.rate = optional_bounded_number(args, "rate", 1000.0, 1e6, false);
  request.seed = optional_seed(args, "seed");
  if (const std::optional<double> tempo = optional_bounded_number(args, "tempo", 0.0, 1000.0, true))
    request.tempo = *tempo;
  if (const std::optional<std::string> rate_class = optional_string(args, "rate_class")) {
    if (*rate_class == "eco") request.rate_class = RateClass::Eco;
    else if (*rate_class == "normal") request.rate_class = RateClass::Normal;
    else if (*rate_class == "high") request.rate_class = RateClass::High;
    else throw InvalidParams("rate_class must be eco, normal or high");
  }
  const Path target = resolve_write_path(root, output_path, ".wav", overwrite);
  request.output_path = target.string();
  request.host_buffer = 512;
  const render::Outcome outcome = render::render(request);
  (void)outcome;
  return Json{{"path", output_path}, {"sha256", pmo::sha256_hex(read_file(target.string()))}};
}

std::string analyze_wav_text(const Json& args, const Path& root) {
  const std::string path = field_string(args, "path");
  const std::optional<std::string> spectrogram = optional_string(args, "spectrogram");
  const bool overwrite = optional_bool(args, "overwrite", false);
  std::optional<Path> spectrogram_target;
  if (spectrogram) spectrogram_target = resolve_write_path(root, *spectrogram, ".png", overwrite);
  analyze::Audio audio;
  std::string error;
  if (!analyze::read_wav(path, audio, &error)) throw ToolError(error);
  analyze::PeakOptions peaks;
  peaks.measure_t60 = true;
  const std::string text = analyze::report_json(audio, peaks);
  if (spectrogram_target) {
    std::string spectrogram_error;
    if (!analyze::write_report_spectrogram(spectrogram_target->string(), audio, analyze::SpectrogramOptions{},
                                           &spectrogram_error))
      throw ToolError(spectrogram_error);
  }
  return text;
}

uint32_t module_argument(const Json& object) {
  if (!object.contains("module")) throw InvalidParams("missing integer argument: module");
  const Json& value = object["module"];
  if (value.is_number_unsigned()) {
    const uint64_t raw = value.get<uint64_t>();
    if (raw > 0xFFFFFFFFull) throw InvalidParams("module must be a non-negative 32-bit integer");
    return uint32_t(raw);
  }
  if (value.is_number_integer()) {
    const int64_t raw = value.get<int64_t>();
    if (raw < 0 || uint64_t(raw) > 0xFFFFFFFFull)
      throw InvalidParams("module must be a non-negative 32-bit integer");
    return uint32_t(raw);
  }
  throw InvalidParams("argument must be an integer: module");
}

double finite_number(const Json& object, const char* key) {
  if (!object.contains(key)) throw InvalidParams(std::string("missing number argument: ") + key);
  if (!object[key].is_number()) throw InvalidParams(std::string("argument must be a number: ") + key);
  const double value = object[key].get<double>();
  if (!std::isfinite(value)) throw InvalidParams(std::string("argument must be finite: ") + key);
  return value;
}

std::string load_live_text(const Json& args) {
  const std::optional<std::string> path = optional_string(args, "path");
  const std::optional<std::string> patch = optional_string(args, "patch");
  if (!path && !patch) throw InvalidParams("load_patch_live needs patch or path");
  if (path) return read_file(*path);
  if (looks_like_json_text(*patch)) return *patch;
  return read_file(*patch);
}

std::string notes_live_text(const Json& args) {
  const std::optional<std::string> path = optional_string(args, "notes_path");
  const std::optional<std::string> notes = optional_string(args, "notes");
  if (path) return read_file(*path);
  if (notes) return *notes;
  throw InvalidParams("play_notes needs notes or notes_path");
}

Json tools_list(bool with_live) {
  Json tools = Json::array();
  tools.push_back({{"name", "list_modules"},
                   {"description", "List every registered Module with its Inlets, Outlets and Parameters."},
                   {"inputSchema", {{"type", "object"}, {"properties", Json::object()}}}});
  tools.push_back({{"name", "validate_patch"},
                   {"description", "Validate Patch JSON text or a Patch file and report load_patch errors."},
                   {"inputSchema",
                    {{"type", "object"},
                     {"properties",
                      {{"patch", {{"type", "string"}}}, {"path", {{"type", "string"}}}}}}}});
  tools.push_back(
      {{"name", "render_patch"},
       {"description", "Render a Patch with optional note script to a stereo float32 WAV and return its SHA-256."},
       {"inputSchema",
        {{"type", "object"},
         {"properties",
          {{"patch", {{"type", "string"}}},
           {"notes", {{"type", "string"}}},
           {"notes_path", {{"type", "string"}}},
           {"seconds", {{"type", "number"}, {"exclusiveMinimum", 0}, {"maximum", 600}}},
           {"rate", {{"type", "number"}, {"minimum", 1000}, {"maximum", 1e6}}},
           {"seed", {{"type", "integer"}, {"minimum", 0}}},
           {"tempo", {{"type", "number"}, {"exclusiveMinimum", 0}, {"maximum", 1000}}},
           {"rate_class", {{"type", "string"}, {"enum", Json::array({"eco", "normal", "high"})}}},
           {"out", {{"type", "string"}}},
           {"overwrite", {{"type", "boolean"}}}}},
         {"required", Json::array({"patch", "out"})}}}});
  tools.push_back(
      {{"name", "analyze_wav"},
       {"description", "Analyze a WAV and return the pmo-analyze JSON report, optionally writing a spectrogram PNG."},
       {"inputSchema",
        {{"type", "object"},
         {"properties",
          {{"path", {{"type", "string"}}},
           {"spectrogram", {{"type", "string"}}},
           {"overwrite", {{"type", "boolean"}}}}},
         {"required", Json::array({"path"})}}}});
  tools.push_back(
      {{"name", "save_patch"},
       {"description", "Validate a Patch and write its canonical JSON text to a file."},
       {"inputSchema",
        {{"type", "object"},
         {"properties",
          {{"path", {{"type", "string"}}},
           {"patch", {{"type", "string"}}},
           {"overwrite", {{"type", "boolean"}}}}},
         {"required", Json::array({"path", "patch"})}}}});
  tools.push_back({{"name", "load_patch"},
                   {"description", "Read and validate a Patch file and return the canonical Patch object."},
                   {"inputSchema",
                    {{"type", "object"},
                     {"properties", {{"path", {{"type", "string"}}}}},
                     {"required", Json::array({"path"})}}}});
  if (!with_live) return Json{{"tools", std::move(tools)}};
  tools.push_back(
      {{"name", "load_patch_live"},
       {"description", "Replace the running standalone Patch; a broken Patch is refused and the old one keeps playing."},
       {"inputSchema",
        {{"type", "object"},
         {"properties", {{"patch", {{"type", "string"}}}, {"path", {{"type", "string"}}}}}}}});
  tools.push_back({{"name", "get_patch"},
                   {"description", "Return the canonical JSON of the Patch that is playing."},
                   {"inputSchema", {{"type", "object"}, {"properties", Json::object()}}}});
  tools.push_back(
      {{"name", "set_parameter"},
       {"description", "Set a Module Parameter through the live edit path with the Control Bay ramp."},
       {"inputSchema",
        {{"type", "object"},
         {"properties",
          {{"module", {{"type", "integer"}, {"minimum", 0}}},
           {"param", {{"type", "string"}}},
           {"value", {{"type", "number"}}}}},
         {"required", Json::array({"module", "param", "value"})}}}});
  tools.push_back(
      {{"name", "play_notes"},
       {"description", "Play a note script in pmo-render format against the audio clock and return its start frame."},
       {"inputSchema",
        {{"type", "object"},
         {"properties", {{"notes", {{"type", "string"}}}, {"notes_path", {{"type", "string"}}}}}}}});
  tools.push_back({{"name", "read_meters"},
                   {"description", "Read output peak and RMS per channel since the last call and the Voice Guard event count."},
                   {"inputSchema", {{"type", "object"}, {"properties", Json::object()}}}});
  return Json{{"tools", std::move(tools)}};
}

Json content_result(const std::string& text, bool is_error) {
  Json result = {{"content", Json::array({{{"type", "text"}, {"text", text}}})}};
  if (is_error) result["isError"] = true;
  return result;
}

bool live_tool_name(const std::string& name) {
  return name == "load_patch_live" || name == "get_patch" || name == "set_parameter" ||
         name == "play_notes" || name == "read_meters";
}

Json tools_call(const Json& params, const Path& root, LiveBackend* live) {
  if (!params.is_object()) throw InvalidParams("tools/call params must be an object");
  const std::string name = field_string(params, "name");
  Json arguments = Json::object();
  if (params.contains("arguments")) {
    if (!params["arguments"].is_object()) throw InvalidParams("arguments must be an object");
    arguments = params["arguments"];
  }
  const bool part_one = name == "list_modules" || name == "validate_patch" || name == "render_patch" ||
                        name == "analyze_wav" || name == "save_patch" || name == "load_patch";
  if (!part_one && !(live != nullptr && live_tool_name(name)))
    throw InvalidParams("Unknown tool: " + name);
  try {
    if (name == "analyze_wav") return content_result(analyze_wav_text(arguments, root), false);
    if (name == "get_patch") return content_result(live->get_patch(), false);
    if (name == "load_patch_live") {
      std::string text;
      try {
        text = load_live_text(arguments);
      } catch (const InvalidParams&) {
        throw;
      } catch (const std::exception& error) {
        return content_result(Json{{"ok", false}, {"error", error.what()}}.dump(), false);
      }
      return content_result(live->load_patch_live(text), false);
    }
    if (name == "set_parameter") {
      const uint32_t module = module_argument(arguments);
      const std::string param = field_string(arguments, "param");
      const double value = finite_number(arguments, "value");
      return content_result(live->set_parameter(module, param, value), false);
    }
    if (name == "play_notes") {
      std::string text;
      try {
        text = notes_live_text(arguments);
      } catch (const InvalidParams&) {
        throw;
      } catch (const std::exception& error) {
        throw ToolError(error.what());
      }
      return content_result(live->play_notes(text), false);
    }
    if (name == "read_meters") return content_result(live->read_meters(), false);
    Json payload;
    if (name == "list_modules") payload = list_modules_payload();
    else if (name == "validate_patch") payload = validate_patch_payload(arguments);
    else if (name == "render_patch") payload = render_patch_payload(arguments, root);
    else if (name == "save_patch") payload = save_patch_payload(arguments, root);
    else payload = load_patch_payload(arguments);
    return content_result(payload.dump(), false);
  } catch (const InvalidParams&) {
    throw;
  } catch (const std::exception& error) {
    return content_result(Json{{"ok", false}, {"error", error.what()}}.dump(), true);
  }
}

std::optional<Json> handle_request(const std::string& line, const Path& root, LiveBackend* live) {
  Json request;
  try {
    request = Json::parse(line);
  } catch (const std::exception& error) {
    return error_response(nullptr, -32700, std::string("Parse error: ") + error.what());
  }
  if (!request.is_object()) return error_response(nullptr, -32600, "Invalid Request");
  const bool has_id = request.contains("id");
  const Json id = has_id ? request["id"] : Json(nullptr);
  if (has_id && !(id.is_null() || id.is_string() || id.is_number()))
    return error_response(nullptr, -32600, "Invalid Request");
  if (!request.contains("jsonrpc") || !request["jsonrpc"].is_string() ||
      request["jsonrpc"].get<std::string>() != "2.0")
    return error_response(id, -32600, "Invalid Request");
  if (!request.contains("method") || !request["method"].is_string())
    return error_response(id, -32600, "Invalid Request");
  if (request.contains("params") && !request["params"].is_object() && !request["params"].is_array())
    return error_response(id, -32600, "Invalid Request");
  const std::string method = request["method"].get<std::string>();
  if (!has_id) return std::nullopt;
  const Json params = request.contains("params") ? request["params"] : Json::object();
  if (method == "initialize") {
    if (!params.is_object()) return error_response(id, -32602, "initialize params must be an object");
    std::string version = "2024-11-05";
    if (params.contains("protocolVersion")) {
      if (!params["protocolVersion"].is_string())
        return error_response(id, -32602, "protocolVersion must be a string");
      version = params["protocolVersion"].get<std::string>();
    }
    return result_response(id, Json{{"protocolVersion", version},
                                    {"capabilities", {{"tools", Json::object()}}},
                                    {"serverInfo", {{"name", "pmo-mcp"}, {"version", "0.1.0"}}}});
  }
  if (method == "ping") return result_response(id, Json::object());
  if (method == "tools/list") return result_response(id, tools_list(live != nullptr));
  if (method == "tools/call") {
    try {
      return result_response(id, tools_call(params, root, live));
    } catch (const InvalidParams& error) {
      return error_response(id, -32602, error.what());
    } catch (const std::exception& error) {
      return error_response(id, -32603, error.what());
    }
  }
  return error_response(id, -32601, "Method not found: " + method);
}

}

int run(std::istream& in, std::ostream& out, const std::string& root_override, LiveBackend* live) {
  const Path root = resolve_root(root_override);
  while (true) {
    std::string line;
    const LineStatus status = read_line(in, line);
    if (status == LineStatus::Eof) break;
    if (status == LineStatus::TooLong) {
      out << error_response(nullptr, -32700, "Parse error: line exceeds 16777216 bytes").dump() << '\n';
      out.flush();
      if (!out) break;
      continue;
    }
    if (line.empty()) continue;
    const std::optional<Json> response = handle_request(line, root, live);
    if (!response) continue;
    out << response->dump() << '\n';
    out.flush();
    if (!out) break;
  }
  return 0;
}

}
