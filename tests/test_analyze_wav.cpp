// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/analyze/wav.h>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <limits>
#include <vector>

#include "support/synth.h"

using namespace pmo::analyze;

namespace {

void put16(std::vector<uint8_t>& b, uint16_t v) { b.push_back(v & 255); b.push_back(v >> 8); }
void put32(std::vector<uint8_t>& b, uint32_t v) { for (int i = 0; i < 4; ++i) b.push_back((v >> (8 * i)) & 255); }
void tag(std::vector<uint8_t>& b, const char* t) { b.insert(b.end(), t, t + 4); }

void save(const std::string& path, const std::vector<uint8_t>& b) {
  std::ofstream f(path, std::ios::binary);
  f.write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size()));
}

std::vector<uint8_t> build_wav(uint16_t fmt_tag, uint16_t bits, uint16_t channels, uint32_t sr,
                               const std::vector<uint8_t>& payload) {
  std::vector<uint8_t> b;
  tag(b, "RIFF"); put32(b, uint32_t(36 + payload.size())); tag(b, "WAVE");
  tag(b, "fmt "); put32(b, 16); put16(b, fmt_tag); put16(b, channels); put32(b, sr);
  put32(b, sr * channels * bits / 8); put16(b, uint16_t(channels * bits / 8)); put16(b, bits);
  tag(b, "data"); put32(b, uint32_t(payload.size()));
  b.insert(b.end(), payload.begin(), payload.end());
  return b;
}

Audio make_audio(double sr, int channels, size_t frames) {
  Audio a;
  a.sample_rate = sr;
  a.channels.assign(size_t(channels), std::vector<float>(frames));
  for (int c = 0; c < channels; ++c)
    for (size_t i = 0; i < frames; ++i)
      a.channels[size_t(c)][i] = float(0.8 * std::sin(0.01 * double(i) * (c + 1)) + 0.1 * c);
  return a;
}

}

TEST_CASE("float32 round trip is bit-exact, mono and stereo, 48 kHz and 96 kHz") {
  for (double sr : {48000.0, 96000.0}) {
    for (int ch : {1, 2}) {
      Audio in = make_audio(sr, ch, 1000);
      in.channels[0][10] = 1.0f; in.channels[0][11] = -1.0f; in.channels[0][12] = 1e-30f;
      const std::string path = pmot::tmp_path("wav_f32.wav");
      std::string err;
      REQUIRE_MESSAGE(write_wav(path, in, WavFormat::Float32, &err), err);
      Audio out;
      REQUIRE_MESSAGE(read_wav(path, out, &err), err);
      CHECK(out.sample_rate == sr);
      REQUIRE(out.channels.size() == size_t(ch));
      for (int c = 0; c < ch; ++c) {
        REQUIRE(out.channels[size_t(c)].size() == 1000);
        CHECK(std::memcmp(out.channels[size_t(c)].data(), in.channels[size_t(c)].data(), 1000 * sizeof(float)) == 0);
      }
    }
  }
}

TEST_CASE("float32 round trip preserves NaN, infinity and subnormal bit patterns") {
  Audio in = make_audio(48000.0, 1, 16);
  uint32_t sub = 5;
  float f; std::memcpy(&f, &sub, 4);
  in.channels[0][3] = std::numeric_limits<float>::quiet_NaN();
  in.channels[0][4] = std::numeric_limits<float>::infinity();
  in.channels[0][5] = -std::numeric_limits<float>::infinity();
  in.channels[0][6] = f;
  const std::string path = pmot::tmp_path("wav_special.wav");
  REQUIRE(write_wav(path, in, WavFormat::Float32));
  Audio out;
  REQUIRE(read_wav(path, out));
  CHECK(std::isnan(out.channels[0][3]));
  CHECK(out.channels[0][4] == std::numeric_limits<float>::infinity());
  CHECK(out.channels[0][5] == -std::numeric_limits<float>::infinity());
  uint32_t got; std::memcpy(&got, &out.channels[0][6], 4);
  CHECK(got == 5u);
}

TEST_CASE("16-bit and 24-bit round trips are within half a quantisation step") {
  struct Case { WavFormat fmt; double step; };
  for (auto cs : {Case{WavFormat::Pcm16, 1.0 / 32768.0}, Case{WavFormat::Pcm24, 1.0 / 8388608.0}}) {
    for (double sr : {48000.0, 96000.0}) {
      for (int ch : {1, 2}) {
        Audio in = make_audio(sr, ch, 2000);
        const std::string path = pmot::tmp_path("wav_pcm.wav");
        std::string err;
        REQUIRE_MESSAGE(write_wav(path, in, cs.fmt, &err), err);
        Audio out;
        REQUIRE_MESSAGE(read_wav(path, out, &err), err);
        CHECK(out.sample_rate == sr);
        REQUIRE(out.channels.size() == size_t(ch));
        double worst = 0;
        for (int c = 0; c < ch; ++c) {
          REQUIRE(out.channels[size_t(c)].size() == 2000);
          for (size_t i = 0; i < 2000; ++i)
            worst = std::max(worst, std::abs(double(out.channels[size_t(c)][i]) - double(in.channels[size_t(c)][i])));
        }
        CHECK(worst <= 0.5 * cs.step * 1.0001);
      }
    }
  }
}

TEST_CASE("reads a hand-built 16-bit stereo PCM file (scale 1/32768)") {
  std::vector<uint8_t> payload;
  const int16_t frames[3][2] = {{0, -32768}, {16384, 32767}, {-16384, 1}};
  for (auto& fr : frames) for (int16_t v : fr) put16(payload, uint16_t(v));
  const std::string path = pmot::tmp_path("hand16.wav");
  save(path, build_wav(1, 16, 2, 48000, payload));
  Audio a;
  std::string err;
  REQUIRE_MESSAGE(read_wav(path, a, &err), err);
  CHECK(a.sample_rate == 48000.0);
  REQUIRE(a.channels.size() == 2);
  REQUIRE(a.channels[0].size() == 3);
  CHECK(a.channels[0][0] == 0.0f);
  CHECK(a.channels[1][0] == -1.0f);
  CHECK(a.channels[0][1] == 0.5f);
  CHECK(a.channels[1][1] == doctest::Approx(32767.0 / 32768.0).epsilon(1e-7));
  CHECK(a.channels[0][2] == -0.5f);
  CHECK(a.channels[1][2] == doctest::Approx(1.0 / 32768.0).epsilon(1e-7));
}

TEST_CASE("reads a hand-built 24-bit mono PCM file (scale 1/8388608)") {
  std::vector<uint8_t> payload;
  for (int32_t v : {0, 4194304, -4194304, 8388607, -8388608}) {
    payload.push_back(uint8_t(v & 255)); payload.push_back(uint8_t((v >> 8) & 255)); payload.push_back(uint8_t((v >> 16) & 255));
  }
  const std::string path = pmot::tmp_path("hand24.wav");
  save(path, build_wav(1, 24, 1, 96000, payload));
  Audio a;
  std::string err;
  REQUIRE_MESSAGE(read_wav(path, a, &err), err);
  CHECK(a.sample_rate == 96000.0);
  REQUIRE(a.channels.size() == 1);
  REQUIRE(a.channels[0].size() == 5);
  CHECK(a.channels[0][0] == 0.0f);
  CHECK(a.channels[0][1] == 0.5f);
  CHECK(a.channels[0][2] == -0.5f);
  CHECK(a.channels[0][3] == doctest::Approx(8388607.0 / 8388608.0).epsilon(1e-7));
  CHECK(a.channels[0][4] == -1.0f);
}

TEST_CASE("reads a hand-built 32-bit float stereo file") {
  std::vector<uint8_t> payload;
  for (float v : {0.25f, -0.75f, 1.5f, -2.0f}) {
    uint32_t u; std::memcpy(&u, &v, 4); put32(payload, u);
  }
  const std::string path = pmot::tmp_path("handf32.wav");
  save(path, build_wav(3, 32, 2, 48000, payload));
  Audio a;
  REQUIRE(read_wav(path, a));
  REQUIRE(a.channels.size() == 2);
  CHECK(a.channels[0] == std::vector<float>{0.25f, 1.5f});
  CHECK(a.channels[1] == std::vector<float>{-0.75f, -2.0f});
}

TEST_CASE("write_wav produces a canonical RIFF header") {
  Audio in = make_audio(96000.0, 2, 100);
  const std::string path = pmot::tmp_path("hdr.wav");
  REQUIRE(write_wav(path, in, WavFormat::Pcm24));
  std::ifstream f(path, std::ios::binary);
  std::vector<uint8_t> b((std::istreambuf_iterator<char>(f)), {});
  REQUIRE(b.size() >= 44);
  CHECK(std::memcmp(b.data(), "RIFF", 4) == 0);
  CHECK(std::memcmp(b.data() + 8, "WAVE", 4) == 0);
  CHECK(std::memcmp(b.data() + 12, "fmt ", 4) == 0);
  auto u16 = [&](size_t o) { return unsigned(b[o] | (b[o + 1] << 8)); };
  auto u32 = [&](size_t o) { return uint32_t(b[o]) | (uint32_t(b[o + 1]) << 8) | (uint32_t(b[o + 2]) << 16) | (uint32_t(b[o + 3]) << 24); };
  CHECK(u16(20) == 1);
  CHECK(u16(22) == 2);
  CHECK(u32(24) == 96000u);
  CHECK(u16(34) == 24);
  CHECK(b.size() == 44 + 100 * 2 * 3);
}

TEST_CASE("read_wav fails cleanly on a missing or malformed file") {
  Audio a;
  std::string err;
  CHECK_FALSE(read_wav(pmot::tmp_path("does_not_exist.wav"), a, &err));
  CHECK_FALSE(err.empty());
  const std::string path = pmot::tmp_path("garbage.wav");
  save(path, std::vector<uint8_t>{'n', 'o', 't', ' ', 'a', ' ', 'w', 'a', 'v'});
  err.clear();
  CHECK_FALSE(read_wav(path, a, &err));
  CHECK_FALSE(err.empty());
}
