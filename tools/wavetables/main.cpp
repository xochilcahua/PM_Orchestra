// SPDX-License-Identifier: GPL-3.0-or-later
#include <wavetable/wavetable.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace {

using pmo::wavetable::FactoryTable;

struct Table {
  std::string name;
  std::string category;
  std::string source;
  int frames = 0;
  std::vector<int16_t> pcm;
  int generated_kind = -1;
};

std::string lower(std::string s) {
  for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

bool has_wav_suffix(const std::filesystem::path& p) { return lower(p.extension().string()) == ".wav"; }

std::vector<uint8_t> read_bytes(const std::filesystem::path& p) {
  std::ifstream in(p, std::ios::binary);
  if (!in) throw std::runtime_error("cannot open " + p.string());
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::vector<std::filesystem::path> sorted_entries(const std::filesystem::path& p, bool want_dir) {
  std::vector<std::filesystem::path> out;
  if (!std::filesystem::is_directory(p)) return out;
  for (const auto& entry : std::filesystem::directory_iterator(p)) {
    if (entry.is_directory() != want_dir) continue;
    out.push_back(entry.path());
  }
  std::sort(out.begin(), out.end());
  return out;
}

Table load_akwf(const std::filesystem::path& dir, const std::string& group, const std::string& name) {
  Table table;
  table.name = "akwf_" + name;
  table.category = group;
  table.source = "akwf-free@8de90bf94376670947369e69de0af6b9fbd19286";
  auto files = sorted_entries(dir, false);
  files.erase(std::remove_if(files.begin(), files.end(), [](const auto& p) { return !has_wav_suffix(p); }),
              files.end());
  std::vector<std::vector<float>> frames;
  for (const auto& file : files) {
    const auto bytes = read_bytes(file);
    const auto data =
        pmo::wavetable::parse_wav(std::span<const uint8_t>(bytes.data(), bytes.size()), 600);
    if (!data || data->frames != 1 || data->source_size != 600)
      throw std::runtime_error("AKWF file is not a 600-sample Frame: " + file.string());
    std::vector<float> frame;
    frame.reserve(size_t(pmo::wavetable::kFrameSize));
    for (int i = 0; i < pmo::wavetable::kFrameSize; ++i) frame.push_back(data->level0(0, i));
    frames.push_back(std::move(frame));
    ++table.frames;
  }
  if (table.frames == 0) throw std::runtime_error("AKWF category has no files: " + dir.string());
  float peak = 0.0f;
  for (const auto& frame : frames)
    for (float v : frame) peak = std::max(peak, std::fabs(v));
  if (!(peak > 0.0f)) throw std::runtime_error("AKWF category is silent: " + dir.string());
  const float gain = 0.8f / peak;
  for (const auto& frame : frames)
    for (float v : frame) table.pcm.push_back(pmo::wavetable::pcm16_from_float(v * gain));
  return table;
}

void write_pcm(std::ostream& out, const std::vector<int16_t>& pcm, size_t index) {
  out << "constexpr int16_t kPcm" << index << "[] = {";
  for (size_t i = 0; i < pcm.size(); ++i) {
    if (i % 32 == 0) out << "\n  ";
    out << int(pcm[i]) << ",";
  }
  out << "\n};\n";
}

}

int main(int argc, char** argv) {
  if (argc != 3) return 2;
  try {
    const std::filesystem::path root = argv[1];
    const std::filesystem::path output = argv[2];
    const char* const groups[] = {"classic", "keys", "bass", "winds", "strings", "synth", "textures"};
    std::vector<Table> tables;
    for (const char* group : groups) {
      for (const auto& category_dir : sorted_entries(root / group, true)) {
        const std::string name = category_dir.filename().string();
        tables.push_back(load_akwf(category_dir, group, name));
      }
    }
    for (int kind = 0; kind < pmo::wavetable::kGeneratedKindCount; ++kind) {
      const auto frames = pmo::wavetable::generated_frames(kind);
      Table table;
      table.name = pmo::wavetable::generated_name(kind);
      table.category = "generated";
      table.source = "generated";
      table.frames = int(frames.size());
      table.generated_kind = kind;
      tables.push_back(std::move(table));
    }
    std::ofstream out(output, std::ios::binary | std::ios::trunc);
    if (!out) throw std::runtime_error("cannot write " + output.string());
    out << "// SPDX-License-Identifier: GPL-3.0-or-later\n"
        << "#include <wavetable/wavetable.h>\n\n"
        << "namespace pmo::wavetable {\nnamespace {\n\n";
    size_t pcm_index = 0;
    for (const Table& table : tables) {
      if (table.generated_kind < 0) write_pcm(out, table.pcm, pcm_index++);
    }
    out << "\nconst FactoryTable kTables[] = {\n";
    const std::vector<Table*> order = [&] {
      std::vector<Table*> v;
      for (Table& t : tables) v.push_back(&t);
      return v;
    }();
    size_t pcm_for_table = 0;
    for (const Table* table : order) {
      out << "    {\"" << table->name << "\", \"" << table->category << "\", \"" << table->source
          << "\", " << table->frames << ", " << pmo::wavetable::kFrameSize << ", ";
      if (table->generated_kind >= 0)
        out << "nullptr, " << table->generated_kind;
      else
        out << "kPcm" << pcm_for_table++ << ", -1";
      out << "},\n";
    }
    out << "};\n\n}\n\nstd::span<const FactoryTable> factory_tables() { return kTables; }\n\n}\n";
    if (!out) throw std::runtime_error("cannot write " + output.string());
  } catch (const std::exception& e) {
    std::fprintf(stderr, "pmo-build-wavetables: %s\n", e.what());
    return 1;
  }
  return 0;
}
