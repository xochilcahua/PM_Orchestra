// SPDX-License-Identifier: GPL-3.0-or-later
#include "wavetable.h"

#include <nlohmann/json.hpp>
#include <pocketfft_hdronly.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstring>
#include <fstream>
#include <mutex>
#include <stdexcept>
#include <string_view>

namespace pmo::wavetable {
namespace {

constexpr double kPi = 3.14159265358979323846;

uint16_t read_u16(const uint8_t* p) {
  return uint16_t(uint16_t(p[0]) | (uint16_t(p[1]) << 8));
}
uint32_t read_u32(const uint8_t* p) {
  return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) |
         (uint32_t(p[3]) << 24);
}
bool is_pow2(int n) { return n > 0 && (n & (n - 1)) == 0; }

using cplx = std::complex<double>;

std::vector<cplx> rfft_of(const std::vector<double>& in, int n) {
  std::vector<cplx> out;
  out.resize(size_t(n / 2 + 1));
  pocketfft::r2c(pocketfft::shape_t{size_t(n)}, pocketfft::stride_t{ptrdiff_t(sizeof(double))},
                 pocketfft::stride_t{ptrdiff_t(sizeof(cplx))}, size_t(0), pocketfft::FORWARD,
                 in.data(), out.data(), 1.0);
  return out;
}

std::vector<double> irfft_of(const std::vector<cplx>& spec, int n) {
  std::vector<double> out;
  out.resize(size_t(n));
  pocketfft::c2r(pocketfft::shape_t{size_t(n)}, pocketfft::stride_t{ptrdiff_t(sizeof(cplx))},
                 pocketfft::stride_t{ptrdiff_t(sizeof(double))}, size_t(0),
                 pocketfft::BACKWARD, spec.data(), out.data(), 1.0 / double(n));
  return out;
}

std::vector<float> resample_bandlimited(const std::vector<float>& src) {
  const int n = int(src.size());
  if (n == kFrameSize) return src;
  std::vector<double> in(src.begin(), src.end());
  const auto spec = rfft_of(in, n);
  std::vector<cplx> target(size_t(kFrameSize / 2 + 1), cplx(0.0, 0.0));
  const double scale = double(kFrameSize) / double(n);
  const int max_interior = std::min(n / 2, kFrameSize / 2 - 1);
  for (int k = 0; k <= max_interior; ++k) {
    cplx v = spec[size_t(k)] * scale;
    if ((n & 1) == 0 && k == n / 2 && n < kFrameSize) v *= 0.5;
    target[size_t(k)] = v;
  }
  if (n > kFrameSize) {
    const int nyq = kFrameSize / 2;
    target[size_t(nyq)] = cplx(spec[size_t(nyq)].real() * 2.0 * scale, 0.0);
  }
  const auto time = irfft_of(target, kFrameSize);
  std::vector<float> out;
  out.resize(size_t(kFrameSize));
  for (int i = 0; i < kFrameSize; ++i) out[size_t(i)] = float(time[size_t(i)]);
  return out;
}

void build_mips_frame(WavetableData& data, int f, std::vector<float>& level0) {
  using fcplx = std::complex<float>;
  float* base = data.mip.data() + size_t(f) * size_t(kMipFloatsPerFrame);
  float* l0 = base + kLevelOffsets[0];
  std::memcpy(l0, level0.data(), sizeof(float) * size_t(kFrameSize));
  l0[-1] = l0[kFrameSize - 1];
  l0[kFrameSize] = l0[0];
  l0[kFrameSize + 1] = l0[1];
  l0[kFrameSize + 2] = l0[2];
  f4* cubic = data.cubic.data() + size_t(f) * size_t(kFrameSize);
  for (int i = 0; i < kFrameSize; ++i) {
    const double c = (double(l0[i + 1]) - double(l0[i - 1])) * 0.5;
    const double v = double(l0[i]) - double(l0[i + 1]);
    const double c3 = c + 2.0 * v + (double(l0[i + 2]) - double(l0[i])) * 0.5;
    const double c2 = -(c + v + c3);
    alignas(16) const float row[4] = {
        float(double(l0[i]) + 0.5 * c + 0.25 * c2 + 0.125 * c3),
        float(c + c2 + 0.75 * c3),
        float(c2 + 1.5 * c3),
        float(c3),
    };
    cubic[i] = f4::load(row);
  }
  std::vector<float>().swap(level0);
  std::vector<fcplx> spec(size_t(kFrameSize / 2 + 1));
  pocketfft::r2c(pocketfft::shape_t{size_t(kFrameSize)}, pocketfft::stride_t{ptrdiff_t(sizeof(float))},
                 pocketfft::stride_t{ptrdiff_t(sizeof(fcplx))}, size_t(0), pocketfft::FORWARD,
                 l0, spec.data(), 1.0f);
  for (int lvl = 1; lvl < kLevels; ++lvl) {
    const int size = kLevelSizes[lvl];
    const int harm = kLevelHarmonics[lvl];
    std::vector<fcplx> target(size_t(size / 2 + 1), fcplx(0.0f, 0.0f));
    const float scale = float(size) / float(kFrameSize);
    const int kmax = std::min(harm, size / 2);
    for (int k = 0; k <= kmax; ++k) target[size_t(k)] = spec[size_t(k)] * scale;
    float* dst = base + kLevelOffsets[lvl];
    pocketfft::c2r(pocketfft::shape_t{size_t(size)}, pocketfft::stride_t{ptrdiff_t(sizeof(fcplx))},
                   pocketfft::stride_t{ptrdiff_t(sizeof(float))}, size_t(0), pocketfft::BACKWARD,
                   target.data(), dst, 1.0f / float(size));
    if (lvl == kLevels - 1) {
      dst[-1] = dst[size - 1];
      dst[size] = dst[0];
      dst[size + 1] = dst[1];
      dst[size + 2] = dst[2];
    }
  }
}

}

std::vector<float> generated_frame(int kind, int frame_index, int frame_count) {
  const double t = frame_count > 1 ? double(frame_index) / double(frame_count - 1) : 0.0;
  constexpr int kSize = 2048;
  constexpr int kHarm = 256;
  std::vector<float> out(size_t(kSize), 0.0f);
  std::vector<double> amp(size_t(kHarm + 1), 0.0);
  std::vector<double> phase(size_t(kHarm + 1), 0.0);
  auto saw_amp = [](int k) { return -(2.0 / kPi) / double(k); };
  auto square_amp = [](int k) { return (k % 2 == 1) ? (4.0 / kPi) / double(k) : 0.0; };
  switch (kind) {
    case kSineToSaw:
      for (int k = 1; k <= kHarm; ++k) amp[size_t(k)] = (k == 1 ? (1.0 - t) : 0.0) + t * saw_amp(k);
      break;
    case kSineToSquare:
      for (int k = 1; k <= kHarm; ++k)
        amp[size_t(k)] = (k == 1 ? (1.0 - t) : 0.0) + t * square_amp(k);
      break;
    case kPwm: {
      const double duty = 0.05 + 0.9 * t;
      for (int k = 1; k <= kHarm; ++k) {
        amp[size_t(k)] = (2.0 / (kPi * double(k))) * std::sin(kPi * double(k) * duty);
        phase[size_t(k)] = kPi * double(k) * duty;
      }
      break;
    }
    case kHarmonicLadder: {
      const double decay = 4.0 + 120.0 * t;
      for (int k = 1; k <= kHarm; ++k)
        amp[size_t(k)] = (k == 1 ? (1.0 - t) : 0.0) +
                         t * std::exp(-double(k) / decay) / std::sqrt(double(k));
      break;
    }
    case kFormants: {
      const double c1 = 3.0 + 5.0 * t;
      const double c2 = 10.0 + 14.0 * t;
      const double c3 = 22.0 + 30.0 * t;
      for (int k = 1; k <= kHarm; ++k) {
        const double dk = double(k);
        amp[size_t(k)] = std::exp(-std::pow((dk - c1) / 2.5, 2.0)) +
                         0.7 * std::exp(-std::pow((dk - c2) / 4.0, 2.0)) +
                         0.45 * std::exp(-std::pow((dk - c3) / 6.0, 2.0)) +
                         0.12 * std::exp(-dk / 40.0);
      }
      amp[1] += 0.3;
      break;
    }
    case kSteppedTriangle: {
      const double steps = 8.0;
      const double st = std::floor(t * steps) / steps;
      for (int k = 1; k <= kHarm; ++k) {
        double tri = 0.0;
        if (k % 2 == 1) {
          const int m = (k - 1) / 2;
          const double sgn = (m % 2 == 0) ? 1.0 : -1.0;
          tri = sgn * (8.0 / (kPi * kPi)) / double(k * k);
        }
        amp[size_t(k)] = (k == 1 ? (1.0 - st) : 0.0) + st * tri;
      }
      break;
    }
    case kSyncSweep: {
      const double kc = 2.0 + 46.0 * t;
      for (int k = 1; k <= kHarm; ++k) {
        const double dk = double(k);
        amp[size_t(k)] = saw_amp(k) * 0.35 +
                         (1.0 / dk) * std::exp(-std::pow((dk - kc) / 3.0, 2.0));
      }
      break;
    }
    default:
      amp[1] = 1.0;
      break;
  }
  for (int k = 1; k <= kHarm; ++k) {
    if (amp[size_t(k)] == 0.0) continue;
    const double step = 2.0 * kPi * double(k) / double(kSize);
    double c = std::cos(phase[size_t(k)]);
    double s = std::sin(phase[size_t(k)]);
    const double dc = std::cos(step);
    const double ds = std::sin(step);
    for (int i = 0; i < kSize; ++i) {
      out[size_t(i)] = float(double(out[size_t(i)]) + amp[size_t(k)] * s);
      const double nc = c * dc - s * ds;
      const double ns = c * ds + s * dc;
      c = nc;
      s = ns;
      if ((i & 255) == 255) {
        const double norm = std::sqrt(c * c + s * s);
        if (norm > 0.0) {
          c /= norm;
          s /= norm;
        }
      }
    }
  }
  double peak = 0.0;
  for (float v : out) peak = std::max(peak, double(std::fabs(v)));
  if (peak > 0.95) {
    const float g = float(0.95 / peak);
    for (float& v : out) v *= g;
  }
  return out;
}

namespace {

int hex_digit(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

std::vector<uint8_t> decode_hex(const std::string& text) {
  if (text.size() % 2 != 0) throw std::runtime_error("wavetable: hex data has odd length");
  std::vector<uint8_t> out;
  out.reserve(text.size() / 2);
  for (size_t i = 0; i < text.size(); i += 2) {
    const int hi = hex_digit(text[i]);
    const int lo = hex_digit(text[i + 1]);
    if (hi < 0 || lo < 0) throw std::runtime_error("wavetable: hex data has invalid characters");
    out.push_back(uint8_t((hi << 4) | lo));
  }
  return out;
}

}

int16_t pcm16_from_float(float value) {
  if (!(value == value)) return 0;
  double scaled = std::round(double(value) * 32768.0);
  if (scaled > 32767.0) scaled = 32767.0;
  if (scaled < -32768.0) scaled = -32768.0;
  return int16_t(scaled);
}

float float_from_pcm16(int16_t value) { return float(double(value) / 32768.0); }

std::string base64_encode(std::span<const uint8_t> bytes) {
  static constexpr char kAlphabet[] =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  out.reserve(((bytes.size() + 2) / 3) * 4);
  for (size_t i = 0; i < bytes.size(); i += 3) {
    const uint32_t b0 = bytes[i];
    const uint32_t b1 = i + 1 < bytes.size() ? bytes[i + 1] : 0u;
    const uint32_t b2 = i + 2 < bytes.size() ? bytes[i + 2] : 0u;
    const uint32_t v = (b0 << 16) | (b1 << 8) | b2;
    out.push_back(kAlphabet[(v >> 18) & 63u]);
    out.push_back(kAlphabet[(v >> 12) & 63u]);
    out.push_back(i + 1 < bytes.size() ? kAlphabet[(v >> 6) & 63u] : '=');
    out.push_back(i + 2 < bytes.size() ? kAlphabet[v & 63u] : '=');
  }
  return out;
}

namespace {

int base64_digit(char c) {
  if (c >= 'A' && c <= 'Z') return c - 'A';
  if (c >= 'a' && c <= 'z') return c - 'a' + 26;
  if (c >= '0' && c <= '9') return c - '0' + 52;
  if (c == '+') return 62;
  if (c == '/') return 63;
  return -1;
}

}

std::vector<uint8_t> base64_decode(std::string_view text) {
  if (text.size() % 4 != 0) throw std::runtime_error("wavetable: pcm16 base64 length is invalid");
  std::vector<uint8_t> out;
  out.reserve((text.size() / 4) * 3);
  for (size_t i = 0; i < text.size(); i += 4) {
    const char c0 = text[i], c1 = text[i + 1], c2 = text[i + 2], c3 = text[i + 3];
    const int d0 = base64_digit(c0);
    const int d1 = base64_digit(c1);
    const bool pad2 = c2 == '=';
    const bool pad3 = c3 == '=';
    const int d2 = pad2 ? 0 : base64_digit(c2);
    const int d3 = pad3 ? 0 : base64_digit(c3);
    if (d0 < 0 || d1 < 0 || d2 < 0 || d3 < 0 || (pad2 && !pad3))
      throw std::runtime_error("wavetable: pcm16 base64 has invalid characters");
    if ((pad2 || pad3) && i + 4 != text.size())
      throw std::runtime_error("wavetable: pcm16 base64 padding is not at the end");
    const uint32_t v = (uint32_t(d0) << 18) | (uint32_t(d1) << 12) | (uint32_t(d2) << 6) | uint32_t(d3);
    out.push_back(uint8_t((v >> 16) & 255u));
    if (!pad2) out.push_back(uint8_t((v >> 8) & 255u));
    if (!pad3) out.push_back(uint8_t(v & 255u));
  }
  return out;
}

Json encode_pcm16(const WavetableData& data) {
  if (data.frames < 1 || data.frames > kMaxFrames)
    throw std::runtime_error("wavetable: Frame count is outside 1 to 512");
  std::vector<uint8_t> bytes;
  bytes.reserve(size_t(data.frames) * size_t(kFrameSize) * 2);
  for (int f = 0; f < data.frames; ++f)
    for (int i = 0; i < kFrameSize; ++i) {
      const uint16_t u = uint16_t(pcm16_from_float(data.level0(f, i)));
      bytes.push_back(uint8_t(u & 0xFF));
      bytes.push_back(uint8_t((u >> 8) & 0xFF));
    }
  Json doc = Json::object();
  doc["pcm16"] = base64_encode(bytes);
  doc["frame_count"] = data.frames;
  doc["frame_length"] = kFrameSize;
  return doc;
}

std::shared_ptr<const WavetableData> make_wavetable(const std::vector<std::vector<float>>& frames) {
  if (frames.empty() || frames.size() > size_t(kMaxFrames))
    throw std::runtime_error("wavetable: Frame count is outside 1 to 512");
  const size_t len = frames[0].size();
  if (len < 2) throw std::runtime_error("wavetable: a Frame has fewer than 2 samples");
  for (const auto& f : frames) {
    if (f.size() != len)
      throw std::runtime_error("wavetable: Frames have different lengths");
    for (float v : f)
      if (!std::isfinite(v))
        throw std::runtime_error("wavetable: a Frame contains a non-finite sample");
  }
  auto data = std::make_shared<WavetableData>();
  data->frames = int(frames.size());
  data->source_size = int(len);
  data->mip.assign(size_t(data->frames) * size_t(kMipFloatsPerFrame), 0.0f);
  data->cubic.resize(size_t(data->frames) * size_t(kFrameSize));
  for (int f = 0; f < data->frames; ++f) {
    std::vector<float> level0 = resample_bandlimited(frames[size_t(f)]);
    build_mips_frame(*data, f, level0);
  }
  return data;
}

std::shared_ptr<const WavetableData> parse_wt(std::span<const uint8_t> bytes) {
  if (bytes.size() < 12 || std::memcmp(bytes.data(), "vawt", 4) != 0)
    throw std::runtime_error("wavetable: not a Surge .wt file (bad magic)");
  const uint32_t wave_size = read_u32(bytes.data() + 4);
  const uint32_t waves = read_u16(bytes.data() + 8);
  const uint32_t flags = read_u16(bytes.data() + 10);
  if (!is_pow2(int(wave_size)) || wave_size < 2 || wave_size > 4096)
    throw std::runtime_error("wavetable: .wt wave size is outside 2 to 4096 or not a power of two");
  if (waves < 1 || waves > 512)
    throw std::runtime_error("wavetable: .wt wave count is outside 1 to 512");
  const bool int16 = (flags & 4) != 0;
  const size_t stride = int16 ? 2 : 4;
  const size_t need = 12 + size_t(waves) * size_t(wave_size) * stride;
  if (bytes.size() < need)
    throw std::runtime_error("wavetable: .wt data is truncated");
  const double scale = int16 ? ((flags & 8) ? (1.0 / 32768.0) : (1.0 / 16384.0)) : 1.0;
  std::vector<std::vector<float>> frames;
  frames.reserve(waves);
  for (uint32_t w = 0; w < waves; ++w) {
    std::vector<float> f(wave_size);
    const uint8_t* p = bytes.data() + 12 + size_t(w) * size_t(wave_size) * stride;
    for (uint32_t i = 0; i < wave_size; ++i) {
      if (int16) {
        const uint16_t u = read_u16(p + 2 * size_t(i));
        int16_t s;
        std::memcpy(&s, &u, 2);
        f[i] = float(double(s) * scale);
      } else {
        const uint32_t u = read_u32(p + 4 * size_t(i));
        float v;
        std::memcpy(&v, &u, 4);
        f[i] = v;
      }
    }
    frames.push_back(std::move(f));
  }
  return make_wavetable(frames);
}

std::shared_ptr<const WavetableData> parse_wav(std::span<const uint8_t> bytes, int frame_length) {
  if (bytes.size() < 12 || std::memcmp(bytes.data(), "RIFF", 4) != 0 ||
      std::memcmp(bytes.data() + 8, "WAVE", 4) != 0)
    throw std::runtime_error("wavetable: not a .wav file (bad RIFF/WAVE magic)");
  bool have_fmt = false;
  bool have_data = false;
  uint16_t format = 0;
  uint16_t channels = 0;
  uint16_t bits = 0;
  std::span<const uint8_t> data;
  int clm_length = -1;
  size_t pos = 12;
  while (pos + 8 <= bytes.size()) {
    const uint8_t* p = bytes.data() + pos;
    const uint32_t chunk_size = read_u32(p + 4);
    const size_t payload = pos + 8;
    if (payload + size_t(chunk_size) > bytes.size())
      throw std::runtime_error("wavetable: .wav chunk is truncated");
    if (std::memcmp(p, "fmt ", 4) == 0) {
      if (chunk_size < 16) throw std::runtime_error("wavetable: .wav fmt chunk is too small");
      format = read_u16(bytes.data() + payload);
      channels = read_u16(bytes.data() + payload + 2);
      bits = read_u16(bytes.data() + payload + 14);
      have_fmt = true;
    } else if (std::memcmp(p, "data", 4) == 0) {
      data = bytes.subspan(payload, chunk_size);
      have_data = true;
    } else if (std::memcmp(p, "clm ", 4) == 0) {
      if (chunk_size < 4) throw std::runtime_error("wavetable: .wav clm chunk is too small");
      const uint32_t v = read_u32(bytes.data() + payload);
      if (v < 2 || v > 16384)
        throw std::runtime_error("wavetable: .wav clm Frame length is outside 2 to 16384");
      clm_length = int(v);
    }
    pos = payload + size_t(chunk_size) + (chunk_size % 2);
  }
  if (!have_fmt) throw std::runtime_error("wavetable: .wav has no fmt chunk");
  if (!have_data) throw std::runtime_error("wavetable: .wav has no data chunk");
  if (channels != 1) throw std::runtime_error("wavetable: .wav must be mono");
  const bool ok_pcm = format == 1 && (bits == 16 || bits == 24);
  const bool ok_float = format == 3 && bits == 32;
  if (!ok_pcm && !ok_float)
    throw std::runtime_error("wavetable: .wav must be mono 16-bit, 24-bit or float32");
  const int effective = clm_length >= 0 ? clm_length : frame_length;
  if (effective < 2 || effective > 16384)
    throw std::runtime_error("wavetable: Frame Length is outside 2 to 16384");
  const size_t bytes_per = size_t(bits / 8);
  const size_t samples = data.size() / bytes_per;
  const size_t frames_count = samples / size_t(effective);
  if (frames_count == 0)
    throw std::runtime_error("wavetable: .wav is shorter than one Frame");
  if (frames_count > size_t(kMaxFrames))
    throw std::runtime_error("wavetable: .wav holds more than 512 Frames");
  std::vector<std::vector<float>> frames;
  frames.reserve(frames_count);
  for (size_t fr = 0; fr < frames_count; ++fr) {
    std::vector<float> f;
    f.resize(size_t(effective));
    for (int i = 0; i < effective; ++i) {
      const uint8_t* p = data.data() + (fr * size_t(effective) + size_t(i)) * bytes_per;
      if (bits == 16) {
        const uint16_t u = read_u16(p);
        int16_t s;
        std::memcpy(&s, &u, 2);
        f[size_t(i)] = float(double(s) / 32768.0);
      } else if (bits == 24) {
        int32_t s = int32_t(p[0]) | (int32_t(p[1]) << 8) | (int32_t(p[2]) << 16);
        if (s & 0x800000) s -= 0x1000000;
        f[size_t(i)] = float(double(s) / 8388608.0);
      } else {
        const uint32_t u = read_u32(p);
        float v;
        std::memcpy(&v, &u, 4);
        f[size_t(i)] = v;
      }
    }
    frames.push_back(std::move(f));
  }
  return make_wavetable(frames);
}

std::vector<std::vector<float>> generated_frames(int kind) {
  const int count = kind == kSteppedTriangle ? 16 : 64;
  std::vector<std::vector<float>> out;
  out.reserve(size_t(count));
  for (int i = 0; i < count; ++i) out.push_back(generated_frame(kind, i, count));
  return out;
}

namespace {

const std::vector<std::vector<float>>& kept_generated_frames(int kind) {
  static std::array<std::once_flag, kGeneratedKindCount> made;
  static std::array<std::vector<std::vector<float>>, kGeneratedKindCount> frames;
  std::call_once(made.at(size_t(kind)), [&] { frames[size_t(kind)] = generated_frames(kind); });
  return frames[size_t(kind)];
}

}

const char* generated_filename(int kind) {
  switch (kind) {
    case kSineToSaw:
      return "sine_to_saw.wt";
    case kSineToSquare:
      return "sine_to_square.wt";
    case kPwm:
      return "pwm.wt";
    case kHarmonicLadder:
      return "harmonic_ladder.wt";
    case kFormants:
      return "formants.wt";
    case kSteppedTriangle:
      return "stepped_triangle.wt";
    case kSyncSweep:
      return "sync_sweep.wt";
    default:
      return "sine_to_saw.wt";
  }
}

bool write_wt_file(const std::string& path, const std::vector<std::vector<float>>& frames) {
  if (frames.empty() || frames.size() > size_t(kMaxFrames)) return false;
  const size_t size = frames[0].size();
  if (!is_pow2(int(size)) || size < 2 || size > 4096) return false;
  for (const auto& f : frames)
    if (f.size() != size) return false;
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if (!out) return false;
  auto put_u16 = [&](uint16_t v) {
    const uint8_t b[2] = {uint8_t(v & 0xFF), uint8_t((v >> 8) & 0xFF)};
    out.write(reinterpret_cast<const char*>(b), 2);
  };
  auto put_u32 = [&](uint32_t v) {
    uint8_t b[4];
    for (int i = 0; i < 4; ++i) b[i] = uint8_t((v >> (8 * i)) & 0xFF);
    out.write(reinterpret_cast<const char*>(b), 4);
  };
  out.write("vawt", 4);
  put_u32(uint32_t(size));
  put_u16(uint16_t(frames.size()));
  put_u16(0);
  for (const auto& f : frames)
    for (float v : f) {
      uint32_t u;
      std::memcpy(&u, &v, 4);
      put_u32(u);
    }
  return bool(out);
}

namespace {

std::vector<std::vector<float>> factory_frames(const FactoryTable& table) {
  if (table.generated_kind >= 0) return kept_generated_frames(table.generated_kind);
  std::vector<std::vector<float>> frames;
  frames.reserve(size_t(table.frames));
  for (int f = 0; f < table.frames; ++f) {
    std::vector<float> frame(static_cast<size_t>(table.frame_length));
    for (int i = 0; i < table.frame_length; ++i)
      frame[size_t(i)] =
          float_from_pcm16(table.pcm[size_t(f) * size_t(table.frame_length) + size_t(i)]);
    frames.push_back(std::move(frame));
  }
  return frames;
}

}

std::shared_ptr<const WavetableData> WavetableScalar::load(const pmo::Json& data, const pmo::Setup&) {
  if (!data.is_object()) throw std::runtime_error("wavetable: data must be an object");
  if (data.contains("factory")) {
    if (!data.at("factory").is_string())
      throw std::runtime_error("wavetable: factory must be text");
    const std::string name = data.at("factory").get<std::string>();
    for (const FactoryTable& table : factory_tables())
      if (name == table.name) return make_wavetable(factory_frames(table));
    throw std::runtime_error("wavetable: unknown factory Wavetable \"" + name + "\"");
  }
  if (data.contains("pcm16")) {
    if (!data.at("pcm16").is_string()) throw std::runtime_error("wavetable: pcm16 must be text");
    if (!data.contains("frame_count") || !data.at("frame_count").is_number() ||
        std::floor(data.at("frame_count").get<double>()) != data.at("frame_count").get<double>() ||
        data.at("frame_count").get<double>() < 1.0 || data.at("frame_count").get<double>() > 512.0)
      throw std::runtime_error("wavetable: pcm16 frame_count must be an integer from 1 to 512");
    if (!data.contains("frame_length") || !data.at("frame_length").is_number() ||
        std::floor(data.at("frame_length").get<double>()) != data.at("frame_length").get<double>() ||
        data.at("frame_length").get<double>() < 2.0 || data.at("frame_length").get<double>() > 16384.0)
      throw std::runtime_error("wavetable: pcm16 frame_length must be an integer from 2 to 16384");
    const int frame_count = int(data.at("frame_count").get<double>());
    const int frame_length = int(data.at("frame_length").get<double>());
    const std::vector<uint8_t> bytes = base64_decode(data.at("pcm16").get<std::string>());
    if (bytes.size() != size_t(frame_count) * size_t(frame_length) * 2)
      throw std::runtime_error("wavetable: pcm16 size does not match frame_count and frame_length");
    std::vector<std::vector<float>> frames;
    frames.reserve(size_t(frame_count));
    for (int f = 0; f < frame_count; ++f) {
      std::vector<float> frame(static_cast<size_t>(frame_length));
      for (int i = 0; i < frame_length; ++i) {
        const size_t at = (size_t(f) * size_t(frame_length) + size_t(i)) * 2;
        const uint16_t u = uint16_t(uint16_t(bytes[at]) | (uint16_t(bytes[at + 1]) << 8));
        int16_t s;
        std::memcpy(&s, &u, 2);
        frame[size_t(i)] = float_from_pcm16(s);
      }
      frames.push_back(std::move(frame));
    }
    return make_wavetable(frames);
  }
  if (data.contains("frames")) {
    const auto& arr = data.at("frames");
    if (!arr.is_array() || arr.empty() || arr.size() > size_t(kMaxFrames))
      throw std::runtime_error("wavetable: frames must hold 1 to 512 Frames");
    std::vector<std::vector<float>> frames;
    frames.reserve(arr.size());
    for (const auto& fr : arr) {
      if (!fr.is_array() || fr.size() < 2)
        throw std::runtime_error("wavetable: each Frame needs at least 2 samples");
      std::vector<float> f;
      f.reserve(fr.size());
      for (const auto& v : fr) {
        if (!v.is_number()) throw std::runtime_error("wavetable: Frame samples must be numbers");
        f.push_back(v.get<float>());
      }
      frames.push_back(std::move(f));
    }
    return make_wavetable(frames);
  }
  if (data.contains("wt_hex")) {
    if (!data.at("wt_hex").is_string()) throw std::runtime_error("wavetable: wt_hex must be text");
    return parse_wt(decode_hex(data.at("wt_hex").get<std::string>()));
  }
  if (data.contains("wav_hex")) {
    if (!data.at("wav_hex").is_string()) throw std::runtime_error("wavetable: wav_hex must be text");
    int frame_length = 2048;
    if (data.contains("frame_length")) {
      if (!data.at("frame_length").is_number())
        throw std::runtime_error("wavetable: frame_length must be a number");
      const double raw = data.at("frame_length").get<double>();
      if (!std::isfinite(raw) || raw < 2.0 || raw > 16384.0 || std::floor(raw) != raw)
        throw std::runtime_error("wavetable: frame_length must be an integer from 2 to 16384");
      frame_length = int(raw);
    }
    return parse_wav(decode_hex(data.at("wav_hex").get<std::string>()), frame_length);
  }
  throw std::runtime_error("wavetable: data has no frames");
}

PMO_MODULE(Wavetable);

}
