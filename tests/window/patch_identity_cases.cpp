// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>
#include "../../shell/patch_identity.h"

namespace {

pmo::ui::FileState file(uint64_t document, const char* path) {
  pmo::ui::FileState state;
  state.known = true;
  state.document = document;
  state.path = path;
  return state;
}

}

TEST_CASE("Patch identity: one Patch is found again by any text it gave") {
  PatchIdentity identity;
  identity.gave_to_host("a", file(1, "one.json"));
  identity.gave_to_host("b", file(1, "one.json"));
  identity.gave_to_host("c", file(2, "two.json"));
  CHECK(identity.find("a", 2).kind == PatchIdentity::Kind::Known);
  CHECK(identity.find("a", 2).file.path == "one.json");
  CHECK(identity.find("x", 2).kind == PatchIdentity::Kind::New);
}

TEST_CASE("Patch identity: a text that two files share names neither") {
  PatchIdentity identity;
  identity.gave_to_host("empty", file(1, "one.json"));
  identity.gave_to_host("empty", file(2, "two.json"));
  CHECK(identity.find("empty", 3).kind == PatchIdentity::Kind::Shared);
  CHECK(identity.find("empty", 1).kind == PatchIdentity::Kind::Shared);
  CHECK(identity.find("empty", 2).kind == PatchIdentity::Kind::Shared);
  identity.gave_to_host("more", file(2, "two.json"));
  CHECK(identity.find("empty", 2).kind == PatchIdentity::Kind::Shared);
}

TEST_CASE("Patch identity: a host that asks for the state again keeps the file") {
  PatchIdentity identity;
  for (const char* text : {"a", "b", "a", "a"}) identity.gave_to_host(text, file(1, "one.json"));
  for (const char* text : {"a", "b"}) {
    CHECK(identity.find(text, 1).kind == PatchIdentity::Kind::Known);
    CHECK(identity.find(text, 1).file.path == "one.json");
  }
}

TEST_CASE("Patch identity: the same file opened twice is still one file") {
  PatchIdentity identity;
  identity.gave_to_host("a", file(1, "one.json"));
  identity.gave_to_host("a", file(2, "one.json"));
  identity.gave_to_host("b", file(2, "one.json"));
  CHECK(identity.find("a", 2).kind == PatchIdentity::Kind::Known);
  CHECK(identity.find("a", 2).file.document == 2);
}

TEST_CASE("Patch identity: a file named later separates two Patches that gave one text") {
  PatchIdentity identity;
  identity.gave_to_host("empty", file(1, ""));
  identity.gave_to_host("empty", file(2, ""));
  identity.gave_to_host("more", file(2, ""));
  CHECK(identity.find("empty", 2).kind == PatchIdentity::Kind::Known);
  identity.remember(file(1, "one.json"));
  CHECK(identity.find("empty", 2).kind == PatchIdentity::Kind::Shared);
}
