// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/patch.h>

#include <cstdint>
#include <optional>
#include <string>

namespace pmo::render {

struct Request {
  std::string patch_text;
  std::string patch_path;
  std::string patch_label;
  std::string notes_text;
  std::string notes_path;
  std::string input_path;
  std::string output_path;
  std::optional<double> seconds;
  std::optional<double> rate;
  std::optional<uint64_t> seed;
  std::optional<RateClass> rate_class;
  double tempo = 120.0;
  int host_buffer = 512;
  bool random_host_buffer = false;
  bool clap_beats = false;
  bool dump_schedule = false;
};

struct Outcome {
  double seconds = 0.0;
  double cpu_seconds = 0.0;
  uint64_t voice_guard_events = 0;
  std::string schedule;
};

Outcome render(const Request& request);

}
