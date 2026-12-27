// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

struct Audio {
  std::vector<float> left, right;
};

struct ViewSize {
  uint32_t w = 0, h = 0;
};

class FormatHost {
 public:
  virtual ~FormatHost() = default;
  virtual void load(const std::string& patch) = 0;
  virtual std::string save() = 0;
  virtual void* make_window(int slot) = 0;
  virtual void prefer(ViewSize) {}
  virtual ViewSize open(void* window) = 0;
  virtual void close() = 0;
  virtual void window_resized(uint32_t w, uint32_t h) = 0;
  virtual ViewSize allowed(ViewSize wanted) = 0;
  virtual Audio play(int key, int frames) = 0;
  virtual Audio listen(int) { return {}; }
  virtual void processing(bool on) = 0;
  virtual void audio_setup(double rate, uint32_t max_frames) = 0;
  virtual void end_instance_first() = 0;
  virtual bool latency_answers_while_locked() { return true; }
  int edits_announced() const { return announced_; }

 protected:
  int announced_ = 0;
};

std::unique_ptr<FormatHost> make_clap_host(const std::string& assets, bool timer, bool standalone);
std::unique_ptr<FormatHost> make_vst3_host(const std::string& assets, bool active);
std::unique_ptr<FormatHost> make_au_host(const std::string& assets);
