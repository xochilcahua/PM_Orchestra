// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/analyze/wav.h>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>

namespace pmo::analyze {
namespace {

bool fail(std::string* err, const std::string& m) {
  if (err) *err = m;
  return false;
}
uint32_t rd32(const uint8_t* p) { return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24); }
uint16_t rd16(const uint8_t* p) { return uint16_t(p[0] | (p[1] << 8)); }
void w16(std::vector<uint8_t>& b, uint32_t v) { b.push_back(uint8_t(v)); b.push_back(uint8_t(v >> 8)); }
void w32(std::vector<uint8_t>& b, uint32_t v) { for (int i = 0; i < 4; ++i) b.push_back(uint8_t(v >> (8 * i))); }
void wtag(std::vector<uint8_t>& b, const char* t) { b.insert(b.end(), t, t + 4); }

}

bool read_wav(const std::string& path, Audio& out, std::string* err) {
  std::ifstream f(path, std::ios::binary);
  if (!f) return fail(err, "cannot open " + path);
  std::vector<uint8_t> b((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  if (b.size() < 12 || std::memcmp(b.data(), "RIFF", 4) != 0 || std::memcmp(b.data() + 8, "WAVE", 4) != 0)
    return fail(err, path + ": not a RIFF/WAVE file");
  uint16_t tag = 0, nch = 0, bits = 0;
  uint32_t sr = 0;
  bool have_fmt = false;
  size_t pos = 12;
  while (pos + 8 <= b.size()) {
    const uint32_t n = rd32(&b[pos + 4]);
    const size_t body = pos + 8;
    const size_t avail = b.size() - body;
    if (std::memcmp(&b[pos], "fmt ", 4) == 0) {
      if (n < 16 || avail < 16) return fail(err, path + ": bad fmt chunk");
      tag = rd16(&b[body]); nch = rd16(&b[body + 2]); sr = rd32(&b[body + 4]); bits = rd16(&b[body + 14]);
      if (tag == 0xFFFE && n >= 26 && avail >= 26) tag = rd16(&b[body + 24]);
      have_fmt = true;
    } else if (std::memcmp(&b[pos], "data", 4) == 0) {
      if (!have_fmt) return fail(err, path + ": data chunk before fmt chunk");
      if (nch == 0 || sr == 0) return fail(err, path + ": bad channel count or sample rate");
      const bool pcm = tag == 1 && (bits == 16 || bits == 24);
      const bool flt = tag == 3 && bits == 32;
      if (!pcm && !flt) return fail(err, path + ": unsupported sample format");
      const size_t len = std::min<size_t>(n, avail);
      const size_t bps = bits / 8, frames = len / (bps * nch);
      out.sample_rate = double(sr);
      out.channels.assign(nch, std::vector<float>(frames));
      const uint8_t* p = &b[body];
      for (size_t i = 0; i < frames; ++i)
        for (size_t c = 0; c < nch; ++c, p += bps) {
          float v;
          if (flt) { uint32_t u = rd32(p); std::memcpy(&v, &u, 4); }
          else if (bits == 16) v = float(int16_t(rd16(p))) * (1.0f / 32768.0f);
          else {
            int32_t s = int32_t(uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16));
            if (s & 0x800000) s -= 0x1000000;
            v = float(s) * (1.0f / 8388608.0f);
          }
          out.channels[c][i] = v;
        }
      return true;
    }
    pos = body + n + (n & 1);
  }
  return fail(err, path + ": no data chunk");
}

bool write_wav(const std::string& path, const Audio& in, WavFormat fmt, std::string* err) {
  const size_t nch = in.channels.size();
  if (nch == 0 || nch > 65535) return fail(err, "need 1 or more channels");
  const size_t frames = in.channels[0].size();
  for (auto& c : in.channels) if (c.size() != frames) return fail(err, "channels differ in length");
  const unsigned bits = fmt == WavFormat::Pcm16 ? 16 : fmt == WavFormat::Pcm24 ? 24 : 32;
  const size_t bps = bits / 8, payload = frames * nch * bps;
  if (payload > 0xFFFFFFFFull - 36) return fail(err, "file too large for WAV");
  const uint32_t sr = uint32_t(std::llround(in.sample_rate));
  std::vector<uint8_t> b;
  b.reserve(44 + payload);
  wtag(b, "RIFF"); w32(b, uint32_t(36 + payload)); wtag(b, "WAVE");
  wtag(b, "fmt "); w32(b, 16); w16(b, fmt == WavFormat::Float32 ? 3 : 1); w16(b, uint32_t(nch)); w32(b, sr);
  w32(b, uint32_t(sr * nch * bps)); w16(b, uint32_t(nch * bps)); w16(b, bits);
  wtag(b, "data"); w32(b, uint32_t(payload));
  for (size_t i = 0; i < frames; ++i)
    for (size_t c = 0; c < nch; ++c) {
      float v = in.channels[c][i];
      if (fmt != WavFormat::Float32 && !(v == v)) v = 0.0f;
      if (fmt == WavFormat::Float32) { uint32_t u; std::memcpy(&u, &v, 4); w32(b, u); }
      else if (fmt == WavFormat::Pcm16) {
        double s = std::nearbyint(double(v) * 32768.0);
        s = s > 32767.0 ? 32767.0 : (s < -32768.0 ? -32768.0 : s);
        w16(b, uint16_t(int16_t(s)));
      } else {
        double s = std::nearbyint(double(v) * 8388608.0);
        s = s > 8388607.0 ? 8388607.0 : (s < -8388608.0 ? -8388608.0 : s);
        const uint32_t u = uint32_t(int32_t(s));
        b.push_back(uint8_t(u)); b.push_back(uint8_t(u >> 8)); b.push_back(uint8_t(u >> 16));
      }
    }
  std::ofstream f(path, std::ios::binary);
  if (!f) return fail(err, "cannot create " + path);
  f.write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size()));
  if (!f) return fail(err, "write failed: " + path);
  return true;
}

}
