// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/analyze/wav.h>
#include <pmo/engine.h>
#include <pmo/render/main.h>
#include <pmo/render/notes.h>
#include <pmo/render/render.h>

#include <algorithm>
#include <cerrno>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <exception>
#include <fstream>
#include <iterator>
#include <limits>
#include <optional>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace pmo::render {

namespace {

constexpr double kClapBeatSteps = double(int64_t{1} << 31);

constexpr const char* kUsage =
    "usage: pmo-render patch.json [notes.txt] [--in in.wav] [--out out.wav] [--seconds S] [--rate R]\n"
    "                  [--seed N] [--tempo BPM] [--rate-class eco|normal|high] [--bench]\n"
    "                  [--dump-schedule] [--host-buffer N|random] [--clap-beats]";

struct Options {
  std::string patch, notes, in, out;
  std::optional<double> seconds, rate;
  std::optional<uint64_t> seed;
  std::optional<RateClass> rate_class;
  double tempo = 120.0;
  bool bench = false;
  bool dump_schedule = false;
  bool clap_beats = false;
  std::string host_buffer = "512";
};

[[noreturn]] void fail(const std::string& message) { throw std::runtime_error(message); }

double positive(const std::string& option, const std::string& text) {
  size_t used = 0;
  double value = 0.0;
  try {
    value = std::stod(text, &used);
  } catch (const std::exception&) {
    used = 0;
  }
  if (used == 0 || used != text.size() || !std::isfinite(value) || value <= 0.0)
    fail(option + " needs a number above 0, not \"" + text + "\"");
  return value;
}

int whole_in(const std::string& what, const std::string& text, long long lo, long long hi) {
  long long value = 0;
  const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
  if (error != std::errc() || end != text.data() + text.size() || value < lo || value > hi)
    fail(what + " must be a whole number from " + std::to_string(lo) + " to " + std::to_string(hi) +
         ", not \"" + text + "\"");
  return int(value);
}

uint64_t whole(const std::string& option, const std::string& text) {
  uint64_t value = 0;
  const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
  if (error != std::errc() || end != text.data() + text.size())
    fail(option + " needs a whole number from 0 to 2^64 - 1, not \"" + text + "\"");
  return value;
}

RateClass rate_class_of(const std::string& text) {
  if (text == "eco") return RateClass::Eco;
  if (text == "normal") return RateClass::Normal;
  if (text == "high") return RateClass::High;
  fail("--rate-class is eco, normal or high, not \"" + text + "\"");
}

Options parse(int argc, char** argv) {
  Options o;
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (!arg.starts_with("--")) {
      if (o.patch.empty()) o.patch = arg;
      else if (o.notes.empty()) o.notes = arg;
      else fail("unexpected argument \"" + arg + "\"");
      continue;
    }
    if (arg == "--bench") {
      o.bench = true;
      continue;
    }
    if (arg == "--dump-schedule") {
      o.dump_schedule = true;
      continue;
    }
    if (arg == "--clap-beats") {
      o.clap_beats = true;
      continue;
    }
    constexpr std::string_view known[] = {"--in", "--out", "--seconds", "--rate", "--seed",
                                          "--tempo", "--rate-class", "--host-buffer"};
    if (std::find(std::begin(known), std::end(known), arg) == std::end(known)) fail("unknown option " + arg);
    if (++i == argc) fail(arg + " needs a value");
    const std::string value = argv[i];
    if (arg == "--in") o.in = value;
    else if (arg == "--out") o.out = value;
    else if (arg == "--seconds") o.seconds = positive(arg, value);
    else if (arg == "--rate") o.rate = positive(arg, value);
    else if (arg == "--seed") o.seed = whole(arg, value);
    else if (arg == "--tempo") o.tempo = positive(arg, value);
    else if (arg == "--host-buffer") o.host_buffer = value;
    else o.rate_class = rate_class_of(value);
  }
  if (o.patch.empty()) fail(kUsage);
  if (o.host_buffer != "random") {
    const int n = whole_in("--host-buffer", o.host_buffer, 1, 1 << 20);
    if (n < 1) fail("--host-buffer needs a positive size or random");
  }
  return o;
}

std::string read_text(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  std::string text{std::istreambuf_iterator<char>(file), {}};
  if (!file.is_open() || file.bad()) fail("cannot read " + path);
  return text;
}

std::vector<std::vector<float>> read_input(const Request& o, std::optional<double>& rate) {
  if (o.input_path.empty()) return {{}, {}};
  analyze::Audio audio;
  std::string error;
  if (!analyze::read_wav(o.input_path, audio, &error)) fail(o.input_path + ": " + error);
  if (audio.channels.empty() || audio.channels.size() > 2) fail(o.input_path + ": one or two channels are needed");
  if (rate && *rate != audio.sample_rate)
    fail(o.input_path + " has the rate " + std::to_string(audio.sample_rate) + " Hz, not that of --rate");
  rate = audio.sample_rate;
  if (audio.channels.size() == 1) audio.channels.push_back(audio.channels[0]);
  return std::move(audio.channels);
}

}

Outcome render(const Request& o) {
  Outcome out;
  std::optional<double> given_rate = o.rate;
  std::vector<std::vector<float>> input = read_input(o, given_rate);
  const double rate = given_rate.value_or(48000.0);

  Patch patch;
  const std::string patch_text = o.patch_path.empty() ? o.patch_text : read_text(o.patch_path);
  const LoadResult loaded = load_patch(patch_text, Registry::global(), patch, float(rate));
  if (!loaded.ok) fail(o.patch_label.empty() ? loaded.error : o.patch_label + ": " + loaded.error);
  if (o.seed) patch.settings.seed = *o.seed;
  if (o.rate_class) patch.settings.rate_class = *o.rate_class;
  CompileResult compiled = compile(patch, Registry::global(), rate);
  if (!compiled.schedule) fail(o.patch_label.empty() ? compiled.error : o.patch_label + ": " + compiled.error);
  if (o.dump_schedule) {
    out.schedule = dump(*compiled.schedule);
    return out;
  }
  std::vector<Event> events;
  if (!o.notes_path.empty()) events = parse_notes(read_text(o.notes_path));
  else if (!o.notes_text.empty()) events = parse_notes(o.notes_text);
  Engine engine(std::move(compiled.schedule));

  const double in_seconds = double(input[0].size()) / rate;
  const double seconds = o.seconds.value_or(o.input_path.empty() ? 10.0 : in_seconds);
  const size_t frames = size_t(std::llround(seconds * rate));
  for (auto& side : input) side.resize(frames);
  analyze::Audio result;
  result.sample_rate = rate;
  result.channels.assign(2, std::vector<float>(frames));

  const int fixed_host = o.random_host_buffer ? 0 : o.host_buffer;
  std::mt19937 random_host(0x5EED1234u);
  auto next_host = [&]() -> int {
    if (o.random_host_buffer) return 1 + int(random_host() % 97u);
    return fixed_host;
  };
  std::vector<Event> slice;
  size_t next_event = 0;
  const std::clock_t started = std::clock();
  for (size_t at = 0; at < frames;) {
    const int n = int(std::min<size_t>(size_t(next_host()), frames - at));
    slice.clear();
    while (next_event < events.size() &&
           events[next_event].frame < int64_t(at) + int64_t(n)) {
      Event e = events[next_event++];
      e.frame -= int(at);
      if (e.frame < 0) e.frame = 0;
      slice.push_back(e);
    }
    const double exact_beat = double(at) * o.tempo / (60.0 * rate);
    const double beat = o.clap_beats ? double(std::llround(exact_beat * kClapBeatSteps)) / kClapBeatSteps : exact_beat;
    const Transport transport{.tempo = o.tempo, .beat = beat, .playing = true};
    const float* const from[2] = {input[0].data() + at, input[1].data() + at};
    float* const to[2] = {result.channels[0].data() + at, result.channels[1].data() + at};
    engine.process(from, to, n, transport, slice);
    at += size_t(n);
  }
  const double cpu = double(std::clock() - started) / double(CLOCKS_PER_SEC);

  if (!o.output_path.empty()) {
    std::string error;
    if (!analyze::write_wav(o.output_path, result, analyze::WavFormat::Float32, &error))
      fail(o.output_path + ": " + error);
  }
  out.seconds = seconds;
  out.cpu_seconds = cpu;
  out.voice_guard_events = engine.voice_guard_events();
  return out;
}

int run(int argc, char** argv) {
  try {
    const Options o = parse(argc, argv);
    Request request;
    request.patch_path = o.patch;
    request.patch_label = o.patch;
    request.notes_path = o.notes;
    request.input_path = o.in;
    request.output_path = o.out;
    request.seconds = o.seconds;
    request.rate = o.rate;
    request.seed = o.seed;
    request.rate_class = o.rate_class;
    request.tempo = o.tempo;
    request.random_host_buffer = o.host_buffer == "random";
    if (!request.random_host_buffer) request.host_buffer = std::stoi(o.host_buffer);
    request.clap_beats = o.clap_beats;
    request.dump_schedule = o.dump_schedule;
    const Outcome outcome = render(request);
    if (o.dump_schedule) {
      std::fputs(outcome.schedule.c_str(), stdout);
      return 0;
    }
    if (outcome.voice_guard_events > 0)
      std::fprintf(stderr, "voice guard: %llu event(s)\n",
                   static_cast<unsigned long long>(outcome.voice_guard_events));
    if (o.bench) std::printf("bench: %.6g s CPU per second of audio\n", outcome.cpu_seconds / outcome.seconds);
    return 0;
  } catch (const std::exception& e) {
    std::fprintf(stderr, "pmo-render: %s\n", e.what());
    return 1;
  }
}

}
