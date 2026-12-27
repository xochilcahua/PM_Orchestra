// SPDX-License-Identifier: GPL-3.0-or-later
#include "plugin_shell.h"

#include <clapwrapper/wrapper_host.h>
#include <pmo/mcp/server.h>
#include <pmo/render/notes.h>

#include <nlohmann/json.hpp>

#include <atomic>
#include <cerrno>
#include <cmath>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <mutex>
#include <new>
#include <optional>
#include <stdexcept>
#include <streambuf>
#include <string>
#include <thread>
#include <vector>

#if defined(__APPLE__)
#include <crt_externs.h>
#elif defined(_WIN32)
#include <windows.h>
#endif
#if !defined(_WIN32)
#include <poll.h>
#include <unistd.h>
#endif

namespace pmo::shell::detail {

namespace {

bool process_has_mcp_flag() {
#if defined(__APPLE__)
  int argc = *_NSGetArgc();
  char** argv = *_NSGetArgv();
  for (int i = 1; i < argc && argv != nullptr; ++i)
    if (argv[i] != nullptr && std::strcmp(argv[i], "--mcp") == 0) return true;
  return false;
#elif defined(_WIN32)
  for (int i = 1; i < __argc; ++i)
    if (__argv != nullptr && __argv[i] != nullptr && std::strcmp(__argv[i], "--mcp") == 0) return true;
  return false;
#else
  std::ifstream file("/proc/self/cmdline", std::ios::binary);
  if (!file.is_open()) return false;
  std::string data{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
  size_t start = 0;
  while (start < data.size()) {
    size_t end = data.find('\0', start);
    if (end == std::string::npos) end = data.size();
    if (end - start == 5 && data.compare(start, 5, "--mcp") == 0) return true;
    start = end + 1;
  }
  return false;
#endif
}

class LiveInputBuffer : public std::streambuf {
 public:
  explicit LiveInputBuffer(std::atomic<bool>& stop) : stop_(stop) {}

 protected:
  int_type underflow() override {
    if (gptr() < egptr()) return traits_type::to_int_type(*gptr());
    while (!stop_.load(std::memory_order_relaxed)) {
#if defined(_WIN32)
      HANDLE handle = GetStdHandle(STD_INPUT_HANDLE);
      const DWORD wait = WaitForSingleObject(handle, 10);
      if (wait == WAIT_TIMEOUT) continue;
      if (wait != WAIT_OBJECT_0) return traits_type::eof();
      DWORD count = 0;
      if (!ReadFile(handle, buffer_, sizeof(buffer_), &count, nullptr) || count == 0)
        return traits_type::eof();
      setg(buffer_, buffer_, buffer_ + count);
      return traits_type::to_int_type(*gptr());
#else
      pollfd pfd{STDIN_FILENO, POLLIN, 0};
      const int ready = ::poll(&pfd, 1, 10);
      if (ready < 0) {
        if (errno == EINTR) continue;
        return traits_type::eof();
      }
      if (ready == 0) continue;
      if ((pfd.revents & POLLNVAL) != 0) return traits_type::eof();
      const ssize_t got = ::read(STDIN_FILENO, buffer_, sizeof(buffer_));
      if (got > 0) {
        setg(buffer_, buffer_, buffer_ + got);
        return traits_type::to_int_type(*gptr());
      }
      if (got < 0 && (errno == EINTR || errno == EAGAIN)) continue;
      return traits_type::eof();
#endif
    }
    return traits_type::eof();
  }

 private:
  std::atomic<bool>& stop_;
  char buffer_[4096];
};

std::string live_get_patch(Shell* s) {
  if (sync_patch_from_slots(s)) s->editor.replace_patch_silently(s->patch);
  const nlohmann::json patch = nlohmann::json::parse(pmo::save_patch(s->patch));
  return nlohmann::json{{"ok", true}, {"patch", patch}}.dump();
}

std::string live_load_patch_live(Shell* s, const std::string& text) {
  std::string error;
  if (load_patch_state(s, text, &error))
    return nlohmann::json{{"ok", true}}.dump();
  return nlohmann::json{{"ok", false}, {"error", error}}.dump();
}

std::string live_set_parameter(Shell* s, uint32_t module, const std::string& param, double value) {
  if (sync_patch_from_slots(s)) s->editor.replace_patch_silently(s->patch);
  const pmo::ModuleInfo* info = s->editor.info_of(module);
  const pmo::PatchModule* existing = s->editor.find_module(module);
  if (info == nullptr || existing == nullptr)
    throw pmo::mcp::InvalidParamsError("unknown Module: " + std::to_string(module));
  const int index = pmo::index_of(info->params, param);
  if (index < 0) throw pmo::mcp::InvalidParamsError("unknown Parameter: " + param);
  const pmo::ParamInfo& parameter = info->params[size_t(index)];
  if (!std::isfinite(value) || value < double(parameter.min) || value > double(parameter.max))
    throw pmo::mcp::InvalidParamsError("value for " + param + " must be from " +
                                       std::to_string(double(parameter.min)) + " to " +
                                       std::to_string(double(parameter.max)));
  if (!s->editor.set_param(module, param, value))
    throw pmo::mcp::InvalidParamsError("cannot set Parameter: " + param);
  double effective = value;
  if (const pmo::PatchModule* updated = s->editor.find_module(module)) {
    const auto at = updated->params.find(param);
    if (at != updated->params.end()) effective = at->second;
  }
  return nlohmann::json{{"ok", true}, {"value", effective}}.dump();
}

std::string live_play_notes(Shell* s, const std::string& text) {
  std::vector<pmo::Event> events;
  try {
    events = pmo::render::parse_notes(text);
  } catch (const std::exception& error) {
    throw pmo::mcp::InvalidParamsError(error.what());
  }
  std::string error;
  const std::optional<uint64_t> start = schedule_live_notes(s, events, error);
  if (!start) throw std::runtime_error(error);
  return nlohmann::json{{"ok", true}, {"start_frame", *start}}.dump();
}

std::string live_read_meters(Shell* s) {
  double peak[2] = {0.0, 0.0};
  double rms[2] = {0.0, 0.0};
  for (size_t c = 0; c < 2; ++c) {
    const uint32_t peak_bits = s->meter_peak_bits[c].exchange(0, std::memory_order_acq_rel);
    float peak_value = 0.0f;
    std::memcpy(&peak_value, &peak_bits, sizeof(peak_value));
    peak[c] = double(peak_value);
    const uint64_t sum_bits = s->meter_sum_bits[c].exchange(0, std::memory_order_acq_rel);
    double sum = 0.0;
    std::memcpy(&sum, &sum_bits, sizeof(sum));
    rms[c] = sum > 0.0 ? std::sqrt(sum) : 0.0;
  }
  const uint64_t frames = s->meter_frames.exchange(0, std::memory_order_acq_rel);
  if (frames > 0) {
    for (size_t c = 0; c < 2; ++c) rms[c] /= std::sqrt(double(frames));
  } else {
    rms[0] = 0.0;
    rms[1] = 0.0;
  }
  const uint64_t guard = s->guard_total.exchange(0, std::memory_order_acq_rel);
  return nlohmann::json{{"ok", true},
                        {"peak", nlohmann::json::array({peak[0], peak[1]})},
                        {"rms", nlohmann::json::array({rms[0], rms[1]})},
                        {"voice_guard_events", guard}}
      .dump();
}

}

struct LiveController final : pmo::mcp::LiveBackend {
  struct Job {
    enum Kind { GetPatch, LoadPatch, SetParameter, PlayNotes, ReadMeters } kind = GetPatch;
    std::string text;
    uint32_t module = 0;
    std::string param;
    double value = 0.0;
    std::string result;
    std::string error;
    bool invalid = false;
    bool failed = false;
    bool done = false;
  };

  explicit LiveController(Shell* owner) : shell(owner) {}

  std::string get_patch() override {
    Job job;
    job.kind = Job::GetPatch;
    return dispatch(job);
  }
  std::string load_patch_live(const std::string& text) override {
    Job job;
    job.kind = Job::LoadPatch;
    job.text = text;
    return dispatch(job);
  }
  std::string set_parameter(uint32_t module, const std::string& param, double value) override {
    Job job;
    job.kind = Job::SetParameter;
    job.module = module;
    job.param = param;
    job.value = value;
    return dispatch(job);
  }
  std::string play_notes(const std::string& text) override {
    Job job;
    job.kind = Job::PlayNotes;
    job.text = text;
    return dispatch(job);
  }
  std::string read_meters() override {
    Job job;
    job.kind = Job::ReadMeters;
    return dispatch(job);
  }

  std::string dispatch(Job& job) {
    {
      std::lock_guard lock(mutex);
      if (stopping) throw std::runtime_error("live MCP is stopping");
      queue.push_back(&job);
    }
    if (shell != nullptr && shell->host != nullptr && shell->host->request_callback != nullptr)
      shell->host->request_callback(shell->host);
    std::unique_lock lock(mutex);
    cv.wait(lock, [&]() { return job.done || stopping; });
    if (!job.done) throw std::runtime_error("live MCP is stopping");
    if (job.invalid) throw pmo::mcp::InvalidParamsError(job.error);
    if (job.failed) throw std::runtime_error(job.error);
    return job.result;
  }

  void execute(Job& job) {
    try {
      if (job.kind == Job::GetPatch) job.result = live_get_patch(shell);
      else if (job.kind == Job::LoadPatch) job.result = live_load_patch_live(shell, job.text);
      else if (job.kind == Job::SetParameter)
        job.result = live_set_parameter(shell, job.module, job.param, job.value);
      else if (job.kind == Job::PlayNotes) job.result = live_play_notes(shell, job.text);
      else job.result = live_read_meters(shell);
    } catch (const pmo::mcp::InvalidParamsError& error) {
      job.invalid = true;
      job.error = error.what();
    } catch (const std::exception& error) {
      job.failed = true;
      job.error = error.what();
    }
  }

  void run_thread() {
    LiveInputBuffer buffer(stop_input);
    std::istream in(&buffer);
    std::ostream out(std::cout.rdbuf());
    std::string root;
    if (const char* env = std::getenv("PMO_MCP_ROOT"); env != nullptr && *env != '\0') root = env;
    try {
      pmo::mcp::run(in, out, root, this);
    } catch (...) {
    }
  }

  Shell* shell = nullptr;
  std::mutex mutex;
  std::condition_variable cv;
  std::vector<Job*> queue;
  bool stopping = false;
  std::atomic<bool> stop_input{false};
  std::thread thread;
};

void pump_live_jobs(Shell* s) {
  LiveController* controller = s->live;
  if (controller == nullptr) return;
  std::vector<LiveController::Job*> jobs;
  {
    std::lock_guard lock(controller->mutex);
    jobs.swap(controller->queue);
  }
  if (jobs.empty()) return;
  for (LiveController::Job* job : jobs) controller->execute(*job);
  {
    std::lock_guard lock(controller->mutex);
    for (LiveController::Job* job : jobs) job->done = true;
  }
  controller->cv.notify_all();
}

void start_live_mcp(Shell* s) {
  if (s == nullptr || !process_has_mcp_flag()) return;
  const char* flavor = wrapper_flavor(s->host);
  if (flavor == nullptr || std::strcmp(flavor, CLAP_WRAPPER_HOST_FLAVOR_STANDALONE) != 0) return;
  auto* controller = new (std::nothrow) LiveController(s);
  if (controller == nullptr) return;
  s->live = controller;
  s->live_enabled.store(true, std::memory_order_release);
  try {
    controller->thread = std::thread([controller]() { controller->run_thread(); });
  } catch (...) {
    s->live = nullptr;
    s->live_enabled.store(false, std::memory_order_release);
    delete controller;
  }
}

void stop_live_mcp(Shell* s) {
  LiveController* controller = s->live;
  if (controller == nullptr) return;
  {
    std::lock_guard lock(controller->mutex);
    controller->stopping = true;
    controller->queue.clear();
  }
  controller->stop_input.store(true, std::memory_order_release);
  controller->cv.notify_all();
  if (controller->thread.joinable()) controller->thread.join();
  delete controller;
  s->live = nullptr;
  s->live_enabled.store(false, std::memory_order_release);
}

}
