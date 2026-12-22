// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "helpers.h"

using namespace voices_test;

namespace {
std::string render_hash(const Scratch& tmp, const std::string& tag, const std::string& hostBuffer) {
  const std::string patch = fixture("cases/determinism.json");
  const std::string notes = fixture("cases/determinism.notes.txt");
  const std::string out = tmp(tag + ".wav");
  const std::string err = tmp(tag + ".err");
  const std::string args = fq(patch) + " " + fq(notes) +
                           " --seconds 0.5 --rate 48000 --seed 9 --host-buffer " + hostBuffer +
                           " --out " + fq(out);
  REQUIRE_MESSAGE(run_render_test(args, "/dev/null", err) == 0, slurp(err));
  const std::string bytes = slurp(out);
  REQUIRE(bytes.size() > 1000);
  return sha256_hex(bytes);
}
}

TEST_CASE("voices: the same Patch, notes and seed give the same SHA-256 in three runs and host buffer patterns") {
  CHECK(sha256_hex("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  Scratch tmp;
  const std::string a = render_hash(tmp, "a", "512");
  const std::string b = render_hash(tmp, "b", "512");
  const std::string c = render_hash(tmp, "c", "512");
  MESSAGE("SHA-256 " << a);
  CHECK(a == b);
  CHECK(a == c);
  for (const char* pattern : {"1", "17", "512", "random"}) {
    CAPTURE(pattern);
    CHECK(render_hash(tmp, std::string("p") + pattern, pattern) == a);
  }
}
