// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <patchbay/patchbay.h>
#include <pmo/gui/golden.h>
#include <pmo/gui/ui.h>
#include <pmo/registry.h>
#include <pmo/testing/module_rig.h>
#include <wavetable/wavetable.h>
#include <wavetable/wavetable_picker.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using pmo::Json;
using pmo::ui::PatchEditor;
using pmo::ui::WavetablePicker;
using pmo::wavetable::Wavetable;

namespace {

constexpr const char* kOut = PMO_WAVETABLE_OUT_DIR;
constexpr const char* kGolden = PMO_WAVETABLE_GOLDEN_DIR;
constexpr const char* kFixtures = PMO_WAVETABLE_FIXTURES;
constexpr const char* kExpected = PMO_WAVETABLE_EXPECTED;
constexpr double kPi = 3.14159265358979323846;
constexpr float kSr = 48000.0f;

std::string slurp(const std::string& path) {
  std::ifstream f(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

void spit_bytes(const std::string& path, const std::vector<uint8_t>& bytes) {
  std::ofstream f(path, std::ios::binary | std::ios::trunc);
  f.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
}

Json data_of(const PatchEditor& ed) {
  const Json doc = Json::parse(ed.save());
  return doc.at("modules").at(0).at("data");
}

double note_of_hz(double hz) { return 69.0 + 12.0 * std::log2(hz / 440.0); }

double fixture_value(int wave, int i, int size) {
  const double p = double(i) / double(size);
  const double a = 0.35 + 0.05 * double(wave % 7);
  const double ph = 0.11 * double(wave % 5);
  return 0.5 * (std::sin(2.0 * kPi * p) + a * std::sin(4.0 * kPi * p + ph) +
                0.17 * std::sin(12.0 * kPi * p + 0.3 * ph));
}

void put_u16(std::vector<uint8_t>& b, uint16_t v) {
  b.push_back(uint8_t(v & 0xFF));
  b.push_back(uint8_t((v >> 8) & 0xFF));
}

void put_u32(std::vector<uint8_t>& b, uint32_t v) {
  for (int i = 0; i < 4; ++i) b.push_back(uint8_t((v >> (8 * i)) & 0xFF));
}

void put_tag(std::vector<uint8_t>& b, const char* t) {
  for (int i = 0; i < 4; ++i) b.push_back(uint8_t(t[i]));
}

std::vector<uint8_t> make_wt(int wave_size, int waves, bool int16) {
  std::vector<uint8_t> b;
  put_tag(b, "vawt");
  put_u32(b, uint32_t(wave_size));
  put_u16(b, uint16_t(waves));
  put_u16(b, int16 ? 12 : 0);
  for (int w = 0; w < waves; ++w)
    for (int i = 0; i < wave_size; ++i) {
      const double v = fixture_value(w, i, wave_size);
      if (int16) {
        long q = std::lround(v * 32767.0);
        q = std::max(-32768L, std::min(32767L, q));
        put_u16(b, uint16_t(int16_t(q)));
      } else {
        const float f = float(v);
        uint32_t u;
        std::memcpy(&u, &f, 4);
        put_u32(b, u);
      }
    }
  return b;
}

void wav_chunk(std::vector<uint8_t>& chunks, const char* tag, const std::vector<uint8_t>& payload) {
  put_tag(chunks, tag);
  put_u32(chunks, uint32_t(payload.size()));
  chunks.insert(chunks.end(), payload.begin(), payload.end());
  if (payload.size() % 2) chunks.push_back(0);
}

std::vector<uint8_t> make_wav16_impl(int frames, int frame_length, bool with_clm, uint32_t clm_length) {
  std::vector<uint8_t> fmt;
  put_u16(fmt, 1);
  put_u16(fmt, 1);
  put_u32(fmt, 48000);
  put_u32(fmt, 48000 * 2);
  put_u16(fmt, 2);
  put_u16(fmt, 16);
  std::vector<uint8_t> data;
  for (int fr = 0; fr < frames; ++fr)
    for (int i = 0; i < frame_length; ++i) {
      const double v = fixture_value(fr, i, frame_length);
      long q = std::lround(v * 32767.0);
      q = std::max(-32768L, std::min(32767L, q));
      put_u16(data, uint16_t(int16_t(q)));
    }
  std::vector<uint8_t> chunks;
  wav_chunk(chunks, "fmt ", fmt);
  if (with_clm) {
    std::vector<uint8_t> clm;
    put_u32(clm, clm_length);
    put_u32(clm, 0);
    wav_chunk(chunks, "clm ", clm);
  }
  wav_chunk(chunks, "data", data);
  std::vector<uint8_t> out;
  put_tag(out, "RIFF");
  put_u32(out, uint32_t(4 + chunks.size()));
  put_tag(out, "WAVE");
  out.insert(out.end(), chunks.begin(), chunks.end());
  return out;
}

std::vector<uint8_t> make_wav16(int frames, int frame_length) {
  return make_wav16_impl(frames, frame_length, false, 0);
}

int16_t oracle_pcm16(float value) {
  const long q = std::lroundf(value * 32768.0f);
  return int16_t(std::max(-32768L, std::min(32767L, q)));
}

std::vector<float> render_data(const Json& data, int frames) {
  pmo::testing::LaneSignals coarse(1, std::vector<float>(size_t(frames), float(note_of_hz(220.0))));
  pmo::testing::LaneSignals zero(1, std::vector<float>(size_t(frames), 0.0f));
  pmo::testing::LaneSignals one(1, std::vector<float>(size_t(frames), 1.0f));
  pmo::testing::ModuleRig rig = pmo::testing::ModuleRig::of<Wavetable>(
      pmo::testing::RigConfig{.lanes = 1, .block = 16, .sample_rate = kSr, .seed = 5});
  rig.set_data(data.dump());
  rig.set_param(Wavetable::kCoarse, coarse);
  rig.set_param(Wavetable::kFine, zero);
  rig.set_param(Wavetable::kFrame, zero);
  rig.set_param(Wavetable::kWarpModel, zero);
  rig.set_param(Wavetable::kWarpAmount, zero);
  rig.set_param(Wavetable::kQuality, zero);
  rig.set_param(Wavetable::kUnison, one);
  rig.set_param(Wavetable::kDetune, zero);
  return rig.run(frames).outlets[size_t(Wavetable::kOut)][0];
}

bool bit_equal(const std::vector<float>& a, const std::vector<float>& b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i)
    if (std::memcmp(&a[i], &b[i], sizeof(float)) != 0) return false;
  return true;
}

pmo::gui::UiConfig cfg() {
  pmo::gui::UiConfig c;
  c.width = 1100;
  c.height = 800;
  return c;
}

struct Rig {
  pmo::gui::Ui ui;
  PatchEditor ed;
  pmo::ui::Patchbay pb;
  WavetablePicker wp;
  std::string saved;

  Rig() : ui(cfg()), ed(pmo::Registry::global()), pb(ed), wp(ed) {
    pb.set_on_save([this](const std::string& s) { saved = s; });
    pb.set_on_open_wavetable([this](uint32_t id) { wp.open(id); });
    ui.set_scene([this] {
      pb.draw("patchbay");
      wp.draw("Wavetable");
    });
    ui.settle();
  }

  void load_file(const std::string& name) {
    const auto r = ed.load(slurp(std::string(kFixtures) + "/" + name));
    REQUIRE_MESSAGE(r.ok, r.error);
    ui.settle();
  }

  bool has(const std::string& name) const { return ui.widgets().has(name); }

  void click(const std::string& name) {
    REQUIRE_MESSAGE(has(name), name);
    ui.click(name);
    ui.settle();
  }

  void open_picker() {
    if (!wp.is_open()) {
      click("data/open/Wavetable#1");
      REQUIRE(wp.is_open());
    }
  }

  void set_field(const std::string& name, const std::string& text) {
    REQUIRE_MESSAGE(has(name), name);
    ui.click(name);
    ui.settle();
    ui.type_text(text);
    ui.settle();
    ui.key(ImGuiKey_Enter, true);
    ui.step();
    ui.key(ImGuiKey_Enter, false);
    ui.settle();
  }

  void shot(const std::string& name) {
    std::filesystem::create_directories(kOut);
    const std::string actual = std::string(kOut) + "/" + name + ".png";
    REQUIRE(ui.write_png(actual));
    const auto gold = pmo::gui::check_golden(ui.image(), std::string(kGolden) + "/" + name + ".png",
                                             std::string(kOut) + "/" + name + "-diff.png", 2);
    CHECK_MESSAGE(gold.ok, gold.message);
  }
};

void check_import_round_trip(Rig& g, const std::string& path, bool is_wt, const std::vector<uint8_t>& bytes) {
  g.open_picker();
  g.set_field("wavetable/import_path", path);
  g.click("wavetable/import");
  REQUIRE_MESSAGE(g.wp.message().empty(), g.wp.message());
  const Json doc = data_of(g.ed);
  CHECK(doc.contains("pcm16"));
  CHECK(doc.contains("frame_count"));
  CHECK(doc.contains("frame_length"));
  CHECK_FALSE(doc.contains("frames"));
  CHECK_FALSE(doc.contains("wt_hex"));
  CHECK_FALSE(doc.contains("wav_hex"));
  CHECK(doc.dump().find(path) == std::string::npos);
  CHECK(doc.at("frame_length") == 2048);
  const auto src = is_wt ? pmo::wavetable::parse_wt(bytes) : pmo::wavetable::parse_wav(bytes, 2048);
  REQUIRE(src != nullptr);
  const auto loaded = Wavetable::load(doc, pmo::Setup{kSr, 16});
  REQUIRE(loaded != nullptr);
  CHECK(loaded->frames == src->frames);
  CHECK(doc.at("frame_count") == src->frames);
  const std::vector<uint8_t> pcm =
      pmo::wavetable::base64_decode(doc.at("pcm16").get<std::string>());
  REQUIRE(pcm.size() == size_t(src->frames) * 2048u * 2u);
  for (int fr = 0; fr < src->frames; ++fr) {
    for (int i = 0; i < 2048; ++i) {
      const int16_t q = oracle_pcm16(src->level0(fr, i));
      const uint16_t u = uint16_t(q);
      const size_t at = (size_t(fr) * 2048u + size_t(i)) * 2u;
      CAPTURE(fr);
      CAPTURE(i);
      REQUIRE(pcm[at] == uint8_t(u & 0xFF));
      REQUIRE(pcm[at + 1] == uint8_t((u >> 8) & 0xFF));
      const float want = float(double(q) / 32768.0);
      const float got = loaded->level0(fr, i);
      REQUIRE(std::memcmp(&want, &got, sizeof(float)) == 0);
    }
  }
  const std::vector<float> before = render_data(doc, 4800);
  const std::string saved = g.ed.save();
  PatchEditor reloaded(pmo::Registry::global());
  const auto result = reloaded.load(saved);
  REQUIRE_MESSAGE(result.ok, result.error);
  CHECK(reloaded.save() == saved);
  const Json after_doc = data_of(reloaded);
  CHECK(after_doc == doc);
  const std::vector<float> after = render_data(after_doc, 4800);
  CHECK(bit_equal(before, after));
}

}

TEST_CASE("wavetable_picker: scripted filter, factory pick, save and screenshots") {
  std::filesystem::create_directories(kOut);
  Rig g;
  g.load_file("editor.json");
  g.open_picker();
  g.click("wavetable/category/classic");
  CHECK(g.has("wavetable/item/akwf_saw"));
  CHECK_FALSE(g.has("wavetable/item/akwf_flute"));
  CHECK_FALSE(g.has("wavetable/item/sine_to_saw"));
  g.click("wavetable/item/akwf_saw");
  CHECK(data_of(g.ed) == Json{{"factory", "akwf_saw"}});
  g.shot("picker");
  g.click("toolbar/save");
  const std::string expected = slurp(kExpected);
  CHECK(g.saved == expected);
  CHECK(g.ed.save() == expected);
  g.set_field("wavetable/import_path", "examples/wavetable.wav");
  g.shot("import");
}

TEST_CASE("wavetable_picker: imported .wav and .wt round-trip as embedded 16-bit PCM") {
  std::filesystem::create_directories(kOut);
  const std::string wav_path = std::string(kOut) + "/fixture_import.wav";
  const std::string wt_path = std::string(kOut) + "/fixture_import.wt";
  const auto wav = make_wav16(4, 2048);
  const auto wt = make_wt(1024, 4, false);
  spit_bytes(wav_path, wav);
  spit_bytes(wt_path, wt);
  Rig g;
  g.load_file("editor.json");
  check_import_round_trip(g, wav_path, false, wav);
  check_import_round_trip(g, wt_path, true, wt);
}

TEST_CASE("wavetable_picker: broken import shows the importer message and keeps the Wavetable") {
  std::filesystem::create_directories(kOut);
  const std::string path = std::string(kOut) + "/broken.wt";
  const std::vector<uint8_t> bytes = {'n', 'o', 't', ' ', 'a', ' ', 'w', 't'};
  spit_bytes(path, bytes);
  Rig g;
  g.load_file("editor.json");
  g.open_picker();
  g.click("wavetable/category/generated");
  g.click("wavetable/item/formants");
  REQUIRE(data_of(g.ed) == Json{{"factory", "formants"}});
  const std::string before = g.ed.save();
  g.set_field("wavetable/import_path", path);
  g.click("wavetable/import");
  CHECK(g.wp.message() == "wavetable: not a Surge .wt file (bad magic)");
  CHECK(g.ed.save() == before);
  CHECK(data_of(g.ed) == Json{{"factory", "formants"}});
}

TEST_CASE("wavetable_picker: imports over 512 Frames are rejected and keep the Wavetable") {
  std::filesystem::create_directories(kOut);
  const std::string wt_path = std::string(kOut) + "/frames513.wt";
  const std::string wav_path = std::string(kOut) + "/frames513.wav";
  spit_bytes(wt_path, make_wt(2, 513, false));
  spit_bytes(wav_path, make_wav16_impl(513, 2, true, 2));
  Rig g;
  g.load_file("editor.json");
  g.open_picker();
  g.click("wavetable/category/generated");
  g.click("wavetable/item/formants");
  REQUIRE(data_of(g.ed) == Json{{"factory", "formants"}});
  const std::string before = g.ed.save();
  g.set_field("wavetable/import_path", wt_path);
  g.click("wavetable/import");
  CHECK(g.wp.message() == "wavetable: .wt wave count is outside 1 to 512");
  CHECK(g.ed.save() == before);
  g.set_field("wavetable/import_path", wav_path);
  g.click("wavetable/import");
  CHECK(g.wp.message() == "wavetable: .wav holds more than 512 Frames");
  CHECK(g.ed.save() == before);
  CHECK(data_of(g.ed) == Json{{"factory", "formants"}});
}

TEST_CASE("wavetable_picker: an oversized import file is rejected before it is read") {
  std::filesystem::create_directories(kOut);
  const std::string path = std::string(kOut) + "/oversized.wt";
  {
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    f << "vawt";
  }
  std::filesystem::resize_file(path, 48u * 1024u * 1024u);
  Rig g;
  g.load_file("editor.json");
  g.open_picker();
  g.click("wavetable/category/generated");
  g.click("wavetable/item/formants");
  const std::string before = g.ed.save();
  g.set_field("wavetable/import_path", path);
  g.click("wavetable/import");
  CHECK(g.wp.message() == "Wavetable file is larger than 40 MiB");
  CHECK(g.ed.save() == before);
  CHECK(data_of(g.ed) == Json{{"factory", "formants"}});
  std::filesystem::remove(path);
}

TEST_CASE("wavetable_picker: a 256-Frame import adds at most 1.4 MiB to Patch JSON") {
  std::filesystem::create_directories(kOut);
  const std::string path = std::string(kOut) + "/frames256.wt";
  spit_bytes(path, make_wt(256, 256, true));
  Rig g;
  g.load_file("editor.json");
  const std::string before = g.ed.save();
  g.open_picker();
  g.set_field("wavetable/import_path", path);
  g.click("wavetable/import");
  REQUIRE_MESSAGE(g.wp.message().empty(), g.wp.message());
  const std::string after = g.ed.save();
  REQUIRE(after.size() > before.size());
  const size_t added = after.size() - before.size();
  CAPTURE(added);
  CHECK(added <= size_t(1.4 * 1024.0 * 1024.0));
  const Json doc = data_of(g.ed);
  CHECK(doc.at("frame_count") == 256);
  CHECK(doc.at("frame_length") == 2048);
  CHECK_FALSE(doc.contains("mip"));
  CHECK_FALSE(doc.contains("mips"));
}
