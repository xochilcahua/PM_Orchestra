// SPDX-License-Identifier: GPL-3.0-or-later
#include "png_io.h"

#include <stb_image_write.h>

#include <fstream>

namespace pmo::gui::detail {

std::vector<uint8_t> encode_png(const Image& im) {
  std::vector<uint8_t> out;
  auto sink = [](void* ctx, void* data, int size) {
    auto* v = static_cast<std::vector<uint8_t>*>(ctx);
    const auto* p = static_cast<const uint8_t*>(data);
    v->insert(v->end(), p, p + size);
  };
  stbi_write_png_to_func(sink, &out, im.width, im.height, 4, im.rgba.data(), im.width * 4);
  return out;
}

bool write_png_file(const std::string& path, const Image& im) {
  const auto bytes = encode_png(im);
  if (bytes.empty()) return false;
  std::ofstream f(path, std::ios::binary | std::ios::trunc);
  if (!f) return false;
  f.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
  return bool(f);
}

}
