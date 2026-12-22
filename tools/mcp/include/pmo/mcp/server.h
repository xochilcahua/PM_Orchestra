// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <iosfwd>
#include <stdexcept>
#include <string>

namespace pmo::mcp {

struct InvalidParamsError : std::runtime_error {
  using std::runtime_error::runtime_error;
};

class LiveBackend {
 public:
  virtual ~LiveBackend() = default;
  virtual std::string get_patch() = 0;
  virtual std::string load_patch_live(const std::string& patch_text) = 0;
  virtual std::string set_parameter(uint32_t module, const std::string& param, double value) = 0;
  virtual std::string play_notes(const std::string& notes_text) = 0;
  virtual std::string read_meters() = 0;
};

int run(std::istream& in, std::ostream& out, const std::string& root = {},
        LiveBackend* live = nullptr);

}
