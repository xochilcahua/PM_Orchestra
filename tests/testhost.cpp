// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "voices/sha256.h"

namespace {

std::string slurp(const std::string& path) {
  std::ifstream f(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(f), {}};
}
std::string quoted(const std::string& s) { return "\"" + s + "\""; }
std::string fixture(const std::string& rel) {
  return std::string(PMO_TESTHOST_FIXTURES) + "/" + rel;
}

int run(const std::string& cmd) { return std::system(cmd.c_str()); }

}

TEST_CASE("testhost: the CLAP plugin renders bit-identical to pmo-render in five Patches and three buffer patterns") {
  const std::filesystem::path evidence = PMO_EVIDENCE_DIR;
  std::filesystem::create_directories(evidence);
  std::ofstream log((evidence / "testhost.log").string(), std::ios::trunc);
  std::ofstream hashes((evidence / "hashes.txt").string(), std::ios::trunc);
  const std::pair<const char*, const char*> cases[] = {
      {"auto_sum", "auto_sum.json"}, {"pan", "pan.json"}, {"noise_lfo", "noise_lfo.json"},
      {"osc_filter", "osc_filter.json"}, {"slot_mod", "slot_mod.json"}};
  const char* buffers[] = {"64", "512", "random"};
  const std::string tmp =
      (std::filesystem::temp_directory_path() / "pmo_testhost_48").string();
  std::filesystem::create_directories(tmp);
  int total = 0;
  for (const auto& [name, file] : cases)
    for (const char* buffer : buffers) {
      CAPTURE(name);
      CAPTURE(buffer);
      const std::string tag = std::string(name) + "_" + buffer;
      const std::string patch = fixture(file);
      const std::string notes = fixture(std::string(name) + ".notes.txt");
      const std::string render_out = tmp + "/" + tag + "_render.wav";
      const std::string host_out = tmp + "/" + tag + "_host.wav";
      const std::string render_err = tmp + "/" + tag + "_render.err";
      const std::string host_err = tmp + "/" + tag + "_host.err";
      const std::string options = " --seconds 0.5 --rate 48000 --seed 7 --rate-class normal --host-buffer " +
                                  std::string(buffer);
      const std::string render_cmd = quoted(PMO_RENDER_EXE) + " " + quoted(patch) + " " +
                                     quoted(notes) + options + " --out " + quoted(render_out) +
                                     " > /dev/null 2> " + quoted(render_err);
      const std::string host_cmd = quoted(PMO_TESTHOST_EXE) + " --clap " + quoted(PMO_CLAP_ASSET) +
                                   " " + quoted(patch) + " " + quoted(notes) + options +
                                   " --out " + quoted(host_out) + " > /dev/null 2> " +
                                   quoted(host_err);
      const int rr = run(render_cmd);
      const int hr = run(host_cmd);
      REQUIRE_MESSAGE(rr == 0, slurp(render_err));
      REQUIRE_MESSAGE(hr == 0, slurp(host_err));
      const std::string a = slurp(render_out);
      const std::string b = slurp(host_out);
      const std::string ha = voices_test::sha256_hex(a);
      const std::string hb = voices_test::sha256_hex(b);
      log << (a == b ? "PASS " : "FAIL ") << name << " host-buffer=" << buffer
          << " bytes=" << a.size() << " sha256=" << ha << " host_sha256=" << hb << "\n";
      hashes << ha << "  " << name << "_" << buffer << ".wav\n";
      CHECK_MESSAGE(a.size() > 44, "render WAV is empty for ", name, " ", buffer);
      CHECK_MESSAGE(a == b, "host output differs for ", name, " buffer ", buffer, " render=", ha,
                    " host=", hb);
      ++total;
    }
  CHECK(total == 15);
}
