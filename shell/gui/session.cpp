// SPDX-License-Identifier: GPL-3.0-or-later
#include "session.h"

#include <file_write.h>
#include <nlohmann/json.hpp>
#include <settings/app_settings.h>

#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <system_error>

namespace pmo::gui {

namespace {

using Json = nlohmann::json;

std::filesystem::path session_file() { return ui::user_settings_path().parent_path() / "session.json"; }

std::string format_mark(uint64_t hash) {
  char out[17];
  std::snprintf(out, sizeof(out), "%016llx", static_cast<unsigned long long>(hash));
  return out;
}

std::string fingerprint(std::string_view text) { return format_mark(ui::content_mark(text)); }

bool parse_mark(const std::string& text, uint64_t& out) {
  if (text.size() != 16) return false;
  uint64_t value = 0;
  for (const char c : text) {
    uint64_t digit = 0;
    if (c >= '0' && c <= '9') digit = uint64_t(c - '0');
    else if (c >= 'a' && c <= 'f') digit = uint64_t(10 + (c - 'a'));
    else if (c >= 'A' && c <= 'F') digit = uint64_t(10 + (c - 'A'));
    else return false;
    value = (value << 4) | digit;
  }
  out = value;
  return true;
}

std::optional<std::string> read_text(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return std::nullopt;
  std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
  if (in.bad()) return std::nullopt;
  return text;
}

std::string text_at(const Json& document, const char* key) {
  const auto at = document.find(key);
  return at != document.end() && at->is_string() ? at->get<std::string>() : std::string();
}

std::string utf8(const std::filesystem::path& path) {
  const std::u8string text = path.u8string();
  return {text.begin(), text.end()};
}

std::filesystem::path path_of(const std::string& text) {
  return std::filesystem::path(std::u8string(text.begin(), text.end()));
}

}

bool save_session(std::string_view state, const ui::FileState& file, bool unsaved) {
  Json document{{"format", 1}, {"patch", fingerprint(state)}, {"unsaved", unsaved}};
  if (!file.path.empty()) {
    document["file"] = utf8(file.path);
    document["file_content"] = format_mark(file.content);
  }
  const std::filesystem::path path = session_file();
  std::error_code ec;
  std::filesystem::create_directories(path.parent_path(), ec);
  std::string error;
  return !ec && ui::write_file_atomic(path, document.dump(2, ' ', false, Json::error_handler_t::replace) + "\n", error);
}

ui::FileState load_session(std::string_view state, std::string_view current_text, bool empty_patch) {
  ui::FileState file;
  file.known = true;
  file.document = ui::new_document();
  if (empty_patch) file.saved_text = current_text;
  const Json document = Json::parse(read_text(session_file()).value_or(std::string()), nullptr, false);
  if (!document.is_object() || text_at(document, "patch") != fingerprint(state)) return file;
  const auto unsaved = document.find("unsaved");
  const bool clean = unsaved != document.end() && unsaved->is_boolean() && !unsaved->get<bool>();
  file.saved_text = clean ? std::string(current_text) : std::string();
  file.path = path_of(text_at(document, "file"));
  if (file.path.empty()) return file;
  const std::string saved_mark = text_at(document, "file_content");
  uint64_t parsed_mark = 0;
  if (parse_mark(saved_mark, parsed_mark)) file.content = parsed_mark;
  const std::optional<std::string> content = read_text(file.path);
  if (!content) {
    file.notice = "Cannot find " + utf8(file.path) + ". The Patch is still here, but it is not saved in any file.";
    file.path.clear();
    file.saved_text.clear();
  } else if (fingerprint(*content) != saved_mark) {
    file.notice = utf8(file.path) + " was changed by something else. Saving replaces it with this Patch.";
    file.saved_text.clear();
  } else {
    file.content = ui::content_mark(*content);
  }
  return file;
}

}
