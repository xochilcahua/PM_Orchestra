// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/analyze/measure.h>
#include <pmo/analyze/wav.h>
#include <pmo/engine.h>
#include <pmo/patch.h>
#include <pmo/registry.h>

#include "voices/sha256.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

constexpr double kSeconds = 4.0;
constexpr double kRate = 48000.0;
constexpr double kTempo = 120.0;
constexpr int kFrames = int(kSeconds * kRate);

std::string slurp(const std::string& path) {
  std::ifstream f(path, std::ios::binary);
  if (!f) throw std::runtime_error("cannot read " + path);
  return {std::istreambuf_iterator<char>(f), {}};
}

void spit(const std::string& path, const std::string& text) {
  std::ofstream f(path, std::ios::binary);
  if (!f) throw std::runtime_error("cannot write " + path);
  f << text;
}

std::string quoted(const std::string& s) { return "\"" + s + "\""; }

void check(bool ok, const std::string& message) {
  if (!ok) throw std::runtime_error(message);
}

int run(const std::string& command) { return std::system(command.c_str()); }

std::string trim(std::string s) {
  const auto a = s.find_first_not_of(" \t\r\n");
  if (a == std::string::npos) return {};
  const auto b = s.find_last_not_of(" \t\r\n");
  return s.substr(a, b - a + 1);
}

std::string patch_dir(const std::string& name) {
  return std::string(PMO_GALLERY_DIR) + "/" + name;
}

std::string render_command(const std::string& patch, const std::string& notes, const std::string& input,
                           const std::string& buffer, const std::string& out, const std::string& err,
                           bool clap_beats = false) {
  std::string cmd = quoted(PMO_RENDER_EXE) + " " + quoted(patch) + " " + quoted(notes);
  if (!input.empty()) cmd += " --in " + quoted(input);
  cmd += " --seconds " + std::to_string(kSeconds) + " --rate " + std::to_string(int(kRate)) +
         " --tempo " + std::to_string(int(kTempo)) + " --host-buffer " + buffer + (clap_beats ? " --clap-beats" : "") + " --out " + quoted(out) +
         " > /dev/null 2> " + quoted(err);
  return cmd;
}

std::string render_once(const std::string& patch, const std::string& notes, const std::string& input,
                        const std::string& buffer, const std::string& out, const std::string& err,
                        bool clap_beats = false) {
  const int rc = run(render_command(patch, notes, input, buffer, out, err, clap_beats));
  const std::string errors = slurp(err);
  check(rc == 0, "pmo-render failed for " + patch + ": " + errors);
  check(errors.find("voice guard") == std::string::npos, "Voice Guard fired for " + patch + ": " + errors);
  return slurp(out);
}

bool follows_song(const pmo::Patch& patch) {
  return std::ranges::any_of(patch.modules, [&](const pmo::PatchModule& m) {
    if (m.type == "transport") return true;
    const auto sync = m.params.find("sync");
    if ((m.type != "lfo" && m.type != "clock") || sync == m.params.end() || sync->second == 0.0) return false;
    return std::ranges::none_of(patch.cables, [&](const pmo::PatchCable& c) {
      return c.to.module == m.id && c.to.inlet == "reset";
    });
  });
}

std::string host_command(const std::string& patch, const std::string& notes, const std::string& input,
                         const std::string& buffer, const std::string& out, const std::string& err,
                         const std::string& state_out = {}) {
  std::string cmd = quoted(PMO_TESTHOST_EXE) + " --clap " + quoted(PMO_CLAP_ASSET) + " " + quoted(patch) + " " +
                    quoted(notes);
  if (!input.empty()) cmd += " --in " + quoted(input);
  cmd += " --seconds " + std::to_string(kSeconds) + " --rate " + std::to_string(int(kRate)) +
         " --tempo " + std::to_string(int(kTempo)) + " --host-buffer " + buffer + " --out " + quoted(out);
  if (!state_out.empty()) cmd += " --state-out " + quoted(state_out);
  cmd += " > /dev/null 2> " + quoted(err);
  return cmd;
}

std::map<std::string, std::string> read_hashes(const std::string& path) {
  std::map<std::string, std::string> out;
  const std::string text = slurp(path);
  std::istringstream in(text);
  std::string line;
  while (std::getline(in, line)) {
    line = trim(line);
    if (line.empty()) continue;
    const auto sep = line.find("  ");
    check(sep != std::string::npos, "bad line in hashes file: " + line);
    out[line.substr(sep + 2)] = line.substr(0, sep);
  }
  return out;
}

std::set<uint32_t> ids_on_line(const std::string& schedule, const std::string& prefix) {
  std::set<uint32_t> ids;
  std::istringstream in(schedule);
  std::string line;
  while (std::getline(in, line)) {
    if (!line.starts_with(prefix)) continue;
    std::istringstream numbers(line.substr(prefix.size()));
    uint32_t id = 0;
    while (numbers >> id) ids.insert(id);
  }
  return ids;
}

std::pair<int, int> note_span(const std::string& notes_text, int frames) {
  int first = frames;
  int last = 0;
  bool any = false;
  std::istringstream in(notes_text);
  std::string line;
  while (std::getline(in, line)) {
    const auto hash = line.find('#');
    if (hash != std::string::npos) line.resize(hash);
    std::istringstream tokens(line);
    long long sample = 0;
    std::string command;
    if (!(tokens >> sample >> command)) continue;
    if (command == "note_on") {
      first = std::min(first, int(sample));
      last = std::max(last, int(sample));
      any = true;
    } else if (command == "note_off") {
      last = std::max(last, int(sample));
      any = true;
    }
  }
  if (!any) return {0, frames};
  first = std::clamp(first, 0, frames);
  last = std::clamp(last, 0, frames);
  if (last <= first) last = std::min(frames, first + 1);
  return {first, last};
}

struct ControllerMotion {
  std::set<int> mod_wheel, expression, pitch_bend;
};

std::optional<double> base_pressure(const std::string& notes_text) {
  std::istringstream in(notes_text);
  std::string line;
  while (std::getline(in, line)) {
    const auto hash = line.find('#');
    if (hash != std::string::npos) line.resize(hash);
    std::istringstream tokens(line);
    long long sample = 0;
    std::string command, key, field;
    double value = 0.0;
    if (!(tokens >> sample >> command >> key >> field >> value)) continue;
    if (command == "expr" && field == "pressure") return value;
  }
  return std::nullopt;
}

std::string chord_notes(int velocity, const std::optional<double>& pressure) {
  std::string text;
  for (int key : {48, 55, 60, 64}) {
    text += "0 note_on " + std::to_string(key) + " " + std::to_string(double(velocity) / 127.0) + "\n";
    if (pressure) text += "0 expr " + std::to_string(key) + " pressure " + std::to_string(*pressure) + "\n";
  }
  for (int key : {48, 55, 60, 64})
    text += "72000 note_off " + std::to_string(key) + " 0.4\n";
  return text;
}

std::string single_note(int velocity, const std::optional<double>& pressure) {
  std::string text = "0 note_on 60 " + std::to_string(double(velocity) / 127.0) + "\n";
  if (pressure) text += "0 expr 60 pressure " + std::to_string(*pressure) + "\n";
  text += "72000 note_off 60 0.4\n";
  return text;
}

double rendered_peak(const std::string& path) {
  pmo::analyze::Audio audio;
  std::string error;
  check(pmo::analyze::read_wav(path, audio, &error), "cannot read " + path + ": " + error);
  double peak = 0.0;
  for (const auto& channel : audio.channels)
    for (float v : channel) peak = std::max(peak, double(std::abs(v)));
  return peak;
}

std::string loud_notes(const std::vector<int>& keys, double velocity) {
  std::string text;
  for (int key : keys) text += "0 note_on " + std::to_string(key) + " " + std::to_string(velocity) + "\n";
  for (int key : keys) text += "72000 note_off " + std::to_string(key) + " 0.4\n";
  return text;
}

double loudest_400ms_lufs(const std::string& path) {
  pmo::analyze::Audio audio;
  std::string error;
  check(pmo::analyze::read_wav(path, audio, &error), "cannot read " + path + ": " + error);
  check(audio.sample_rate == kRate, "loudness is measured at 48 kHz");
  std::vector<double> sums(size_t(kFrames) + 1, 0.0);
  for (const auto& channel : audio.channels) {
    double x1 = 0, x2 = 0, y1 = 0, y2 = 0, z1 = 0, z2 = 0, total = 0;
    for (size_t i = 0; i < size_t(kFrames); ++i) {
      const double x = channel[i];
      const double y = 1.53512485958697 * x - 2.69169618940638 * x1 + 1.19839281085285 * x2 +
                       1.69065929318241 * y1 - 0.73248077421585 * y2;
      const double z = y - 2.0 * y1 + y2 + 1.99004745483398 * z1 - 0.99007225036621 * z2;
      x2 = x1;
      x1 = x;
      y2 = y1;
      y1 = y;
      z2 = z1;
      z1 = z;
      total += z * z;
      sums[i + 1] += total;
    }
  }
  const size_t window = size_t(0.4 * kRate), hop = size_t(0.1 * kRate);
  double loudest = 0.0;
  for (size_t i = 0; i + window < sums.size(); i += hop)
    loudest = std::max(loudest, (sums[i + window] - sums[i]) / double(window));
  return -0.691 + 10.0 * std::log10(std::max(loudest, 1.0e-12));
}

void check_levels(const std::string& name, const pmo::Patch& patch, const std::string& limited_path,
                  const std::string& tmp) {
  pmo::Patch open = patch;
  open.settings.safety_limiter = false;
  const std::string open_path = tmp + "/" + name + "_open.json";
  spit(open_path, pmo::save_patch(open));
  const std::string notes = tmp + "/" + name + "_level.notes.txt";
  const std::string out = tmp + "/" + name + "_level.wav";
  const std::string err = tmp + "/" + name + "_level.err";
  const auto peak_of = [&](const std::string& path, const std::vector<int>& keys) {
    spit(notes, loud_notes(keys, 1.0));
    render_once(path, notes, "", "512", out, err);
    return rendered_peak(out);
  };
  const std::vector<int> one = {60}, four = {48, 55, 60, 64}, eight = {48, 52, 55, 60, 64, 67, 72, 76};
  std::vector<int> low = eight, high = eight, sixteen;
  for (int& key : low) key -= 24;
  for (int& key : high) key += 24;
  for (int key = 36; key <= 96; key += 4) sixteen.push_back(key);
  std::string table;
  const std::vector<std::pair<std::string, std::vector<int>>> chords = {
      {"1 note", one}, {"4 notes", four}, {"8 notes", eight}, {"8 low notes", low}, {"8 high notes", high}};
  for (const auto& [what, keys] : chords) {
    const double peak = peak_of(open_path, keys);
    table += " " + what + " " + std::to_string(peak);
    check(peak < 1.0, name + ": " + what + " at full velocity peak at " + std::to_string(peak) +
                          " before the Safety Limiter");
  }
  check(sixteen.size() == 16, "sixteen notes are wanted");
  const double open_peak = peak_of(open_path, sixteen);
  check(open_peak < std::pow(10.0, 3.0 / 20.0),
        name + ": 16 notes at full velocity peak more than 3 dB over full scale before the Safety Limiter: " +
            std::to_string(open_peak));
  const double limited_peak = peak_of(limited_path, sixteen);
  check(limited_peak <= 1.0, name + ": the Safety Limiter let " + std::to_string(limited_peak) + " through");
  spit(notes, loud_notes(one, 0.8));
  render_once(open_path, notes, "", "512", out, err);
  const double loudness = loudest_400ms_lufs(out);
  const bool drums = patch.tags && !patch.tags->empty() && patch.tags->front() == "drums";
  std::printf("levels %s:%s 16 notes %.3f loudness %.1f LUFS\n", name.c_str(), table.c_str(), open_peak, loudness);
  check(loudness > (drums ? -31.0 : -27.5) && loudness < -21.0,
        name + ": one note is " + std::to_string(loudness) + " LUFS, far from the other presets");
}

ControllerMotion controller_motion(const std::string& notes_text) {
  ControllerMotion out;
  std::istringstream in(notes_text);
  std::string line;
  while (std::getline(in, line)) {
    const auto hash = line.find('#');
    if (hash != std::string::npos) line.resize(hash);
    std::istringstream tokens(line);
    long long sample = 0;
    std::string command;
    int status = 0, data1 = 0, data2 = 0;
    if (!(tokens >> sample >> command)) continue;
    if (command != "midi" && command != "mpe") continue;
    if (!(tokens >> status >> data1 >> data2)) continue;
    const int kind = status & 0xF0;
    if (kind == 0xB0 && data1 == 1) out.mod_wheel.insert(data2);
    if (kind == 0xB0 && data1 == 11) out.expression.insert(data2);
    if (kind == 0xE0) out.pitch_bend.insert(data1 | (data2 << 7));
  }
  return out;
}

std::vector<std::string> gallery_names() {
  std::vector<std::string> names;
  for (const auto& entry : std::filesystem::directory_iterator(PMO_GALLERY_DIR)) {
    if (entry.is_directory() && std::filesystem::exists(entry.path() / "patch.json"))
      names.push_back(entry.path().filename().string());
  }
  std::sort(names.begin(), names.end());
  return names;
}

void update_hashes(const std::string& tmp) {
  std::filesystem::create_directories(tmp);
  std::vector<std::pair<std::string, std::string>> rows;
  for (const std::string& name : gallery_names()) {
    const std::string dir = patch_dir(name);
    const std::string input = std::filesystem::exists(dir + "/input.wav") ? dir + "/input.wav" : "";
    const std::string bytes = render_once(dir + "/patch.json", dir + "/notes.txt", input, "512",
                                          tmp + "/" + name + ".wav", tmp + "/" + name + ".err");
    rows.emplace_back(name, voices_test::sha256_hex(bytes));
  }
  std::string text;
  for (const auto& [name, hash] : rows) text += hash + "  " + name + "\n";
  spit(std::string(PMO_GALLERY_DIR) + "/hashes.txt", text);
  std::printf("wrote %zu hashes to %s/hashes.txt\n", rows.size(), PMO_GALLERY_DIR);
}

void check_patch(const std::string& name, const std::string& tmp) {
  const std::string dir = patch_dir(name);
  const std::string patch_path = dir + "/patch.json";
  const std::string notes_path = dir + "/notes.txt";
  const std::string desc_path = dir + "/description.txt";
  const std::string input_path = dir + "/input.wav";
  check(std::filesystem::exists(patch_path), "missing " + patch_path);
  check(std::filesystem::exists(notes_path), "missing " + notes_path);
  check(std::filesystem::exists(desc_path), "missing " + desc_path);

  const std::string description = trim(slurp(desc_path));
  const auto periods = std::count(description.begin(), description.end(), '.');
  check(periods == 2 && description.ends_with('.'), name + ": description.txt needs two sentences");

  const std::string text = slurp(patch_path);
  pmo::Patch patch;
  const pmo::LoadResult loaded = pmo::load_patch(text, pmo::Registry::global(), patch, float(kRate));
  check(loaded.ok, name + ": load_patch failed: " + loaded.error);
  check(pmo::save_patch(patch) == text, name + ": Patch JSON does not survive load and save byte for byte");

  check(patch.name && !trim(*patch.name).empty(), name + ": Patch needs a name");
  check(patch.author && *patch.author == "PM Orchestra", name + ": author must be PM Orchestra");
  check(patch.tags && !patch.tags->empty(), name + ": Patch needs tags");
  for (const std::string& tag : patch.tags.value_or(std::vector<std::string>{}))
    check(!trim(tag).empty(), name + ": empty tag");
  check(patch.notes && !trim(*patch.notes).empty() && patch.notes->find('\n') == std::string::npos &&
            patch.notes->find('\r') == std::string::npos,
        name + ": Patch needs one line of notes");

  check(patch.exposed.size() >= 4 && patch.exposed.size() <= 8,
        name + ": needs 4 to 8 Exposed Controls, has " + std::to_string(patch.exposed.size()));
  for (const pmo::ExposedControl& e : patch.exposed)
    check(e.group && !trim(*e.group).empty(),
          name + ": Exposed Control " + e.param + " needs a group");

  std::set<std::string> cabled;
  for (const pmo::PatchCable& c : patch.cables) {
    const std::string target = std::to_string(c.to.module) + "." + c.to.inlet + c.to.param;
    check(cabled.insert(target).second, name + ": two Cables meet at " + target + "; use a Mixer");
  }

  std::map<uint32_t, std::string> types;
  bool has_note_in = false;
  bool has_audio_in = false;
  bool has_lfo_or_env = false;
  uint32_t note_in_id = 0;
  for (const pmo::PatchModule& m : patch.modules) {
    types[m.id] = m.type;
    if (m.type == "note_in") {
      has_note_in = true;
      note_in_id = m.id;
    }
    if (m.type == "audio_in") has_audio_in = true;
    if (m.type == "lfo" || m.type == "envelope") has_lfo_or_env = true;
  }
  check(has_lfo_or_env, name + ": needs an LFO or Envelope");
  if (has_audio_in) {
    check(!has_note_in, name + ": Audio In Patch also has Note In");
    check(std::filesystem::exists(input_path), name + ": Audio In Patch needs input.wav");
    pmo::analyze::Audio input;
    std::string error;
    check(pmo::analyze::read_wav(input_path, input, &error), name + ": " + error);
    check(input.channels.size() == 1, name + ": input.wav must be mono");
    check(input.sample_rate == kRate, name + ": input.wav must be 48 kHz");
    check(!input.channels[0].empty() && input.channels[0].size() < size_t(5 * kRate),
          name + ": input.wav must be under 5 seconds");
    const std::string script = std::string(PMO_GALLERY_DIR) + "/make_input.py";
    check(std::filesystem::exists(script), name + ": missing gallery/make_input.py");
    const std::string generated = tmp + "/" + name + "_input.wav";
    const int rc = run(quoted(PMO_PYTHON_EXE) + " " + quoted(script) + " " + quoted(generated) +
                       " > /dev/null 2>&1");
    check(rc == 0, name + ": gallery/make_input.py failed");
    check(slurp(generated) == slurp(input_path), name + ": input.wav differs from gallery/make_input.py");
  }
  check(patch.settings.safety_limiter, name + ": the Safety Limiter must be on");
  if (has_note_in) {
    check_levels(name, patch, patch_path, tmp);
    bool velocity = false;
    bool pressure = false;
    bool mod_wheel = false;
    bool expression = false;
    bool pitch_bend = false;
    bool pitch_bend_non_pitch = false;
    for (const pmo::PatchCable& c : patch.cables) {
      if (c.from.module != note_in_id) continue;
      if (c.from.outlet == "velocity") velocity = true;
      if (c.from.outlet == "pressure") pressure = true;
      if (c.from.outlet == "mod_wheel") mod_wheel = true;
      if (c.from.outlet == "expression") expression = true;
      if (c.from.outlet == "pitch_bend") {
        pitch_bend = true;
        if (c.to.param != "pitch" && c.to.inlet != "pitch") pitch_bend_non_pitch = true;
      }
    }
    check(velocity, name + ": Note In Velocity is not cabled");
    check(pressure, name + ": Note In Pressure is not cabled");
    if (mod_wheel || expression || pitch_bend) {
      check(mod_wheel && expression && pitch_bend,
            name + ": an expressive Patch needs Mod Wheel, Expression and Pitch Bend cabled");
      check(pitch_bend_non_pitch, name + ": Pitch Bend must drive something besides pitch");
      const ControllerMotion motion = controller_motion(slurp(notes_path));
      check(motion.mod_wheel.size() >= 2, name + ": note script must move the Mod Wheel");
      check(motion.expression.size() >= 2, name + ": note script must move Expression");
      check(motion.pitch_bend.size() >= 2, name + ": note script must move Pitch Bend");
    }
  }

  pmo::CompileResult compiled = pmo::compile(patch, pmo::Registry::global(), kRate);
  check(compiled.schedule != nullptr, name + ": compile failed: " + compiled.error);
  const std::string schedule = pmo::dump(*compiled.schedule);
  const std::set<uint32_t> per_voice = ids_on_line(schedule, "per-voice:");
  const std::set<uint32_t> once = ids_on_line(schedule, "once-per-patch:");
  const std::set<std::string> stereo_effects = {"chorus", "phaser", "reverb", "delay", "eq", "compressor"};
  for (const pmo::PatchModule& m : patch.modules) {
    if (!stereo_effects.contains(m.type)) continue;
    check(once.contains(m.id) && !per_voice.contains(m.id),
          name + ": stereo effect " + m.type + " id " + std::to_string(m.id) +
              " must run once per Patch");
  }

  const std::string input = has_audio_in ? input_path : "";
  const std::string r1 = tmp + "/" + name + "_r1.wav";
  const std::string r2 = tmp + "/" + name + "_r2.wav";
  const std::string r3 = tmp + "/" + name + "_r3.wav";
  const std::string err = tmp + "/" + name + ".err";
  const std::string first = render_once(patch_path, notes_path, input, "512", r1, err);
  check(render_once(patch_path, notes_path, input, "512", r2, err) == first, name + ": second run differs");
  check(render_once(patch_path, notes_path, input, "512", r3, err) == first, name + ": third run differs");
  const std::string hash = voices_test::sha256_hex(first);
  const std::map<std::string, std::string> hashes =
      read_hashes(std::string(PMO_GALLERY_DIR) + "/hashes.txt");
  const auto expected = hashes.find(name);
  check(expected != hashes.end(), name + ": no stored hash; run test_gallery --update-hashes");
  check(expected->second == hash, name + ": stored hash " + expected->second + " differs from " + hash);
  for (const char* buffer : {"1", "17", "random"}) {
    const std::string out = tmp + "/" + name + "_b" + buffer + ".wav";
    check(render_once(patch_path, notes_path, input, buffer, out, err) == first,
          name + ": output differs at host buffer " + buffer);
  }

  const std::string host_out = tmp + "/" + name + "_host.wav";
  const std::string host_err = tmp + "/" + name + "_host.err";
  const std::string host_state = tmp + "/" + name + "_state.json";
  const int host_rc = run(host_command(patch_path, notes_path, input, "17", host_out, host_err, host_state));
  const std::string host_errors = slurp(host_err);
  check(host_rc == 0, name + ": pmo-testhost failed: " + host_errors);
  const std::string as_host =
      render_once(patch_path, notes_path, input, "17", tmp + "/" + name + "_clap.wav", err, true);
  check(slurp(host_out) == as_host, name + ": test host output differs from pmo-render");
  check(follows_song(patch) || as_host == first, name + ": test host output depends on the song position");
  check(slurp(host_state) == text, name + ": plugin state does not reload to identical Patch JSON");

  pmo::analyze::Audio audio;
  std::string error;
  check(pmo::analyze::read_wav(r1, audio, &error), name + ": " + error);
  check(audio.sample_rate == kRate, name + ": rendered sample rate is not 48 kHz");
  check(audio.channels.size() == 2, name + ": rendered WAV is not stereo");
  check(audio.channels[0].size() == size_t(kFrames), name + ": rendered WAV has wrong length");
  double peak = 0.0;
  for (const auto& channel : audio.channels) {
    check(channel.size() == size_t(kFrames), name + ": channel length mismatch");
    const pmo::analyze::ScanResult scan = pmo::analyze::scan_non_finite(channel);
    check(scan.nan_count == 0 && scan.pos_inf_count == 0 && scan.neg_inf_count == 0 &&
              scan.denormal_count == 0,
          name + ": non-finite or denormal samples in output");
    for (float v : channel) peak = std::max(peak, double(std::abs(v)));
  }
  const double peak_limit = std::pow(10.0, -1.0 / 20.0);
  check(peak > 0.0 && peak < peak_limit,
        name + ": peak is not below -1 dBFS: " + std::to_string(peak));
  const auto [from, to] = note_span(slurp(notes_path), kFrames);
  double energy = 0.0;
  size_t count = 0;
  for (const auto& channel : audio.channels) {
    for (int i = from; i < to; ++i) {
      const double v = channel[size_t(i)];
      energy += v * v;
      ++count;
    }
  }
  const double rms = count > 0 ? std::sqrt(energy / double(count)) : 0.0;
  const double threshold = std::pow(10.0, -40.0 / 20.0);
  check(rms > threshold, name + ": RMS over the notes is not above -40 dBFS: " + std::to_string(rms));
  if (has_note_in) {
    const std::optional<double> pressure = base_pressure(slurp(notes_path));
    const double minus_one = std::pow(10.0, -1.0 / 20.0);
    const double plus_one = std::pow(10.0, 1.0 / 20.0);
    const std::string c100 = tmp + "/" + name + "_chord100.notes.txt";
    const std::string c120 = tmp + "/" + name + "_chord120.notes.txt";
    const std::string s120 = tmp + "/" + name + "_single120.notes.txt";
    spit(c100, chord_notes(100, pressure));
    spit(c120, chord_notes(120, pressure));
    spit(s120, single_note(120, pressure));
    const std::string c100_out = tmp + "/" + name + "_chord100.wav";
    const std::string c120_out = tmp + "/" + name + "_chord120.wav";
    const std::string s120_out = tmp + "/" + name + "_single120.wav";
    const std::string open_path = tmp + "/" + name + "_open.json";
    render_once(open_path, c100, "", "512", c100_out, err);
    render_once(open_path, c120, "", "512", c120_out, err);
    render_once(open_path, s120, "", "512", s120_out, err);
    const double chord100 = rendered_peak(c100_out);
    const double chord120 = rendered_peak(c120_out);
    const double single120 = rendered_peak(s120_out);
    check(chord100 <= minus_one, name + ": velocity-100 chord peak " + std::to_string(chord100) + " is above -1 dBFS");
    check(chord120 <= plus_one, name + ": velocity-120 chord peak " + std::to_string(chord120) + " is above +1 dBFS");
    check(single120 < minus_one, name + ": velocity-120 single note peak " + std::to_string(single120) + " is not below -1 dBFS");
  }
  std::printf("gallery %s: peak %.4f rms %.4f sha256 %s\n", name.c_str(), peak, rms, hash.c_str());
}

}

int main(int argc, char** argv) {
  try {
    const std::string tmp = PMO_GALLERY_TMP_DIR;
    std::filesystem::create_directories(tmp);
    if (argc == 2 && std::string(argv[1]) == "--update-hashes") {
      update_hashes(tmp);
      return 0;
    }
    check(argc == 2, "usage: test_gallery <name> | --update-hashes");
    check_patch(argv[1], tmp);
    return 0;
  } catch (const std::exception& e) {
    std::fprintf(stderr, "gallery: %s\n", e.what());
    return 1;
  }
}
