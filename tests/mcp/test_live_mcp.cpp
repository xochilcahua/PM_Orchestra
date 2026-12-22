// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/analyze/wav.h>
#include <pmo/engine.h>
#include <pmo/patch.h>
#include <pmo/registry.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <poll.h>
#include <set>
#include <stdexcept>
#include <string>
#include <sys/types.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>

#if defined(__APPLE__)
#include <libproc.h>
#include <sys/proc_info.h>
#elif defined(__linux__)
#include <limits.h>
#endif

namespace {

using Json = nlohmann::json;

struct TestFailure : std::runtime_error {
  using std::runtime_error::runtime_error;
};

void require(bool ok, const std::string& message) {
  if (!ok) throw TestFailure(message);
}

std::string slurp(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  require(file.is_open(), "cannot read " + path);
  std::string data{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
  require(!file.bad(), "cannot read " + path);
  return data;
}

void spit(const std::string& path, std::string_view data) {
  std::ofstream file(path, std::ios::binary | std::ios::trunc);
  require(file.is_open(), "cannot write " + path);
  file.write(data.data(), std::streamsize(data.size()));
  require(file.good(), "cannot write " + path);
}

std::string shell_quote(const std::string& text) {
  std::string out = "'";
  for (char c : text) {
    if (c == '\'') out += "'\\''";
    else out.push_back(c);
  }
  out.push_back('\'');
  return out;
}

void require_command(int status, const std::string& err_path, const std::string& what) {
  if (status == -1 || !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
    std::string err;
    try {
      err = slurp(err_path);
    } catch (const std::exception&) {
      err = "no stderr capture";
    }
    throw TestFailure(what + " failed: " + err);
  }
}

int run_shell(const std::string& command) { return std::system(command.c_str()); }

std::string make_temp_dir() {
  static int counter = 0;
  const auto dir = std::filesystem::temp_directory_path() /
                   ("pmo_live_mcp_test_" + std::to_string(::getpid()) + "_" + std::to_string(counter++));
  std::filesystem::create_directories(dir);
  return dir.string();
}

void ignore_sigpipe() {
  static const bool done = []() {
    std::signal(SIGPIPE, SIG_IGN);
    return true;
  }();
  (void)done;
}

std::string field_string(const Json& object, const char* key) {
  require(object.is_object(), "expected JSON object, got " + object.dump());
  require(object.contains(key), std::string("missing field ") + key + " in " + object.dump());
  require(object[key].is_string(), std::string("field is not a string: ") + key);
  return object[key].get<std::string>();
}

const char* live_host_exe() { return PMO_LIVE_HOST_EXE; }

class HostProcess {
 public:
  HostProcess(const std::vector<std::string>& args, std::string cwd) : dir_(std::move(cwd)) {
    ignore_sigpipe();
    err_path_ = dir_ + "/host_stderr.txt";
    control_path_ = dir_ + "/control";
    int in_pipe[2] = {-1, -1};
    int out_pipe[2] = {-1, -1};
    require(::pipe(in_pipe) == 0, "cannot create stdin pipe");
    require(::pipe(out_pipe) == 0, "cannot create stdout pipe");
    pid_ = ::fork();
    require(pid_ >= 0, "cannot fork live test host");
    if (pid_ == 0) {
      ::dup2(in_pipe[0], STDIN_FILENO);
      ::dup2(out_pipe[1], STDOUT_FILENO);
      const int err_fd = ::open(err_path_.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
      if (err_fd >= 0) ::dup2(err_fd, STDERR_FILENO);
      ::close(in_pipe[0]);
      ::close(in_pipe[1]);
      ::close(out_pipe[0]);
      ::close(out_pipe[1]);
      if (err_fd >= 0) ::close(err_fd);
      long max_fd = ::sysconf(_SC_OPEN_MAX);
      if (max_fd < 0 || max_fd > 65536) max_fd = 65536;
      for (int fd = 3; fd < int(max_fd); ++fd) ::close(fd);
      ::unsetenv("PMO_MCP_ROOT");
      if (::chdir(dir_.c_str()) != 0) {
        std::perror("chdir");
        ::_exit(127);
      }
      std::vector<std::string> argv_storage = {live_host_exe()};
      for (const std::string& arg : args) argv_storage.push_back(arg);
      std::vector<char*> argv;
      argv.reserve(argv_storage.size() + 1);
      for (std::string& arg : argv_storage) argv.push_back(arg.data());
      argv.push_back(nullptr);
      ::execv(live_host_exe(), argv.data());
      std::perror("test_live_host");
      ::_exit(127);
    }
    ::close(in_pipe[0]);
    ::close(out_pipe[1]);
    in_fd_ = in_pipe[1];
    out_fd_ = out_pipe[0];
    const int flags = ::fcntl(out_fd_, F_GETFL, 0);
    if (flags >= 0) ::fcntl(out_fd_, F_SETFL, flags | O_NONBLOCK);
  }

  HostProcess(const HostProcess&) = delete;
  HostProcess& operator=(const HostProcess&) = delete;

  ~HostProcess() { cleanup(); }

  const std::string& dir() const { return dir_; }
  std::string path(const std::string& name) const { return dir_ + "/" + name; }
  pid_t pid() const { return pid_; }

  void send_raw(const std::string& line) {
    std::string data = line;
    data.push_back('\n');
    size_t offset = 0;
    while (offset < data.size()) {
      const ssize_t n = ::write(in_fd_, data.data() + offset, data.size() - offset);
      if (n > 0) {
        offset += size_t(n);
        continue;
      }
      if (n < 0 && errno == EINTR) continue;
      throw TestFailure("cannot write to live host: " + std::string(std::strerror(errno)) + stderr_suffix());
    }
  }

  void send_json(const Json& value) { send_raw(value.dump()); }

  std::string read_line(int timeout_ms = 5000) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    for (;;) {
      const size_t newline = buffer_.find('\n');
      if (newline != std::string::npos) {
        std::string line = buffer_.substr(0, newline);
        buffer_.erase(0, newline + 1);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        return line;
      }
      if (std::chrono::steady_clock::now() >= deadline)
        throw TestFailure("live host response timed out" + stderr_suffix());
      const int remaining = int(std::chrono::duration_cast<std::chrono::milliseconds>(
                                    deadline - std::chrono::steady_clock::now()).count());
      pollfd pfd{out_fd_, POLLIN, 0};
      const int ready = ::poll(&pfd, 1, std::max(remaining, 0));
      if (ready < 0) {
        if (errno == EINTR) continue;
        throw TestFailure("poll on live host failed: " + std::string(std::strerror(errno)));
      }
      if (ready == 0) continue;
      char chunk[8192];
      const ssize_t n = ::read(out_fd_, chunk, sizeof chunk);
      if (n > 0) {
        buffer_.append(chunk, size_t(n));
        continue;
      }
      if (n == 0) throw TestFailure("live host closed stdout before a response" + stderr_suffix());
      if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) continue;
      throw TestFailure("read from live host failed: " + std::string(std::strerror(errno)));
    }
  }

  bool expect_no_output(int timeout_ms) {
    if (buffer_.find('\n') != std::string::npos) return false;
    pollfd pfd{out_fd_, POLLIN, 0};
    const int ready = ::poll(&pfd, 1, timeout_ms);
    if (ready <= 0) return ready == 0;
    char chunk[256];
    const ssize_t n = ::read(out_fd_, chunk, sizeof chunk);
    if (n > 0) {
      buffer_.append(chunk, size_t(n));
      return false;
    }
    return n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK);
  }

  Json read_json() {
    const std::string line = read_line();
    try {
      Json value = Json::parse(line);
      require(value.is_object(), "response is not a JSON object: " + line);
      return value;
    } catch (const TestFailure&) {
      throw;
    } catch (const std::exception& e) {
      throw TestFailure("invalid JSON from live host (" + std::string(e.what()) + "): " + line);
    }
  }

  Json request(const std::string& method, const Json& params = Json()) {
    const int id = next_id_++;
    Json req = {{"jsonrpc", "2.0"}, {"id", id}, {"method", method}};
    if (!params.is_null()) req["params"] = params;
    send_json(req);
    Json response = read_json();
    require(response.contains("jsonrpc") && response["jsonrpc"] == "2.0",
            "response lacks jsonrpc 2.0: " + response.dump());
    require(response.contains("id") && response["id"] == id,
            "response id does not match " + std::to_string(id) + ": " + response.dump());
    return response;
  }

  void notify(const std::string& method, const Json& params = Json()) {
    Json notification = {{"jsonrpc", "2.0"}, {"method", method}};
    if (!params.is_null()) notification["params"] = params;
    send_json(notification);
  }

  Json handshake() {
    Json init = request("initialize", {{"protocolVersion", "2024-11-05"},
                                       {"capabilities", Json::object()},
                                       {"clientInfo", {{"name", "live-mcp-test"}, {"version", "1"}}}});
    require(init.contains("result") && !init.contains("error"), "initialize failed: " + init.dump());
    require(field_string(init["result"], "protocolVersion").size() > 0, "protocolVersion is empty");
    require(init["result"].contains("capabilities") && init["result"]["capabilities"].is_object(),
            "capabilities missing");
    require(init["result"].contains("serverInfo") && init["result"]["serverInfo"].is_object(),
            "serverInfo missing");
    require(field_string(init["result"]["serverInfo"], "name") == "pmo-mcp", "serverInfo.name is not pmo-mcp");
    notify("notifications/initialized");
    Json pong = request("ping");
    require(pong.contains("result") && pong["result"].is_object() && !pong.contains("error"),
            "ping failed: " + pong.dump());
    return init;
  }

  struct ToolResult {
    bool is_error = false;
    std::string text;
    Json payload;
  };

  ToolResult call_tool(const std::string& name, const Json& args) {
    Json response = request("tools/call", {{"name", name}, {"arguments", args}});
    require(!response.contains("error"), "tools/call " + name + " failed: " + response.dump());
    require(response.contains("result") && response["result"].is_object(),
            "tools/call " + name + " lacks result: " + response.dump());
    const Json& result = response["result"];
    require(result.contains("content") && result["content"].is_array() && result["content"].size() == 1,
            "tools/call " + name + " needs one content item: " + response.dump());
    const Json& item = result["content"][0];
    require(field_string(item, "type") == "text", "tools/call " + name + " content is not text");
    ToolResult out;
    out.is_error = result.contains("isError") && result["isError"].is_boolean() && result["isError"].get<bool>();
    out.text = field_string(item, "text");
    try {
      out.payload = Json::parse(out.text);
    } catch (const std::exception& e) {
      throw TestFailure("tool " + name + " text is not JSON (" + e.what() + "): " + out.text);
    }
    require(out.payload.is_object(), "tool " + name + " text is not a JSON object: " + out.text);
    return out;
  }

  Json call_error(const std::string& name, const Json& args) {
    Json response = request("tools/call", {{"name", name}, {"arguments", args}});
    require(!response.contains("result"), "tools/call " + name + " unexpectedly succeeded: " + response.dump());
    require(response.contains("error") && response["error"].is_object(),
            "tools/call " + name + " lacks error: " + response.dump());
    const Json& error = response["error"];
    require(error.contains("code") && error["code"].is_number_integer(),
            "tools/call " + name + " error lacks code: " + response.dump());
    require(error.contains("message") && error["message"].is_string() &&
                !error["message"].get<std::string>().empty(),
            "tools/call " + name + " error lacks message: " + response.dump());
    return error;
  }

  std::string control(const std::string& command, int timeout_ms = 5000) {
    const std::string out_path = control_path_ + ".out";
    const std::string temporary = control_path_ + ".tmp";
    std::error_code ec;
    std::filesystem::remove(out_path, ec);
    {
      std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
      require(file.is_open(), "cannot write control file");
      file << command << "\n";
    }
    std::filesystem::rename(temporary, control_path_, ec);
    require(!ec, "cannot publish control file");
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    for (;;) {
      if (std::filesystem::exists(out_path, ec) && !ec) {
        std::string text = slurp(out_path);
        std::filesystem::remove(out_path, ec);
        while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) text.pop_back();
        if (!text.empty()) return text;
      }
      if (std::chrono::steady_clock::now() >= deadline)
        throw TestFailure("control command timed out: " + command + stderr_suffix());
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
  }

  uint64_t frames() {
    const std::string response = control("frames");
    if (response.rfind("value ", 0) != 0) throw TestFailure("bad frames response: " + response);
    return std::stoull(response.substr(6));
  }

  void wait_frames(uint64_t wanted, int timeout_ms = 5000) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    for (;;) {
      if (frames() >= wanted) return;
      if (std::chrono::steady_clock::now() >= deadline)
        throw TestFailure("audio clock did not reach " + std::to_string(wanted) + stderr_suffix());
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
  }

  int stop() {
    if (pid_ > 0 && !reaped_) {
      ::kill(pid_, SIGTERM);
      int status = 0;
      const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
      for (;;) {
        const pid_t done = ::waitpid(pid_, &status, WNOHANG);
        if (done == pid_) {
          reaped_ = true;
          last_status_ = status;
          break;
        }
        if (done < 0) {
          if (errno == EINTR) continue;
          throw TestFailure("waitpid failed: " + std::string(std::strerror(errno)));
        }
        if (std::chrono::steady_clock::now() >= deadline) {
          ::kill(pid_, SIGKILL);
          while (::waitpid(pid_, &status, 0) < 0 && errno == EINTR) {}
          reaped_ = true;
          last_status_ = status;
          throw TestFailure("live host did not exit after SIGTERM" + stderr_suffix());
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
      }
    }
    if (in_fd_ >= 0) {
      ::close(in_fd_);
      in_fd_ = -1;
    }
    if (out_fd_ >= 0) {
      ::close(out_fd_);
      out_fd_ = -1;
    }
    return reaped_ && WIFEXITED(last_status_) ? WEXITSTATUS(last_status_) : -1;
  }

 private:
  std::string stderr_suffix() const {
    std::ifstream file(err_path_, std::ios::binary);
    if (!file.is_open()) return {};
    std::string err{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    while (!err.empty() && (err.back() == '\n' || err.back() == '\r')) err.pop_back();
    if (err.empty()) return {};
    return " (stderr: " + err + ")";
  }

  void cleanup() {
    if (in_fd_ >= 0) {
      ::close(in_fd_);
      in_fd_ = -1;
    }
    if (pid_ > 0 && !reaped_) {
      const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(500);
      int status = 0;
      for (;;) {
        const pid_t done = ::waitpid(pid_, &status, WNOHANG);
        if (done == pid_) {
          reaped_ = true;
          break;
        }
        if (done < 0) {
          reaped_ = true;
          break;
        }
        if (std::chrono::steady_clock::now() >= deadline) {
          ::kill(pid_, SIGKILL);
          while (::waitpid(pid_, &status, 0) < 0 && errno == EINTR) {}
          reaped_ = true;
          break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
      }
    }
    if (out_fd_ >= 0) {
      ::close(out_fd_);
      out_fd_ = -1;
    }
  }

  pid_t pid_ = -1;
  int in_fd_ = -1;
  int out_fd_ = -1;
  std::string buffer_;
  std::string dir_;
  std::string err_path_;
  std::string control_path_;
  int next_id_ = 1;
  bool reaped_ = false;
  int last_status_ = 0;
};

std::string live_patch_text() {
  return R"({
  "format": 1,
  "settings": {"polyphony": 8, "block_size": 16, "seed": 7, "safety_limiter": false},
  "modules": [
    {"id": 1, "type": "note_in"},
    {"id": 2, "type": "analog_osc"},
    {"id": 3, "type": "envelope", "params": {"attack": 0.01, "decay": 0.1, "sustain": 0.6, "release": 0.2}},
    {"id": 4, "type": "vca"},
    {"id": 5, "type": "voice_mix", "params": {"max_tail": 0.0}},
    {"id": 6, "type": "audio_out"}
  ],
  "cables": [
    {"from": {"module": 1, "outlet": "pitch"}, "to": {"module": 2, "inlet": "pitch"}, "amount": 1.0},
    {"from": {"module": 1, "outlet": "gate"}, "to": {"module": 3, "inlet": "gate"}, "amount": 1.0},
    {"from": {"module": 2, "outlet": "out"}, "to": {"module": 4, "inlet": "in"}, "amount": 1.0},
    {"from": {"module": 3, "outlet": "out"}, "to": {"module": 4, "param": "gain"}, "amount": 1.0},
    {"from": {"module": 4, "outlet": "out"}, "to": {"module": 5, "inlet": "left"}, "amount": 1.0},
    {"from": {"module": 4, "outlet": "out"}, "to": {"module": 5, "inlet": "right"}, "amount": 1.0},
    {"from": {"module": 5, "outlet": "left"}, "to": {"module": 6, "inlet": "left"}, "amount": 1.0},
    {"from": {"module": 5, "outlet": "right"}, "to": {"module": 6, "inlet": "right"}, "amount": 1.0}
  ],
  "exposed": []
})";
}

std::string live_notes_text() { return "0 note_on 60 0.8\n4800 note_off 60 0.3\n"; }

std::string live_control_patch_text() {
  std::string patch = live_patch_text();
  const std::string empty_exposed = "\"exposed\": []";
  const size_t at = patch.find(empty_exposed);
  require(at != std::string::npos, "live patch fixture has no exposed list");
  patch.replace(at, empty_exposed.size(),
                "\"exposed\": [{\"module\": 2, \"param\": \"pulse_width\", \"slot\": 0}]");
  return patch;
}

std::string live_guard_patch_text(double level) {
  std::string patch = R"({
  "format": 1,
  "settings": {"polyphony": 8, "block_size": 16, "seed": 3, "safety_limiter": false},
  "modules": [
    {"id": 1, "type": "note_in"},
    {"id": 2, "type": "t37_osc", "params": {"level": 0.5}},
    {"id": 3, "type": "t37_nan", "params": {"key": 60.0, "at": 0.01}},
    {"id": 4, "type": "voice_mix", "params": {"max_tail": 0.0}},
    {"id": 5, "type": "audio_out"}
  ],
  "cables": [
    {"from": {"module": 1, "outlet": "pitch"}, "to": {"module": 2, "inlet": "pitch"}, "amount": 1.0},
    {"from": {"module": 2, "outlet": "out"}, "to": {"module": 3, "inlet": "in"}, "amount": 1.0},
    {"from": {"module": 1, "outlet": "pitch"}, "to": {"module": 3, "inlet": "pitch"}, "amount": 1.0},
    {"from": {"module": 3, "outlet": "out"}, "to": {"module": 4, "inlet": "left"}, "amount": 1.0},
    {"from": {"module": 3, "outlet": "out"}, "to": {"module": 4, "inlet": "right"}, "amount": 1.0},
    {"from": {"module": 4, "outlet": "left"}, "to": {"module": 5, "inlet": "left"}, "amount": 1.0},
    {"from": {"module": 4, "outlet": "right"}, "to": {"module": 5, "inlet": "right"}, "amount": 1.0}
  ],
  "exposed": []
})";
  const std::string needle = "\"level\": 0.5";
  const size_t at = patch.find(needle);
  require(at != std::string::npos, "guard patch fixture has no level");
  patch.replace(at, needle.size(), "\"level\": " + std::to_string(level));
  return patch;
}

std::string invalid_patch_text() {
  return R"({"format":1,"modules":[{"id":1,"type":"no_such_module"}]})";
}

Json canonical_patch_object(const std::string& text) {
  pmo::Patch parsed;
  const pmo::LoadResult loaded = pmo::load_patch(text, pmo::Registry::global(), parsed, 48000.0f);
  require(loaded.ok, "test patch does not load: " + loaded.error);
  const pmo::CompileResult compiled = pmo::compile(parsed, pmo::Registry::global(), 48000.0);
  require(compiled.schedule != nullptr, "test patch does not compile: " + compiled.error);
  return Json::parse(pmo::save_patch(parsed));
}

const Json* patch_module(const Json& patch, uint32_t id) {
  require(patch.is_object() && patch.contains("modules") && patch["modules"].is_array(), "patch has no modules");
  for (const Json& module : patch["modules"])
    if (module.contains("id") && module["id"].is_number_unsigned() && module["id"].get<uint32_t>() == id)
      return &module;
  return nullptr;
}

double param_value(const Json& patch, uint32_t id, const std::string& param, bool& found) {
  const Json* module = patch_module(patch, id);
  found = false;
  if (module == nullptr || !module->contains("params") || !(*module)["params"].is_object()) return 0.0;
  const auto at = (*module)["params"].find(param);
  if (at == (*module)["params"].end() || !at->is_number()) return 0.0;
  found = true;
  return at->get<double>();
}

bool has_socket_fd(pid_t pid) {
#if defined(__linux__)
  const std::string dir = "/proc/" + std::to_string(pid) + "/fd";
  std::error_code ec;
  std::filesystem::directory_iterator it(dir, ec);
  require(!ec, "cannot inspect " + dir + ": " + ec.message());
  for (const auto& entry : it) {
    std::array<char, 256> buf{};
    const ssize_t n = ::readlink(entry.path().c_str(), buf.data(), buf.size() - 1);
    if (n > 0) {
      const std::string target(buf.data(), size_t(n));
      if (target.rfind("socket:[", 0) == 0) return true;
    }
  }
  return false;
#elif defined(__APPLE__)
  const int size = ::proc_pidinfo(pid, PROC_PIDLISTFDS, 0, nullptr, 0);
  require(size > 0, "cannot list live host file descriptors");
  std::vector<proc_fdinfo> fds(size_t(size) / sizeof(proc_fdinfo) + 4);
  const int got = ::proc_pidinfo(pid, PROC_PIDLISTFDS, 0, fds.data(), int(fds.size() * sizeof(proc_fdinfo)));
  require(got > 0, "cannot list live host file descriptors");
  const size_t count = size_t(got) / sizeof(proc_fdinfo);
  for (size_t i = 0; i < count; ++i)
    if (fds[i].proc_fdtype == PROX_FDTYPE_SOCKET) return true;
  return false;
#else
  (void)pid;
  return false;
#endif
}

std::string control_path_for(const std::string& dir) { return dir + "/control"; }

void write_capture_args(std::vector<std::string>& args, const std::string& dir) {
  args.push_back("--control");
  args.push_back(control_path_for(dir));
  args.push_back("--capture");
  args.push_back(dir + "/live.wav");
}

}

TEST_CASE("live mcp: standalone serves the live tools and gating leaves other launches unchanged") {
  const std::string dir = make_temp_dir();
  {
    std::vector<std::string> args = {"--mcp"};
    write_capture_args(args, dir);
    auto host = std::make_unique<HostProcess>(args, dir);
    host->handshake();
    const Json listed = host->request("tools/list");
    REQUIRE_FALSE(listed.contains("error"));
    const Json& tools = listed["result"]["tools"];
    REQUIRE(tools.is_array());
    std::set<std::string> names;
    for (const Json& tool : tools) {
      const std::string name = field_string(tool, "name");
      names.insert(name);
      REQUIRE_FALSE(field_string(tool, "description").empty());
      REQUIRE(tool.contains("inputSchema"));
      CHECK(tool["inputSchema"].is_object());
      CHECK(tool["inputSchema"]["type"] == "object");
    }
    const std::set<std::string> expected = {"list_modules", "validate_patch", "render_patch", "analyze_wav",
                                            "save_patch",    "load_patch",     "load_patch_live", "get_patch",
                                            "set_parameter", "play_notes",     "read_meters"};
    CHECK(names == expected);

    const auto modules = host->call_tool("list_modules", Json::object());
    REQUIRE_FALSE(modules.is_error);
    CHECK(modules.payload["modules"].size() == pmo::Registry::global().entries().size());

    const auto validated = host->call_tool("validate_patch", {{"patch", live_patch_text()}});
    REQUIRE_FALSE(validated.is_error);
    CHECK(validated.payload["ok"] == true);

    const auto patch = host->call_tool("get_patch", Json::object());
    REQUIRE_FALSE(patch.is_error);
    REQUIRE(patch.payload.contains("ok"));
    CHECK(patch.payload["ok"] == true);
    REQUIRE(patch.payload.contains("patch"));
    CHECK(patch.payload["patch"].is_object());

    CHECK_FALSE(has_socket_fd(host->pid()));
    CHECK(host->stop() == 0);
  }
  {
    const std::string plain_dir = make_temp_dir();
    std::vector<std::string> args = {"--control", control_path_for(plain_dir), "--capture", plain_dir + "/plain.wav"};
    auto host = std::make_unique<HostProcess>(args, plain_dir);
    host->wait_frames(1024);
    host->send_json({{"jsonrpc", "2.0"}, {"id", 1}, {"method", "initialize"}, {"params", Json::object()}});
    CHECK(host->expect_no_output(250));
    CHECK_FALSE(has_socket_fd(host->pid()));
    CHECK(host->stop() == 0);
  }
  {
    const std::string vst_dir = make_temp_dir();
    std::vector<std::string> args = {"--mcp", "--flavor", "vst3", "--control", control_path_for(vst_dir),
                                     "--capture", vst_dir + "/vst.wav"};
    auto host = std::make_unique<HostProcess>(args, vst_dir);
    host->wait_frames(1024);
    host->send_json({{"jsonrpc", "2.0"}, {"id", 1}, {"method", "initialize"}, {"params", Json::object()}});
    CHECK(host->expect_no_output(250));
    CHECK_FALSE(has_socket_fd(host->pid()));
    CHECK(host->stop() == 0);
  }
}

TEST_CASE("live mcp: load, set Parameter, window edits and play notes match pmo-render") {
  const std::string dir = make_temp_dir();
  const std::string control_path = control_path_for(dir);
  std::vector<std::string> args = {"--mcp", "--control", control_path, "--capture", dir + "/live.wav"};
  auto host = std::make_unique<HostProcess>(args, dir);
  host->handshake();

  const std::string patch_text = live_patch_text();
  const Json canonical = canonical_patch_object(patch_text);

  const auto loaded = host->call_tool("load_patch_live", {{"patch", patch_text}});
  REQUIRE_FALSE(loaded.is_error);
  CHECK(loaded.payload["ok"] == true);
  {
    const auto current = host->call_tool("get_patch", Json::object());
    REQUIRE_FALSE(current.is_error);
    REQUIRE(current.payload.contains("patch"));
    CHECK(current.payload["patch"] == canonical);
  }

  {
    const std::string patch_file = dir + "/input.patch.json";
    spit(patch_file, patch_text);
    const auto by_path = host->call_tool("load_patch_live", {{"path", patch_file}});
    REQUIRE_FALSE(by_path.is_error);
    CHECK(by_path.payload["ok"] == true);
  }

  CHECK(host->call_error("set_parameter", {{"module", 999}, {"param", "shape"}, {"value", 0.5}})["code"] == -32602);
  CHECK(host->call_error("set_parameter", {{"module", 2}, {"param", "no_such"}, {"value", 0.5}})["code"] == -32602);
  CHECK(host->call_error("set_parameter", {{"module", 2}, {"param", "shape"}, {"value", 1.5}})["code"] == -32602);
  CHECK(host->call_error("set_parameter", {{"module", 2}, {"param", "shape"}, {"value", -0.1}})["code"] == -32602);
  CHECK(host->call_error("set_parameter", {{"module", 2}, {"param", "shape"}, {"value", "loud"}})["code"] == -32602);
  CHECK(host->call_error("set_parameter", {{"param", "shape"}, {"value", 0.5}})["code"] == -32602);

  const uint64_t revision_before = std::stoull(host->control("revision").substr(6));
  const auto changed = host->call_tool("set_parameter", {{"module", 2}, {"param", "shape"}, {"value", 0.25}});
  REQUIRE_FALSE(changed.is_error);
  CHECK(changed.payload["ok"] == true);
  const uint64_t revision_after_mcp = std::stoull(host->control("revision").substr(6));
  CHECK(revision_after_mcp > revision_before);

  {
    const auto current = host->call_tool("get_patch", Json::object());
    REQUIRE_FALSE(current.is_error);
    bool found = false;
    const double value = param_value(current.payload["patch"], 2, "shape", found);
    REQUIRE(found);
    CHECK(value == 0.25);
  }
  CHECK(host->control("read 2 shape") == "value 0.25");

  CHECK(host->control("edit 2 shape 0.75") == "ok");
  {
    const auto current = host->call_tool("get_patch", Json::object());
    REQUIRE_FALSE(current.is_error);
    bool found = false;
    const double value = param_value(current.payload["patch"], 2, "shape", found);
    REQUIRE(found);
    CHECK(value == 0.75);
  }
  const uint64_t revision_after_window = std::stoull(host->control("revision").substr(6));
  CHECK(revision_after_window > revision_after_mcp);
  const auto restored = host->call_tool("set_parameter", {{"module", 2}, {"param", "shape"}, {"value", 0.25}});
  REQUIRE_FALSE(restored.is_error);
  CHECK(host->control("read 2 shape") == "value 0.25");

  host->wait_frames(2048);
  {
    const auto meters = host->call_tool("read_meters", Json::object());
    REQUIRE_FALSE(meters.is_error);
    REQUIRE(meters.payload.contains("ok"));
    CHECK(meters.payload["ok"] == true);
    REQUIRE(meters.payload.contains("peak"));
    REQUIRE(meters.payload["peak"].is_array());
    REQUIRE(meters.payload.contains("rms"));
    REQUIRE(meters.payload["rms"].is_array());
    REQUIRE(meters.payload["peak"].size() == 2);
    REQUIRE(meters.payload["rms"].size() == 2);
    for (size_t c = 0; c < 2; ++c) {
      CHECK(meters.payload["peak"][c].get<double>() == 0.0);
      CHECK(meters.payload["rms"][c].get<double>() == 0.0);
    }
    REQUIRE(meters.payload.contains("voice_guard_events"));
    CHECK(meters.payload["voice_guard_events"].is_number_unsigned());
  }

  CHECK(host->call_error("play_notes", {{"notes", "0 bogus 60\n"}})["code"] == -32602);
  Json expected = canonical;
  for (Json& module : expected["modules"])
    if (module["id"] == 2) module["params"]["shape"] = 0.25;
  pmo::Patch final_parsed;
  const pmo::LoadResult final_loaded =
      pmo::load_patch(expected.dump(), pmo::Registry::global(), final_parsed, 48000.0f);
  REQUIRE(final_loaded.ok);
  const std::string final_patch_text = pmo::save_patch(final_parsed);
  REQUIRE(Json::parse(final_patch_text) == expected);

  const uint64_t before_play = host->frames();
  const std::string notes = live_notes_text();
  const auto played = host->call_tool("play_notes", {{"notes", notes}});
  REQUIRE_FALSE(played.is_error);
  REQUIRE(played.payload.contains("ok"));
  CHECK(played.payload["ok"] == true);
  REQUIRE(played.payload.contains("start_frame"));
  REQUIRE(played.payload["start_frame"].is_number_unsigned());
  const uint64_t start_frame = played.payload["start_frame"].get<uint64_t>();
  CHECK(start_frame % 512 == 0);
  CHECK(start_frame >= before_play + 1024);
  CHECK(start_frame >= before_play + 512);

  const std::string broken = invalid_patch_text();
  pmo::Patch scratch;
  const pmo::LoadResult broken_result = pmo::load_patch(broken, pmo::Registry::global(), scratch, 48000.0f);
  REQUIRE_FALSE(broken_result.ok);
  const auto refused = host->call_tool("load_patch_live", {{"patch", broken}});
  CHECK_FALSE(refused.is_error);
  REQUIRE(refused.payload.contains("ok"));
  CHECK(refused.payload["ok"] == false);
  REQUIRE(refused.payload.contains("error"));
  CHECK(refused.payload["error"].is_string());
  CHECK(refused.payload["error"].get<std::string>() == broken_result.error);
  {
    const auto current = host->call_tool("get_patch", Json::object());
    REQUIRE_FALSE(current.is_error);
    CHECK(current.payload["patch"] == expected);
  }

  const size_t render_frames = size_t(0.4 * 48000.0);
  host->wait_frames(start_frame + render_frames + 512);

  {
    const auto meters = host->call_tool("read_meters", Json::object());
    REQUIRE_FALSE(meters.is_error);
    REQUIRE(meters.payload["peak"].size() == 2);
    REQUIRE(meters.payload["rms"].size() == 2);
    for (size_t c = 0; c < 2; ++c) {
      CHECK(meters.payload["peak"][c].get<double>() > 0.0);
      CHECK(meters.payload["rms"][c].get<double>() > 0.0);
    }
    CHECK(meters.payload["voice_guard_events"].get<uint64_t>() == 0);
  }

  const uint64_t after_signal = host->frames();
  host->wait_frames(after_signal + 48000);
  {
    const auto meters = host->call_tool("read_meters", Json::object());
    REQUIRE_FALSE(meters.is_error);
    REQUIRE(meters.payload["peak"].size() == 2);
    REQUIRE(meters.payload["rms"].size() == 2);
    for (size_t c = 0; c < 2; ++c) {
      CHECK(meters.payload["peak"][c].get<double>() == 0.0);
      CHECK(meters.payload["rms"][c].get<double>() == 0.0);
    }
  }

  const std::string allocs = host->control("allocs");
  CHECK(allocs == "value 0");

  const auto final_patch = host->call_tool("get_patch", Json::object());
  REQUIRE_FALSE(final_patch.is_error);
  CHECK(final_patch.payload["patch"] == expected);

  CHECK(host->stop() == 0);

  const std::string patch_file = dir + "/render.patch.json";
  const std::string notes_file = dir + "/render.notes.txt";
  const std::string reference_wav = dir + "/reference.wav";
  const std::string render_err = dir + "/render.err";
  spit(patch_file, final_patch_text);
  spit(notes_file, notes);
  const std::string render_command = shell_quote(PMO_RENDER_EXE) + " " + shell_quote(patch_file) + " " +
                                     shell_quote(notes_file) +
                                     " --seconds 0.4 --rate 48000 --seed 7 --tempo 120 --host-buffer 512 --out " +
                                     shell_quote(reference_wav) + " >/dev/null 2> " + shell_quote(render_err);
  require_command(run_shell(render_command), render_err, "pmo-render");

  pmo::analyze::Audio live_audio, reference_audio;
  std::string error;
  REQUIRE(pmo::analyze::read_wav(dir + "/live.wav", live_audio, &error));
  REQUIRE(pmo::analyze::read_wav(reference_wav, reference_audio, &error));
  REQUIRE(live_audio.channels.size() == 2);
  REQUIRE(reference_audio.channels.size() == 2);
  REQUIRE(reference_audio.channels[0].size() == render_frames);
  REQUIRE(live_audio.channels[0].size() >= start_frame + render_frames);
  require(live_audio.sample_rate == 48000.0 && reference_audio.sample_rate == 48000.0,
          "sample rate mismatch");
  for (size_t channel = 0; channel < 2; ++channel) {
    for (size_t i = 0; i < render_frames; ++i) {
      const float a = live_audio.channels[channel][start_frame + i];
      const float b = reference_audio.channels[channel][i];
      if (std::memcmp(&a, &b, sizeof(float)) != 0) {
        throw TestFailure("live output differs from pmo-render at channel " + std::to_string(channel) +
                          " frame " + std::to_string(i) + " (live " + std::to_string(a) + ", render " +
                          std::to_string(b) + ")");
      }
    }
  }
}

TEST_CASE("live mcp: set_parameter syncs host Control Slots") {
  const std::string dir = make_temp_dir();
  std::vector<std::string> args = {"--mcp", "--control", control_path_for(dir), "--capture", dir + "/live.wav"};
  auto host = std::make_unique<HostProcess>(args, dir);
  host->handshake();

  const auto loaded = host->call_tool("load_patch_live", {{"patch", live_control_patch_text()}});
  REQUIRE_FALSE(loaded.is_error);
  CHECK(loaded.payload["ok"] == true);
  host->wait_frames(2048);

  CHECK(host->control("slot 0 0.8") == "ok");
  const uint64_t after_slot = host->frames();
  host->wait_frames(after_slot + 1024);

  const auto set = host->call_tool("set_parameter", {{"module", 2}, {"param", "shape"}, {"value", 0.25}});
  REQUIRE_FALSE(set.is_error);
  CHECK(set.payload["ok"] == true);

  const std::string synced = host->control("read 2 pulse_width");
  REQUIRE(synced.rfind("value ", 0) == 0);
  const double pulse_width = std::stod(synced.substr(6));
  CHECK(pulse_width > 0.79);
  CHECK(pulse_width < 0.81);
  CHECK(host->control("read 2 shape") == "value 0.25");

  const auto current = host->call_tool("get_patch", Json::object());
  REQUIRE_FALSE(current.is_error);
  bool found = false;
  const double patched_width = param_value(current.payload["patch"], 2, "pulse_width", found);
  REQUIRE(found);
  CHECK(patched_width > 0.79);
  CHECK(patched_width < 0.81);
  CHECK(host->stop() == 0);
}

TEST_CASE("live mcp: live writes keep the Part 1 write-root rules") {
  const std::string dir = make_temp_dir();
  std::vector<std::string> args = {"--mcp", "--control", control_path_for(dir), "--capture", dir + "/live.wav"};
  auto host = std::make_unique<HostProcess>(args, dir);
  host->handshake();

  const std::string patch_text = live_patch_text();
  const std::string outside = make_temp_dir();
  const std::string outside_name = std::filesystem::path(outside).filename().string();
  const std::string dots = "../" + outside_name + "/dots.json";
  CHECK(host->call_error("save_patch", {{"path", dots}, {"patch", patch_text}})["code"] == -32602);
  CHECK_FALSE(std::filesystem::exists(outside + "/dots.json"));

  std::filesystem::create_directory_symlink(outside, host->path("escape_dir"));
  CHECK(host->call_error("save_patch", {{"path", "escape_dir/symlink.json"}, {"patch", patch_text}})["code"] == -32602);
  CHECK_FALSE(std::filesystem::exists(outside + "/symlink.json"));

  const std::string outside_target = outside + "/target.json";
  spit(outside_target, "sentinel");
  std::filesystem::create_symlink(outside_target, host->path("escape_file.json"));
  CHECK(host->call_error("save_patch", {{"path", "escape_file.json"}, {"patch", patch_text}})["code"] == -32602);
  CHECK(slurp(outside_target) == "sentinel");

  CHECK(host->call_error("save_patch", {{"path", "patch.txt"}, {"patch", patch_text}})["code"] == -32602);
  CHECK_FALSE(std::filesystem::exists(host->path("patch.txt")));
  CHECK(host->call_error("render_patch",
                         {{"patch", patch_text}, {"seconds", 0.01}, {"out", "render.json"}})["code"] == -32602);
  CHECK_FALSE(std::filesystem::exists(host->path("render.json")));
  CHECK(host->call_error("render_patch",
                         {{"patch", patch_text}, {"seconds", 0.01}, {"out", "../" + outside_name + "/escape.wav"}})["code"] ==
        -32602);
  CHECK_FALSE(std::filesystem::exists(outside + "/escape.wav"));

  const std::string saved = "saved.json";
  const auto first = host->call_tool("save_patch", {{"path", saved}, {"patch", patch_text}});
  REQUIRE_FALSE(first.is_error);
  CHECK(first.payload["ok"] == true);
  const std::string first_bytes = slurp(host->path(saved));
  CHECK(Json::parse(first_bytes) == canonical_patch_object(patch_text));
  const Json overwrite_denied = host->call_error("save_patch", {{"path", saved}, {"patch", live_control_patch_text()}});
  CHECK(overwrite_denied["code"] == -32602);
  CHECK(overwrite_denied["message"].get<std::string>().find("overwrite") != std::string::npos);
  CHECK(slurp(host->path(saved)) == first_bytes);
  const auto overwritten = host->call_tool(
      "save_patch", {{"path", saved}, {"patch", live_control_patch_text()}, {"overwrite", true}});
  REQUIRE_FALSE(overwritten.is_error);
  CHECK(overwritten.payload["ok"] == true);
  CHECK(slurp(host->path(saved)) != first_bytes);
  CHECK(Json::parse(slurp(host->path(saved))) == canonical_patch_object(live_control_patch_text()));
  CHECK(host->stop() == 0);
}

TEST_CASE("live mcp: Voice Guard count survives a schedule swap") {
  const std::string dir = make_temp_dir();
  std::vector<std::string> args = {"--mcp", "--control", control_path_for(dir), "--capture", dir + "/live.wav"};
  auto host = std::make_unique<HostProcess>(args, dir);
  host->handshake();

  const auto loaded = host->call_tool("load_patch_live", {{"patch", live_guard_patch_text(0.5)}});
  REQUIRE_FALSE(loaded.is_error);
  CHECK(loaded.payload["ok"] == true);
  host->wait_frames(1024);

  const auto first_play = host->call_tool("play_notes", {{"notes", "0 note_on 60 0.8\n"}});
  REQUIRE_FALSE(first_play.is_error);
  const uint64_t first_start = first_play.payload["start_frame"].get<uint64_t>();
  host->wait_frames(first_start + 2048);

  const auto swapped = host->call_tool("load_patch_live", {{"patch", live_guard_patch_text(0.4)}});
  REQUIRE_FALSE(swapped.is_error);
  CHECK(swapped.payload["ok"] == true);
  const uint64_t after_swap = host->frames();
  host->wait_frames(after_swap + 1024);

  const auto second_play = host->call_tool("play_notes", {{"notes", "0 note_on 60 0.8\n"}});
  REQUIRE_FALSE(second_play.is_error);
  const uint64_t second_start = second_play.payload["start_frame"].get<uint64_t>();
  host->wait_frames(second_start + 2048);

  const auto meters = host->call_tool("read_meters", Json::object());
  REQUIRE_FALSE(meters.is_error);
  REQUIRE(meters.payload.contains("voice_guard_events"));
  CHECK(meters.payload["voice_guard_events"].get<uint64_t>() == 2);
  CHECK(host->stop() == 0);
}

TEST_CASE("live mcp: Engine Voice Guard count survives a schedule swap") {
  auto schedule_of = [](const std::string& text) {
    pmo::Patch patch;
    const pmo::LoadResult loaded = pmo::load_patch(text, pmo::Registry::global(), patch, 48000.0f);
    require(loaded.ok, "guard patch does not load: " + loaded.error);
    pmo::CompileResult compiled = pmo::compile(patch, pmo::Registry::global(), 48000.0);
    require(compiled.schedule != nullptr, "guard patch does not compile: " + compiled.error);
    return std::move(compiled.schedule);
  };
  pmo::Engine engine(schedule_of(live_guard_patch_text(0.5)));
  std::array<float, 512> left{}, right{};
  const float* in[2] = {left.data(), right.data()};
  float* out[2] = {left.data(), right.data()};
  pmo::Transport transport{120.0, 0.0, true};
  pmo::Event note{};
  note.kind = pmo::Event::NoteOn;
  note.frame = 0;
  note.channel = 0;
  note.key = 60;
  note.note_id = -1;
  note.velocity = 0.8f;
  note.port = 0;
  engine.process(in, out, 512, transport, std::span<const pmo::Event>(&note, 1));
  REQUIRE(engine.voice_guard_events() == 1);

  REQUIRE(engine.post_schedule(schedule_of(live_guard_patch_text(0.4))));
  engine.process(in, out, 512, transport, {});
  CHECK(engine.voice_guard_events() == 1);

  engine.process(in, out, 512, transport, std::span<const pmo::Event>(&note, 1));
  CHECK(engine.voice_guard_events() == 2);
}

TEST_CASE("live mcp: malformed and oversized requests behave as Part 1 while audio runs") {
  const std::string dir = make_temp_dir();
  std::vector<std::string> args = {"--mcp", "--control", control_path_for(dir), "--capture", dir + "/live.wav"};
  auto host = std::make_unique<HostProcess>(args, dir);
  host->handshake();

  host->send_raw("{");
  Json response = host->read_json();
  REQUIRE(response.contains("error"));
  CHECK(response["id"].is_null());
  CHECK(response["error"]["code"] == -32700);

  host->send_json(Json::array());
  response = host->read_json();
  REQUIRE(response.contains("error"));
  CHECK(response["id"].is_null());
  CHECK(response["error"]["code"] == -32600);

  host->send_json({{"jsonrpc", "1.0"}, {"id", 2}, {"method", "ping"}});
  response = host->read_json();
  REQUIRE(response.contains("error"));
  CHECK(response["id"] == 2);
  CHECK(response["error"]["code"] == -32600);

  host->send_json({{"jsonrpc", "2.0"}, {"id", 3}, {"method", "no/such/method"}});
  response = host->read_json();
  REQUIRE(response.contains("error"));
  CHECK(response["id"] == 3);
  CHECK(response["error"]["code"] == -32601);

  host->send_json({{"jsonrpc", "2.0"},
                   {"id", 4},
                   {"method", "tools/call"},
                   {"params", {{"name", "no_such_tool"}, {"arguments", Json::object()}}}});
  response = host->read_json();
  REQUIRE(response.contains("error"));
  CHECK(response["id"] == 4);
  CHECK(response["error"]["code"] == -32602);

  host->send_json({{"jsonrpc", "2.0"},
                   {"id", 5},
                   {"method", "tools/call"},
                   {"params", {{"name", "set_parameter"}, {"arguments", Json::object()}}}});
  response = host->read_json();
  REQUIRE(response.contains("error"));
  CHECK(response["id"] == 5);
  CHECK(response["error"]["code"] == -32602);

  host->notify("notifications/unknown_event", {{"value", 1}});
  const Json pong = host->request("ping");
  REQUIRE_FALSE(pong.contains("error"));
  CHECK(pong["result"].is_object());

  const uint64_t before = host->frames();
  host->wait_frames(before + 1024);
  const std::string huge(16u * 1024u * 1024u + 64u, 'x');
  host->send_raw(huge);
  response = host->read_json();
  REQUIRE(response.contains("error"));
  CHECK(response["id"].is_null());
  CHECK(response["error"]["code"] == -32700);
  CHECK(response["error"]["message"].get<std::string>().find("16777216") != std::string::npos);
  const Json after = host->request("ping");
  REQUIRE_FALSE(after.contains("error"));
  CHECK(host->frames() > before + 1024);
  CHECK(host->stop() == 0);
}
