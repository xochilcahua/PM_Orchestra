// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/analyze/wav.h>
#include <pmo/engine.h>
#include <pmo/patch.h>

#include "support/process.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <random>
#include <string>
#include <utility>
#include <vector>

namespace t13 {

constexpr double kPi = 3.14159265358979323846;
constexpr int kBlocks[] = {1, 2, 4, 8, 16, 32, 64};
inline double db(double x) { return 20.0 * std::log10(std::max(x, 1e-300)); }

class Build {
 public:
  explicit Build(int block = 16, bool limiter = false) {
    j_["format"] = 1;
    j_["settings"] = {{"block_size", block}, {"safety_limiter", limiter}};
    j_["modules"] = j_["cables"] = j_["exposed"] = pmo::Json::array();
  }
  Build& set(const char* key, pmo::Json v) { j_["settings"][key] = std::move(v); return *this; }
  Build& mod(uint32_t id, const std::string& type, pmo::Json params = pmo::Json::object()) {
    j_["modules"].push_back({{"id", id}, {"type", type}, {"params", std::move(params)}});
    return *this;
  }
  Build& data(pmo::Json d) { j_["modules"].back()["data"] = std::move(d); return *this; }
  Build& cable(uint32_t from, const char* outlet, uint32_t to, const char* inlet, double amount = 1.0) {
    return add(from, outlet, to, "inlet", inlet, amount);
  }
  Build& mod_cable(uint32_t from, const char* outlet, uint32_t to, const char* param, double amount = 1.0) {
    return add(from, outlet, to, "param", param, amount);
  }
  Build& expose(uint32_t module, const char* param, int slot) {
    j_["exposed"].push_back({{"module", module}, {"param", param}, {"slot", slot}});
    return *this;
  }
  Build& reverse_modules() { std::reverse(j_["modules"].begin(), j_["modules"].end()); return *this; }
  std::string json() const { return j_.dump(2); }
  pmo::Patch patch() const {
    pmo::Patch p;
    const pmo::LoadResult r = pmo::load_patch(json(), pmo::Registry::global(), p);
    REQUIRE_MESSAGE(r.ok, r.error);
    return p;
  }

 private:
  Build& add(uint32_t from, const char* outlet, uint32_t to, const char* kind, const char* id, double amount) {
    j_["cables"].push_back({{"from", {{"module", from}, {"outlet", outlet}}},
                            {"to", {{"module", to}, {kind, id}}}, {"amount", amount}});
    return *this;
  }
  pmo::Json j_;
};

struct Stereo {
  std::vector<float> l, r;
  bool operator==(const Stereo&) const = default;
};

inline std::unique_ptr<pmo::Engine> make_engine(const pmo::Patch& p, double rate = 48000.0) {
  pmo::CompileResult c = pmo::compile(p, pmo::Registry::global(), rate);
  REQUIRE_MESSAGE(c.schedule != nullptr, c.error);
  return std::make_unique<pmo::Engine>(std::move(c.schedule));
}

using NextSize = std::function<int()>;
inline NextSize fixed(int n) { return [n] { return n; }; }
inline NextSize random_sizes(unsigned seed, int limit) {
  return [rng = std::mt19937(seed), limit]() mutable { return 1 + int(rng() % unsigned(limit)); };
}

struct Options {
  double rate = 48000.0;
  std::vector<pmo::Event> events = {};
  Stereo in = {};
  NextSize sizes = fixed(512);
  pmo::Transport transport = {};
};

inline Stereo run(pmo::Engine& e, size_t frames, Options o = {}) {
  o.in.l.resize(frames);
  o.in.r.resize(frames);
  Stereo out{std::vector<float>(frames, 99.0f), std::vector<float>(frames, 99.0f)};
  std::vector<pmo::Event> now;
  size_t next = 0;
  for (size_t at = 0; at < frames;) {
    const int n = int(std::min<size_t>(size_t(o.sizes()), frames - at));
    now.clear();
    for (; next < o.events.size() && size_t(o.events[next].frame) < at + size_t(n); ++next) {
      now.push_back(o.events[next]);
      now.back().frame -= int(at);
    }
    pmo::Transport t = o.transport;
    if (t.playing) t.beat += double(at) * t.tempo / (60.0 * o.rate);
    const float* in[2] = {o.in.l.data() + at, o.in.r.data() + at};
    float* to[2] = {out.l.data() + at, out.r.data() + at};
    e.process(in, to, n, t, now);
    at += size_t(n);
  }
  return out;
}
inline Stereo render(const pmo::Patch& p, size_t frames, Options o = {}) {
  auto e = make_engine(p, o.rate);
  return run(*e, frames, std::move(o));
}

inline pmo::Event param_event(int frame, uint32_t module, int index, float value) {
  return {pmo::Event::Param, frame, module, index, value};
}
inline pmo::Event slot_event(int frame, int slot, float value) {
  return {pmo::Event::Slot, frame, 0, slot, value};
}

inline long first_difference(const std::vector<float>& a, const std::vector<float>& b, size_t shift_a = 0) {
  for (size_t i = 0; i < b.size() && i + shift_a < a.size(); ++i)
    if (!(a[i + shift_a] == b[i])) return long(i);
  return -1;
}
inline bool silent(const std::vector<float>& x) {
  return std::all_of(x.begin(), x.end(), [](float v) { return v == 0.0f; });
}

inline std::vector<float> expected_noise(uint64_t seed, uint32_t id, float level, size_t frames) {
  pmo::Rng rng(seed, id, 0);
  std::vector<float> x(frames);
  for (float& v : x) v = level * (2.0f * rng.uniform() - 1.0f);
  return x;
}

inline double amplitude_at(const std::vector<float>& x, double hz, double rate, size_t from, size_t n) {
  double re = 0, im = 0, sum = 0;
  for (size_t i = 0; i < n; ++i) {
    const double w = 0.5 - 0.5 * std::cos(2 * kPi * (double(i) + 0.5) / double(n));
    const double a = 2 * kPi * hz * double(i) / rate;
    re += w * x.at(from + i) * std::cos(a);
    im += w * x.at(from + i) * std::sin(a);
    sum += w;
  }
  return 2.0 * std::sqrt(re * re + im * im) / sum;
}
inline double rms(const std::vector<float>& x, size_t from, size_t n) {
  double s = 0;
  for (size_t i = 0; i < n; ++i) s += double(x.at(from + i)) * x.at(from + i);
  return std::sqrt(s / double(n));
}
inline double centroid(const std::vector<float>& x) {
  double m = 0, s = 0;
  for (size_t i = 0; i < x.size(); ++i) { m += double(i) * x[i]; s += x[i]; }
  return m / s;
}

class Scratch {
 public:
  Scratch() : dir_(std::filesystem::temp_directory_path() /
                   ("pmo_t13_" + std::to_string(pmo_test::current_process_id()) + "_" +
                    std::to_string(std::random_device{}()))) {
    std::filesystem::create_directories(dir_);
  }
  ~Scratch() { std::error_code ec; std::filesystem::remove_all(dir_, ec); }
  std::string operator()(const std::string& name) const { return (dir_ / name).string(); }

 private:
  std::filesystem::path dir_;
};
inline std::string slurp(const std::string& path) {
  std::ifstream f(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(f), {}};
}
inline void spit(const std::string& path, const std::string& text) { std::ofstream(path, std::ios::binary) << text; }
inline std::string quoted(const std::string& s) { return "\"" + s + "\""; }
inline int run_cli(const std::string& command, const std::string& out = "/dev/null",
                   const std::string& err = "/dev/null") {
  return pmo_test::run_process(pmo_test::split_args(command), out, err);
}
inline pmo::analyze::Audio read_audio(const std::string& path) {
  pmo::analyze::Audio a;
  std::string err;
  REQUIRE_MESSAGE(pmo::analyze::read_wav(path, a, &err), err);
  REQUIRE(a.channels.size() == 2);
  return a;
}

}
