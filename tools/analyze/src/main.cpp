// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/analyze/report.h>
#include <pmo/analyze/wav.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

using namespace pmo::analyze;

namespace {

void usage() {
  std::fputs("usage: pmo-analyze in.wav [--json out.json] [--spectrogram out.png] [--width N] [--height N]\n"
             "                  [--min-level-db X] [--max-peaks N] [--silence-db X] [--f0 Hz]\n"
             "                  [--t60-range FROM,TO]\n"
             "Without --json the JSON goes to standard output.\n", stderr);
}

}

int main(int argc, char** argv) {
  std::string in, json_path, png_path;
  PeakOptions po;
  po.measure_t60 = true;
  SpectrogramOptions so;
  double silence_db = -90.0;
  double f0_given = 0.0;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    auto val = [&]() -> const char* { return i + 1 < argc ? argv[++i] : nullptr; };
    const char* v = nullptr;
    if (a == "--json" || a == "--spectrogram" || a == "--width" || a == "--height" || a == "--min-level-db" ||
        a == "--max-peaks" || a == "--silence-db" || a == "--f0" || a == "--t60-range") {
      v = val();
      if (!v) { std::fprintf(stderr, "pmo-analyze: %s needs a value\n", a.c_str()); usage(); return 2; }
      if (a == "--json") json_path = v;
      else if (a == "--spectrogram") png_path = v;
      else if (a == "--width") so.width = std::atoi(v);
      else if (a == "--height") so.height = std::atoi(v);
      else if (a == "--min-level-db") po.min_level_db = std::atof(v);
      else if (a == "--max-peaks") po.max_peaks = size_t(std::atoi(v));
      else if (a == "--f0") {
        char* end = nullptr;
        f0_given = std::strtod(v, &end);
        if (end == v || *end || !(f0_given > 0.0) || !std::isfinite(f0_given)) {
          std::fputs("pmo-analyze: --f0 needs a frequency in Hz above 0\n", stderr);
          return 2;
        }
      } else if (a == "--t60-range") {
        double from = 0.0, to = 0.0;
        char extra = 0;
        if (std::sscanf(v, "%lf,%lf%c", &from, &to, &extra) != 2 || !(from <= 0.0 && from > to) || !std::isfinite(to)) {
          std::fputs("pmo-analyze: --t60-range needs <from dB>,<to dB> with 0 >= from > to\n", stderr);
          return 2;
        }
        po.t60_from_db = from;
        po.t60_to_db = to;
      } else silence_db = std::atof(v);
    } else if (!a.empty() && a[0] == '-') {
      std::fprintf(stderr, "pmo-analyze: unknown option %s\n", a.c_str());
      usage();
      return 2;
    } else if (in.empty()) in = a;
    else { usage(); return 2; }
  }
  if (in.empty()) { usage(); return 2; }

  Audio au;
  std::string err;
  if (!read_wav(in, au, &err)) { std::fprintf(stderr, "pmo-analyze: %s\n", err.c_str()); return 1; }

  const std::string j = report_json(au, po, silence_db, f0_given);
  if (json_path.empty()) std::fputs(j.c_str(), stdout);
  else {
    FILE* f = std::fopen(json_path.c_str(), "wb");
    if (!f || std::fwrite(j.data(), 1, j.size(), f) != j.size()) {
      std::fprintf(stderr, "pmo-analyze: cannot write %s\n", json_path.c_str());
      if (f) std::fclose(f);
      return 1;
    }
    std::fclose(f);
  }

  if (!png_path.empty() && !write_report_spectrogram(png_path, au, so, &err)) {
    std::fprintf(stderr, "pmo-analyze: %s\n", err.c_str());
    return 1;
  }
  return 0;
}
