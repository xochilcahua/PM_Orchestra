// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/analyze/wav.h>
#include <pmo/engine.h>
#include <pmo/patch.h>
#include <pmo/param_map.h>
#include <pmo/registry.h>
#include <pmo/render/notes.h>
#include <pmo/sha256.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

constexpr int kRate = 48000;
constexpr int kSeconds = 4;
constexpr int kFrames = kRate * kSeconds;
constexpr double kPanGain = 0.7071067811865475244;
constexpr double kTriangleRms = 0.5773502691896257645;
constexpr double kEnvGain = 0.2;
constexpr double kPressureGain = 0.45;
constexpr int kTrackStart = 28800;
constexpr int kTrackEnd = 163200;
constexpr int kTrackWindow = 512;
constexpr int kTrackHop = 256;
constexpr int kPlateau = 2400;
constexpr int kLevelWindow = 2048;
constexpr int kModFrame = 60000;
constexpr double kModAmount = 0.05;
constexpr double kMaxCents = 5.0;
constexpr double kMaxLevelDb = 0.5;
constexpr double kMaxSum = 1e-5;

[[noreturn]] void fail(const std::string& message) { throw std::runtime_error(message); }

void require(bool ok, const std::string& message) {
  if (!ok) fail(message);
}

std::string quoted(const std::string& path) { return "\"" + path + "\""; }

std::string slurp_file(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), {}};
}

void write_file(const std::string& path, const std::string& bytes) {
  std::ofstream out(path, std::ios::binary);
  require(out.good(), "cannot write " + path);
  out.write(bytes.data(), std::streamsize(bytes.size()));
  require(out.good(), "cannot write " + path);
}

std::string trim(std::string s) {
  while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ' || s.back() == '\t'))
    s.pop_back();
  return s;
}

std::string number_text(double v) {
  std::ostringstream o;
  o << std::setprecision(9) << v;
  return o.str();
}

std::string fixed_text(double v, int digits) {
  std::ostringstream o;
  o << std::fixed << std::setprecision(digits) << v;
  return o.str();
}

void run_render(const std::string& patch, const std::string& notes, const std::string& out,
                const std::string& buffer = "512", int seconds = kSeconds) {
  const std::string err = out + ".err";
  const std::string cmd = quoted(PMO_RENDER_EXE) + " " + quoted(patch) + " " + quoted(notes) +
                          " --seconds " + std::to_string(seconds) + " --rate 48000 --host-buffer " +
                          buffer + " --out " + quoted(out) + " > /dev/null 2> " + quoted(err);
  const int rc = std::system(cmd.c_str());
  const std::string e = slurp_file(err);
  require(rc == 0, "pmo-render failed for " + notes + ": " + trim(e));
  require(e.find("voice guard") == std::string::npos, "Voice Guard fired: " + trim(e));
}

void run_host(const std::string& patch, const std::string& notes, const std::string& out,
              const std::string& buffer = "512", int seconds = kSeconds) {
  const std::string err = out + ".err";
  const std::string cmd = quoted(PMO_TESTHOST_EXE) + " --clap " + quoted(PMO_CLAP_ASSET) + " " +
                          quoted(patch) + " " + quoted(notes) + " --seconds " +
                          std::to_string(seconds) + " --rate 48000 --host-buffer " + buffer +
                          " --out " + quoted(out) + " > /dev/null 2> " + quoted(err);
  const int rc = std::system(cmd.c_str());
  require(rc == 0, "pmo-testhost failed for " + notes + ": " + trim(slurp_file(err)));
}

pmo::analyze::Audio read_wav(const std::string& path) {
  pmo::analyze::Audio audio;
  std::string err;
  require(pmo::analyze::read_wav(path, audio, &err), "cannot read " + path + ": " + err);
  require(audio.sample_rate == double(kRate), path + ": sample rate is not 48 kHz");
  require(audio.channels.size() == 2, path + ": output is not stereo");
  require(audio.channels[0].size() == size_t(kFrames) &&
              audio.channels[1].size() == size_t(kFrames),
          path + ": output has wrong frame count");
  for (const auto& channel : audio.channels)
    for (float sample : channel) require(std::isfinite(sample), path + ": non-finite sample");
  return audio;
}

std::vector<double> left_double(const pmo::analyze::Audio& audio) {
  const auto& c = audio.channels[0];
  return std::vector<double>(c.begin(), c.end());
}

std::string filter_solo_script(const std::string& text, int channel) {
  std::istringstream in(text);
  std::ostringstream out;
  std::string line;
  while (std::getline(in, line)) {
    std::istringstream tokens(line);
    std::string sample;
    std::string command;
    if (!(tokens >> sample >> command)) continue;
    if (command == "mpe" || command == "midi") {
      std::string status_text;
      std::string d1;
      std::string d2;
      if (!(tokens >> status_text >> d1 >> d2)) continue;
      const int status = std::stoi(status_text);
      if ((status & 0x0F) != channel && (status & 0x0F) != 0) continue;
      out << line << '\n';
    } else if (command == "note_on" || command == "note_off" || command == "expr" ||
               command == "slot" || command == "mod") {
      int line_channel = 0;
      std::string token;
      while (tokens >> token) {
        if (token.rfind("channel=", 0) == 0) line_channel = std::stoi(token.substr(8));
      }
      if (line_channel == channel) out << line << '\n';
    }
  }
  return out.str();
}

std::string convert_to_host_script(const std::string& raw) {
  const std::vector<pmo::Event> events = pmo::render::parse_notes(raw);
  std::array<std::set<int>, 16> active;
  std::ostringstream out;
  for (const pmo::Event& e : events) {
    if (e.channel < 0 || e.channel >= 16) continue;
    if (e.kind == pmo::Event::NoteOn) {
      out << e.frame << " note_on " << e.key << ' ' << number_text(e.velocity)
          << " channel=" << e.channel;
      if (e.note_id != -1) out << " id=" << e.note_id;
      if (e.port != 0) out << " port=" << e.port;
      if (e.retune != 0.0f) out << " retune=" << number_text(e.retune);
      out << '\n';
      active[size_t(e.channel)].insert(e.key);
    } else if (e.kind == pmo::Event::NoteOff) {
      out << e.frame << " note_off " << e.key << ' ' << number_text(e.release_velocity)
          << " channel=" << e.channel;
      if (e.note_id != -1) out << " id=" << e.note_id;
      if (e.port != 0) out << " port=" << e.port;
      out << '\n';
    } else if (e.kind == pmo::Event::PitchBend) {
      auto emit = [&](int key) {
        out << e.frame << " expr " << key << " tuning " << number_text(e.bend_semitones)
            << " channel=" << e.channel;
        if (e.note_id != -1) out << " id=" << e.note_id;
        out << '\n';
      };
      if (e.key >= 0) {
        emit(e.key);
      } else if (e.key == -1) {
        for (int key : active[size_t(e.channel)]) emit(key);
      }
    } else if (e.kind == pmo::Event::NoteExpression && e.index >= 1 && e.index <= 3) {
      const char* name = e.index == 1 ? "tuning" : e.index == 2 ? "pressure" : "brightness";
      auto emit = [&](int key) {
        out << e.frame << " expr " << key << ' ' << name << ' ' << number_text(e.value)
            << " channel=" << e.channel;
        if (e.note_id != -1) out << " id=" << e.note_id;
        out << '\n';
      };
      if (e.key >= 0) {
        emit(e.key);
      } else if (e.key == -1) {
        for (int key : active[size_t(e.channel)]) emit(key);
      }
    }
  }
  return out.str();
}

struct Change {
  int frame = 0;
  double value = 0.0;
};

struct ChannelCurves {
  int key = -1;
  int start = -1;
  int off = -1;
  std::vector<Change> bend;
  std::vector<Change> pressure;
};

void append_change(std::vector<Change>& changes, int frame, double value) {
  if (!changes.empty() && changes.back().frame == frame) {
    changes.back().value = value;
    return;
  }
  changes.push_back({frame, value});
}

std::array<ChannelCurves, 16> parse_curves(const std::string& text) {
  std::array<ChannelCurves, 16> curves;
  std::array<double, 16> member_bend{};
  double manager_bend = 0.0;
  bool mpe = false;
  std::istringstream in(text);
  std::string line;
  while (std::getline(in, line)) {
    const size_t hash = line.find('#');
    if (hash != std::string::npos) line.resize(hash);
    std::istringstream tokens(line);
    std::string sample_text;
    std::string command;
    if (!(tokens >> sample_text >> command)) continue;
    if (command != "mpe" && command != "midi") continue;
    std::string status_text;
    std::string d1_text;
    std::string d2_text;
    if (!(tokens >> status_text >> d1_text >> d2_text)) continue;
    const int frame = std::stoi(sample_text);
    const int status = std::stoi(status_text);
    const int d1 = std::stoi(d1_text);
    const int d2 = std::stoi(d2_text);
    const int type = status & 0xF0;
    const int channel = status & 0x0F;
    if (command == "mpe") mpe = true;
    if (type == 0xE0) {
      const int raw = d1 | (d2 << 7);
      const double range = (mpe && channel > 0) ? 48.0 : 2.0;
      const double value = (double(raw - 8192) / 8192.0) * range;
      if (channel == 0) {
        manager_bend = value;
        for (int c = 1; c < 16; ++c)
          if (!curves[size_t(c)].bend.empty())
            append_change(curves[size_t(c)].bend, frame, manager_bend + member_bend[size_t(c)]);
      } else {
        member_bend[size_t(channel)] = value;
        append_change(curves[size_t(channel)].bend, frame, manager_bend + value);
      }
    } else if (type == 0xD0) {
      append_change(curves[size_t(channel)].pressure, frame, double(d1) / 127.0);
    } else if (type == 0xA0) {
      append_change(curves[size_t(channel)].pressure, frame, double(d2) / 127.0);
    } else if (type == 0x90 && d2 > 0) {
      curves[size_t(channel)].key = d1;
      curves[size_t(channel)].start = frame;
    } else if (type == 0x80 || (type == 0x90 && d2 == 0)) {
      curves[size_t(channel)].off = frame;
    }
  }
  return curves;
}

double value_at(const std::vector<Change>& changes, double time) {
  const int sample = int(std::floor(time));
  auto it = std::upper_bound(changes.begin(), changes.end(), sample,
                             [](int s, const Change& c) { return s < c.frame; });
  if (it == changes.begin()) return 0.0;
  return std::prev(it)->value;
}

double expected_freq(const ChannelCurves& c, double t0, double t1) {
  require(t1 > t0, "empty f0 measurement interval");
  require(c.key >= 0, "channel has no note key");
  std::vector<double> pts;
  pts.push_back(t0);
  for (const Change& change : c.bend)
    if (double(change.frame) > t0 && double(change.frame) < t1) pts.push_back(double(change.frame));
  pts.push_back(t1);
  std::sort(pts.begin(), pts.end());
  double total = 0.0;
  for (size_t i = 0; i + 1 < pts.size(); ++i) {
    const double a = pts[i];
    const double b = pts[i + 1];
    if (!(b > a)) continue;
    const double bend = value_at(c.bend, std::floor(0.5 * (a + b)));
    const double freq = 440.0 * std::pow(2.0, (double(c.key) + bend - 69.0) / 12.0);
    total += freq * (b - a);
  }
  return total / (t1 - t0);
}

struct TrackRow {
  std::string render;
  int window_start = 0;
  int window_end = 0;
  double expected_hz = 0.0;
  double measured_hz = 0.0;
  double cents = 0.0;
};

struct TrackResult {
  std::vector<TrackRow> rows;
  double max_abs_cents = 0.0;
  int worst_window = 0;
};

TrackResult track_f0(const std::vector<double>& signal, const ChannelCurves& curves, int latency,
                     const std::string& render) {
  TrackResult result;
  for (int a = kTrackStart; a + kTrackWindow <= kTrackEnd; a += kTrackHop) {
    const int b = a + kTrackWindow;
    std::vector<double> crossings;
    for (int k = a; k < b; ++k) {
      const double x0 = signal[size_t(k)];
      const double x1 = signal[size_t(k + 1)];
      if (x0 <= 0.0 && x1 > 0.0) {
        const double frac = (x0 == x1) ? 0.0 : x0 / (x0 - x1);
        crossings.push_back(double(k) + frac);
      }
    }
    if (crossings.size() < 2) continue;
    const double measured = double(crossings.size() - 1) /
                            (crossings.back() - crossings.front()) * double(kRate);
    const double expected = expected_freq(curves, crossings.front() - double(latency),
                                          crossings.back() - double(latency));
    const double cents = 1200.0 * std::log2(measured / expected);
    result.rows.push_back({render, a, b, expected, measured, cents});
    if (std::abs(cents) > std::abs(result.max_abs_cents)) {
      result.max_abs_cents = cents;
      result.worst_window = a;
    }
  }
  return result;
}

struct LevelResult {
  int windows = 0;
  double max_abs_db = 0.0;
  int worst_window = 0;
};

double pressure_at(const ChannelCurves& curves, int sample) {
  const auto& changes = curves.pressure;
  auto it = std::upper_bound(changes.begin(), changes.end(), sample,
                             [](int s, const Change& c) { return s < c.frame; });
  if (it == changes.begin()) return 0.0;
  const size_t index = size_t(std::prev(it) - changes.begin());
  const Change& change = changes[index];
  if (index == 0) return change.value;
  const double from = changes[index - 1].value;
  const int ramp = int(std::llround(0.005 * double(kRate)));
  if (sample >= change.frame + ramp) return change.value;
  return from + (change.value - from) * double(sample - change.frame + 1) / double(ramp);
}

LevelResult track_level(const std::vector<double>& signal, const ChannelCurves& curves, int latency) {
  LevelResult result;
  const int total = curves.off - curves.start;
  for (int k = 0; (k + 1) * kPlateau <= total; ++k) {
    const int plateau_internal = curves.start + k * kPlateau;
    const int plateau_output = plateau_internal + latency;
    const int w0 = plateau_output + (kPlateau - kLevelWindow) / 2;
    const int w1 = w0 + kLevelWindow;
    if (w0 < 0 || w1 > int(signal.size())) continue;
    double gain_squares = 0.0;
    for (int i = w0; i < w1; ++i) {
      const double p = pressure_at(curves, i - latency);
      const double gain = kEnvGain + kPressureGain * p;
      gain_squares += gain * gain;
    }
    const double expected = std::sqrt(gain_squares / double(kLevelWindow)) * kPanGain * kTriangleRms;
    double energy = 0.0;
    for (int i = w0; i < w1; ++i) energy += signal[size_t(i)] * signal[size_t(i)];
    const double rms = std::sqrt(energy / double(kLevelWindow));
    const double db = 20.0 * std::log10(std::max(rms, 1e-300) / expected);
    if (std::abs(db) > std::abs(result.max_abs_db)) {
      result.max_abs_db = db;
      result.worst_window = w0;
    }
    ++result.windows;
  }
  return result;
}

double mean_freq(const std::vector<double>& signal, int a, int b) {
  std::vector<double> crossings;
  for (int k = a; k < b; ++k) {
    const double x0 = signal[size_t(k)];
    const double x1 = signal[size_t(k + 1)];
    if (x0 <= 0.0 && x1 > 0.0) {
      const double frac = (x0 == x1) ? 0.0 : x0 / (x0 - x1);
      crossings.push_back(double(k) + frac);
    }
  }
  require(crossings.size() >= 2, "not enough zero crossings in measurement window");
  return double(crossings.size() - 1) / (crossings.back() - crossings.front()) * double(kRate);
}

struct Outputs {
  TrackResult solo_track[4];
  TrackResult together_track[4];
  LevelResult solo_level[4];
  LevelResult together_level[4];
  double sum_max_diff = 0.0;
  std::string sha256;
  double mod_shift = 0.0;
  double combined_mod_diff = 0.0;
  double pressure_before = 0.0;
  double pressure_after = 0.0;
  int pressure_first_frame = 0;
  int pressure_full_frame = 0;
  double pressure_ratio_first = 0.0;
  double pressure_ratio_full = 0.0;
};

void run_all(bool write_evidence) {
  const std::string data_dir = PMO_MPE_DATA_DIR;
  const std::string patch_path = data_dir + "/performance.patch.json";
  const std::string notes_path = data_dir + "/performance.notes.txt";
  const std::string out_dir = write_evidence ? PMO_MPE_TRACKED_EVIDENCE : PMO_MPE_EVIDENCE_DIR;
  const std::string work_dir = std::string(PMO_MPE_EVIDENCE_DIR) + "/work";
  std::filesystem::create_directories(out_dir);
  std::filesystem::create_directories(work_dir);

  const std::string patch_text = slurp_file(patch_path);
  const std::string raw_notes = slurp_file(notes_path);
  require(!patch_text.empty(), "missing " + patch_path);
  require(!raw_notes.empty(), "missing " + notes_path);
  pmo::Patch patch;
  const pmo::LoadResult loaded =
      pmo::load_patch(patch_text, pmo::Registry::global(), patch, float(kRate));
  require(loaded.ok, "MPE Patch failed to load: " + loaded.error);
  require(pmo::save_patch(patch) == patch_text, "MPE Patch JSON is not canonical save_patch text");
  require(patch.settings.polyphony == 4, "MPE Patch Polyphony must be 4");
  require(patch.settings.block_size == 16, "MPE Patch block size must be 16");
  require(!patch.settings.safety_limiter, "MPE Patch Safety Limiter must be off");
  std::map<std::string, int> module_counts;
  int osc_id = -1;
  double coarse_base = 0.0;
  for (const pmo::PatchModule& m : patch.modules) {
    ++module_counts[m.type];
    if (m.type == "analog_osc") {
      osc_id = int(m.id);
      const auto shape = m.params.find("shape");
      require(shape != m.params.end() && std::abs(shape->second - 0.5) < 1e-9,
              "Analog Osc must be triangle (shape 0.5)");
      coarse_base = m.params.at("coarse");
    }
  }
  for (const char* type : {"note_in", "analog_osc", "envelope", "vca", "voice_mix", "audio_out"})
    require(module_counts[type] > 0, std::string("missing Module ") + type);
  require(patch.exposed.size() == 1 && int(patch.exposed[0].module) == osc_id &&
              patch.exposed[0].param == "coarse" && patch.exposed[0].slot == 0,
          "Exposed Control must map Analog Osc coarse to slot 0");

  pmo::CompileResult compiled = pmo::compile(patch, pmo::Registry::global(), double(kRate));
  require(compiled.schedule != nullptr, "MPE Patch failed to compile: " + compiled.error);
  const std::string schedule_text = pmo::dump(*compiled.schedule);
  require(schedule_text.find("per-voice:") != std::string::npos, "no per-voice schedule");
  pmo::Engine engine(std::move(compiled.schedule));
  const int latency = engine.latency();
  require(latency >= 0 && latency < 1000, "unexpected engine latency");

  const auto curves = parse_curves(raw_notes);
  for (int ch : {1, 2, 3}) {
    require(curves[size_t(ch)].key >= 0 && curves[size_t(ch)].start >= 0 &&
                curves[size_t(ch)].off > curves[size_t(ch)].start,
            "MPE channel " + std::to_string(ch + 1) + " has no note");
    require(!curves[size_t(ch)].bend.empty() && !curves[size_t(ch)].pressure.empty(),
            "MPE channel " + std::to_string(ch + 1) + " has no bend or pressure");
  }
  require(std::max({curves[1].start, curves[2].start, curves[3].start}) <
              std::min({curves[1].off, curves[2].off, curves[3].off}),
          "the three MPE notes do not overlap");
  auto bend_range = [&](int ch) {
    double lo = 1e9, hi = -1e9;
    for (const Change& change : curves[size_t(ch)].bend) {
      lo = std::min(lo, change.value);
      hi = std::max(hi, change.value);
    }
    return std::pair<double, double>{lo, hi};
  };
  const auto bend1 = bend_range(1);
  const auto bend2 = bend_range(2);
  const auto bend3 = bend_range(3);
  require(bend1.first > -0.01 && std::abs(bend1.second - 2.0) < 0.02, "ch2 bend is not up 2");
  require(bend2.second < 0.01 && std::abs(bend2.first + 7.0) < 0.02, "ch3 bend is not down 7");
  require(std::abs(bend3.first + 0.5) < 0.02 && std::abs(bend3.second - 0.5) < 0.02,
          "ch4 vibrato is not 0.5 semitone");

  std::array<std::string, 4> solo_raw;
  for (int ch : {1, 2, 3}) {
    solo_raw[size_t(ch)] = filter_solo_script(raw_notes, ch);
    write_file(work_dir + "/solo_ch" + std::to_string(ch + 1) + ".notes.txt",
               solo_raw[size_t(ch)]);
  }

  const std::string host_master = convert_to_host_script(raw_notes);
  write_file(work_dir + "/host_master.notes.txt", host_master);
  std::array<std::string, 4> host_solo;
  for (int ch : {1, 2, 3}) {
    host_solo[size_t(ch)] = convert_to_host_script(solo_raw[size_t(ch)]);
    write_file(work_dir + "/host_solo_ch" + std::to_string(ch + 1) + ".notes.txt",
               host_solo[size_t(ch)]);
  }
  const std::string mod_line =
      std::to_string(kModFrame) + " mod 0 " + number_text(kModAmount) + " port=0 channel=1 key=60\n";
  const std::string host_master_mod = host_master + mod_line;
  write_file(work_dir + "/host_master_mod.notes.txt", host_master_mod);

  const std::string together_path = work_dir + "/together.wav";
  run_render(patch_path, notes_path, together_path, "512");
  const std::string baseline_bytes = slurp_file(together_path);
  const std::string baseline_hash = pmo::sha256_hex(baseline_bytes);

  std::array<std::string, 4> solo_path;
  std::array<pmo::analyze::Audio, 4> solo_audio;
  for (int ch : {1, 2, 3}) {
    solo_path[size_t(ch)] = work_dir + "/solo_ch" + std::to_string(ch + 1) + ".wav";
    run_render(patch_path, work_dir + "/solo_ch" + std::to_string(ch + 1) + ".notes.txt",
               solo_path[size_t(ch)], "512");
    solo_audio[size_t(ch)] = read_wav(solo_path[size_t(ch)]);
  }
  const pmo::analyze::Audio together_audio = read_wav(together_path);

  const std::string direct_path = work_dir + "/direct_render.wav";
  run_render(patch_path, work_dir + "/host_master.notes.txt", direct_path, "512");
  const std::string direct_bytes = slurp_file(direct_path);
  require(direct_bytes == baseline_bytes, "direct-event conversion differs from raw MPE render");

  const std::string host_path = work_dir + "/host_master.wav";
  run_host(patch_path, work_dir + "/host_master.notes.txt", host_path, "512");
  require(slurp_file(host_path) == direct_bytes, "pmo-testhost differs from pmo-render");

  for (const char* buffer : {"1", "17", "random"}) {
    const std::string out = work_dir + "/render_b" + buffer + ".wav";
    run_render(patch_path, notes_path, out, buffer);
    require(slurp_file(out) == baseline_bytes,
            std::string("pmo-render output differs at host buffer ") + buffer);
    const std::string host_out = work_dir + "/host_b" + buffer + ".wav";
    run_host(patch_path, work_dir + "/host_master.notes.txt", host_out, buffer);
    require(slurp_file(host_out) == direct_bytes,
            std::string("pmo-testhost output differs at host buffer ") + buffer);
  }

  Outputs out;
  out.sha256 = baseline_hash;

  const std::vector<double> together_left = left_double(together_audio);
  std::array<std::vector<double>, 4> residual_left;
  for (int ch : {1, 2, 3}) {
    const std::vector<double> solo_left = left_double(solo_audio[size_t(ch)]);
    out.solo_track[size_t(ch)] = track_f0(solo_left, curves[size_t(ch)], latency, "solo");
    require(out.solo_track[size_t(ch)].rows.size() >= 500,
            "too few solo f0 windows for channel " + std::to_string(ch + 1));
    require(std::abs(out.solo_track[size_t(ch)].max_abs_cents) <= kMaxCents,
            "channel " + std::to_string(ch + 1) + " solo f0 error " +
                std::to_string(out.solo_track[size_t(ch)].max_abs_cents) + " cents");
    out.solo_level[size_t(ch)] = track_level(solo_left, curves[size_t(ch)], latency);
    require(out.solo_level[size_t(ch)].windows >= 60,
            "too few solo level windows for channel " + std::to_string(ch + 1));
    require(std::abs(out.solo_level[size_t(ch)].max_abs_db) <= kMaxLevelDb,
            "channel " + std::to_string(ch + 1) + " solo level error " +
                std::to_string(out.solo_level[size_t(ch)].max_abs_db) + " dB");

    const int o1 = ch == 1 ? 2 : 1;
    const int o2 = ch == 3 ? 2 : 3;
    const std::vector<double> s1 = left_double(solo_audio[size_t(o1)]);
    const std::vector<double> s2 = left_double(solo_audio[size_t(o2)]);
    residual_left[size_t(ch)].resize(size_t(kFrames));
    for (int i = 0; i < kFrames; ++i)
      residual_left[size_t(ch)][size_t(i)] =
          together_left[size_t(i)] - s1[size_t(i)] - s2[size_t(i)];
    out.together_track[size_t(ch)] =
        track_f0(residual_left[size_t(ch)], curves[size_t(ch)], latency, "together");
    require(out.together_track[size_t(ch)].rows.size() >= 500,
            "too few together f0 windows for channel " + std::to_string(ch + 1));
    require(std::abs(out.together_track[size_t(ch)].max_abs_cents) <= kMaxCents,
            "channel " + std::to_string(ch + 1) + " together f0 error " +
                std::to_string(out.together_track[size_t(ch)].max_abs_cents) + " cents");
    out.together_level[size_t(ch)] =
        track_level(residual_left[size_t(ch)], curves[size_t(ch)], latency);
    require(out.together_level[size_t(ch)].windows >= 60,
            "too few together level windows for channel " + std::to_string(ch + 1));
    require(std::abs(out.together_level[size_t(ch)].max_abs_db) <= kMaxLevelDb,
            "channel " + std::to_string(ch + 1) + " together level error " +
                std::to_string(out.together_level[size_t(ch)].max_abs_db) + " dB");
  }

  for (int side = 0; side < 2; ++side) {
    const auto& t = together_audio.channels[size_t(side)];
    for (int i = 0; i < kFrames; ++i) {
      const double sum = double(solo_audio[1].channels[size_t(side)][size_t(i)]) +
                         double(solo_audio[2].channels[size_t(side)][size_t(i)]) +
                         double(solo_audio[3].channels[size_t(side)][size_t(i)]);
      out.sum_max_diff = std::max(out.sum_max_diff, std::abs(sum - double(t[size_t(i)])));
    }
  }
  require(out.sum_max_diff <= kMaxSum,
          "solo sum differs from together by " + std::to_string(out.sum_max_diff) +
              " (limit " + std::to_string(kMaxSum) + ")");

  std::array<std::string, 4> host_solo_path;
  std::array<std::string, 4> host_solo_mod_path;
  for (int ch : {1, 2, 3}) {
    host_solo_path[size_t(ch)] = work_dir + "/host_solo_ch" + std::to_string(ch + 1) + ".wav";
    run_host(patch_path, work_dir + "/host_solo_ch" + std::to_string(ch + 1) + ".notes.txt",
             host_solo_path[size_t(ch)], "512");
    host_solo_mod_path[size_t(ch)] = work_dir + "/host_solo_mod_ch" + std::to_string(ch + 1) + ".wav";
    write_file(work_dir + "/host_solo_mod_ch" + std::to_string(ch + 1) + ".notes.txt",
               host_solo[size_t(ch)] + mod_line);
    run_host(patch_path, work_dir + "/host_solo_mod_ch" + std::to_string(ch + 1) + ".notes.txt",
             host_solo_mod_path[size_t(ch)], "512");
  }
  for (int ch : {2, 3})
    require(slurp_file(host_solo_path[size_t(ch)]) == slurp_file(host_solo_mod_path[size_t(ch)]),
            "PARAM_MOD addressed to another note changed channel " + std::to_string(ch + 1));
  require(slurp_file(host_solo_path[1]) != slurp_file(host_solo_mod_path[1]),
          "PARAM_MOD addressed to the note changed nothing");

  const pmo::analyze::Audio host_base_audio = read_wav(host_solo_path[1]);
  const pmo::analyze::Audio host_mod_audio = read_wav(host_solo_mod_path[1]);
  const int mod_output_frame = kModFrame + latency;
  for (int i = 0; i < mod_output_frame; ++i)
    require(host_base_audio.channels[0][size_t(i)] == host_mod_audio.channels[0][size_t(i)],
            "PARAM_MOD affected samples before its frame");
  const std::vector<double> host_base_left = left_double(host_base_audio);
  const std::vector<double> host_mod_left = left_double(host_mod_audio);
  const double f_before = mean_freq(host_base_left, 50000, 51024);
  const double f_after = mean_freq(host_mod_left, 70000, 71024);
  out.mod_shift = 12.0 * std::log2(f_after / f_before);
  const pmo::RegistryEntry* osc_entry = pmo::Registry::global().find("analog_osc");
  require(osc_entry != nullptr, "no Analog Osc registry entry");
  const int coarse_index = pmo::index_of(osc_entry->info->params, "coarse");
  require(coarse_index >= 0, "Analog Osc has no coarse Parameter");
  const pmo::ParamInfo& coarse_info = osc_entry->info->params[size_t(coarse_index)];
  const float slot0 = pmo::slot_from_param(coarse_info, float(coarse_base));
  const float slot1 = std::clamp(float(slot0 + kModAmount), 0.0f, 1.0f);
  const double expected_shift =
      double(pmo::param_from_slot(coarse_info, slot1)) - coarse_base;
  require(std::abs(out.mod_shift - expected_shift) < 0.05,
          "PARAM_MOD target shift is " + std::to_string(out.mod_shift) + " semitones, expected " +
              std::to_string(expected_shift));

  const std::string host_mod_combined_path = work_dir + "/host_master_mod.wav";
  run_host(patch_path, work_dir + "/host_master_mod.notes.txt", host_mod_combined_path, "512");
  const pmo::analyze::Audio host_combined_audio = read_wav(host_path);
  const pmo::analyze::Audio host_mod_combined_audio = read_wav(host_mod_combined_path);
  const pmo::analyze::Audio host_base_target = read_wav(host_solo_path[1]);
  const pmo::analyze::Audio host_mod_target = read_wav(host_solo_mod_path[1]);
  for (int i = 0; i < kFrames; ++i) {
    const double want = double(host_combined_audio.channels[0][size_t(i)]) +
                        double(host_mod_target.channels[0][size_t(i)]) -
                        double(host_base_target.channels[0][size_t(i)]);
    out.combined_mod_diff = std::max(
        out.combined_mod_diff,
        std::abs(want - double(host_mod_combined_audio.channels[0][size_t(i)])));
  }
  require(out.combined_mod_diff <= kMaxSum,
          "combined PARAM_MOD difference exceeds the addressed Voice: " +
              std::to_string(out.combined_mod_diff));

  const std::string raw_host_out = work_dir + "/host_raw_mpe.wav";
  const std::string raw_host_err = work_dir + "/host_raw_mpe.err";
  const std::string raw_host_cmd =
      quoted(PMO_TESTHOST_EXE) + " --clap " + quoted(PMO_CLAP_ASSET) + " " + quoted(patch_path) +
      " " + quoted(notes_path) + " --seconds 4 --rate 48000 --host-buffer 512 --out " +
      quoted(raw_host_out) + " > /dev/null 2> " + quoted(raw_host_err);
  const int raw_host_rc = std::system(raw_host_cmd.c_str());
  require(raw_host_rc == 0, "pmo-testhost raw MPE failed: " + trim(slurp_file(raw_host_err)));
  require(slurp_file(raw_host_out) == baseline_bytes,
          "pmo-testhost raw MPE output differs from pmo-render");

  const std::string step_notes = work_dir + "/pressure_step.notes.txt";
  write_file(step_notes,
             "0 mpe 224 0 64\n"
             "4800 mpe 145 60 100\n"
             "4800 mpe 209 64 0\n"
             "10000 mpe 209 127 0\n"
             "12000 mpe 129 60 64\n");
  const std::string step_wav = work_dir + "/pressure_step.wav";
  run_render(patch_path, step_notes, step_wav, "512");
  const pmo::analyze::Audio step_audio = read_wav(step_wav);
  const int step_frame = 10000 + latency;
  out.pressure_before = kEnvGain + kPressureGain * (64.0 / 127.0);
  out.pressure_after = kEnvGain + kPressureGain;
  const std::string step_control_notes = work_dir + "/pressure_step_control.notes.txt";
  write_file(step_control_notes,
             "0 mpe 224 0 64\n"
             "4800 mpe 145 60 100\n"
             "4800 mpe 209 64 0\n"
             "12000 mpe 129 60 64\n");
  const std::string step_control_wav = work_dir + "/pressure_step_control.wav";
  run_render(patch_path, step_control_notes, step_control_wav, "512");
  const pmo::analyze::Audio step_control_audio = read_wav(step_control_wav);
  auto stable_frame = [&](int from) {
    for (int k = from; k < from + 128; ++k)
      if (std::abs(double(step_control_audio.channels[0][size_t(k)])) > 0.05) return k;
    return from;
  };
  out.pressure_first_frame = stable_frame(step_frame);
  out.pressure_full_frame = stable_frame(step_frame + 240);
  out.pressure_ratio_first =
      double(step_audio.channels[0][size_t(out.pressure_first_frame)]) /
      double(step_control_audio.channels[0][size_t(out.pressure_first_frame)]);
  out.pressure_ratio_full =
      double(step_audio.channels[0][size_t(out.pressure_full_frame)]) /
      double(step_control_audio.channels[0][size_t(out.pressure_full_frame)]);
  const int pressure_ramp = int(std::llround(0.005 * double(kRate)));
  const double gain_ratio = out.pressure_after / out.pressure_before;
  auto ramp_ratio = [&](int frame) {
    const int offset = frame - step_frame;
    if (offset >= pressure_ramp) return gain_ratio;
    if (offset < 0) return 1.0;
    return 1.0 + (gain_ratio - 1.0) * double(offset + 1) / double(pressure_ramp);
  };
  require(std::abs(out.pressure_ratio_first - ramp_ratio(out.pressure_first_frame)) < 5e-4,
          "Pressure step first-sample ratio " + std::to_string(out.pressure_ratio_first) +
              " does not match the 5 ms ramp " +
              std::to_string(ramp_ratio(out.pressure_first_frame)));
  require(std::abs(out.pressure_ratio_full - gain_ratio) < 5e-4,
          "Pressure step does not reach its final ratio " + std::to_string(gain_ratio) +
              " after 5 ms: " + std::to_string(out.pressure_ratio_full));

  write_file(out_dir + "/performance.wav", baseline_bytes);

  const std::string spectrogram = out_dir + "/performance.png";
  const std::string analyze_err = work_dir + "/analyze.err";
  const std::string analyze_cmd = quoted(PMO_ANALYZE_EXE) + " " +
                                  quoted(out_dir + "/performance.wav") + " --spectrogram " +
                                  quoted(spectrogram) + " > /dev/null 2> " + quoted(analyze_err);
  require(std::system(analyze_cmd.c_str()) == 0, "pmo-analyze failed: " + trim(slurp_file(analyze_err)));
  require(std::filesystem::file_size(spectrogram) > 0, "spectrogram PNG is empty");

  for (int ch : {1, 2, 3}) {
    std::ostringstream csv;
    csv << "render,window_start,window_end,expected_hz,measured_hz,cents\n";
    auto add_rows = [&](const TrackResult& result) {
      for (const TrackRow& row : result.rows)
        csv << row.render << ',' << row.window_start << ',' << row.window_end << ','
            << std::fixed << std::setprecision(6) << row.expected_hz << ','
            << row.measured_hz << ',' << std::setprecision(4) << row.cents << '\n';
    };
    add_rows(out.solo_track[size_t(ch)]);
    add_rows(out.together_track[size_t(ch)]);
    write_file(out_dir + "/f0_ch" + std::to_string(ch + 1) + ".csv", csv.str());
  }

  std::ostringstream repro_pressure;
  repro_pressure << "Pressure step ramps over 5 ms (240 samples).\n"
                 << "Patch: tests/data/mpe/performance.patch.json\n"
                 << "Pressure step at script sample 10000 appears at output frame " << step_frame
                 << ".\n"
                 << "VCA gain changes from " << fixed_text(out.pressure_before, 6) << " to "
                 << fixed_text(out.pressure_after, 6) << "; gain ratio "
                 << fixed_text(gain_ratio, 4) << ".\n"
                 << "Step/control sample ratio at output frame " << out.pressure_first_frame
                 << " = " << fixed_text(out.pressure_ratio_first, 4) << " (expected "
                 << fixed_text(ramp_ratio(out.pressure_first_frame), 4) << ") and at frame "
                 << out.pressure_full_frame << " = " << fixed_text(out.pressure_ratio_full, 4)
                 << " (expected " << fixed_text(ramp_ratio(out.pressure_full_frame), 4) << ").\n";
  write_file(out_dir + "/pressure_step.txt", repro_pressure.str());

  std::array<std::string, 15> summary;
  summary[0] = "Scripted MPE performance evidence, 4 s, 48 kHz, block 16, Polyphony 4, safety limiter off";
  summary[1] = "Patch: Note In -> Analog Osc triangle -> VCA; Envelope 0.20 + Pressure 0.45 on VCA gain; Voice Mix -> Audio Out";
  summary[2] = "MPE Lower Zone: notes on MIDI channels 2, 3, 4 at keys 60, 72, 76; member bend range 48 semitones";
  summary[3] = "f0 ch2 bend 0 to +2 semitones: " + std::to_string(out.solo_track[1].rows.size()) +
               " solo windows max " + fixed_text(std::abs(out.solo_track[1].max_abs_cents), 4) +
               " cents; together max " + fixed_text(std::abs(out.together_track[1].max_abs_cents), 4) +
               " cents (limit 5.000)";
  summary[4] = "f0 ch3 bend 0 to -7 semitones: " + std::to_string(out.solo_track[2].rows.size()) +
               " solo windows max " + fixed_text(std::abs(out.solo_track[2].max_abs_cents), 4) +
               " cents; together max " + fixed_text(std::abs(out.together_track[2].max_abs_cents), 4) +
               " cents (limit 5.000)";
  summary[5] = "f0 ch4 vibrato 0.5 semitone at 5 Hz: " + std::to_string(out.solo_track[3].rows.size()) +
               " solo windows max " + fixed_text(std::abs(out.solo_track[3].max_abs_cents), 4) +
               " cents; together max " + fixed_text(std::abs(out.together_track[3].max_abs_cents), 4) +
               " cents (limit 5.000)";
  summary[6] = "Level ch2: " + std::to_string(out.solo_level[1].windows) + " solo windows max " +
               fixed_text(std::abs(out.solo_level[1].max_abs_db), 3) + " dB; together max " +
               fixed_text(std::abs(out.together_level[1].max_abs_db), 3) + " dB (limit 0.500)";
  summary[7] = "Level ch3: " + std::to_string(out.solo_level[2].windows) + " solo windows max " +
               fixed_text(std::abs(out.solo_level[2].max_abs_db), 3) + " dB; together max " +
               fixed_text(std::abs(out.together_level[2].max_abs_db), 3) + " dB (limit 0.500)";
  summary[8] = "Level ch4: " + std::to_string(out.solo_level[3].windows) + " solo windows max " +
               fixed_text(std::abs(out.solo_level[3].max_abs_db), 3) + " dB; together max " +
               fixed_text(std::abs(out.together_level[3].max_abs_db), 3) + " dB (limit 0.500)";
  summary[9] = "PARAM_MOD slot 0 Analog Osc coarse +0.05 addressed to MIDI ch2 key 60: target shift " +
               fixed_text(out.mod_shift, 3) + " semitones; ch3 and ch4 renders bit-identical; combined change within " +
               number_text(out.combined_mod_diff);
  const double sum_db = out.sum_max_diff > 0.0 ? 20.0 * std::log10(out.sum_max_diff) : -300.0;
  summary[10] = "Linear sum: max |sum(solo) - together| " + number_text(out.sum_max_diff) +
                " (" + fixed_text(sum_db, 2) + " dBFS, limit -100.000)";
  summary[11] = "Host buffers 1, 17, 512, random: pmo-render and pmo-testhost bit-identical, SHA-256 " +
                out.sha256;
  summary[12] = "Direct-event conversion equals the raw MPE render bit for bit and pmo-testhost equals pmo-render on it";
  summary[13] = "pmo-testhost plays the raw MPE note script bit-identically to pmo-render";
  summary[14] = "Note In Pressure step at output frame " + std::to_string(step_frame) +
                " ramps over 5 ms: first-sample ratio " + fixed_text(out.pressure_ratio_first, 4) +
                " reaches " + fixed_text(gain_ratio, 4) + " at frame " +
                std::to_string(out.pressure_full_frame) + " (pressure_step.txt)";
  std::ostringstream summary_text;
  for (size_t i = 0; i < summary.size(); ++i) {
    require(summary[i].find('\n') == std::string::npos, "summary line contains a newline");
    summary_text << summary[i] << '\n';
  }
  write_file(out_dir + "/summary.txt", summary_text.str());
}

}

int main(int argc, char** argv) {
  try {
    const bool write_evidence = argc > 1 && std::string(argv[1]) == "--write-evidence";
    run_all(write_evidence);
    return 0;
  } catch (const std::exception& e) {
    std::fprintf(stderr, "voices_mpe: %s\n", e.what());
    return 1;
  }
}
