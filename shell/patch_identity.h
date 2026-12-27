// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <file_state.h>

#include <algorithm>
#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

class PatchIdentity {
 public:
  enum class Kind { New, Known, Shared };
  struct Found {
    Kind kind = Kind::New;
    pmo::ui::FileState file;
  };

  void gave_to_host(const std::string& state, const pmo::ui::FileState& file) {
    const std::size_t text = std::hash<std::string>{}(state);
    std::vector<uint64_t>& givers = givers_[text];
    std::erase(givers, file.document);
    givers.push_back(file.document);
    documents_.insert_or_assign(file.document, Document{file, text});
  }

  void remember(const pmo::ui::FileState& file) {
    if (const auto known = documents_.find(file.document); known != documents_.end()) known->second.file = file;
  }

  Found find(const std::string& state, uint64_t current) const {
    const std::size_t text = std::hash<std::string>{}(state);
    const auto givers = givers_.find(text);
    if (givers == givers_.end()) return {};
    const pmo::ui::FileState& last = documents_.at(givers->second.back()).file;
    const bool one_file = std::all_of(givers->second.begin(), givers->second.end(), [&](uint64_t giver) {
      const pmo::ui::FileState& other = documents_.at(giver).file;
      return other.path == last.path && other.factory == last.factory;
    });
    if (!one_file) return {Kind::Shared, {}};
    if (const auto now = documents_.find(current); now != documents_.end() && now->second.latest == text)
      return {Kind::Known, now->second.file};
    return {Kind::Known, last};
  }

 private:
  struct Document {
    pmo::ui::FileState file;
    std::size_t latest = 0;
  };
  std::unordered_map<std::size_t, std::vector<uint64_t>> givers_;
  std::unordered_map<uint64_t, Document> documents_;
};
