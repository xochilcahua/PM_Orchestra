// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <nlohmann/json.hpp>
#include <pmo/analyze/measure.h>
#include <pmo/math.h>
#include <pmo/testing/module_rig.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <memory>
#include <new>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "module_checks.h"
#include "wavetable/wavetable.h"

namespace {

bool g_alloc_active = false;
long long g_alloc_current = 0;
long long g_alloc_peak = 0;

constexpr std::size_t kAllocHeader = 24;

std::size_t align_up(std::size_t v, std::size_t a) {
  return ((v + a - 1) / a) * a;
}

void* tracked_allocate(std::size_t n, std::size_t align) {
  const std::size_t a = align > 16 ? align : 16;
  const std::size_t extra = a + kAllocHeader;
  void* raw = std::malloc(n + extra);
  if (!raw) return nullptr;
  auto base = reinterpret_cast<std::uintptr_t>(raw);
  auto p = reinterpret_cast<void*>(align_up(base + kAllocHeader, a));
  auto* header = reinterpret_cast<std::uintptr_t*>(reinterpret_cast<std::uintptr_t>(p) - kAllocHeader);
  header[0] = base;
  header[1] = n;
  header[2] = g_alloc_active ? 1 : 0;
  if (g_alloc_active) {
    g_alloc_current += static_cast<long long>(n);
    if (g_alloc_current > g_alloc_peak) g_alloc_peak = g_alloc_current;
  }
  return p;
}

void tracked_release(void* p) noexcept {
  if (!p) return;
  auto* header = reinterpret_cast<std::uintptr_t*>(reinterpret_cast<std::uintptr_t>(p) - kAllocHeader);
  const std::uintptr_t base = header[0];
  const std::size_t n = header[1];
  const bool tracked = header[2] != 0;
  if (tracked) g_alloc_current -= static_cast<long long>(n);
  std::free(reinterpret_cast<void*>(base));
}

struct AllocScope {
  AllocScope() {
    g_alloc_current = 0;
    g_alloc_peak = 0;
    g_alloc_active = true;
  }
  ~AllocScope() { g_alloc_active = false; }
  long long peak() const { return g_alloc_peak; }
  long long current() const { return g_alloc_current; }
};

}

void* operator new(std::size_t n) {
  void* p = tracked_allocate(n ? n : 1, __STDCPP_DEFAULT_NEW_ALIGNMENT__);
  if (!p) throw std::bad_alloc();
  return p;
}
void* operator new[](std::size_t n) { return ::operator new(n); }
void* operator new(std::size_t n, std::align_val_t a) {
  void* p = tracked_allocate(n ? n : 1, std::size_t(a));
  if (!p) throw std::bad_alloc();
  return p;
}
void* operator new[](std::size_t n, std::align_val_t a) { return ::operator new(n, a); }
void* operator new(std::size_t n, const std::nothrow_t&) noexcept {
  return tracked_allocate(n ? n : 1, __STDCPP_DEFAULT_NEW_ALIGNMENT__);
}
void* operator new[](std::size_t n, const std::nothrow_t&) noexcept {
  return tracked_allocate(n ? n : 1, __STDCPP_DEFAULT_NEW_ALIGNMENT__);
}
void* operator new(std::size_t n, std::align_val_t a, const std::nothrow_t&) noexcept {
  return tracked_allocate(n ? n : 1, std::size_t(a));
}
void* operator new[](std::size_t n, std::align_val_t a, const std::nothrow_t&) noexcept {
  return tracked_allocate(n ? n : 1, std::size_t(a));
}
void operator delete(void* p) noexcept { tracked_release(p); }
void operator delete[](void* p) noexcept { tracked_release(p); }
void operator delete(void* p, std::size_t) noexcept { tracked_release(p); }
void operator delete[](void* p, std::size_t) noexcept { tracked_release(p); }
void operator delete(void* p, std::align_val_t) noexcept { tracked_release(p); }
void operator delete[](void* p, std::align_val_t) noexcept { tracked_release(p); }
void operator delete(void* p, std::size_t, std::align_val_t) noexcept { tracked_release(p); }
void operator delete[](void* p, std::size_t, std::align_val_t) noexcept { tracked_release(p); }

using namespace pmot::module_checks;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;
using pmo::wavetable::Wavetable;
using pmo::wavetable::WavetableScalar;

namespace {

constexpr float kSr = 48000.0f;
constexpr int kBlock = 16;
constexpr double kPi = 3.141592653589793;

std::vector<float> harmonic_frame(int size, const std::vector<std::pair<int, double>>& parts) {
  std::vector<float> f(size_t(size), 0.0f);
  for (int i = 0; i < size; ++i) {
    const double p = double(i) / double(size);
    double v = 0.0;
    for (const auto& [k, a] : parts) v += a * std::sin(2.0 * kPi * double(k) * p);
    f[size_t(i)] = float(v);
  }
  return f;
}

std::vector<float> sine_frame(int size = 2048) {
  return harmonic_frame(size, {{1, 1.0}});
}

std::vector<float> saw_frame(int size = 2048, int harmonics = 1024) {
  std::vector<std::pair<int, double>> parts;
  const int h = std::min(harmonics, size / 2);
  for (int k = 1; k <= h; ++k) parts.push_back({k, -(2.0 / kPi) / double(k)});
  return harmonic_frame(size, parts);
}

std::vector<float> square_frame(int size = 2048) {
  std::vector<std::pair<int, double>> parts;
  for (int k = 1; k <= 511; k += 2) parts.push_back({k, (4.0 / kPi) / double(k)});
  return harmonic_frame(size, parts);
}

std::string num_text(double v) {
  std::ostringstream s;
  s.precision(9);
  s << v;
  return s.str();
}

std::string frames_json(const std::vector<std::vector<float>>& frames) {
  std::string out = "{\"frames\":[";
  for (size_t fi = 0; fi < frames.size(); ++fi) {
    if (fi) out += ",";
    out += "[";
    for (size_t i = 0; i < frames[fi].size(); ++i) {
      if (i) out += ",";
      out += num_text(double(frames[fi][i]));
    }
    out += "]";
  }
  out += "]}";
  return out;
}

struct WtRun {
  int lanes = 1;
  int frames = 48000;
  int block = kBlock;
  float sample_rate = kSr;
  float frame = 0.0f;
  float warp_model = 0.0f;
  float warp_amount = 0.0f;
  float quality = 0.0f;
  float coarse = 69.0f;
  float fine = 0.0f;
  float unison = 1.0f;
  float detune = 0.0f;
  uint64_t seed = 7;
  std::optional<LaneSignals> pitch;
  std::optional<LaneSignals> fm;
  std::optional<LaneSignals> pm;
  std::optional<LaneSignals> phase_in;
  std::optional<LaneSignals> reset_in;
  std::optional<LaneSignals> frame_sig;
  std::optional<LaneSignals> warp_amount_sig;
  std::optional<LaneSignals> detune_sig;
  std::optional<LaneSignals> unison_sig;
  std::optional<std::string> data_json;
};

RigResult run_wt(const WtRun& c) {
  ModuleRig rig = ModuleRig::of<Wavetable>(
      RigConfig{.lanes = c.lanes, .block = c.block, .sample_rate = c.sample_rate, .seed = c.seed});
  if (c.data_json) rig.set_data(*c.data_json);
  auto setp = [&](int p, float v, const std::optional<LaneSignals>& sig) {
    if (sig)
      rig.set_param(p, *sig);
    else
      rig.set_param(p, const_lanes(c.lanes, c.frames, v));
  };
  setp(Wavetable::kFrame, c.frame, c.frame_sig);
  setp(Wavetable::kWarpModel, c.warp_model, std::nullopt);
  setp(Wavetable::kWarpAmount, c.warp_amount, c.warp_amount_sig);
  setp(Wavetable::kQuality, c.quality, std::nullopt);
  setp(Wavetable::kCoarse, c.coarse, std::nullopt);
  setp(Wavetable::kFine, c.fine, std::nullopt);
  setp(Wavetable::kUnison, c.unison, c.unison_sig);
  setp(Wavetable::kDetune, c.detune, c.detune_sig);
  if (c.pitch) rig.set_inlet(Wavetable::kPitch, *c.pitch);
  if (c.fm) rig.set_inlet(Wavetable::kFm, *c.fm);
  if (c.pm) rig.set_inlet(Wavetable::kPm, *c.pm);
  if (c.phase_in) rig.set_inlet(Wavetable::kPhaseIn, *c.phase_in);
  if (c.reset_in) rig.set_inlet(Wavetable::kReset, *c.reset_in);
  return rig.run(c.frames);
}

double note_of_hz(double hz) { return 69.0 + 12.0 * std::log2(hz / 440.0); }

LaneSignals sine_sig(int lanes, int frames, double freq, double amp, double sr = 48000.0) {
  LaneSignals s(lanes, std::vector<float>(size_t(frames)));
  for (int l = 0; l < lanes; ++l)
    for (int i = 0; i < frames; ++i)
      s[size_t(l)][size_t(i)] =
          float(amp * std::sin(2.0 * kPi * freq * double(i) / sr + 0.31 * l));
  return s;
}

double measured_hz_from_phase(const std::vector<float>& phase) {
  double total = 0.0;
  for (size_t i = 1; i < phase.size(); ++i) {
    double d = double(phase[i]) - double(phase[i - 1]);
    if (d < -0.5) d += 1.0;
    if (d > 0.5) d -= 1.0;
    total += d;
  }
  return total * 48000.0 / double(phase.size() - 1);
}

void put_u16(std::vector<uint8_t>& b, uint16_t v) {
  b.push_back(uint8_t(v & 0xFF));
  b.push_back(uint8_t((v >> 8) & 0xFF));
}
void put_u32(std::vector<uint8_t>& b, uint32_t v) {
  for (int i = 0; i < 4; ++i) b.push_back(uint8_t((v >> (8 * i)) & 0xFF));
}
void put_f32(std::vector<uint8_t>& b, float v) {
  uint32_t u;
  std::memcpy(&u, &v, 4);
  put_u32(b, u);
}
void put_tag(std::vector<uint8_t>& b, const char* t) {
  for (int i = 0; i < 4; ++i) b.push_back(uint8_t(t[i]));
}
void set_u32(std::vector<uint8_t>& b, size_t at, uint32_t v) {
  for (int i = 0; i < 4; ++i) b[at + size_t(i)] = uint8_t((v >> (8 * i)) & 0xFF);
}

double fixture_value(int wave, int i, int size) {
  const double p = double(i) / double(size);
  const double a = 0.35 + 0.05 * double(wave % 7);
  const double ph = 0.11 * double(wave % 5);
  return 0.5 * (std::sin(2.0 * kPi * p) + a * std::sin(4.0 * kPi * p + ph) +
                0.17 * std::sin(12.0 * kPi * p + 0.3 * ph));
}

std::vector<uint8_t> make_wt(int wave_size, int waves, bool int16, bool full16 = true,
                             bool bad_magic = false, bool truncate = false) {
  std::vector<uint8_t> b;
  put_tag(b, bad_magic ? "vaxx" : "vawt");
  put_u32(b, uint32_t(wave_size));
  put_u16(b, uint16_t(waves));
  uint16_t flags = 0;
  if (int16) flags |= 4;
  if (int16 && full16) flags |= 8;
  put_u16(b, flags);
  for (int w = 0; w < waves; ++w)
    for (int i = 0; i < wave_size; ++i) {
      const double v = fixture_value(w, i, wave_size);
      if (int16) {
        long q = std::lround(v * 32767.0);
        q = std::max(-32768L, std::min(32767L, q));
        put_u16(b, uint16_t(int16_t(q)));
      } else {
        put_f32(b, float(v));
      }
    }
  if (truncate && b.size() > 16) b.resize(b.size() / 2);
  return b;
}

void wav_chunk(std::vector<uint8_t>& chunks, const char* tag, const std::vector<uint8_t>& payload) {
  put_tag(chunks, tag);
  put_u32(chunks, uint32_t(payload.size()));
  chunks.insert(chunks.end(), payload.begin(), payload.end());
  if (payload.size() % 2) chunks.push_back(0);
}

std::vector<uint8_t> wrap_riff(const std::vector<uint8_t>& chunks) {
  std::vector<uint8_t> b;
  put_tag(b, "RIFF");
  put_u32(b, uint32_t(4 + chunks.size()));
  put_tag(b, "WAVE");
  b.insert(b.end(), chunks.begin(), chunks.end());
  return b;
}

std::vector<uint8_t> make_wav(int format, int channels, int bits, const std::vector<double>& samples,
                              bool clm_present = false, uint32_t clm_frame_length = 1024,
                              bool truncate_data = false) {
  std::vector<uint8_t> fmt;
  const int block_align = channels * bits / 8;
  put_u16(fmt, uint16_t(format));
  put_u16(fmt, uint16_t(channels));
  put_u32(fmt, 48000);
  put_u32(fmt, uint32_t(48000 * block_align));
  put_u16(fmt, uint16_t(block_align));
  put_u16(fmt, uint16_t(bits));
  std::vector<uint8_t> data;
  for (double v : samples) {
    for (int ch = 0; ch < channels; ++ch) {
      if (bits == 16) {
        long q = std::lround(v * 32767.0);
        put_u16(data, uint16_t(int16_t(std::max(-32768L, std::min(32767L, q)))));
      } else if (bits == 24) {
        long q = std::lround(v * 8388607.0);
        q = std::max(-8388608L, std::min(8388607L, q));
        const uint32_t u = uint32_t(int32_t(q));
        data.push_back(uint8_t(u & 0xFF));
        data.push_back(uint8_t((u >> 8) & 0xFF));
        data.push_back(uint8_t((u >> 16) & 0xFF));
      } else {
        put_f32(data, float(v));
      }
    }
  }
  std::vector<uint8_t> chunks;
  wav_chunk(chunks, "fmt ", fmt);
  if (clm_present) {
    std::vector<uint8_t> clm;
    put_u32(clm, clm_frame_length);
    put_u32(clm, 0);
    wav_chunk(chunks, "clm ", clm);
  }
  const size_t data_at = chunks.size();
  wav_chunk(chunks, "data", data);
  if (truncate_data) {
    const size_t payload_at = data_at + 8;
    chunks.resize(payload_at + data.size() / 2);
  }
  return wrap_riff(chunks);
}

std::string thrown_message(const std::vector<uint8_t>& bytes, int which, int arg = 2048) {
  try {
    if (which == 0)
      (void)pmo::wavetable::parse_wt(bytes);
    else
      (void)pmo::wavetable::parse_wav(bytes, arg);
  } catch (const std::exception& e) {
    return e.what();
  }
  return "";
}

double dft_amplitude(const std::vector<float>& x, int start, int len, double hz) {
  double re = 0.0;
  double im = 0.0;
  for (int j = 0; j < len; ++j) {
    const double phase = 2.0 * kPi * hz * double(j) / 48000.0;
    re += double(x[size_t(start + j)]) * std::cos(phase);
    im -= double(x[size_t(start + j)]) * std::sin(phase);
  }
  return 2.0 * std::hypot(re, im) / double(len);
}

std::string hex_encode(const std::vector<uint8_t>& bytes) {
  static const char* digits = "0123456789abcdef";
  std::string out;
  out.reserve(bytes.size() * 2);
  for (uint8_t b : bytes) {
    out.push_back(digits[b >> 4]);
    out.push_back(digits[b & 15]);
  }
  return out;
}

uint64_t hash_result(const RigResult& r) {
  uint64_t h = 1469598103934665603ull;
  auto mix = [&](uint32_t u) {
    h ^= uint64_t(u);
    h *= 1099511628211ull;
  };
  for (const LaneSignals& outlet : r.outlets)
    for (const std::vector<float>& lane : outlet)
      for (float x : lane) mix(pmot::bits(x));
  return h;
}

}

TEST_CASE("wavetable: ports and Parameters match the ticket") {
  REQUIRE(Wavetable::info.inlets.size() == 5);
  CHECK(std::string(Wavetable::info.inlets[size_t(Wavetable::kPitch)].id) == "pitch");
  CHECK(std::string(Wavetable::info.inlets[size_t(Wavetable::kFm)].id) == "fm");
  CHECK(std::string(Wavetable::info.inlets[size_t(Wavetable::kPm)].id) == "pm");
  CHECK(std::string(Wavetable::info.inlets[size_t(Wavetable::kPhaseIn)].id) == "phase");
  CHECK(std::string(Wavetable::info.inlets[size_t(Wavetable::kReset)].id) == "reset");
  REQUIRE(Wavetable::info.outlets.size() == 2);
  CHECK(std::string(Wavetable::info.outlets[size_t(Wavetable::kOut)].id) == "out");
  CHECK(std::string(Wavetable::info.outlets[size_t(Wavetable::kPhase)].id) == "phase");
  const auto& p = Wavetable::info.params;
  REQUIRE(p.size() == 8);
  for (const auto& pi : p) CHECK(std::string(pi.id) != "frame_length");
  CHECK(p[size_t(Wavetable::kFrame)].min == 0.0f);
  CHECK(p[size_t(Wavetable::kFrame)].max == 511.0f);
  CHECK(p[size_t(Wavetable::kFrame)].def == 0.0f);
  const auto& wm = p[size_t(Wavetable::kWarpModel)];
  CHECK(wm.unit == pmo::Unit::Choice);
  CHECK(wm.min == 0.0f);
  CHECK(wm.max == 5.0f);
  CHECK(wm.def == 0.0f);
  REQUIRE(wm.options.size() == 6);
  CHECK(std::string(wm.options[0]) == "None");
  CHECK(std::string(wm.options[1]) == "Bend");
  CHECK(std::string(wm.options[2]) == "Squeeze");
  CHECK(std::string(wm.options[3]) == "Quantize");
  CHECK(std::string(wm.options[4]) == "Sync");
  CHECK(std::string(wm.options[5]) == "Pulse Width");
  CHECK(p[size_t(Wavetable::kWarpAmount)].min == 0.0f);
  CHECK(p[size_t(Wavetable::kWarpAmount)].max == 1.0f);
  CHECK(p[size_t(Wavetable::kWarpAmount)].def == 0.0f);
  const auto& q = p[size_t(Wavetable::kQuality)];
  CHECK(q.unit == pmo::Unit::Choice);
  CHECK(q.min == 0.0f);
  CHECK(q.max == 1.0f);
  CHECK(q.def == 0.0f);
  REQUIRE(q.options.size() == 2);
  CHECK(std::string(q.options[0]) == "Clean");
  CHECK(std::string(q.options[1]) == "Raw");
  CHECK(p[size_t(Wavetable::kCoarse)].unit == pmo::Unit::Semitones);
  CHECK(p[size_t(Wavetable::kCoarse)].min == -48.0f);
  CHECK(p[size_t(Wavetable::kCoarse)].max == 127.0f);
  CHECK(p[size_t(Wavetable::kCoarse)].def == 0.0f);
  CHECK(p[size_t(Wavetable::kFine)].unit == pmo::Unit::Semitones);
  CHECK(p[size_t(Wavetable::kFine)].min == -1.0f);
  CHECK(p[size_t(Wavetable::kFine)].max == 1.0f);
  CHECK(p[size_t(Wavetable::kFine)].def == 0.0f);
  CHECK(p[size_t(Wavetable::kUnison)].min == 1.0f);
  CHECK(p[size_t(Wavetable::kUnison)].max == 7.0f);
  CHECK(p[size_t(Wavetable::kUnison)].def == 1.0f);
  CHECK(p[size_t(Wavetable::kDetune)].min == 0.0f);
  CHECK(p[size_t(Wavetable::kDetune)].max == 100.0f);
  CHECK(p[size_t(Wavetable::kDetune)].def == 0.0f);
}

TEST_CASE("wavetable: steady saw alias at 2, 5 and 10 kHz in Clean is at most -60 dB") {
  const std::string data = frames_json({saw_frame()});
  for (double hz : {2003.0, 5003.0, 10003.0}) {
    CAPTURE(hz);
    WtRun c;
    c.frames = 48000;
    c.coarse = float(note_of_hz(hz));
    c.data_json = data;
    const RigResult r = run_wt(c);
    const double alias = pmo::analyze::alias_level_db(
        r.outlets[size_t(Wavetable::kOut)][0], 48000.0, hz);
    CAPTURE(alias);
    CHECK(alias <= -60.0);
  }
}

TEST_CASE("wavetable: Hermite read matches Catmull-Rom cubic interpolation") {
  constexpr int kSize = 16;
  float table[kSize];
  for (int i = 0; i < kSize; ++i)
    table[i] = float(std::sin(2.0 * kPi * double(i) / double(kSize)));
  for (int node = 0; node < kSize; ++node) {
    for (double frac : {0.2, 0.5, 0.8}) {
      const double x = double(node) + frac;
      const float phase = float(x / double(kSize));
      const int i = int(std::floor(phase * double(kSize)));
      const double f = double(phase) * double(kSize) - double(i);
      const int mask = kSize - 1;
      const double xm1 = table[(i - 1) & mask];
      const double x0 = table[i & mask];
      const double x1 = table[(i + 1) & mask];
      const double x2 = table[(i + 2) & mask];
      const double c = (x1 - xm1) * 0.5;
      const double v = x0 - x1;
      const double w = c + v;
      const double a_ = w + v + (x2 - x0) * 0.5;
      const double b_ = w + a_;
      const double want = (((a_ * f) - b_) * f + c) * f + x0;
      const double got = double(pmo::wavetable::hermite_read(table, kSize, phase));
      CAPTURE(node);
      CAPTURE(frac);
      CHECK(std::fabs(got - want) <= 1e-5);
    }
  }
}

TEST_CASE("wavetable: pure sine at 1 kHz in Clean has every spurious peak at most -80 dB") {
  WtRun c;
  c.frames = 48000;
  c.coarse = float(note_of_hz(1000.0));
  c.data_json = frames_json({sine_frame()});
  const RigResult r = run_wt(c);
  pmo::analyze::PeakOptions opt;
  opt.min_level_db = -120.0;
  opt.max_peaks = 64;
  const auto peaks = pmo::analyze::find_peaks(
      r.outlets[size_t(Wavetable::kOut)][0], 48000.0, opt);
  REQUIRE(!peaks.empty());
  bool saw_fundamental = false;
  for (const auto& pk : peaks) {
    if (std::fabs(pk.freq_hz - 1000.0) < 5.0) {
      saw_fundamental = true;
      continue;
    }
    CAPTURE(pk.freq_hz);
    CAPTURE(pk.level_db);
    CHECK(pk.level_db <= -80.0);
  }
  CHECK(saw_fundamental);
}

TEST_CASE("wavetable: Clean alias under FM, PM and Phase is at least 20 dB below Raw") {
  const std::string data = frames_json({saw_frame()});
  for (double hz : {1997.0, 5003.0}) {
    for (int how = 0; how < 3; ++how) {
      CAPTURE(hz);
      CAPTURE(how);
      WtRun base;
      base.frames = 48000;
      base.coarse = float(note_of_hz(hz));
      base.data_json = data;
      WtRun clean = base;
      WtRun raw = base;
      raw.quality = 1.0f;
      const double amp_cycles = 0.5 / (2.0 * kPi);
      if (how == 0) {
        clean.fm = sine_sig(1, base.frames, hz, 0.5);
        raw.fm = clean.fm;
      } else if (how == 1) {
        clean.pm = sine_sig(1, base.frames, hz, amp_cycles);
        raw.pm = clean.pm;
      } else {
        LaneSignals ph(1, std::vector<float>(size_t(base.frames)));
        for (int i = 0; i < base.frames; ++i) {
          const double d = double(i) / 48000.0;
          double v = hz * d - amp_cycles * std::cos(2.0 * kPi * hz * d);
          v = v - std::floor(v);
          ph[0][size_t(i)] = float(v);
        }
        clean.phase_in = ph;
        raw.phase_in = ph;
      }
      const double a_clean = pmo::analyze::alias_level_db(
          run_wt(clean).outlets[size_t(Wavetable::kOut)][0], 48000.0, hz);
      const double a_raw = pmo::analyze::alias_level_db(
          run_wt(raw).outlets[size_t(Wavetable::kOut)][0], 48000.0, hz);
      CAPTURE(a_clean);
      CAPTURE(a_raw);
      CHECK(std::isfinite(a_clean));
      CHECK(std::isfinite(a_raw));
      CHECK(a_clean <= a_raw - 20.0);
      if (hz < 3000.0) CHECK(a_clean <= -40.0);
    }
  }
}

TEST_CASE("wavetable: Mip Level follows the phase slope per sample and crossfades the two nearest") {
  const float inc_a = std::ldexp(1.0f, -8);
  const float inc_b = std::ldexp(1.0f, -5);
  for (int n = 0; n < 16; ++n) {
    const float inc = (n % 2 == 0) ? inc_a : inc_b;
    const auto sel = pmo::wavetable::mip_selection(inc);
    CAPTURE(n);
    CAPTURE(sel.lo);
    CAPTURE(sel.hi);
    CAPTURE(sel.mix_hi);
    if (n % 2 == 0) {
      CHECK(sel.lo == 4);
      CHECK(sel.hi == 4);
      CHECK(sel.mix_hi == 0.0f);
    } else {
      CHECK(sel.lo == 7);
      CHECK(sel.hi == 7);
      CHECK(sel.mix_hi == 0.0f);
    }
  }
  const auto mid = pmo::wavetable::mip_selection(std::ldexp(1.0f, -5) * std::exp2(-0.25f));
  CHECK(mid.lo == 6);
  CHECK(mid.hi == 7);
  CHECK(std::fabs(double(mid.mix_hi) - 0.5) <= 0.002);
  const auto quarter = pmo::wavetable::mip_selection(std::exp2(5.52f - 11.0f));
  CHECK(quarter.lo == 6);
  CHECK(quarter.hi == 7);
  CHECK(std::fabs(double(quarter.mix_hi) - 0.04) <= 0.005);
  const auto low = pmo::wavetable::mip_selection(std::ldexp(1.0f, -12));
  CHECK(low.lo == 0);
  CHECK(low.hi == 0);
  CHECK(low.mix_hi == 0.0f);
  const auto high = pmo::wavetable::mip_selection(0.4f);
  CHECK(high.lo == 10);
  CHECK(high.hi == 10);
  const auto edge = pmo::wavetable::mip_selection(std::ldexp(1.0f, -3));
  CHECK(edge.lo == 9);
  CHECK(edge.hi == 9);
  CHECK(edge.mix_hi == 0.0f);
  const auto top = pmo::wavetable::mip_selection(0.5f);
  CHECK(top.lo == 10);
  CHECK(top.hi == 10);
  CHECK(top.mix_hi == 0.0f);
}

TEST_CASE("wavetable: running Module holds the slope peak briefly and recovers brightness within 5 ms") {
  const int frames = 24000;
  const int step = 12000;
  const std::string data = frames_json({harmonic_frame(2048, {{48, 1.0}})});
  LaneSignals pitch(1, std::vector<float>(size_t(frames)));
  for (int i = 0; i < frames; ++i)
    pitch[0][size_t(i)] =
        float(note_of_hz(i < step ? 12000.0 : 200.0));
  WtRun c;
  c.frames = frames;
  c.coarse = 0.0f;
  c.data_json = data;
  c.pitch = pitch;
  const RigResult r = run_wt(c);
  LaneSignals low_pitch(1, std::vector<float>(size_t(frames), float(note_of_hz(200.0))));
  WtRun ref = c;
  ref.pitch = low_pitch;
  const RigResult rr = run_wt(ref);
  const double h48 = 9600.0;
  const double steady = dft_amplitude(rr.outlets[size_t(Wavetable::kOut)][0], 13000, 2400, h48);
  const double early = dft_amplitude(r.outlets[size_t(Wavetable::kOut)][0], step, 72, h48);
  const double recovered =
      dft_amplitude(r.outlets[size_t(Wavetable::kOut)][0], step + 240, 2400, h48);
  int onset = step;
  while (onset < frames &&
         std::fabs(double(r.outlets[size_t(Wavetable::kOut)][0][size_t(onset)])) <= 1e-3)
    ++onset;
  CAPTURE(steady);
  CAPTURE(early);
  CAPTURE(onset);
  CAPTURE(recovered);
  CHECK(steady >= 0.45);
  CHECK(early <= 0.1 * steady);
  CHECK(onset >= step + 130);
  CHECK(onset <= step + 240);
  CHECK(recovered >= 0.9 * steady);
}

TEST_CASE("wavetable: running Module crossfades the two nearest Mip Levels") {
  const float target_inc = std::ldexp(1.0f, -5) * 0.8409f;
  const double hz = double(target_inc) * 48000.0;
  const auto expected_sel = pmo::wavetable::mip_selection(target_inc);
  REQUIRE(expected_sel.lo == 6);
  REQUIRE(expected_sel.hi == 7);
  REQUIRE(expected_sel.mix_hi > 0.2f);
  REQUIRE(expected_sel.mix_hi < 0.8f);
  const int frames = 48000;
  WtRun c;
  c.frames = frames;
  c.coarse = float(note_of_hz(hz));
  c.data_json = frames_json({harmonic_frame(2048, {{1, 1.0}, {12, 1.0}})});
  const RigResult r = run_wt(c);
  const double amp = dft_amplitude(r.outlets[size_t(Wavetable::kOut)][0], 24000, 24000,
                                    12.0 * hz);
  const double expected = 1.0 - double(expected_sel.mix_hi);
  CAPTURE(amp);
  CAPTURE(expected);
  CHECK(std::fabs(amp - expected) <= 0.1);
}

TEST_CASE("wavetable: Fine shifts pitch by semitones and ranges are honoured") {
  const std::string data = frames_json({sine_frame()});
  for (float fine : {-1.0f, 1.0f}) {
    CAPTURE(fine);
    WtRun c;
    c.frames = 48000;
    c.coarse = float(note_of_hz(440.0));
    c.fine = fine;
    c.data_json = data;
    const RigResult r = run_wt(c);
    const double got = measured_hz_from_phase(r.outlets[size_t(Wavetable::kPhase)][0]);
    const double want = pmo::math::note_to_freq(float(note_of_hz(440.0) + fine));
    const double cents = 1200.0 * std::log2(got / want);
    CAPTURE(got);
    CAPTURE(want);
    CHECK(std::fabs(cents) <= 0.5);
  }
}

TEST_CASE("wavetable: pitch within 0.5 cent from 20 Hz to 5 kHz") {
  const std::string data = frames_json({sine_frame()});
  for (double hz : {20.0, 55.0, 110.0, 440.0, 1000.0, 5000.0}) {
    CAPTURE(hz);
    WtRun c;
    c.frames = 96000;
    c.coarse = float(note_of_hz(hz));
    c.data_json = data;
    const RigResult r = run_wt(c);
    const double got = measured_hz_from_phase(r.outlets[size_t(Wavetable::kPhase)][0]);
    const double cents = 1200.0 * std::log2(got / hz);
    CAPTURE(got);
    CAPTURE(cents);
    CHECK(std::fabs(cents) <= 0.5);
  }
}

TEST_CASE("wavetable: negative FM runs the phase backwards with the same level") {
  const std::string data = frames_json({saw_frame()});
  WtRun pos;
  pos.frames = 4800;
  pos.coarse = float(note_of_hz(1000.0));
  pos.data_json = data;
  pos.fm = const_lanes(1, pos.frames, 0.0f);
  WtRun neg = pos;
  neg.fm = const_lanes(1, neg.frames, -2.0f);
  const RigResult rp = run_wt(pos);
  const RigResult rn = run_wt(neg);
  require_clean(rn.outlets[size_t(Wavetable::kOut)][0]);
  const double p_rms = pmo::analyze::measure_levels(rp.outlets[size_t(Wavetable::kOut)][0]).rms;
  const double n_rms = pmo::analyze::measure_levels(rn.outlets[size_t(Wavetable::kOut)][0]).rms;
  const double db = 20.0 * std::log10(n_rms / p_rms);
  CAPTURE(p_rms);
  CAPTURE(n_rms);
  CAPTURE(db);
  CHECK(std::fabs(db) <= 0.01);
  const std::vector<float>& ph = rn.outlets[size_t(Wavetable::kPhase)][0];
  double total = 0.0;
  for (size_t i = 1; i < ph.size(); ++i) {
    double d = double(ph[i]) - double(ph[i - 1]);
    if (d > 0.5) d -= 1.0;
    if (d < -0.5) d += 1.0;
    total += d;
  }
  const double backward_hz = total * 48000.0 / double(ph.size() - 1);
  CAPTURE(backward_hz);
  CHECK(std::fabs(backward_hz + 1000.0) <= 2.0);
}

TEST_CASE("wavetable: Frame at 0.5 equals the average of the two Frames within 1e-6") {
  const std::vector<std::vector<float>> frames{sine_frame(), square_frame()};
  const std::string data = frames_json(frames);
  WtRun c;
  c.frames = 4800;
  c.coarse = float(note_of_hz(440.0));
  c.data_json = data;
  WtRun a = c;
  a.frame = 0.0f;
  WtRun b = c;
  b.frame = 1.0f;
  WtRun m = c;
  m.frame = 0.5f;
  const RigResult ra = run_wt(a);
  const RigResult rb = run_wt(b);
  const RigResult rm = run_wt(m);
  double frame_diff = 0.0;
  for (int i = 0; i < c.frames; ++i) {
    const double want = 0.5 * (double(ra.outlets[size_t(Wavetable::kOut)][0][size_t(i)]) +
                               double(rb.outlets[size_t(Wavetable::kOut)][0][size_t(i)]));
    const double got = double(rm.outlets[size_t(Wavetable::kOut)][0][size_t(i)]);
    CAPTURE(i);
    CHECK(std::fabs(got - want) <= 1e-6);
    frame_diff = std::max(frame_diff, std::fabs(
        double(ra.outlets[size_t(Wavetable::kOut)][0][size_t(i)]) -
        double(rb.outlets[size_t(Wavetable::kOut)][0][size_t(i)])));
  }
  CHECK(frame_diff > 0.5);
  WtRun above = b;
  above.frame = 10.0f;
  const RigResult rabove = run_wt(above);
  require_bit_exact(rabove.outlets[size_t(Wavetable::kOut)], rb.outlets[size_t(Wavetable::kOut)]);
  WtRun zero = a;
  zero.frame = 0.0f;
  const RigResult rzero = run_wt(zero);
  require_bit_exact(rzero.outlets[size_t(Wavetable::kOut)], ra.outlets[size_t(Wavetable::kOut)]);
}

TEST_CASE("wavetable: every Warp Model at Amount 0 is bit-identical to None") {
  const std::string data = frames_json({saw_frame()});
  WtRun base;
  base.frames = 4800;
  base.coarse = float(note_of_hz(440.0));
  base.data_json = data;
  base.warp_model = 0.0f;
  base.warp_amount = 1.0f;
  const RigResult none = run_wt(base);
  for (int model = 1; model < 6; ++model) {
    CAPTURE(model);
    WtRun c = base;
    c.warp_model = float(model);
    c.warp_amount = 0.0f;
    const RigResult r = run_wt(c);
    require_bit_exact(r.outlets[size_t(Wavetable::kOut)], none.outlets[size_t(Wavetable::kOut)]);
    require_bit_exact(r.outlets[size_t(Wavetable::kPhase)], none.outlets[size_t(Wavetable::kPhase)]);
  }
}

TEST_CASE("wavetable: Warp phase curves match the documented formulas") {
  const double points[] = {0.01, 0.1, 0.2, 0.25, 0.4, 0.5, 0.75, 0.9, 0.99};
  for (double pd : points) {
    const float p = float(pd);
    CAPTURE(pd);
    for (int model = 1; model < 6; ++model) {
      const float none = pmo::wavetable::warp_phase(model, 0.0f, p);
      CHECK(pmot::same(none, p));
    }
    const float bend = p * p * p - 3.0f * p * p + 3.0f * p;
    CHECK(std::fabs(double(pmo::wavetable::warp_phase(1, 1.0f, p) - bend)) <= 1e-5);
    const float sq = float(pd - 0.5 * std::sin(2.0 * kPi * pd) / (2.0 * kPi));
    CHECK(std::fabs(double(pmo::wavetable::warp_phase(2, 1.0f, p) - sq)) <= 1e-5);
    const float sq_half = float(pd - 0.25 * std::sin(2.0 * kPi * pd) / (2.0 * kPi));
    CHECK(std::fabs(double(pmo::wavetable::warp_phase(2, 0.5f, p) - sq_half)) <= 1e-5);
    float q = (std::floor(pd * 8.0) + 0.5) * 0.125;
    if (q >= 1.0) q = 0.9375;
    const float quant = float(q);
    CHECK(std::fabs(double(pmo::wavetable::warp_phase(3, 1.0f, p) - quant)) <= 1e-5);
    const float quant_half = float(pd + 0.5 * (q - pd));
    CHECK(std::fabs(double(pmo::wavetable::warp_phase(3, 0.5f, p) - quant_half)) <= 1e-5);
    const double x = pd * 3.0;
    const double sync = pd + ((x - std::floor(x)) / 3.0 - pd);
    CHECK(std::fabs(double(pmo::wavetable::warp_phase(4, 1.0f, p) - float(sync))) <= 1e-5);
    const double sync_half = pd + 0.5 * ((x - std::floor(x)) / 3.0 - pd);
    CHECK(std::fabs(double(pmo::wavetable::warp_phase(4, 0.5f, p) - float(sync_half))) <= 1e-5);
    CHECK(std::fabs(double(pmo::wavetable::warp_phase(5, 1.0f, p) - p * 0.5f)) <= 1e-6);
    CHECK(std::fabs(double(pmo::wavetable::warp_phase(5, 0.5f, p) - p * 0.75f)) <= 1e-6);
  }
  CHECK(std::fabs(double(pmo::wavetable::warp_phase(1, 2.0f, 0.5f) -
                        pmo::wavetable::warp_phase(1, 1.0f, 0.5f))) <= 1e-6);
}

TEST_CASE("wavetable: Clean warp smoothing matches its quintic Hermite transitions") {
  const float inc1 = 0.06f;
  const double w1 = double(std::min(inc1 * 0.5f, 0.03f));
  const double len1 = 2.0 * w1;
  const double q0 = 1.0 - w1;
  const double q1 = w1;
  auto bend = [](double p, double a) {
    return p + a * (p * p * p - 3.0 * p * p + 3.0 * p - p);
  };
  for (float amount : {0.5f, 1.0f}) {
    const double a = double(amount);
    const double y0 = bend(q0, a);
    const double y1 = 1.0 + bend(q1, a);
    const double v0 = 1.0 + 2.0 * a - 6.0 * a * q0 + 3.0 * a * q0 * q0;
    const double v1 = 1.0 + 2.0 * a - 6.0 * a * q1 + 3.0 * a * q1 * q1;
    const double a0 = -6.0 * a * (1.0 - q0);
    const double a1 = -6.0 * a * (1.0 - q1);
    for (double pd : {0.005, 0.012, 0.022, 0.978, 0.988, 0.995}) {
      const float p = float(pd);
      const double x = pd < w1 ? pd + 1.0 : pd;
      const double t = (x - (1.0 - w1)) / len1;
      const double t2 = t * t, t3 = t2 * t, t4 = t3 * t, t5 = t4 * t;
      const double h00 = 1.0 - 10.0 * t3 + 15.0 * t4 - 6.0 * t5;
      const double h10 = t - 6.0 * t3 + 8.0 * t4 - 3.0 * t5;
      const double h01 = 10.0 * t3 - 15.0 * t4 + 6.0 * t5;
      const double h11 = -4.0 * t3 + 7.0 * t4 - 3.0 * t5;
      const double h20 = 0.5 * t2 - 1.5 * t3 + 1.5 * t4 - 0.5 * t5;
      const double h21 = 0.5 * t3 - t4 + 0.5 * t5;
      double want = h00 * y0 + h01 * y1 + len1 * (h10 * v0 + h11 * v1) +
                    len1 * len1 * (h20 * a0 + h21 * a1);
      want -= std::floor(want);
      const double got = double(pmo::wavetable::warp_phase_clean(1, amount, p, inc1));
      CAPTURE(pd);
      CAPTURE(amount);
      CHECK(std::fabs(got - want) <= 1e-5);
    }
  }
  CHECK(std::fabs(double(pmo::wavetable::warp_phase_clean(1, 1.0f, 0.5f, inc1)) -
                  double(pmo::wavetable::warp_phase(1, 1.0f, 0.5f))) <= 1e-6);
  CHECK(std::fabs(double(pmo::wavetable::warp_phase_clean(1, 2.0f, 0.005f, inc1)) -
                  double(pmo::wavetable::warp_phase_clean(1, 1.0f, 0.005f, inc1))) <= 1e-6);

  const float inc3 = 0.015f;
  const double w3 = double(std::min(inc3 * 2.0f, 0.035f));
  const double wx3 = w3 * 8.0;
  for (double pd : {0.11, 0.125, 0.14, 0.25, 0.375, 0.9}) {
    const float p = float(pd);
    const double x = pd * 8.0;
    const double k = std::floor(x + 0.5);
    const double d = x - k;
    double q;
    if (d > -wx3 && d < wx3) {
      const double t = (d + wx3) / (2.0 * wx3);
      const double s = t * t * t * (t * (t * 6.0 - 15.0) + 10.0);
      q = (k - 0.5 + s) * 0.125;
    } else {
      q = (std::floor(x) + 0.5) * 0.125;
    }
    q -= std::floor(q);
    const double got = double(pmo::wavetable::warp_phase_clean(3, 1.0f, p, inc3));
    CAPTURE(pd);
    CHECK(std::fabs(got - q) <= 1e-4);
  }

  const float inc4 = 0.02f;
  const double w4 = double(std::min(inc4 * 0.5f, 0.02f));
  const double wx = w4 * 3.0;
  const double len4 = 2.0 * wx;
  const double s0 = (1.0 - wx) / 3.0;
  const double s1 = wx / 3.0;
  for (double pd : {0.01, 0.32, 0.333, 0.34, 0.66, 0.99}) {
    const float p = float(pd);
    const double x = pd * 3.0;
    const double k = std::floor(x + 0.5);
    const double d = x - k;
    double want;
    if (d > -wx && d < wx) {
      const double t = (d + wx) / len4;
      const double t2 = t * t, t3 = t2 * t, t4 = t3 * t, t5 = t4 * t;
      const double h00 = 1.0 - 10.0 * t3 + 15.0 * t4 - 6.0 * t5;
      const double h10 = t - 6.0 * t3 + 8.0 * t4 - 3.0 * t5;
      const double h01 = 10.0 * t3 - 15.0 * t4 + 6.0 * t5;
      const double h11 = -4.0 * t3 + 7.0 * t4 - 3.0 * t5;
      const double m = len4 / 3.0;
      want = h00 * s0 + h01 * s1 + (h10 + h11) * m;
    } else {
      want = (x - std::floor(x)) / 3.0;
    }
    want -= std::floor(want);
    const double got = double(pmo::wavetable::warp_phase_clean(4, 1.0f, p, inc4));
    CAPTURE(pd);
    CHECK(std::fabs(got - want) <= 1e-4);
  }
}

TEST_CASE("wavetable: Quantize step centres sit at every eighth and transitions are smooth") {
  for (float inc : {0.015f, 0.001f}) {
    const double w = double(std::min(inc * 2.0f, 0.035f));
    const double wx = w * 8.0;
    std::vector<double> points = {0.0};
    for (int n = 1; n < 8; ++n) {
      for (double off : {-1.5, -1.0, -0.5, 0.0, 0.5, 1.0, 1.5})
        points.push_back((double(n) + off * wx) / 8.0);
    }
    for (double t : {0.1, 0.5, 1.0, 1.25, 1.5}) points.push_back((8.0 - t * wx) / 8.0);
    for (float amount : {0.5f, 1.0f}) {
      const double a = double(amount);
      for (double pd : points) {
        const float p = float(pd);
        const double x = pd * 8.0;
        const double k = std::floor(x + 0.5);
        const double d = x - k;
        double q;
        if (d > -wx && d < wx) {
          const double t = (d + wx) / (2.0 * wx);
          const double s = t * t * t * (t * (t * 6.0 - 15.0) + 10.0);
          q = (k - 0.5 + s) * 0.125;
        } else {
          q = (std::floor(x) + 0.5) * 0.125;
        }
        double r = pd + a * (q - pd);
        r -= std::floor(r);
        const double got = double(pmo::wavetable::warp_phase_clean(3, amount, p, inc));
        CAPTURE(inc);
        CAPTURE(amount);
        CAPTURE(pd);
        CHECK(std::fabs(got - r) <= 1e-4);
      }
      for (int n = 0; n < 8; ++n) {
        const float p = float(n) / 8.0f;
        const float got = pmo::wavetable::warp_phase_clean(3, amount, p, inc);
        CAPTURE(inc);
        CAPTURE(amount);
        CAPTURE(n);
        CHECK(pmot::same(got, p));
      }
    }
  }
}

TEST_CASE("wavetable: SIMD Quantize warp matches the scalar formula at centres and outside transitions") {
  for (float inc : {0.015f, 0.001f, 0.1f}) {
    const double w = double(std::min(inc * 2.0f, 0.035f));
    const double wx = w * 8.0;
    std::vector<double> points = {0.0};
    for (int n = 1; n < 8; ++n) {
      for (double off : {-1.5, -1.0, -0.5, 0.0, 0.5, 1.0, 1.5})
        points.push_back((double(n) + off * wx) / 8.0);
    }
    for (double t : {0.1, 0.5, 1.0, 1.25, 1.5}) points.push_back((8.0 - t * wx) / 8.0);
    std::vector<float> ps;
    for (double pd : points) ps.push_back(float(pd));
    for (size_t base = 0; base < ps.size(); base += 4) {
      float p4[4];
      for (int l = 0; l < 4; ++l) p4[l] = ps[std::min(base + size_t(l), ps.size() - 1)];
      for (float amount : {0.5f, 1.0f}) {
        const pmo::f4 clean4 = pmo::wavetable::warp_phase_clean4(3, pmo::f4(amount), pmo::f4::load(p4),
                                                                 pmo::f4(inc));
        const pmo::f4 raw4 = pmo::wavetable::warp_phase4(3, pmo::f4(amount), pmo::f4::load(p4));
        alignas(16) float clean[4];
        alignas(16) float raw[4];
        clean4.store(clean);
        raw4.store(raw);
        for (int l = 0; l < 4; ++l) {
          CAPTURE(inc);
          CAPTURE(amount);
          CAPTURE(base);
          CAPTURE(l);
          CAPTURE(p4[l]);
          const double want_clean = double(pmo::wavetable::warp_phase_clean(3, amount, p4[l], inc));
          const double want_raw = double(pmo::wavetable::warp_phase(3, amount, p4[l]));
          CHECK(std::fabs(double(clean[l]) - want_clean) <= 1e-6);
          CHECK(std::fabs(double(raw[l]) - want_raw) <= 1e-6);
        }
      }
    }
  }
}

TEST_CASE("wavetable: Clean alias at Amount 1 and 1 kHz stays at most -40 dB for every Warp Model") {
  const std::string data = frames_json({saw_frame()});
  const double hz = 1003.0;
  for (int model = 1; model < 6; ++model) {
    CAPTURE(model);
    WtRun c;
    c.frames = 48000;
    c.coarse = float(note_of_hz(hz));
    c.data_json = data;
    c.warp_model = float(model);
    c.warp_amount = 1.0f;
    const RigResult r = run_wt(c);
    const double alias = pmo::analyze::alias_level_db(
        r.outlets[size_t(Wavetable::kOut)][0], 48000.0, hz);
    CAPTURE(alias);
    CHECK(alias <= -40.0);
  }
}

TEST_CASE("wavetable: Raw is bit-identical to a linear read of level 0") {
  const std::vector<float> frame = saw_frame();
  WtRun c;
  c.frames = 4800;
  c.coarse = float(note_of_hz(1000.0));
  c.data_json = frames_json({frame});
  c.quality = 1.0f;
  const RigResult r = run_wt(c);
  const float freq = pmo::math::note_to_freq(c.coarse);
  const float inc = freq / 48000.0f;
  double phase = 0.0;
  for (int i = 0; i < c.frames; ++i) {
    const float pf = float(phase);
    const float x = pf * 2048.0f;
    int idx = int(std::floor(x));
    const float frac = x - float(idx);
    idx &= 2047;
    const float a = frame[size_t(idx)];
    const float b = frame[size_t((idx + 1) & 2047)];
    const float want = a + (b - a) * frac;
    CAPTURE(i);
    CHECK(pmot::same(r.outlets[size_t(Wavetable::kOut)][0][size_t(i)], want));
    phase += double(inc);
    phase -= std::floor(phase);
  }
}

TEST_CASE("wavetable: Unison 7 at Detune 20 cents gives 7 evenly spaced peaks and matched RMS") {
  const std::string data = frames_json({sine_frame()});
  WtRun c;
  c.frames = 192000;
  c.coarse = float(note_of_hz(2000.0));
  c.data_json = data;
  c.unison = 7.0f;
  c.detune = 20.0f;
  const RigResult r = run_wt(c);
  constexpr int kNfft = 262144;
  std::vector<double> re(size_t(kNfft), 0.0);
  std::vector<double> im(size_t(kNfft), 0.0);
  const std::vector<float>& x = r.outlets[size_t(Wavetable::kOut)][0];
  for (size_t i = 0; i < x.size() && i < size_t(kNfft); ++i) {
    const double w = 0.5 - 0.5 * std::cos(2.0 * kPi * double(i) / double(kNfft - 1));
    re[i] = double(x[i]) * w;
  }
  for (int i = 1, j = 0; i < kNfft; ++i) {
    int bit = kNfft >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) {
      std::swap(re[size_t(i)], re[size_t(j)]);
      std::swap(im[size_t(i)], im[size_t(j)]);
    }
  }
  for (int len = 2; len <= kNfft; len <<= 1) {
    const double ang = -2.0 * kPi / double(len);
    const double wre = std::cos(ang), wim = std::sin(ang);
    for (int i = 0; i < kNfft; i += len) {
      double cre = 1.0, cim = 0.0;
      for (int j = 0; j < len / 2; ++j) {
        const double ure = re[size_t(i + j)], uim = im[size_t(i + j)];
        const double vre = re[size_t(i + j + len / 2)], vim = im[size_t(i + j + len / 2)];
        const double tre = vre * cre - vim * cim, tim = vre * cim + vim * cre;
        re[size_t(i + j)] = ure + tre;
        im[size_t(i + j)] = uim + tim;
        re[size_t(i + j + len / 2)] = ure - tre;
        im[size_t(i + j + len / 2)] = uim - tim;
        const double nre = cre * wre - cim * wim;
        cim = cre * wim + cim * wre;
        cre = nre;
      }
    }
  }
  auto mag_db = [&](int bin) {
    const double m = std::hypot(re[size_t(bin)], im[size_t(bin)]);
    return 20.0 * std::log10(std::max(m, 1e-300));
  };
  for (int voice = 0; voice < 7; ++voice) {
    const double want_cents = (double(voice) / 6.0 - 0.5) * 20.0;
    const double f0 = 2000.0 * std::pow(2.0, want_cents / 1200.0);
    const int center = int(std::lround(f0 * double(kNfft) / 48000.0));
    int best = center;
    for (int b = center - 8; b <= center + 8; ++b)
      if (mag_db(b) > mag_db(best)) best = b;
    const double y0 = mag_db(best - 1), y1 = mag_db(best), y2 = mag_db(best + 1);
    const double delta = 0.5 * (y0 - y2) / (y0 - 2.0 * y1 + y2);
    const double fgot = (double(best) + delta) * 48000.0 / double(kNfft);
    const double off = 1200.0 * std::log2(fgot / 2000.0);
    CAPTURE(voice);
    CAPTURE(off);
    CAPTURE(want_cents);
    CHECK(std::fabs(off - want_cents) <= 0.5);
    CHECK(mag_db(best) > mag_db(best - 12));
    CHECK(mag_db(best) > mag_db(best + 12));
  }
  WtRun one = c;
  one.unison = 1.0f;
  one.frames = 192000;
  const RigResult r1 = run_wt(one);
  const double rms7 = pmo::analyze::measure_levels(r.outlets[size_t(Wavetable::kOut)][0]).rms;
  const double rms1 = pmo::analyze::measure_levels(r1.outlets[size_t(Wavetable::kOut)][0]).rms;
  const double db = 20.0 * std::log10(rms7 / rms1);
  CAPTURE(db);
  CHECK(std::fabs(db) <= 1.0);
}

TEST_CASE("wavetable: Unison 7 starts copies 2 to 7 at random phases") {
  constexpr int kFrames = 96000;
  const std::string data = frames_json({saw_frame()});
  WtRun c;
  c.frames = kFrames;
  c.coarse = float(note_of_hz(440.0));
  c.data_json = data;
  c.unison = 7.0f;
  c.detune = 100.0f;
  c.seed = 7;
  const RigResult r = run_wt(c);
  const std::vector<float>& x = r.outlets[size_t(Wavetable::kOut)][0];
  const int first = int(0.01 * double(kSr));
  double p_first = 0.0;
  double p_long = 0.0;
  for (int i = 0; i < kFrames; ++i) {
    const double a = std::fabs(double(x[size_t(i)]));
    if (i < first) p_first = std::max(p_first, a);
    if (i >= kFrames / 2) p_long = std::max(p_long, a);
  }
  CAPTURE(p_first);
  CAPTURE(p_long);
  CHECK(p_first <= 1.3 * p_long);
  const RigResult r2 = run_wt(c);
  require_bit_exact(r.outlets[size_t(Wavetable::kOut)], r2.outlets[size_t(Wavetable::kOut)]);
  require_bit_exact(r.outlets[size_t(Wavetable::kPhase)], r2.outlets[size_t(Wavetable::kPhase)]);
}

TEST_CASE("wavetable: Unison scaling matches 1/sqrt(N) for 1 to 7 and moving Detune stays finite") {
  const std::string data = frames_json({sine_frame()});
  for (int n = 1; n <= 7; ++n) {
    CAPTURE(n);
    WtRun c;
    c.frames = 96000;
    c.coarse = float(note_of_hz(2000.0));
    c.data_json = data;
    c.unison = float(n);
    c.detune = 100.0f;
    const RigResult r = run_wt(c);
    require_clean(r.outlets[size_t(Wavetable::kOut)][0]);
    const double rms = pmo::analyze::measure_levels(r.outlets[size_t(Wavetable::kOut)][0]).rms;
    const double expected = 1.0 / std::sqrt(2.0);
    const double db = 20.0 * std::log10(rms / expected);
    CAPTURE(rms);
    CAPTURE(db);
    CHECK(std::fabs(db) <= 0.05);
  }
  WtRun moving;
  moving.frames = 4800;
  moving.coarse = float(note_of_hz(440.0));
  moving.data_json = data;
  moving.unison = 7.0f;
  moving.detune_sig = LaneSignals(1, std::vector<float>(size_t(moving.frames)));
  for (int i = 0; i < moving.frames; ++i)
    moving.detune_sig->at(0)[size_t(i)] =
        float(50.0 + 50.0 * std::sin(2.0 * kPi * 173.0 * double(i) / 48000.0));
  const RigResult r = run_wt(moving);
  CHECK(require_stable(r, 3.0) <= 3.0);
}

TEST_CASE("wavetable: moving Detune uses each sample value") {
  const std::string data = frames_json({sine_frame()});
  const int frames = 4800;
  WtRun varied;
  varied.frames = frames;
  varied.coarse = float(note_of_hz(440.0));
  varied.data_json = data;
  varied.unison = 7.0f;
  varied.detune = 0.0f;
  varied.detune_sig = LaneSignals(1, std::vector<float>(size_t(frames), 0.0f));
  for (int i = 0; i < frames; ++i)
    varied.detune_sig->at(0)[size_t(i)] = (i % kBlock == kBlock - 1) ? 50.0f : 0.0f;
  WtRun fixed = varied;
  fixed.detune_sig.reset();
  fixed.detune = 50.0f;
  const RigResult rv = run_wt(varied);
  const RigResult rf = run_wt(fixed);
  double diff = 0.0;
  for (int i = 0; i < frames; ++i)
    diff = std::max(diff, std::fabs(double(rv.outlets[size_t(Wavetable::kOut)][0][size_t(i)]) -
                                    double(rf.outlets[size_t(Wavetable::kOut)][0][size_t(i)])));
  CAPTURE(diff);
  CHECK(diff > 0.05);
}

TEST_CASE("wavetable: Unison rounds to the nearest whole number") {
  const std::string data = frames_json({sine_frame()});
  WtRun two;
  two.frames = 4800;
  two.coarse = float(note_of_hz(440.0));
  two.data_json = data;
  two.unison = 2.0f;
  WtRun one = two;
  one.unison = 1.0f;
  WtRun rounded = two;
  rounded.unison = 1.52f;
  WtRun down = one;
  down.unison = 1.48f;
  const RigResult r2 = run_wt(two);
  const RigResult r1 = run_wt(one);
  const RigResult rr = run_wt(rounded);
  const RigResult rd = run_wt(down);
  require_bit_exact(rr.outlets[size_t(Wavetable::kOut)], r2.outlets[size_t(Wavetable::kOut)]);
  require_bit_exact(rd.outlets[size_t(Wavetable::kOut)], r1.outlets[size_t(Wavetable::kOut)]);
}

TEST_CASE("wavetable: increasing Unison mid-run copies the running voice state") {
  const int frames = 480;
  WtRun base;
  base.frames = frames;
  base.coarse = float(note_of_hz(440.0));
  base.data_json = frames_json({saw_frame()});
  base.warp_model = 1.0f;
  base.warp_amount = 1.0f;
  WtRun one = base;
  one.unison = 1.0f;
  WtRun grow = base;
  grow.unison = 1.0f;
  grow.unison_sig = LaneSignals(1, std::vector<float>(size_t(frames), 2.0f));
  grow.unison_sig->at(0)[0] = 1.0f;
  const RigResult r1 = run_wt(one);
  const RigResult r2 = run_wt(grow);
  for (int i = 0; i < frames; ++i) {
    const double want = i >= 1 ? std::sqrt(2.0) * double(r1.outlets[size_t(Wavetable::kOut)][0][size_t(i)])
                               : double(r1.outlets[size_t(Wavetable::kOut)][0][size_t(i)]);
    const double got = double(r2.outlets[size_t(Wavetable::kOut)][0][size_t(i)]);
    CAPTURE(i);
    CHECK(std::fabs(got - want) <= 1e-5);
  }
}

TEST_CASE("wavetable: steady and moving Detune branches match for the same value") {
  const std::string data_json = frames_json({sine_frame()});
  auto loaded = Wavetable::load(pmo::Json::parse(data_json), pmo::Setup{kSr, kBlock});
  REQUIRE(loaded != nullptr);
  auto render = [&](bool steady_detune) {
    WavetableScalar wt;
    wt.prepare(pmo::Setup{kSr, kBlock});
    wt.reset();
    float inlets[5 * 64] = {};
    float params[8 * 64] = {};
    float outlets[2 * 64] = {};
    const int stride = 64;
    auto fill = [&](int idx, float v) {
      for (int i = 0; i < kBlock; ++i) params[idx * stride + i] = v;
    };
    fill(int(Wavetable::kFrame), 0.0f);
    fill(int(Wavetable::kWarpModel), 0.0f);
    fill(int(Wavetable::kWarpAmount), 0.0f);
    fill(int(Wavetable::kQuality), 0.0f);
    fill(int(Wavetable::kCoarse), float(note_of_hz(440.0)));
    fill(int(Wavetable::kFine), 0.0f);
    fill(int(Wavetable::kUnison), 7.0f);
    fill(int(Wavetable::kDetune), 40.0f);
    bool connected[5] = {false, false, false, false, false};
    pmo::LaneBits steady[8];
    for (int i = 0; i < 8; ++i) steady[i] = pmo::kAllLanes;
    if (!steady_detune) steady[int(Wavetable::kDetune)] = 0;
    pmo::Transport transport;
    pmo::Rng rngs[4];
    for (int l = 0; l < 4; ++l) rngs[l].seed(3, 0, uint32_t(l));
    pmo::GroupSignals signals;
    signals.frames = kBlock;
    signals.connected = connected;
    signals.steady = steady;
    signals.rngs = rngs;
    signals.transport = &transport;
    signals.data = loaded.get();
    std::vector<float> out;
    out.reserve(256);
    for (int b = 0; b < 16; ++b) {
      pmo::LaneIo io(signals, 0, b == 0, inlets, params, outlets, stride);
      wt.process(io);
      for (int i = 0; i < kBlock; ++i) out.push_back(outlets[i]);
    }
    return out;
  };
  const std::vector<float> steady = render(true);
  const std::vector<float> moving = render(false);
  REQUIRE(steady.size() == moving.size());
  for (size_t i = 0; i < steady.size(); ++i) {
    CAPTURE(i);
    CHECK(pmot::same(steady[i], moving[i]));
  }
}

TEST_CASE("wavetable: Surge .wt fixtures load and resample to 2048") {
  for (int size : {256, 2048}) {
    for (int waves : {1, 64, 512}) {
      for (bool int16 : {false, true}) {
        CAPTURE(size);
        CAPTURE(waves);
        CAPTURE(int16);
        const auto bytes = make_wt(size, waves, int16);
        auto data = pmo::wavetable::parse_wt(bytes);
        REQUIRE(data != nullptr);
        CHECK(data->frames == waves);
        double worst = 0.0;
        for (int w = 0; w < waves; ++w) {
          std::vector<double> src;
          std::vector<double> bre, bim;
          if (size == 256) {
            src.resize(256);
            for (int j = 0; j < 256; ++j) {
              double v = fixture_value(w, j, size);
              if (int16) {
                double q = std::lround(v * 32767.0);
                q = std::max(-32768.0, std::min(32767.0, q));
                v = q / 32768.0;
              } else {
                v = double(float(v));
              }
              src[size_t(j)] = v;
            }
            bre.assign(129, 0.0);
            bim.assign(129, 0.0);
            for (int k = 0; k <= 128; ++k)
              for (int j = 0; j < 256; ++j) {
                const double ang = -2.0 * kPi * double(k * j) / 256.0;
                bre[size_t(k)] += src[size_t(j)] * std::cos(ang);
                bim[size_t(k)] += src[size_t(j)] * std::sin(ang);
              }
          }
          for (int i = 0; i < 2048; ++i) {
            const double p = double(i) / 2048.0;
            double want;
            if (size == 2048) {
              want = fixture_value(w, i, size);
              if (int16) {
                double q = std::lround(want * 32767.0);
                q = std::max(-32768.0, std::min(32767.0, q));
                want = q / 32768.0;
              }
            } else {
              want = bre[0] / 256.0 + bre[128] * std::cos(2.0 * kPi * 128.0 * p) / 256.0;
              for (int k = 1; k < 128; ++k) {
                const double ang = 2.0 * kPi * double(k) * p;
                want += 2.0 * (bre[size_t(k)] * std::cos(ang) -
                               bim[size_t(k)] * std::sin(ang)) /
                        256.0;
              }
            }
            worst = std::max(worst, std::fabs(double(data->level0(w, i)) - want));
          }
        }
        CAPTURE(worst);
        CHECK(worst <= (int16 ? 1.0 / 32768.0 + 1e-7 : 1e-5));
      }
    }
  }
}

TEST_CASE("wavetable: a 4096-sample Frame keeps its Nyquist harmonic at unit gain") {
  std::vector<float> frame(4096);
  for (int i = 0; i < 4096; ++i)
    frame[size_t(i)] = float(std::cos(2.0 * kPi * 1024.0 * double(i) / 4096.0));
  auto data = pmo::wavetable::make_wavetable({frame});
  REQUIRE(data != nullptr);
  double worst = 0.0;
  for (int i = 0; i < 2048; ++i) {
    const double want = std::cos(kPi * double(i));
    worst = std::max(worst, std::fabs(double(data->level0(0, i)) - want));
  }
  CAPTURE(worst);
  CHECK(worst <= 1e-5);
}

TEST_CASE("wavetable: a non-power-of-two Frame is resampled band-limited") {
  std::vector<float> frame(1000);
  for (int i = 0; i < 1000; ++i)
    frame[size_t(i)] = float(std::sin(2.0 * kPi * 400.0 * double(i) / 1000.0));
  auto data = pmo::wavetable::make_wavetable({frame});
  REQUIRE(data != nullptr);
  double worst = 0.0;
  for (int i = 0; i < 2048; ++i) {
    const double want = std::sin(2.0 * kPi * 400.0 * double(i) / 2048.0);
    worst = std::max(worst, std::fabs(double(data->level0(0, i)) - want));
  }
  CAPTURE(worst);
  CHECK(worst <= 1e-4);
}

TEST_CASE("wavetable: .wav fixtures load at the default and a custom Frame Length") {
  for (int bits : {16, 24, 32}) {
    CAPTURE(bits);
    const int format = (bits == 32) ? 3 : 1;
    std::vector<double> samples;
    for (int fr = 0; fr < 3; ++fr)
      for (int i = 0; i < 2048; ++i) {
        const double p = double(i) / 2048.0;
        samples.push_back(std::sin(2.0 * kPi * p) * (0.4 + 0.2 * fr) +
                          0.2 * std::sin(6.0 * kPi * p + 0.1 * fr));
      }
    const auto bytes = make_wav(format, 1, bits, samples);
    auto data = pmo::wavetable::parse_wav(bytes, 2048);
    REQUIRE(data != nullptr);
    CHECK(data->frames == 3);
    for (int fr = 0; fr < 3; ++fr)
      for (int i = 0; i < 2048; i += 97) {
        const double p = double(i) / 2048.0;
        double want = std::sin(2.0 * kPi * p) * (0.4 + 0.2 * fr) +
                      0.2 * std::sin(6.0 * kPi * p + 0.1 * fr);
        if (bits == 16) want = std::lround(want * 32767.0) / 32768.0;
        if (bits == 24) want = std::lround(want * 8388607.0) / 8388608.0;
        const double tol = 1e-6;
        CAPTURE(fr);
        CAPTURE(i);
        CHECK(std::fabs(double(data->level0(fr, i)) - want) <= tol + 1e-7);
      }
  }
  std::vector<double> samples;
  for (int fr = 0; fr < 4; ++fr)
    for (int i = 0; i < 1024; ++i)
      samples.push_back(std::sin(2.0 * kPi * double(i) / 1024.0) * (0.3 + 0.15 * fr));
  const auto bytes = make_wav(1, 1, 16, samples);
  auto data = pmo::wavetable::parse_wav(bytes, 1024);
  REQUIRE(data != nullptr);
  CHECK(data->frames == 4);
  CHECK(data->source_size == 1024);
  for (int fr = 0; fr < 4; ++fr)
    for (int i = 0; i < 2048; i += 113) {
      const double want = std::sin(2.0 * kPi * double(i) / 2048.0) * (0.3 + 0.15 * fr);
      CAPTURE(fr);
      CAPTURE(i);
      CHECK(std::fabs(double(data->level0(fr, i)) - want) <= 1e-3);
    }
  std::vector<double> two_frames;
  for (int fr = 0; fr < 2; ++fr)
    for (int i = 0; i < 1024; ++i)
      two_frames.push_back(std::sin(2.0 * kPi * double(i) / 1024.0) * (0.3 + 0.15 * fr));
  const auto wav = make_wav(3, 1, 32, two_frames);
  const std::string hex = hex_encode(wav);
  auto loaded_default =
      Wavetable::load(pmo::Json::parse("{\"wav_hex\":\"" + hex + "\"}"),
                      pmo::Setup{kSr, kBlock});
  REQUIRE(loaded_default != nullptr);
  CHECK(loaded_default->frames == 1);
  CHECK(loaded_default->source_size == 2048);
  auto loaded_custom =
      Wavetable::load(pmo::Json::parse("{\"wav_hex\":\"" + hex + "\",\"frame_length\":1024}"),
                      pmo::Setup{kSr, kBlock});
  REQUIRE(loaded_custom != nullptr);
  CHECK(loaded_custom->frames == 2);
  CHECK(loaded_custom->source_size == 1024);
  auto loaded_clm =
      Wavetable::load(pmo::Json::parse("{\"wav_hex\":\"" +
                                       hex_encode(make_wav(3, 1, 32, two_frames, true, 1024)) +
                                       "\",\"frame_length\":2048}"),
                      pmo::Setup{kSr, kBlock});
  REQUIRE(loaded_clm != nullptr);
  CHECK(loaded_clm->frames == 2);
  CHECK(loaded_clm->source_size == 1024);
}

TEST_CASE("wavetable: a clm chunk sets the Frame length") {
  std::vector<double> samples;
  for (int fr = 0; fr < 4; ++fr)
    for (int i = 0; i < 1024; ++i)
      samples.push_back(std::sin(2.0 * kPi * double(i) / 1024.0) * (0.3 + 0.15 * fr));
  const auto bytes = make_wav(1, 1, 16, samples, true, 1024);
  auto data = pmo::wavetable::parse_wav(bytes, 2048);
  REQUIRE(data != nullptr);
  CHECK(data->frames == 4);
  CHECK(data->source_size == 1024);
}

TEST_CASE("wavetable: bad frame_length values are rejected") {
  const std::string hex = hex_encode(make_wav(1, 1, 16, std::vector<double>(8, 0.25)));
  for (double bad : {1e300, -5.0, std::numeric_limits<double>::quiet_NaN(), 2.5}) {
    CAPTURE(bad);
    pmo::Json data = pmo::Json::object();
    data["wav_hex"] = hex;
    data["frame_length"] = bad;
    bool threw = false;
    try {
      (void)Wavetable::load(data, pmo::Setup{kSr, kBlock});
    } catch (const std::exception& e) {
      threw = std::string(e.what()).size() > 0;
    }
    CHECK(threw);
  }
}

TEST_CASE("wavetable: broken files are rejected with a message and keep the old Wavetable") {
  auto good = pmo::wavetable::parse_wt(make_wt(256, 2, false));
  REQUIRE(good != nullptr);
  const float keep = good->level0(0, 10);
  CHECK(!thrown_message(make_wt(256, 1, false, true, true), 0).empty());
  CHECK(!thrown_message(make_wt(8192, 1, false), 0).empty());
  CHECK(!thrown_message(make_wt(3, 1, false), 0).empty());
  CHECK(!thrown_message(make_wt(256, 513, false), 0).empty());
  CHECK(!thrown_message(make_wt(256, 4, false, true, false, true), 0).empty());
  std::vector<double> stereo(4096, 0.25);
  CHECK(!thrown_message(make_wav(1, 2, 16, stereo), 1).empty());
  auto bad_riff = make_wav(1, 1, 16, stereo);
  bad_riff[0] = 'X';
  CHECK(!thrown_message(bad_riff, 1).empty());
  CHECK(!thrown_message(make_wav(1, 1, 16, stereo, false, 1024, true), 1).empty());
  CHECK(good->frames == 2);
  CHECK(pmot::same(good->level0(0, 10), keep));
  bool threw = false;
  try {
    (void)Wavetable::load(pmo::Json::parse("{\"frames\":[[1.0]]}"), pmo::Setup{kSr, kBlock});
  } catch (const std::exception& e) {
    threw = std::string(e.what()).size() > 0;
  }
  CHECK(threw);
  const std::string good_json =
      "{\"wt_hex\":\"" + hex_encode(make_wt(256, 2, false)) + "\"}";
  const std::string bad_json =
      "{\"wt_hex\":\"" + hex_encode(make_wt(256, 1, false, true, true)) + "\"}";
  ModuleRig fresh = ModuleRig::of<Wavetable>(
      RigConfig{.lanes = 1, .block = kBlock, .sample_rate = kSr, .seed = 11});
  fresh.set_data(good_json);
  fresh.set_param(Wavetable::kCoarse, const_lanes(1, 480, float(note_of_hz(440.0))));
  const RigResult expected = fresh.run(480);
  ModuleRig rig = ModuleRig::of<Wavetable>(
      RigConfig{.lanes = 1, .block = kBlock, .sample_rate = kSr, .seed = 11});
  rig.set_data(good_json);
  rig.set_param(Wavetable::kCoarse, const_lanes(1, 480, float(note_of_hz(440.0))));
  bool rejected = false;
  try {
    rig.set_data(bad_json);
  } catch (const std::exception& e) {
    rejected = std::string(e.what()).size() > 0;
  }
  CHECK(rejected);
  const RigResult kept = rig.run(480);
  require_bit_exact(kept.outlets[size_t(Wavetable::kOut)],
                    expected.outlets[size_t(Wavetable::kOut)]);
}

TEST_CASE("wavetable: building Mip Levels for 256 Frames takes under 500 ms and at most 21 MiB") {
  std::vector<std::vector<float>> frames;
  for (int f = 0; f < 256; ++f) {
    const double p = double(f) / 255.0;
    std::vector<std::pair<int, double>> parts;
    parts.push_back({1, 1.0});
    for (int k = 2; k <= 64; ++k)
      parts.push_back({k, (1.0 - p) * 0.0 + p * (-(2.0 / kPi) / double(k))});
    frames.push_back(harmonic_frame(2048, parts));
  }
  const auto t0 = std::chrono::steady_clock::now();
  std::shared_ptr<const pmo::wavetable::WavetableData> data;
  long long peak_bytes = 0;
  {
    AllocScope scope;
    data = pmo::wavetable::make_wavetable(frames);
    peak_bytes = scope.peak();
  }
  const auto t1 = std::chrono::steady_clock::now();
  const double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
  CAPTURE(ms);
  CAPTURE(peak_bytes);
  CAPTURE(data->mip_bytes());
  CHECK(ms < 500.0);
  CHECK(data->mip_bytes() <= size_t(21) * 1024 * 1024);
  CHECK(peak_bytes <= 21LL * 1024LL * 1024LL);
  CHECK(data->frames == 256);
}

TEST_CASE("wavetable: process does not allocate") {
  const std::string data_json = frames_json({sine_frame(), saw_frame()});
  auto loaded = Wavetable::load(pmo::Json::parse(data_json), pmo::Setup{kSr, kBlock});
  REQUIRE(loaded != nullptr);
  struct WtDataHolder {
    std::shared_ptr<const void> ptr;
  } holder;
  holder.ptr = loaded;
  float inlets[5 * 64] = {};
  float params[9 * 64] = {};
  float outlets[2 * 64] = {};
  const int stride = 64;
  auto fill = [&](int idx, float v) {
    for (int i = 0; i < kBlock; ++i) params[idx * stride + i] = v;
  };
  fill(int(Wavetable::kFrame), 0.0f);
  fill(int(Wavetable::kWarpModel), 0.0f);
  fill(int(Wavetable::kWarpAmount), 0.0f);
  fill(int(Wavetable::kQuality), 0.0f);
  fill(int(Wavetable::kCoarse), float(note_of_hz(440.0)));
  fill(int(Wavetable::kFine), 0.0f);
  fill(int(Wavetable::kUnison), 1.0f);
  fill(int(Wavetable::kDetune), 0.0f);
  bool connected[5] = {false, false, false, false, false};
  pmo::LaneBits steady[9];
  for (int i = 0; i < 9; ++i) steady[i] = pmo::kAllLanes;
  pmo::Transport transport;
  pmo::Rng rngs[4];
  for (int l = 0; l < 4; ++l) rngs[l].seed(3, 0, uint32_t(l));
  pmo::GroupSignals signals;
  signals.frames = kBlock;
  signals.connected = connected;
  signals.steady = steady;
  signals.rngs = rngs;
  signals.transport = &transport;
  signals.data = holder.ptr.get();
  WavetableScalar wt;
  wt.prepare(pmo::Setup{kSr, kBlock});
  wt.reset();
  pmo::LaneIo io(signals, 0, true, inlets, params, outlets, stride);
  long long peak = 0;
  {
    AllocScope scope;
    for (int b = 0; b < 4; ++b) wt.process(io);
    peak = scope.peak();
  }
  CHECK(peak == 0);
}

TEST_CASE("wavetable: generated Wavetables load and play") {
  for (int kind = 0; kind < 7; ++kind) {
    CAPTURE(kind);
    const auto frames = pmo::wavetable::generated_frames(kind);
    REQUIRE(frames.size() > 1);
    auto data = pmo::wavetable::make_wavetable(frames);
    REQUIRE(data != nullptr);
    WtRun c;
    c.frames = 4800;
    c.coarse = float(note_of_hz(220.0));
    c.data_json = frames_json(frames);
    c.frame_sig = [&] {
      LaneSignals s(1, std::vector<float>(size_t(c.frames)));
      for (int i = 0; i < c.frames; ++i)
        s[0][size_t(i)] = float(double(frames.size() - 1) * double(i) / double(c.frames - 1));
      return s;
    }();
    const RigResult r = run_wt(c);
    CHECK(require_stable(r, 1.5) <= 1.5);
    const std::vector<float>& out = r.outlets[size_t(Wavetable::kOut)][0];
    double peak = 0.0;
    double energy = 0.0;
    for (float x : out) {
      peak = std::max(peak, double(std::fabs(x)));
      energy += double(x) * double(x);
    }
    const double rms = std::sqrt(energy / double(out.size()));
    CAPTURE(peak);
    CAPTURE(rms);
    CHECK(peak > 0.05);
    CHECK(rms > 0.005);
  }
#ifdef PMO_MAKE_WAVETABLES_EXE
  const auto dir =
      std::filesystem::temp_directory_path() /
      ("pmo_wavetable_gen_test_" +
       std::to_string(std::hash<std::string>{}(std::string(PMO_MAKE_WAVETABLES_EXE))));
  std::filesystem::remove_all(dir);
  std::filesystem::create_directories(dir);
  const std::string cmd = std::string("\"") + PMO_MAKE_WAVETABLES_EXE + "\" \"" +
                          dir.string() + "\"";
  CHECK(std::system(cmd.c_str()) == 0);
  for (int kind = 0; kind < 7; ++kind) {
    const auto path = dir / pmo::wavetable::generated_filename(kind);
    REQUIRE(std::filesystem::exists(path));
    std::ifstream in(path, std::ios::binary);
    REQUIRE(in.good());
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    auto data = pmo::wavetable::parse_wt(bytes);
    REQUIRE(data != nullptr);
    CHECK(data->frames > 1);
    WtRun tc;
    tc.frames = 4800;
    tc.coarse = float(note_of_hz(220.0));
    tc.data_json = "{\"wt_hex\":\"" + hex_encode(bytes) + "\"}";
    const RigResult tr = run_wt(tc);
    CHECK(require_stable(tr, 1.5) <= 1.5);
    double peak = 0.0;
    for (float x : tr.outlets[size_t(Wavetable::kOut)][0])
      peak = std::max(peak, double(std::fabs(x)));
    CAPTURE(peak);
    CHECK(peak > 0.05);
  }
  std::filesystem::remove_all(dir);
#endif
}

TEST_CASE("wavetable: 60 s at extremes for every Warp Model in Clean and Raw is stable") {
  constexpr int frames = 60 * 48000;
  const std::string data = frames_json({sine_frame(), saw_frame(), square_frame()});
  LaneSignals pitch(1, std::vector<float>(size_t(frames)));
  LaneSignals fm(1, std::vector<float>(size_t(frames)));
  LaneSignals pm(1, std::vector<float>(size_t(frames)));
  LaneSignals phase_in(1, std::vector<float>(size_t(frames)));
  LaneSignals frame_sig(1, std::vector<float>(size_t(frames)));
  LaneSignals warp_sig(1, std::vector<float>(size_t(frames)));
  for (int i = 0; i < frames; ++i) {
    const double t = double(i) / 48000.0;
    const double hz =
        20.0 * std::pow(12000.0 / 20.0, 0.5 + 0.5 * std::sin(2.0 * kPi * 137.0 * t));
    pitch[0][size_t(i)] = float(note_of_hz(hz));
    fm[0][size_t(i)] = float(std::sin(2.0 * kPi * 587.0 * t));
    pm[0][size_t(i)] = float(std::sin(2.0 * kPi * 733.0 * t + 1.0));
    double ph = 300.0 * t;
    phase_in[0][size_t(i)] = float(ph - std::floor(ph));
    frame_sig[0][size_t(i)] = float(1.0 + std::sin(2.0 * kPi * 157.0 * t));
    warp_sig[0][size_t(i)] = float(0.5 + 0.5 * std::sin(2.0 * kPi * 211.0 * t + 2.0));
  }
  for (int model = 0; model < 6; ++model) {
    for (float quality : {0.0f, 1.0f}) {
      CAPTURE(model);
      CAPTURE(quality);
      WtRun c;
      c.frames = frames;
      c.data_json = data;
      c.warp_model = float(model);
      c.quality = quality;
      c.coarse = 0.0f;
      c.pitch = pitch;
      c.fm = fm;
      c.pm = pm;
      c.phase_in = phase_in;
      c.frame_sig = frame_sig;
      c.warp_amount_sig = warp_sig;
      const RigResult r = run_wt(c);
      CHECK(require_stable(r, 1.5) <= 1.5);
    }
  }
}

TEST_CASE("wavetable: output is bit-identical at block sizes 1, 4, 16 and 64") {
  const std::string data = frames_json({sine_frame(), saw_frame()});
  LaneSignals pitch(1, std::vector<float>(4800));
  LaneSignals fm(1, std::vector<float>(4800));
  for (int i = 0; i < 4800; ++i) {
    pitch[0][size_t(i)] = float(60.0 + 24.0 * std::sin(2.0 * kPi * 3.0 * i / 48000.0));
    fm[0][size_t(i)] = float(0.3 * std::sin(2.0 * kPi * 110.0 * i / 48000.0));
  }
  auto run_at = [&](int block) {
    WtRun c;
    c.frames = 4800;
    c.block = block;
    c.coarse = 0.0f;
    c.data_json = data;
    c.pitch = pitch;
    c.fm = fm;
    c.frame = 0.37f;
    c.warp_model = 1.0f;
    c.warp_amount = 0.4f;
    return run_wt(c);
  };
  const RigResult ref = run_at(1);
  for (int block : {4, 16, 64}) {
    CAPTURE(block);
    const RigResult r = run_at(block);
    require_bit_exact(r.outlets[size_t(Wavetable::kOut)], ref.outlets[size_t(Wavetable::kOut)]);
    require_bit_exact(r.outlets[size_t(Wavetable::kPhase)], ref.outlets[size_t(Wavetable::kPhase)]);
  }
}

TEST_CASE("wavetable: every Squeeze path gives bit-identical output") {
  constexpr int frames = 2432;
  constexpr int lanes = 4;
  constexpr int compared = 3;
  const std::string data = frames_json({sine_frame(), saw_frame(), square_frame()});
  struct Route {
    const char* name;
    int block;
    bool reset_cable;
    float last_quality;
    bool mixed_unison;
  };
  const Route routes[] = {{"steady, block 1", 1, false, 0.0f, false},
                          {"steady, block 64", 64, false, 0.0f, false},
                          {"cabled Reset", kBlock, true, 0.0f, false},
                          {"mixed Unison", kBlock, false, 0.0f, true},
                          {"one Lane Raw", kBlock, false, 1.0f, false}};
  auto run_route = [&](const Route& route, int unison, float coarse, bool frame_per_lane) {
    ModuleRig rig = ModuleRig::of<Wavetable>(
        RigConfig{.lanes = lanes, .block = route.block, .sample_rate = kSr, .seed = 29});
    rig.set_data(data);
    const float step = frame_per_lane ? 1.0f : 0.0f;
    rig.set_param(Wavetable::kFrame, const_per_lane({1.0f, 1.0f + step, 1.0f - step, 1.0f}, frames));
    rig.set_param(Wavetable::kWarpModel, const_lanes(lanes, frames, 2.0f));
    rig.set_param(Wavetable::kWarpAmount, const_per_lane({0.85f, 1.0f, 0.1f, 0.5f}, frames));
    rig.set_param(Wavetable::kQuality,
                  const_per_lane({0.0f, 0.0f, 0.0f, route.last_quality}, frames));
    rig.set_param(Wavetable::kCoarse,
                  const_per_lane({coarse, coarse + 0.3f, coarse - 7.0f, coarse}, frames));
    rig.set_param(Wavetable::kFine, const_lanes(lanes, frames, 0.0f));
    const float u = float(unison);
    const float last = route.mixed_unison ? float(unison % 7 + 1) : u;
    rig.set_param(Wavetable::kUnison, const_per_lane({u, u, u, last}, frames));
    rig.set_param(Wavetable::kDetune, const_lanes(lanes, frames, 37.5f));
    if (route.reset_cable) rig.set_inlet(Wavetable::kReset, const_lanes(lanes, frames, 0.0f));
    return rig.run(frames);
  };
  for (int unison : {1, 2, 5, 7})
    for (float coarse : {33.0f, 69.0f, 105.0f})
      for (bool frame_per_lane : {false, true}) {
        const RigResult ref =
            run_route({"steady", kBlock, false, 0.0f, false}, unison, coarse, frame_per_lane);
        for (const Route& route : routes) {
          const RigResult r = run_route(route, unison, coarse, frame_per_lane);
          for (int outlet : {int(Wavetable::kOut), int(Wavetable::kPhase)})
            for (int l = 0; l < compared; ++l) {
              CAPTURE(route.name);
              CAPTURE(unison);
              CAPTURE(coarse);
              CAPTURE(frame_per_lane);
              CAPTURE(l);
              CHECK(r.outlets[size_t(outlet)][size_t(l)] == ref.outlets[size_t(outlet)][size_t(l)]);
            }
        }
      }
}

TEST_CASE("wavetable: a Reset edge sets the phase to zero in that sample") {
  WtRun c;
  c.frames = 4800;
  c.coarse = float(note_of_hz(440.0));
  c.data_json = frames_json({sine_frame()});
  LaneSignals reset(1, std::vector<float>(4800, 0.0f));
  for (int i = 1000; i < 1100; ++i) reset[0][size_t(i)] = 1.0f;
  c.reset_in = reset;
  const RigResult r = run_wt(c);
  CHECK(pmot::bits(r.outlets[size_t(Wavetable::kPhase)][0][1000]) == pmot::bits(0.0f));
  CHECK(std::fabs(double(r.outlets[size_t(Wavetable::kOut)][0][1000])) <= 1e-6);
}

TEST_CASE("wavetable: without data the output is silent and finite") {
  WtRun c;
  c.frames = 4800;
  const RigResult r = run_wt(c);
  require_clean(r.outlets[size_t(Wavetable::kOut)][0]);
  for (float x : r.outlets[size_t(Wavetable::kOut)][0]) CHECK(x == 0.0f);
}

TEST_CASE("wavetable: Clean sine at 6, 10 and 15 kHz has products below the 32-sample Hermite bound") {
  for (double hz : {6000.0, 10000.0, 15000.0}) {
    WtRun c;
    c.frames = 48000;
    c.coarse = 0.0f;
    c.pitch = const_lanes(1, c.frames, float(note_of_hz(hz)));
    c.data_json = frames_json({sine_frame()});
    const RigResult r = run_wt(c);
    const double alias = pmo::analyze::alias_level_db(
        r.outlets[size_t(Wavetable::kOut)][0], 48000.0, hz);
    CAPTURE(hz);
    CAPTURE(alias);
    CHECK(alias <= -83.0);
  }
}

TEST_CASE("wavetable: Clean warp brightness is within 1 dB of ideal below 12 kHz at 110 and 440 Hz") {
  const int K = 8192;
  auto fft = [](std::vector<double>& re, std::vector<double>& im) {
    const int n = int(re.size());
    for (int i = 1, j = 0; i < n; ++i) {
      int bit = n >> 1;
      for (; j & bit; bit >>= 1) j ^= bit;
      j ^= bit;
      if (i < j) {
        std::swap(re[size_t(i)], re[size_t(j)]);
        std::swap(im[size_t(i)], im[size_t(j)]);
      }
    }
    for (int len = 2; len <= n; len <<= 1) {
      const double ang = -2.0 * kPi / double(len);
      const double wr = std::cos(ang), wi = std::sin(ang);
      for (int i = 0; i < n; i += len) {
        double cr = 1.0, ci = 0.0;
        for (int j = 0; j < len / 2; ++j) {
          const double ur = re[size_t(i + j)], ui = im[size_t(i + j)];
          const double vr = re[size_t(i + j + len / 2)] * cr - im[size_t(i + j + len / 2)] * ci;
          const double vi = re[size_t(i + j + len / 2)] * ci + im[size_t(i + j + len / 2)] * cr;
          re[size_t(i + j)] = ur + vr;
          im[size_t(i + j)] = ui + vi;
          re[size_t(i + j + len / 2)] = ur - vr;
          im[size_t(i + j + len / 2)] = ui - vi;
          const double nr = cr * wr - ci * wi;
          ci = cr * wi + ci * wr;
          cr = nr;
        }
      }
    }
  };
  const std::vector<float> frame = saw_frame();
  const double band_edges[8] = {62.5, 125.0, 250.0, 500.0, 1000.0, 2000.0, 4000.0, 8000.0};
  const int n_bands = 8;
  for (int model : {1, 3, 4}) {
    std::vector<std::complex<double>> coeff(221);
    std::vector<double> re(size_t(K), 0.0), im(size_t(K), 0.0);
    for (int j = 0; j < K; ++j) {
      const double p = double(j) / double(K);
      re[size_t(j)] = double(pmo::wavetable::hermite_read(
          frame.data(), 2048, pmo::wavetable::warp_phase(model, 1.0f, float(p))));
    }
    fft(re, im);
    for (int n = 0; n <= 220; ++n) coeff[size_t(n)] = std::complex<double>(re[size_t(n)], im[size_t(n)]) / double(K);
    for (double hz : {110.0, 440.0, 1000.0, 2000.0}) {
      const float note = float(note_of_hz(hz));
      const double actual = double(pmo::math::note_to_freq(note));
      const int frames = 4800;
      WtRun c;
      c.frames = frames;
      c.coarse = note;
      c.data_json = frames_json({frame});
      c.warp_model = float(model);
      c.warp_amount = 1.0f;
      const RigResult r = run_wt(c);
      std::vector<double> clean(static_cast<size_t>(frames));
      for (int i = 0; i < frames; ++i) clean[size_t(i)] = r.outlets[size_t(Wavetable::kOut)][0][size_t(i)];
      std::vector<double> ideal(static_cast<size_t>(frames), 0.0);
      const int nmax = std::min(220, int(std::floor(24000.0 / actual)));
      for (int n = 1; n <= nmax; ++n) {
        const double ang = 2.0 * kPi * double(n) * actual / 48000.0;
        const double cr = std::cos(ang), ci = std::sin(ang);
        double c0 = 1.0, s0 = 0.0;
        const std::complex<double> cn = coeff[size_t(n)];
        for (int i = 0; i < frames; ++i) {
          ideal[size_t(i)] += 2.0 * (cn.real() * c0 - cn.imag() * s0);
          const double nr = c0 * cr - s0 * ci;
          s0 = c0 * ci + s0 * cr;
          c0 = nr;
        }
      }
      auto band_levels = [&](const std::vector<double>& x) {
        std::vector<double> p(size_t(n_bands), 0.0);
        double wsum = 0.0;
        std::vector<double> win(static_cast<size_t>(frames));
        for (int i = 0; i < frames; ++i) {
          win[static_cast<size_t>(i)] = 0.5 - 0.5 * std::cos(2.0 * kPi * double(i) / double(frames - 1));
          wsum += win[static_cast<size_t>(i)];
        }
        const int nmax16 = int(std::floor(16000.0 / actual));
        for (int n = 1; n <= nmax16; ++n) {
          const double f = double(n) * actual;
          int bi = -1;
          for (int b = 0; b < n_bands; ++b)
            if (f >= band_edges[b] && f < band_edges[b] * 2.0) bi = b;
          if (bi < 0) continue;
          const double step = 2.0 * kPi * double(n) * actual / 48000.0;
          const double cr = std::cos(step), ci = std::sin(step);
          double c0 = 1.0, s0 = 0.0;
          double sr = 0.0, si = 0.0;
          for (int i = 0; i < frames; ++i) {
            const double v = win[size_t(i)] * x[size_t(i)];
            sr += v * c0;
            si -= v * s0;
            const double nr = c0 * cr - s0 * ci;
            s0 = c0 * ci + s0 * cr;
            c0 = nr;
          }
          const double amp = 2.0 * std::hypot(sr, si) / wsum;
          p[size_t(bi)] += amp * amp * 0.5;
        }
        return p;
      };
      const auto pc = band_levels(clean);
      const auto pi = band_levels(ideal);
      double max_i = 0.0;
      for (int b = 0; b < n_bands; ++b) max_i = std::max(max_i, pi[size_t(b)]);
      for (int b = 0; b < n_bands; ++b) {
        if (pi[size_t(b)] <= 1e-6 * max_i) continue;
        const double db = 10.0 * std::log10(std::max(pc[size_t(b)], 1e-30) /
                                            std::max(pi[size_t(b)], 1e-30));
        CAPTURE(model);
        CAPTURE(hz);
        CAPTURE(b);
        CAPTURE(db);
        if (hz <= 440.0) CHECK(db >= -1.0);
      }
    }
  }
}

TEST_CASE("wavetable: fixed settings match their frozen golden hashes") {
  const std::string data = frames_json({sine_frame(), saw_frame(), square_frame()});
  const float rates[2] = {48000.0f, 96000.0f};
  const float unisons[3] = {1.0f, 3.0f, 7.0f};
  const float warp_models[3] = {1.0f, 1.0f, 2.0f};
  const float warp_amounts[3] = {0.0f, 0.85f, 0.85f};
  const float pitches[2] = {45.0f, 69.0f};
  const float frames_at[3] = {0.0f, 1.0f, 2.0f};
  const uint64_t golden[108] = {
      0x8361e88ecf5bbf2cull, 0xe524671a2a92bbd4ull, 0xca731656a657f60full, 0xe859545bd161f316ull,
      0xe0e3080c4c11be3eull, 0xe065c6cee8b890e9ull, 0xa5fe9962c9ef9475ull, 0xbedfa67b15cf1f5aull,
      0xb9d8a72adcda95beull, 0xf39eec246a3d5d03ull, 0x85e77f1c1f9474a8ull, 0x4202e41c64da0cc4ull,
      0xdaf4bb722bb6d3d3ull, 0xf54cc463fec70443ull, 0x4b08a598552afb0dull, 0xec7210d28dd37144ull,
      0x0c23c85baaf41d31ull, 0x0f1c4e7a3b2b9da0ull, 0xac3ee8ce4b3b60a7ull, 0xd763f5f63c209273ull,
      0x85577a6045c70945ull, 0x1bbf2117f78e614eull, 0xffb4ed3f300cc35dull, 0x1c2030d8bdd6dd30ull,
      0x5178ac8f757a9386ull, 0x7479c15093f56c5eull, 0x77d57cf7ff595270ull, 0xf6bb0ef58f581227ull,
      0x5fc77fa93ed2d7dfull, 0x9626a90a53fa6fb7ull, 0x9a2e4cd3532f2aa0ull, 0xc4f467ad96ddb7f1ull,
      0xb96e0669e228c874ull, 0x350e264b35ba45b7ull, 0x5ad610241b3d1305ull, 0x0f25216c1df967fcull,
      0xed32b0181df05981ull, 0xbdf49ab5f6afb91full, 0xfcee93e1ad793a6dull, 0xb3297af816f228f8ull,
      0xf9cb201fade62976ull, 0x32723f8e49c723acull, 0xe498565711afad6dull, 0xea5fe1651c3d9a1full,
      0xf2b1c12bd9a9b708ull, 0x46f4e381d83db7efull, 0xc9bc608c78bd97e8ull, 0xc04f086171f451acull,
      0xb92c67c13d8ed4c0ull, 0x592c400ba37176acull, 0xd8f442e509fd4c51ull, 0xf38ff4ea71a30372ull,
      0x58c5e833c1e18a46ull, 0x8e7f8e87ab44dd25ull, 0x9d6f763ac83b4981ull, 0x72beecd904aaaf5aull,
      0x54e8eb6e96c13fa1ull, 0x8bb20737c0a0304aull, 0x7683bd8458f651c0ull, 0x0186e883defaf351ull,
      0x67003bc6ba76152bull, 0xa6922c28bcdc67f2ull, 0x5204e9557bcb44ffull, 0xe162250e42214534ull,
      0xb9ee8130628aafe7ull, 0xe0c187a5e2a59defull, 0x5a7d5c322c1090faull, 0x4e4211a1c1b4849bull,
      0xce3c12c05c0ce68aull, 0x7f10dd9f73e12e73ull, 0x409eed37cd9016dcull, 0x70e72e65fbf4c9f6ull,
      0x1866a03e0750b502ull, 0x82feca4ed34acf3dull, 0x26877ee019c71677ull, 0xdcef12d4c83cff1bull,
      0x9af90a1a89643271ull, 0x3abd6ea4b1e0b497ull, 0xe5bb82b3e0043444ull, 0x151e97a6c54ebc7full,
      0x67d18f1898541199ull, 0x19fc3ab0120b7d4eull, 0xbc37ef32fb723484ull, 0x94f419d6023faff2ull,
      0x695fe338f71f9004ull, 0xad5087fa958d6141ull, 0x6cf88818cf60c817ull, 0x2069beb17a914d56ull,
      0xbae98f7513e15943ull, 0xf7986ff26ad5d91full, 0xf22f32b0360ded9eull, 0xa0b916f68ccbaf53ull,
      0x8d2288dc2ba5f030ull, 0x110f1af483b1d7aeull, 0xc745c04d1483b6caull, 0x1b35aa8175803477ull,
      0x4fdb3e16fb74d055ull, 0xa79f46694603b6aeull, 0x0d954d67f1a0abb6ull, 0x0a25f380cbc561c8ull,
      0x38112e1d410e8f42ull, 0xc579ab9d45d98330ull, 0x1cffa7b1b87c0c05ull, 0x394d42273eec5f5eull,
      0x010ba69c72f0df88ull, 0x7065f61c6e61dac0ull, 0x6308344bdc8c46e1ull, 0x5ceb5ef1a5d0b458ull};
  int idx = 0;
  for (float rate : rates) {
    for (float unison : unisons) {
      for (int wi = 0; wi < 3; ++wi) {
        for (float pitch : pitches) {
          for (float frame : frames_at) {
            WtRun c;
            c.frames = 2400;
            c.block = kBlock;
            c.sample_rate = rate;
            c.coarse = pitch;
            c.fine = 0.0f;
            c.frame = frame;
            c.warp_model = warp_models[wi];
            c.warp_amount = warp_amounts[wi];
            c.quality = 0.0f;
            c.unison = unison;
            c.detune = unison > 1.0f ? 37.5f : 0.0f;
            c.seed = 29;
            c.data_json = data;
            const uint64_t h = hash_result(run_wt(c));
            CAPTURE(idx);
            CAPTURE(rate);
            CAPTURE(unison);
            CAPTURE(wi);
            CAPTURE(pitch);
            CAPTURE(frame);
            if (h != golden[idx])
              std::printf("GOLDEN idx=%d hash=0x%016llx\n", idx, static_cast<unsigned long long>(h));
            CHECK(h == golden[idx]);
            ++idx;
          }
        }
      }
    }
  }
}

TEST_CASE("wavetable: Phase-connected Unison goldens match the merge-base hashes") {
  const std::string data = frames_json({sine_frame(), saw_frame(), square_frame()});
  const float unisons[3] = {2.0f, 3.0f, 7.0f};
  const float warp_models[2] = {0.0f, 2.0f};
  const float warp_amounts[2] = {0.0f, 0.85f};
  const uint64_t golden[6] = {
      0x503c94668bf71e48ull, 0x2481bbad42dea993ull, 0xbca14fe75867b0b6ull,
      0x9ad7afb19c8825bbull, 0x2f7da8c844728281ull, 0x4989dc8b586be373ull};
  constexpr int frames = 2400;
  LaneSignals phase(1, std::vector<float>(size_t(frames)));
  for (int i = 0; i < frames; ++i) {
    const double ph = 0.137 * double(i);
    phase[0][size_t(i)] = float(ph - std::floor(ph));
  }
  int idx = 0;
  for (float unison : unisons) {
    for (int w = 0; w < 2; ++w) {
      WtRun c;
      c.frames = frames;
      c.block = kBlock;
      c.coarse = 69.0f;
      c.fine = 0.0f;
      c.frame = 0.0f;
      c.warp_model = warp_models[w];
      c.warp_amount = warp_amounts[w];
      c.quality = 0.0f;
      c.unison = unison;
      c.detune = 37.5f;
      c.seed = 29;
      c.data_json = data;
      c.phase_in = phase;
      const uint64_t h = hash_result(run_wt(c));
      CAPTURE(idx);
      CAPTURE(unison);
      CAPTURE(warp_models[w]);
      if (h != golden[idx])
        std::printf("PHASE GOLDEN idx=%d hash=0x%016llx\n", idx, static_cast<unsigned long long>(h));
      CHECK(h == golden[idx]);
      ++idx;
    }
  }
}

TEST_CASE("wavetable: peak hold decrement matches its frozen golden hash") {
  constexpr int frames = 1200;
  const std::string data = frames_json({harmonic_frame(2048, {{48, 1.0}})});
  LaneSignals pitch(1, std::vector<float>(size_t(frames)));
  for (int i = 0; i < frames; ++i)
    pitch[0][size_t(i)] = float(note_of_hz(i < 600 ? 12000.0 : 200.0));
  WtRun c;
  c.frames = frames;
  c.block = kBlock;
  c.coarse = 0.0f;
  c.data_json = data;
  c.pitch = pitch;
  const RigResult r = run_wt(c);
  const uint64_t h = hash_result(r);
  CAPTURE(h);
  CHECK(h == 0xe011047b74efee2aull);
}

TEST_CASE("wavetable: Warp Mip wrap threshold matches its frozen golden hash") {
  constexpr int frames = 320;
  const std::string data = frames_json({sine_frame(), saw_frame()});
  LaneSignals phase(1, std::vector<float>(size_t(frames)));
  for (int i = 0; i < frames; ++i)
    phase[0][size_t(i)] = (i < 6 && (i % 2) == 1) ? 0.3975f : 0.9f;
  WtRun c;
  c.frames = frames;
  c.block = kBlock;
  c.coarse = 69.0f;
  c.data_json = data;
  c.phase_in = phase;
  const RigResult r = run_wt(c);
  const uint64_t h = hash_result(r);
  CAPTURE(h);
  CHECK(h == 0xbfe99584764125d6ull);
}

TEST_CASE("wavetable: fractional Frame blends linearly on Warp paths") {
  const std::string data = frames_json({sine_frame(), saw_frame(), square_frame()});
  for (double hz : {440.0, 5000.0}) {
    constexpr int frames = 2400;
    auto render = [&](float frame) {
      WtRun c;
      c.frames = frames;
      c.block = kBlock;
      c.coarse = float(note_of_hz(hz));
      c.fine = 0.0f;
      c.frame = frame;
      c.warp_model = 2.0f;
      c.warp_amount = 0.85f;
      c.quality = 0.0f;
      c.unison = 1.0f;
      c.detune = 0.0f;
      c.seed = 29;
      c.data_json = data;
      return run_wt(c);
    };
    const RigResult r0 = render(0.0f);
    const RigResult r1 = render(1.0f);
    const RigResult rh = render(0.5f);
    const RigResult rq = render(0.25f);
    const std::vector<float>& a = r0.outlets[size_t(Wavetable::kOut)][0];
    const std::vector<float>& b = r1.outlets[size_t(Wavetable::kOut)][0];
    double rail_diff = 0.0;
    for (int i = 0; i < frames; ++i)
      rail_diff = std::max(rail_diff, std::fabs(double(a[size_t(i)]) - double(b[size_t(i)])));
    CAPTURE(hz);
    CAPTURE(rail_diff);
    CHECK(rail_diff > 0.05);
    for (float frac : {0.5f, 0.25f}) {
      CAPTURE(frac);
      const std::vector<float>& x =
          frac == 0.5f ? rh.outlets[size_t(Wavetable::kOut)][0] : rq.outlets[size_t(Wavetable::kOut)][0];
      for (int i = 0; i < frames; ++i) {
        const double want = double(a[size_t(i)]) +
                            (double(b[size_t(i)]) - double(a[size_t(i)])) * double(frac);
        const double got = double(x[size_t(i)]);
        CAPTURE(i);
        CHECK(std::fabs(got - want) <= 1e-6);
      }
    }
  }
}

TEST_CASE("wavetable: Warp off after on returns to the Mip path after hold and release") {
  constexpr int frames = 24000;
  constexpr int switch_at = 4800;
  const std::string data = frames_json({sine_frame()});
  WtRun off;
  off.frames = frames;
  off.coarse = float(note_of_hz(440.0));
  off.data_json = data;
  off.warp_model = 1.0f;
  off.warp_amount = 0.0f;
  WtRun on_off = off;
  on_off.warp_amount_sig = LaneSignals(1, std::vector<float>(size_t(frames), 0.0f));
  for (int i = 0; i < switch_at; ++i) on_off.warp_amount_sig->at(0)[size_t(i)] = 0.8f;
  const RigResult r0 = run_wt(off);
  const RigResult r1 = run_wt(on_off);
  require_clean(r1.outlets[size_t(Wavetable::kOut)][0]);
  require_bit_exact(r1.outlets[size_t(Wavetable::kPhase)], r0.outlets[size_t(Wavetable::kPhase)]);
  double diff = 0.0;
  for (int i = 0; i < switch_at; ++i)
    diff = std::max(diff, std::fabs(double(r1.outlets[size_t(Wavetable::kOut)][0][size_t(i)]) -
                                    double(r0.outlets[size_t(Wavetable::kOut)][0][size_t(i)])));
  CHECK(diff > 0.01);
  const std::vector<float>& a = r1.outlets[size_t(Wavetable::kOut)][0];
  const std::vector<float>& b = r0.outlets[size_t(Wavetable::kOut)][0];
  for (int i = switch_at + 4800; i < frames; ++i) {
    CAPTURE(i);
    REQUIRE(pmot::same(a[size_t(i)], b[size_t(i)]));
  }
}

TEST_CASE("wavetable: switching Warp on and off mid-run is click-free") {
  constexpr int frames = 9600;
  constexpr int switch_at = 4800;
  const std::string data = frames_json({sine_frame()});
  auto check_step = [&](float from, float to) {
    WtRun c;
    c.frames = frames;
    c.coarse = float(note_of_hz(101.0));
    c.data_json = data;
    c.warp_model = 2.0f;
    c.warp_amount = from;
    c.warp_amount_sig = LaneSignals(1, std::vector<float>(size_t(frames), from));
    for (int i = switch_at; i < frames; ++i) c.warp_amount_sig->at(0)[size_t(i)] = to;
    const RigResult r = run_wt(c);
    const std::vector<float>& x = r.outlets[size_t(Wavetable::kOut)][0];
    require_clean(x);
    double max_step = 0.0;
    for (int i = switch_at - 64; i < switch_at + 512; ++i)
      max_step = std::max(max_step, std::fabs(double(x[size_t(i + 1)]) - double(x[size_t(i)])));
    CAPTURE(from);
    CAPTURE(to);
    CAPTURE(max_step);
    CHECK(max_step <= 0.12);
  };
  check_step(0.0f, 1.0f);
  check_step(1.0f, 0.0f);
}

TEST_CASE("wavetable: CPU bench at 48 kHz, block 16, Unison 7 with Warp is within 2 percent per Voice") {
  constexpr double seconds = 0.25;
  const int frames = int(seconds * double(kSr));
  ModuleRig rig = ModuleRig::of<Wavetable>(
      RigConfig{.lanes = 16, .block = kBlock, .sample_rate = kSr, .seed = 3});
  rig.set_data(frames_json({saw_frame()}));
  rig.set_param(Wavetable::kFrame, const_lanes(16, frames, 0.0f));
  rig.set_param(Wavetable::kWarpModel, const_lanes(16, frames, 2.0f));
  rig.set_param(Wavetable::kWarpAmount, const_lanes(16, frames, 1.0f));
  rig.set_param(Wavetable::kQuality, const_lanes(16, frames, 0.0f));
  rig.set_param(Wavetable::kCoarse, const_lanes(16, frames, 69.0f));
  rig.set_param(Wavetable::kFine, const_lanes(16, frames, 0.0f));
  rig.set_param(Wavetable::kUnison, const_lanes(16, frames, 7.0f));
  rig.set_param(Wavetable::kDetune, const_lanes(16, frames, 100.0f));
  const double ns = rig.bench(seconds);
  const double pct = percent_of_one_core(ns);
  std::printf("BENCH wavetable-unison7-warp ns_per_lane_second=%.1f percent_one_core_per_voice=%.5f\n",
              ns, pct);
  CHECK(std::isfinite(ns));
  CHECK(ns > 0.0);
#ifndef PMO_MODULE_CHECKS_SANITIZED
  CHECK(pct <= 2.0);
#endif
}

TEST_CASE("wavetable: CPU scaling at the worst setting adds at most 0.45 percent per Voice") {
  constexpr double seconds = 0.1;
  const int frames = int(seconds * double(kSr));
  const std::string data = frames_json({saw_frame()});
  auto total_percent = [&](int lanes) {
    ModuleRig rig = ModuleRig::of<Wavetable>(
        RigConfig{.lanes = lanes, .block = kBlock, .sample_rate = kSr, .seed = 3});
    rig.set_data(data);
    rig.set_param(Wavetable::kFrame, const_lanes(lanes, frames, 511.0f));
    rig.set_param(Wavetable::kWarpModel, const_lanes(lanes, frames, 2.0f));
    rig.set_param(Wavetable::kWarpAmount, const_lanes(lanes, frames, 1.0f));
    rig.set_param(Wavetable::kQuality, const_lanes(lanes, frames, 0.0f));
    rig.set_param(Wavetable::kCoarse, const_lanes(lanes, frames, 69.0f));
    rig.set_param(Wavetable::kFine, const_lanes(lanes, frames, 0.0f));
    rig.set_param(Wavetable::kUnison, const_lanes(lanes, frames, 7.0f));
    rig.set_param(Wavetable::kDetune, const_lanes(lanes, frames, 100.0f));
    const double ns = rig.bench(seconds);
    return percent_of_one_core(ns) * double(lanes);
  };
  const double t16 = total_percent(16);
  const double t128 = total_percent(128);
  const double per_voice = (t128 - t16) / 112.0;
  const double fixed = t16 - per_voice * 16.0;
  std::printf("BENCH wavetable-scaling per_voice=%.6f fixed=%.5f\n", per_voice, fixed);
  CHECK(std::isfinite(t16));
  CHECK(std::isfinite(t128));
  CHECK(t16 > 0.0);
  CHECK(t128 > t16);
#ifndef PMO_MODULE_CHECKS_SANITIZED
  CHECK(per_voice <= 0.45);
#endif
}

TEST_CASE("wavetable: CPU bench at 48 kHz, block 16, 16 Lanes, Clean, Unison 1 is within 0.5 percent per Voice") {
  constexpr int frames = 48000;
  ModuleRig rig = ModuleRig::of<Wavetable>(
      RigConfig{.lanes = 16, .block = kBlock, .sample_rate = kSr, .seed = 3});
  rig.set_data(frames_json({saw_frame()}));
  rig.set_param(Wavetable::kFrame, const_lanes(16, frames, 0.0f));
  rig.set_param(Wavetable::kWarpModel, const_lanes(16, frames, 0.0f));
  rig.set_param(Wavetable::kWarpAmount, const_lanes(16, frames, 0.0f));
  rig.set_param(Wavetable::kQuality, const_lanes(16, frames, 0.0f));
  rig.set_param(Wavetable::kCoarse, const_lanes(16, frames, 69.0f));
  rig.set_param(Wavetable::kFine, const_lanes(16, frames, 0.0f));
  rig.set_param(Wavetable::kUnison, const_lanes(16, frames, 1.0f));
  rig.set_param(Wavetable::kDetune, const_lanes(16, frames, 0.0f));
  const double ns = rig.bench(1.0);
  std::printf("BENCH wavetable ns_per_lane_second=%.1f percent_one_core_per_voice=%.5f\n", ns,
              percent_of_one_core(ns));
  CHECK(std::isfinite(ns));
  CHECK(ns > 0.0);
#ifndef PMO_MODULE_CHECKS_SANITIZED
  CHECK(percent_of_one_core(ns) <= 0.5);
#endif
}

TEST_CASE("wavetable: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical (shared)") {
  check_reset_one_lane_leaves_others_bit_identical<Wavetable>();
}

TEST_CASE("wavetable: unit sine matches the general sine bit for bit") {
  const pmo::f4 two_pi(6.283185307179586f);
  std::vector<float> points = {0.0f, 1e-30f, 1e-8f, 0.25f, 0.4999999f, 0.49999994f,
                               0.49999997f, 0.5f, 0.50000006f, 0.75f, 0.99999994f};
  for (int k = 0; k <= 4096; ++k) points.push_back(float(k) / 4096.0f);
  for (size_t base = 0; base < points.size(); base += 4) {
    alignas(16) float p_l[4];
    for (int l = 0; l < 4; ++l) p_l[l] = points[(base + size_t(l)) % points.size()];
    const pmo::f4 p = pmo::f4::load(p_l);
    const pmo::f4 got = pmo::wavetable::sin_two_pi_unit(p);
    const pmo::f4 want = pmo::math::sin(two_pi * p);
    alignas(16) float g[4];
    alignas(16) float w[4];
    got.store(g);
    want.store(w);
    for (int l = 0; l < 4; ++l) {
      CAPTURE(p_l[l]);
      CHECK(pmot::bits(g[l]) == pmot::bits(w[l]));
    }
  }
}

TEST_CASE("wavetable: SIMD mip selection matches the scalar contract") {
  float max_mix = 0.0f;
  auto check_lane = [&](float inc, int lo, int hi, float mix) {
    const auto ref = pmo::wavetable::mip_selection(inc);
    CAPTURE(inc);
    CAPTURE(lo);
    CAPTURE(hi);
    CAPTURE(mix);
    CHECK(lo == ref.lo);
    const float diff = std::fabs(mix - ref.mix_hi);
    max_mix = std::max(max_mix, diff);
    CHECK(diff <= 5e-5f);
    if (ref.mix_hi > 1e-4f) {
      CHECK(hi == ref.hi);
    } else if (mix == 0.0f) {
      CHECK(hi == ref.hi);
    }
  };
  const float specials[] = {0.0f,          -0.0f,          -0.1f,          1e-6f, 0.00048828125f,
                            0.0006f,       0.001f,         0.05f,          0.06f, 0.0625f,
                            0.249f,        0.25f,          0.2501f,        0.251f, 0.2511f,
                            0.3f,          0.4f,           1.0f,           100.0f};
  for (float inc : specials) {
    alignas(16) float inc_l[4] = {inc, -inc, inc * 0.5f, inc * 2.0f};
    int lo[4];
    int hi[4];
    float mix[4];
    pmo::wavetable::mip_selection4(pmo::f4::load(inc_l), lo, hi, mix);
    for (int l = 0; l < 4; ++l) check_lane(inc_l[l], lo[l], hi[l], mix[l]);
  }
  for (int e = -14; e <= 0; ++e) {
    for (int k = 0; k <= 256; ++k) {
      const float inc = std::ldexp(1.0f, e) * (1.0f + float(k) / 256.0f);
      alignas(16) float inc_l[4] = {inc, -inc, inc * 0.5f, inc * 2.0f};
      int lo[4];
      int hi[4];
      float mix[4];
      pmo::wavetable::mip_selection4(pmo::f4::load(inc_l), lo, hi, mix);
      for (int l = 0; l < 4; ++l) check_lane(inc_l[l], lo[l], hi[l], mix[l]);
    }
  }
  CHECK(max_mix <= 5e-5f);
}

TEST_CASE("wavetable: SIMD warp phase matches the scalar reference") {
  std::vector<float> points;
  for (int k = 0; k < 256; ++k) points.push_back(float(k) / 256.0f);
  points.push_back(0.0f);
  for (int n = 0; n < 16; ++n) {
    points.push_back(float(n) / 16.0f + 1e-5f);
    points.push_back(float(n) / 8.0f);
    points.push_back(float(n) / 3.0f - float(int(float(n) / 3.0f)));
  }
  const float amounts[] = {0.0f, 0.25f, 0.5f, 0.85f, 1.0f, 1.5f};
  const float incs[] = {0.0005f, 0.015f, 0.06f, 0.2f};
  for (int model = 0; model <= 5; ++model) {
    for (float amount : amounts) {
      for (float inc : incs) {
        for (size_t base = 0; base < points.size(); base += 4) {
          alignas(16) float p_l[4];
          for (int l = 0; l < 4; ++l) p_l[l] = points[(base + size_t(l)) % points.size()];
          const pmo::f4 got_f =
              pmo::wavetable::warp_phase_clean4(model, pmo::f4(amount), pmo::f4::load(p_l),
                                                pmo::f4(inc));
          alignas(16) float got[4];
          got_f.store(got);
          for (int l = 0; l < 4; ++l) {
            const float want =
                pmo::wavetable::warp_phase_clean(model, amount, p_l[l], inc);
            CAPTURE(model);
            CAPTURE(amount);
            CAPTURE(inc);
            CAPTURE(p_l[l]);
            CHECK(std::fabs(double(got[l]) - double(want)) <= 1e-4);
          }
        }
      }
    }
  }
}

TEST_CASE("wavetable: SIMD Hermite reads across different Mip tables match scalar reads") {
  const int sizes[4] = {2048, 1024, 512, 256};
  std::vector<std::vector<float>> data(4);
  const float* tables[4];
  for (int l = 0; l < 4; ++l) {
    data[size_t(l)].resize(size_t(sizes[l]));
    for (int i = 0; i < sizes[l]; ++i)
      data[size_t(l)][size_t(i)] =
          float(0.7 * std::sin(2.0 * kPi * double(i) / double(sizes[l])) +
                0.2 * std::cos(6.0 * kPi * double(i) / double(sizes[l]) + 0.3 * l));
    tables[l] = data[size_t(l)].data();
  }
  const int phases_i[4] = {1, 511, 0, sizes[3] - 1};
  alignas(16) float phases[4];
  for (int l = 0; l < 4; ++l) phases[l] = (float(phases_i[l]) + 0.37f) / float(sizes[l]);
  const pmo::f4 got_f =
      pmo::wavetable::hermite_read_lanes4(tables, sizes, pmo::f4::load(phases));
  alignas(16) float got[4];
  got_f.store(got);
  for (int l = 0; l < 4; ++l) {
    const float want = pmo::wavetable::hermite_read(tables[l], sizes[l], phases[l]);
    CAPTURE(l);
    CHECK(std::fabs(double(got[l]) - double(want)) <= 1e-5);
  }
  auto wt = pmo::wavetable::make_wavetable({sine_frame(), saw_frame()});
  const int lo[4] = {0, 2, 5, 9};
  const int hi[4] = {1, 4, 7, 10};
  const float mix[4] = {0.3f, 0.7f, 0.0f, 0.5f};
  const float warped[4] = {0.11f, 0.43f, 0.87f, 0.995f};
  const pmo::f4 clean_f =
      pmo::wavetable::read_frame_clean_lanes4(*wt, 1, lo, hi, mix, pmo::f4::load(warped));
  alignas(16) float clean[4];
  clean_f.store(clean);
  for (int l = 0; l < 4; ++l) {
    const float want = pmo::wavetable::read_frame_clean(*wt, 1, lo[l], hi[l], mix[l], warped[l]);
    CAPTURE(l);
    CHECK(std::fabs(double(clean[l]) - double(want)) <= 2e-5);
  }
}

TEST_CASE("wavetable: high-pitch Clean Warp on the Mip path matches the scalar reference") {
  const std::string data_json = frames_json({sine_frame()});
  auto wt = pmo::wavetable::make_wavetable({sine_frame()});
  for (double hz : {3500.0, 6000.0}) {
    for (int model = 1; model <= 5; ++model) {
      WtRun c;
      c.frames = 2400;
      c.coarse = float(note_of_hz(hz));
      c.data_json = data_json;
      c.warp_model = float(model);
      c.warp_amount = 1.0f;
      c.quality = 0.0f;
      c.unison = 1.0f;
      const RigResult r = run_wt(c);
      const std::vector<float>& out = r.outlets[size_t(Wavetable::kOut)][0];
      const std::vector<float>& ph = r.outlets[size_t(Wavetable::kPhase)][0];
      require_clean(out);
      const float inc = pmo::math::note_to_freq(float(note_of_hz(hz))) / kSr;
      REQUIRE(inc >= 0.06f);
      const float release =
          1.0f - pmo::math::exp2(-1.0f / (0.00025f * 0.6931471805599453f * kSr));
      const int hold_frames = std::max(1, int(kSr * 0.002f));
      float prev_read = 0.0f;
      float peak = 0.0f;
      float hold = 0.0f;
      bool have_prev = false;
      for (int i = 0; i < c.frames; ++i) {
        const float p = ph[size_t(i)];
        const float warped_hard = pmo::wavetable::warp_phase(model, 1.0f, p);
        float slope = std::fabs(inc);
        if (have_prev) {
          float d = warped_hard - prev_read;
          if (d > 0.5f) d -= 1.0f;
          if (d < -0.5f) d += 1.0f;
          slope = std::fabs(d);
        }
        prev_read = warped_hard;
        have_prev = true;
        const bool cond = slope >= peak * 0.95f;
        const float peak_max = slope > peak ? slope : peak;
        const float held = peak * (1.0f - release);
        const float fallback = slope > held ? slope : held;
        const bool hold_pos = hold > 0.0f;
        const float new_peak = cond ? peak_max : (hold_pos ? peak : fallback);
        const float new_hold = cond ? float(hold_frames) : (hold_pos ? hold - 1.0f : hold);
        peak = new_peak;
        hold = new_hold;
        const auto sel = pmo::wavetable::mip_selection(peak);
        const float warped =
            pmo::wavetable::warp_phase_clean(model, 1.0f, p, inc);
        const float want = pmo::wavetable::read_frame_clean(*wt, 0, sel.lo, sel.hi,
                                                            sel.mix_hi, warped);
        CAPTURE(hz);
        CAPTURE(model);
        CAPTURE(i);
        CHECK(std::fabs(double(out[size_t(i)]) - double(want)) <= 5e-4);
      }
    }
  }
}

TEST_CASE("wavetable: a gate Reset during a Warp path fade starts clean") {
  constexpr int frames = 2400;
  const int reset_at = 1100;
  const std::string data = frames_json({sine_frame()});
  WtRun a;
  a.frames = frames;
  a.coarse = float(note_of_hz(440.0));
  a.data_json = data;
  a.warp_model = 2.0f;
  a.warp_amount_sig = LaneSignals(1, std::vector<float>(size_t(frames), 1.0f));
  for (int i = 1000; i < reset_at; ++i) a.warp_amount_sig->at(0)[size_t(i)] = 0.0f;
  a.reset_in = LaneSignals(1, std::vector<float>(size_t(frames), 0.0f));
  a.reset_in->at(0)[size_t(reset_at)] = 1.0f;
  WtRun b = a;
  for (int i = 0; i < reset_at; ++i) b.warp_amount_sig->at(0)[size_t(i)] = 0.0f;
  const RigResult ra = run_wt(a);
  const RigResult rb = run_wt(b);
  require_clean(ra.outlets[size_t(Wavetable::kOut)][0]);
  double diff = 0.0;
  for (int i = reset_at; i < frames; ++i) {
    diff = std::max(diff,
                    std::fabs(double(ra.outlets[size_t(Wavetable::kOut)][0][size_t(i)]) -
                              double(rb.outlets[size_t(Wavetable::kOut)][0][size_t(i)])));
  }
  CAPTURE(diff);
  CHECK(diff <= 1e-6);
}

TEST_CASE("wavetable: module reset clears Warp filter state to match a fresh instance") {
  const std::string data_json = frames_json({sine_frame()});
  auto loaded = Wavetable::load(pmo::Json::parse(data_json), pmo::Setup{kSr, kBlock});
  REQUIRE(loaded != nullptr);
  auto render = [&](WavetableScalar& wt, int blocks) {
    float inlets[5 * 64] = {};
    float params[9 * 64] = {};
    float outlets[2 * 64] = {};
    const int stride = 64;
    auto fill = [&](int idx, float v) {
      for (int i = 0; i < kBlock; ++i) params[idx * stride + i] = v;
    };
    fill(int(Wavetable::kFrame), 0.0f);
    fill(int(Wavetable::kWarpModel), 1.0f);
    fill(int(Wavetable::kWarpAmount), 0.85f);
    fill(int(Wavetable::kQuality), 0.0f);
    fill(int(Wavetable::kCoarse), float(note_of_hz(440.0)));
    fill(int(Wavetable::kFine), 0.0f);
    fill(int(Wavetable::kUnison), 1.0f);
    fill(int(Wavetable::kDetune), 0.0f);
    bool connected[5] = {false, false, false, false, false};
    pmo::LaneBits steady[9];
    for (int i = 0; i < 9; ++i) steady[i] = pmo::kAllLanes;
    pmo::Transport transport;
    pmo::Rng rngs[4];
    for (int l = 0; l < 4; ++l) rngs[l].seed(3, 0, uint32_t(l));
    pmo::GroupSignals signals;
    signals.frames = kBlock;
    signals.connected = connected;
    signals.steady = steady;
    signals.rngs = rngs;
    signals.transport = &transport;
    signals.data = loaded.get();
    pmo::LaneIo io(signals, 0, true, inlets, params, outlets, stride);
    std::vector<float> out;
    for (int b = 0; b < blocks; ++b) {
      wt.process(io);
      for (int i = 0; i < kBlock; ++i) out.push_back(outlets[i]);
    }
    return out;
  };
  WavetableScalar warmed;
  warmed.prepare(pmo::Setup{kSr, kBlock});
  warmed.reset();
  const std::vector<float> pre = render(warmed, 4);
  REQUIRE(pre.size() == 4 * kBlock);
  warmed.reset();
  const std::vector<float> after_reset = render(warmed, 8);
  WavetableScalar fresh;
  fresh.prepare(pmo::Setup{kSr, kBlock});
  fresh.reset();
  const std::vector<float> ref = render(fresh, 8);
  REQUIRE(after_reset.size() == ref.size());
  double diff = 0.0;
  for (size_t i = 0; i < ref.size(); ++i)
    diff = std::max(diff, std::fabs(double(after_reset[i]) - double(ref[i])));
  CAPTURE(diff);
  CHECK(diff <= 1e-6);
}
