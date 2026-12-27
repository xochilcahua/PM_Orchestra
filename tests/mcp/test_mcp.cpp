// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/analyze/wav.h>
#include <pmo/curve_text.h>
#include <pmo/engine.h>
#include <pmo/param_map.h>
#include <pmo/patch.h>
#include <pmo/registry.h>

#include <nlohmann/json.hpp>

#include "voices/sha256.h"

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
#include <random>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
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
  std::ofstream file(path, std::ios::binary);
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
                   ("pmo_mcp_test_" + std::to_string(::getpid()) + "_" + std::to_string(counter++));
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

struct ServerOptions {
  std::string cwd;
  std::vector<std::string> args;
  std::vector<std::string> env;
};

class Server {
 public:
  explicit Server(ServerOptions options = {}) : dir_(make_temp_dir()), err_path_(dir_ + "/stderr.txt") {
    ignore_sigpipe();
    int in_pipe[2] = {-1, -1};
    int out_pipe[2] = {-1, -1};
    require(::pipe(in_pipe) == 0, "cannot create stdin pipe");
    require(::pipe(out_pipe) == 0, "cannot create stdout pipe");
    pid_ = ::fork();
    require(pid_ >= 0, "cannot fork pmo-mcp");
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
      for (const std::string& entry : options.env) {
        const size_t eq = entry.find('=');
        if (eq == std::string::npos) continue;
        ::setenv(entry.substr(0, eq).c_str(), entry.substr(eq + 1).c_str(), 1);
      }
      const std::string cwd = options.cwd.empty() ? dir_ : options.cwd;
      if (::chdir(cwd.c_str()) != 0) {
        std::perror("chdir");
        ::_exit(127);
      }
      std::vector<std::string> argv_storage = {PMO_MCP_EXE};
      for (const std::string& arg : options.args) argv_storage.push_back(arg);
      std::vector<char*> argv;
      argv.reserve(argv_storage.size() + 1);
      for (std::string& arg : argv_storage) argv.push_back(arg.data());
      argv.push_back(nullptr);
      ::execv(PMO_MCP_EXE, argv.data());
      std::perror("pmo-mcp");
      ::_exit(127);
    }
    ::close(in_pipe[0]);
    ::close(out_pipe[1]);
    in_fd_ = in_pipe[1];
    out_fd_ = out_pipe[0];
    const int flags = ::fcntl(out_fd_, F_GETFL, 0);
    if (flags >= 0) ::fcntl(out_fd_, F_SETFL, flags | O_NONBLOCK);
  }

  Server(const Server&) = delete;
  Server& operator=(const Server&) = delete;

  ~Server() { cleanup(); }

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
      throw TestFailure("cannot write to pmo-mcp: " + std::string(std::strerror(errno)) + stderr_suffix());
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
        throw TestFailure("pmo-mcp response timed out" + stderr_suffix());
      const int remaining = int(std::chrono::duration_cast<std::chrono::milliseconds>(
                                    deadline - std::chrono::steady_clock::now()).count());
      pollfd pfd{out_fd_, POLLIN, 0};
      const int ready = ::poll(&pfd, 1, std::max(remaining, 0));
      if (ready < 0) {
        if (errno == EINTR) continue;
        throw TestFailure("poll on pmo-mcp failed: " + std::string(std::strerror(errno)));
      }
      if (ready == 0) continue;
      char chunk[4096];
      const ssize_t n = ::read(out_fd_, chunk, sizeof chunk);
      if (n > 0) {
        buffer_.append(chunk, size_t(n));
        continue;
      }
      if (n == 0) throw TestFailure("pmo-mcp closed stdout before a response" + stderr_suffix());
      if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) continue;
      throw TestFailure("read from pmo-mcp failed: " + std::string(std::strerror(errno)));
    }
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
      throw TestFailure("invalid JSON from pmo-mcp (" + std::string(e.what()) + "): " + line);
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
                                       {"clientInfo", {{"name", "mcp-test"}, {"version", "1"}}}});
    require(init.contains("result") && !init.contains("error"), "initialize failed: " + init.dump());
    const Json& result = init["result"];
    require(field_string(result, "protocolVersion").size() > 0, "initialize protocolVersion is empty");
    require(result.contains("capabilities") && result["capabilities"].is_object(),
            "initialize capabilities is missing");
    require(result["capabilities"].contains("tools") && result["capabilities"]["tools"].is_object(),
            "initialize capabilities.tools is missing");
    require(result.contains("serverInfo") && result["serverInfo"].is_object(),
            "initialize serverInfo is missing");
    require(field_string(result["serverInfo"], "name") == "pmo-mcp",
            "initialize serverInfo.name is not pmo-mcp");
    notify("notifications/initialized");
    Json pong = request("ping");
    require(pong.contains("result") && pong["result"].is_object() && !pong.contains("error"),
            "ping after initialized failed: " + pong.dump());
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

  int shutdown() {
    if (in_fd_ >= 0) {
      ::close(in_fd_);
      in_fd_ = -1;
    }
    int status = 0;
    if (pid_ > 0 && !reaped_) {
      const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
      for (;;) {
        const pid_t done = ::waitpid(pid_, &status, WNOHANG);
        if (done == pid_) {
          reaped_ = true;
          break;
        }
        if (done < 0) {
          if (errno == EINTR) continue;
          reaped_ = true;
          throw TestFailure("waitpid failed: " + std::string(std::strerror(errno)));
        }
        if (std::chrono::steady_clock::now() >= deadline) {
          ::kill(pid_, SIGKILL);
          while (::waitpid(pid_, &status, 0) < 0 && errno == EINTR) {}
          reaped_ = true;
          throw TestFailure("pmo-mcp did not exit after stdin closed" + stderr_suffix());
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
      }
    }
    if (out_fd_ >= 0) {
      ::close(out_fd_);
      out_fd_ = -1;
    }
    if (!(WIFEXITED(status) && WEXITSTATUS(status) == 0))
      throw TestFailure("pmo-mcp exited with an error" + stderr_suffix());
    return WEXITSTATUS(status);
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
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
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
  int next_id_ = 1;
  bool reaped_ = false;
};

const char* unit_name(pmo::Unit unit) {
  switch (unit) {
    case pmo::Unit::Plain: return "Plain";
    case pmo::Unit::Semitones: return "Semitones";
    case pmo::Unit::Decibels: return "Decibels";
    case pmo::Unit::Seconds: return "Seconds";
    case pmo::Unit::Hertz: return "Hertz";
    case pmo::Unit::Choice: return "Choice";
  }
  return "";
}

void check_ports(const Json& ports, std::span<const pmo::PortInfo> want, bool with_copies,
                 const std::string& where) {
  require(ports.is_array(), where + " is not an array");
  require(ports.size() == want.size(), where + " count mismatch");
  for (size_t i = 0; i < want.size(); ++i) {
    const std::string at = where + "[" + std::to_string(i) + "]";
    const Json& port = ports[i];
    require(field_string(port, "id") == want[i].id, at + ".id mismatch");
    require(field_string(port, "label") == want[i].label, at + ".label mismatch");
    if (with_copies) {
      require(port.contains("copies") && port["copies"].is_number_integer(), at + ".copies is missing");
      require(port["copies"].get<int>() == want[i].copies, at + ".copies mismatch");
    } else {
      require(!port.contains("copies"), at + " should not contain copies");
    }
  }
}

void check_params(const Json& params, std::span<const pmo::ParamInfo> want, const std::string& where) {
  require(params.is_array(), where + " is not an array");
  require(params.size() == want.size(), where + " count mismatch");
  for (size_t i = 0; i < want.size(); ++i) {
    const std::string at = where + "[" + std::to_string(i) + "]";
    const Json& param = params[i];
    const pmo::ParamInfo& expected = want[i];
    require(field_string(param, "id") == expected.id, at + ".id mismatch");
    require(field_string(param, "label") == expected.label, at + ".label mismatch");
    require(field_string(param, "unit") == unit_name(expected.unit), at + ".unit mismatch");
    require(field_string(param, "curve") == pmo::curve_text(expected.curve), at + ".curve mismatch");
    require(param.contains("knob_middle") && param["knob_middle"].is_number(), at + ".knob_middle is missing");
    require(param["knob_middle"].get<double>() == double(pmo::param_from_slot(expected, 0.5f)),
            at + ".knob_middle mismatch");
    for (const char* key : {"min", "max", "default"}) {
      require(param.contains(key) && param[key].is_number(), at + "." + key + " is missing");
    }
    require(param["min"].get<double>() == double(expected.min), at + ".min mismatch");
    require(param["max"].get<double>() == double(expected.max), at + ".max mismatch");
    require(param["default"].get<double>() == double(expected.def), at + ".default mismatch");
    require(param.contains("options") && param["options"].is_array(), at + ".options is missing");
    require(param["options"].size() == expected.options.size(), at + ".options count mismatch");
    for (size_t j = 0; j < expected.options.size(); ++j) {
      require(param["options"][j].is_string(), at + ".options[" + std::to_string(j) + "] is not a string");
      require(param["options"][j].get<std::string>() == expected.options[j],
              at + ".options[" + std::to_string(j) + "] mismatch");
    }
  }
}

std::string test_patch_text() {
  return R"({
  "format": 1,
  "settings": {"polyphony": 4, "block_size": 16, "seed": 7, "safety_limiter": false},
  "modules": [
    {"id": 1, "type": "note_in"},
    {"id": 2, "type": "analog_osc"},
    {"id": 3, "type": "envelope", "params": {"attack": 0.01, "decay": 0.1, "sustain": 0.6, "release": 0.2}},
    {"id": 4, "type": "vca"},
    {"id": 5, "type": "voice_mix", "params": {"max_tail": 0.5}},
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

std::string test_notes_text() { return "0 note_on 60 0.8\n24000 note_off 60 0.3\n"; }

std::string invalid_patch_text() {
  return R"({"format":1,"modules":[{"id":1,"type":"no_such_module"}]})";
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
  require(size > 0, "cannot list pmo-mcp file descriptors");
  std::vector<proc_fdinfo> fds(size_t(size) / sizeof(proc_fdinfo) + 4);
  const int got = ::proc_pidinfo(pid, PROC_PIDLISTFDS, 0, fds.data(), int(fds.size() * sizeof(proc_fdinfo)));
  require(got > 0, "cannot list pmo-mcp file descriptors");
  const size_t count = size_t(got) / sizeof(proc_fdinfo);
  for (size_t i = 0; i < count; ++i)
    if (fds[i].proc_fdtype == PROX_FDTYPE_SOCKET) return true;
  return false;
#else
  (void)pid;
  return false;
#endif
}

}

TEST_CASE("mcp: stdio server initializes, lists tools and every registered Module") {
  auto server = std::make_unique<Server>();
  const Json init = server->handshake();
  CHECK(init["result"]["serverInfo"]["name"].get<std::string>() == "pmo-mcp");

  Json tools_response = server->request("tools/list");
  REQUIRE_FALSE(tools_response.contains("error"));
  REQUIRE(tools_response.contains("result"));
  REQUIRE(tools_response["result"].contains("tools"));
  const Json& tools = tools_response["result"]["tools"];
  REQUIRE(tools.is_array());
  std::set<std::string> tool_names;
  for (const auto& tool : tools) {
    REQUIRE(tool.is_object());
    const std::string name = field_string(tool, "name");
    tool_names.insert(name);
    REQUIRE_FALSE(field_string(tool, "description").empty());
    REQUIRE(tool.contains("inputSchema"));
    REQUIRE(tool["inputSchema"].is_object());
    REQUIRE(tool["inputSchema"].contains("type"));
    CHECK(tool["inputSchema"]["type"] == "object");
  }
  const std::set<std::string> expected_tools = {"list_modules", "validate_patch", "render_patch",
                                                "analyze_wav", "save_patch", "load_patch"};
  CHECK(tool_names == expected_tools);
  CHECK(tools.size() == expected_tools.size());

  const auto listed = server->call_tool("list_modules", Json::object());
  REQUIRE_FALSE(listed.is_error);
  REQUIRE(listed.payload.contains("modules"));
  const Json& modules = listed.payload["modules"];
  REQUIRE(modules.is_array());
  const auto entries = pmo::Registry::global().entries();
  REQUIRE_FALSE(entries.empty());
  REQUIRE(modules.size() == entries.size());
  size_t seen = 0;
  for (const auto& entry : entries) {
    CAPTURE(entry.info->type);
    const auto found = std::find_if(modules.begin(), modules.end(), [&](const Json& module) {
      return module.is_object() && module.contains("type") && module["type"].is_string() &&
             module["type"].get<std::string>() == entry.info->type;
    });
    REQUIRE(found != modules.end());
    ++seen;
    const std::string where = std::string("module ") + entry.info->type;
    REQUIRE(field_string(*found, "label") == entry.info->label);
    REQUIRE(found->contains("inlets"));
    REQUIRE(found->contains("outlets"));
    REQUIRE(found->contains("parameters"));
    check_ports((*found)["inlets"], entry.info->inlets, true, where + " inlets");
    check_ports((*found)["outlets"], entry.info->outlets, false, where + " outlets");
    check_params((*found)["parameters"], entry.info->params, where + " parameters");
  }
  CHECK(seen == entries.size());
}

TEST_CASE("mcp: validate_patch returns load_patch errors for text and paths") {
  auto server = std::make_unique<Server>();
  server->handshake();

  const std::string good = test_patch_text();
  const auto valid = server->call_tool("validate_patch", {{"patch", good}});
  REQUIRE_FALSE(valid.is_error);
  REQUIRE(valid.payload.contains("ok"));
  CHECK(valid.payload["ok"] == true);
  CHECK_FALSE(valid.payload.contains("error"));

  pmo::Patch parsed;
  REQUIRE(pmo::load_patch(good, pmo::Registry::global(), parsed, 48000.0f).ok);
  const pmo::CompileResult compiled = pmo::compile(parsed, pmo::Registry::global(), 48000.0);
  REQUIRE(compiled.schedule != nullptr);
  const std::string good_path = server->path("good.patch.json");
  spit(good_path, good);
  const auto valid_path = server->call_tool("validate_patch", {{"path", good_path}});
  REQUIRE_FALSE(valid_path.is_error);
  REQUIRE(valid_path.payload.contains("ok"));
  CHECK(valid_path.payload["ok"] == true);

  auto check_invalid = [&](const std::string& text) {
    pmo::Patch scratch;
    const pmo::LoadResult loaded = pmo::load_patch(text, pmo::Registry::global(), scratch, 48000.0f);
    REQUIRE_FALSE(loaded.ok);
    REQUIRE_FALSE(loaded.error.empty());
    const auto result = server->call_tool("validate_patch", {{"patch", text}});
    CHECK_FALSE(result.is_error);
    REQUIRE(result.payload.contains("ok"));
    CHECK(result.payload["ok"] == false);
    REQUIRE(result.payload.contains("error"));
    REQUIRE(result.payload["error"].is_string());
    CHECK(result.payload["error"].get<std::string>() == loaded.error);
  };

  check_invalid(invalid_patch_text());
  check_invalid("{not json");

  const std::string bad = invalid_patch_text();
  const std::string bad_path = server->path("bad.patch.json");
  spit(bad_path, bad);
  pmo::Patch scratch;
  const pmo::LoadResult loaded = pmo::load_patch(bad, pmo::Registry::global(), scratch, 48000.0f);
  REQUIRE_FALSE(loaded.ok);
  const auto by_path = server->call_tool("validate_patch", {{"path", bad_path}});
  CHECK_FALSE(by_path.is_error);
  REQUIRE(by_path.payload.contains("ok"));
  CHECK(by_path.payload["ok"] == false);
  REQUIRE(by_path.payload["error"].is_string());
  CHECK(by_path.payload["error"].get<std::string>() == loaded.error);

  const auto patch_as_path = server->call_tool("validate_patch", {{"patch", bad_path}});
  CHECK_FALSE(patch_as_path.is_error);
  REQUIRE(patch_as_path.payload.contains("ok"));
  CHECK(patch_as_path.payload["ok"] == false);
  REQUIRE(patch_as_path.payload["error"].is_string());
  CHECK(patch_as_path.payload["error"].get<std::string>() == loaded.error);
}

TEST_CASE("mcp: render_patch matches pmo-render and analyze_wav matches pmo-analyze") {
  auto server = std::make_unique<Server>();
  server->handshake();

  const std::string patch_path = server->path("render.patch.json");
  const std::string notes_path = server->path("render.notes.txt");
  const std::string reference_wav = server->path("reference.wav");
  const std::string mcp_wav = server->path("mcp.wav");
  const std::string render_err = server->path("render.err");
  spit(patch_path, test_patch_text());
  spit(notes_path, test_notes_text());

  const std::string render_args = " " + shell_quote(patch_path) + " " + shell_quote(notes_path) +
                                  " --seconds 2 --rate 48000 --seed 7 --tempo 120 --out ";
  require_command(run_shell(shell_quote(PMO_RENDER_EXE) + render_args + shell_quote(reference_wav) +
                            " >/dev/null 2> " + shell_quote(render_err)),
                  render_err, "pmo-render");

  const auto rendered = server->call_tool(
      "render_patch", {{"patch", patch_path}, {"notes_path", notes_path}, {"seconds", 2}, {"rate", 48000},
                       {"seed", 7}, {"tempo", 120}, {"out", mcp_wav}});
  REQUIRE_FALSE(rendered.is_error);
  REQUIRE(rendered.payload.contains("path"));
  REQUIRE(rendered.payload["path"].is_string());
  CHECK(rendered.payload["path"].get<std::string>() == mcp_wav);
  REQUIRE(rendered.payload.contains("sha256"));
  REQUIRE(rendered.payload["sha256"].is_string());

  const std::string reference_bytes = slurp(reference_wav);
  const std::string mcp_bytes = slurp(mcp_wav);
  const std::string reference_hash = voices_test::sha256_hex(reference_bytes);
  CHECK(voices_test::sha256_hex(mcp_bytes) == reference_hash);
  CHECK(rendered.payload["sha256"].get<std::string>() == reference_hash);
  CHECK(reference_bytes == mcp_bytes);
  CHECK(reference_hash.size() == 64);

  pmo::analyze::Audio rendered_audio;
  REQUIRE(pmo::analyze::read_wav(mcp_wav, rendered_audio));
  CHECK(rendered_audio.sample_rate == 48000.0);
  CHECK(rendered_audio.channels.size() == 2);
  REQUIRE(rendered_audio.channels.size() == 2);
  CHECK(rendered_audio.channels[0].size() == 96000);
  CHECK(rendered_audio.channels[1].size() == 96000);

  const std::string reference_json = server->path("reference.json");
  const std::string reference_png = server->path("reference.png");
  const std::string mcp_png = server->path("mcp.png");
  const std::string analyze_err = server->path("analyze.err");
  const std::string analyze_command =
      shell_quote(PMO_ANALYZE_EXE) + " " + shell_quote(reference_wav) + " --json " +
      shell_quote(reference_json) + " --spectrogram " + shell_quote(reference_png) + " >/dev/null 2> " +
      shell_quote(analyze_err);
  require_command(run_shell(analyze_command), analyze_err, "pmo-analyze");

  const auto analyzed = server->call_tool("analyze_wav", {{"path", mcp_wav}, {"spectrogram", mcp_png}});
  REQUIRE_FALSE(analyzed.is_error);
  const std::string reference_text = slurp(reference_json);
  CHECK(analyzed.text == reference_text);
  REQUIRE(analyzed.payload.contains("channels"));
  REQUIRE(analyzed.payload["channels"].is_array());
  CHECK(analyzed.payload["channels"].size() == 2);
  CHECK(analyzed.payload["sample_rate"].get<double>() == 48000.0);
  CHECK(analyzed.payload["num_channels"].get<int>() == 2);
  CHECK(analyzed.payload["num_frames"].get<int>() == 96000);

  const std::string png = slurp(mcp_png);
  REQUIRE(png.size() > 8);
  CHECK(png.substr(1, 3) == "PNG");
  CHECK(png == slurp(reference_png));

  const auto missing = server->call_tool("analyze_wav", {{"path", server->path("missing.wav")}});
  CHECK(missing.is_error);
  REQUIRE(missing.payload.contains("ok"));
  CHECK(missing.payload["ok"] == false);
  REQUIRE(missing.payload.contains("error"));
  CHECK(missing.payload["error"].is_string());
  CHECK_FALSE(missing.payload["error"].get<std::string>().empty());

  pmo::Patch scratch;
  const std::string bad = invalid_patch_text();
  const pmo::LoadResult bad_load = pmo::load_patch(bad, pmo::Registry::global(), scratch, 48000.0f);
  REQUIRE_FALSE(bad_load.ok);
  const auto bad_render = server->call_tool("render_patch", {{"patch", bad}, {"seconds", 0.1},
                                                             {"out", server->path("bad.wav")}});
  CHECK(bad_render.is_error);
  REQUIRE(bad_render.payload.contains("ok"));
  CHECK(bad_render.payload["ok"] == false);
  REQUIRE(bad_render.payload.contains("error"));
  REQUIRE(bad_render.payload["error"].is_string());
  CHECK(bad_render.payload["error"].get<std::string>() == bad_load.error);
}

TEST_CASE("mcp: save_patch writes canonical Patch text and load_patch reads it") {
  auto server = std::make_unique<Server>();
  server->handshake();

  const std::string input = test_patch_text();
  pmo::Patch parsed;
  const pmo::LoadResult loaded = pmo::load_patch(input, pmo::Registry::global(), parsed, 48000.0f);
  REQUIRE(loaded.ok);
  const std::string canonical = pmo::save_patch(parsed);

  const std::string saved = server->path("saved.patch.json");
  const auto save = server->call_tool("save_patch", {{"path", saved}, {"patch", input}});
  REQUIRE_FALSE(save.is_error);
  REQUIRE(save.payload.contains("ok"));
  CHECK(save.payload["ok"] == true);
  REQUIRE(save.payload.contains("path"));
  REQUIRE(save.payload["path"].is_string());
  CHECK(save.payload["path"].get<std::string>() == saved);
  CHECK(slurp(saved) == canonical);

  const std::string saved_object = server->path("saved_object.patch.json");
  const auto save_object = server->call_tool(
      "save_patch", {{"path", saved_object}, {"patch", Json::parse(input)}});
  REQUIRE_FALSE(save_object.is_error);
  CHECK(save_object.payload["ok"] == true);
  CHECK(slurp(saved_object) == canonical);

  const std::string input_path = server->path("input.patch.json");
  spit(input_path, input);
  const std::string saved_path = server->path("saved_path.patch.json");
  const auto save_path = server->call_tool("save_patch", {{"path", saved_path}, {"patch", input_path}});
  REQUIRE_FALSE(save_path.is_error);
  CHECK(save_path.payload["ok"] == true);
  CHECK(slurp(saved_path) == canonical);

  const auto read = server->call_tool("load_patch", {{"path", saved}});
  REQUIRE_FALSE(read.is_error);
  REQUIRE(read.payload.contains("ok"));
  CHECK(read.payload["ok"] == true);
  REQUIRE(read.payload.contains("patch"));
  REQUIRE(read.payload["patch"].is_object());
  CHECK(read.payload["patch"] == Json::parse(canonical));

  const std::string bad = invalid_patch_text();
  const std::string bad_path = server->path("bad_load.patch.json");
  spit(bad_path, bad);
  pmo::Patch scratch;
  const pmo::LoadResult bad_load = pmo::load_patch(bad, pmo::Registry::global(), scratch, 48000.0f);
  REQUIRE_FALSE(bad_load.ok);
  const auto read_bad = server->call_tool("load_patch", {{"path", bad_path}});
  CHECK_FALSE(read_bad.is_error);
  REQUIRE(read_bad.payload.contains("ok"));
  CHECK(read_bad.payload["ok"] == false);
  REQUIRE(read_bad.payload.contains("error"));
  REQUIRE(read_bad.payload["error"].is_string());
  CHECK(read_bad.payload["error"].get<std::string>() == bad_load.error);
}

TEST_CASE("mcp: writes stay within root and require extension and overwrite opt-in") {
  auto server = std::make_unique<Server>();
  server->handshake();

  const std::string input = test_patch_text();
  std::string changed = input;
  const std::string seed7 = "\"seed\": 7";
  const size_t seed_at = changed.find(seed7);
  require(seed_at != std::string::npos, "test Patch lacks seed 7");
  changed.replace(seed_at, seed7.size(), "\"seed\": 8");

  const std::string saved = server->path("saved.patch.json");
  const auto first_save = server->call_tool("save_patch", {{"path", saved}, {"patch", input}});
  REQUIRE_FALSE(first_save.is_error);
  CHECK(first_save.payload["ok"] == true);
  const std::string first_bytes = slurp(saved);

  const Json overwrite_denied =
      server->call_error("save_patch", {{"path", saved}, {"patch", changed}});
  CHECK(overwrite_denied["code"] == -32602);
  CHECK(overwrite_denied["message"].get<std::string>().find("overwrite") != std::string::npos);
  CHECK(slurp(saved) == first_bytes);
  const auto overwrite_allowed =
      server->call_tool("save_patch", {{"path", saved}, {"patch", changed}, {"overwrite", true}});
  REQUIRE_FALSE(overwrite_allowed.is_error);
  CHECK(overwrite_allowed.payload["ok"] == true);
  CHECK(slurp(saved) != first_bytes);

  const Json bad_overwrite_flag = server->call_error(
      "save_patch", {{"path", server->path("flag.json")}, {"patch", input}, {"overwrite", "yes"}});
  CHECK(bad_overwrite_flag["code"] == -32602);
  CHECK_FALSE(std::filesystem::exists(server->path("flag.json")));

  const std::string outside = make_temp_dir();
  const std::string outside_patch = outside + "/escape.json";
  const Json absolute_error =
      server->call_error("save_patch", {{"path", outside_patch}, {"patch", input}});
  CHECK(absolute_error["code"] == -32602);
  CHECK(absolute_error["message"].get<std::string>().find("root") != std::string::npos);
  CHECK_FALSE(std::filesystem::exists(outside_patch));

  const std::string outside_name = std::filesystem::path(outside).filename().string();
  const std::string dotdot_path = "../" + outside_name + "/dots.json";
  const Json dotdot_error =
      server->call_error("save_patch", {{"path", dotdot_path}, {"patch", input}});
  CHECK(dotdot_error["code"] == -32602);
  CHECK_FALSE(std::filesystem::exists(outside + "/dots.json"));

  std::filesystem::create_directory_symlink(outside, server->path("escape_dir"));
  const Json dir_symlink_error = server->call_error(
      "save_patch", {{"path", server->path("escape_dir") + "/symlink_dir.json"}, {"patch", input}});
  CHECK(dir_symlink_error["code"] == -32602);
  CHECK_FALSE(std::filesystem::exists(outside + "/symlink_dir.json"));

  const std::string outside_target = outside + "/target.json";
  spit(outside_target, "sentinel");
  std::filesystem::create_symlink(outside_target, server->path("escape_file.json"));
  const Json file_symlink_error =
      server->call_error("save_patch", {{"path", server->path("escape_file.json")}, {"patch", input}});
  CHECK(file_symlink_error["code"] == -32602);
  CHECK(slurp(outside_target) == "sentinel");

  const std::string dangling_target = outside + "/dangling.json";
  std::filesystem::create_symlink(dangling_target, server->path("dangling.json"));
  const Json dangling_error =
      server->call_error("save_patch", {{"path", server->path("dangling.json")}, {"patch", input}});
  CHECK(dangling_error["code"] == -32602);
  CHECK_FALSE(std::filesystem::exists(dangling_target));

  const Json patch_extension =
      server->call_error("save_patch", {{"path", server->path("patch.txt")}, {"patch", input}});
  CHECK(patch_extension["code"] == -32602);
  CHECK(patch_extension["message"].get<std::string>().find(".json") != std::string::npos);
  CHECK_FALSE(std::filesystem::exists(server->path("patch.txt")));

  const std::string wrong_render_ext = server->path("render.json");
  const Json render_extension = server->call_error(
      "render_patch", {{"patch", input}, {"seconds", 0.01}, {"out", wrong_render_ext}});
  CHECK(render_extension["code"] == -32602);
  CHECK(render_extension["message"].get<std::string>().find(".wav") != std::string::npos);
  CHECK_FALSE(std::filesystem::exists(wrong_render_ext));

  const std::string outside_render = outside + "/render_escape.wav";
  const Json render_absolute = server->call_error(
      "render_patch", {{"patch", input}, {"seconds", 0.01}, {"out", outside_render}});
  CHECK(render_absolute["code"] == -32602);
  CHECK_FALSE(std::filesystem::exists(outside_render));

  const std::string small_wav = server->path("small.wav");
  const auto small_render = server->call_tool(
      "render_patch", {{"patch", input}, {"seconds", 0.01}, {"out", small_wav}});
  REQUIRE_FALSE(small_render.is_error);
  CHECK(small_render.payload["path"] == small_wav);
  REQUIRE(std::filesystem::exists(small_wav));
  const Json render_overwrite_denied = server->call_error(
      "render_patch", {{"patch", input}, {"seconds", 0.01}, {"out", small_wav}});
  CHECK(render_overwrite_denied["code"] == -32602);
  CHECK(render_overwrite_denied["message"].get<std::string>().find("overwrite") != std::string::npos);
  const auto render_overwrite_allowed = server->call_tool(
      "render_patch", {{"patch", input}, {"seconds", 0.01}, {"out", small_wav}, {"overwrite", true}});
  REQUIRE_FALSE(render_overwrite_allowed.is_error);

  const std::string wrong_png_ext = server->path("spectrogram.bmp");
  const Json png_extension = server->call_error(
      "analyze_wav", {{"path", small_wav}, {"spectrogram", wrong_png_ext}});
  CHECK(png_extension["code"] == -32602);
  CHECK(png_extension["message"].get<std::string>().find(".png") != std::string::npos);
  CHECK_FALSE(std::filesystem::exists(wrong_png_ext));

  const std::string png = server->path("small.png");
  const auto analyzed =
      server->call_tool("analyze_wav", {{"path", small_wav}, {"spectrogram", png}});
  REQUIRE_FALSE(analyzed.is_error);
  REQUIRE(std::filesystem::exists(png));
  const std::string png_bytes = slurp(png);
  const Json png_overwrite_denied =
      server->call_error("analyze_wav", {{"path", small_wav}, {"spectrogram", png}});
  CHECK(png_overwrite_denied["code"] == -32602);
  CHECK(png_overwrite_denied["message"].get<std::string>().find("overwrite") != std::string::npos);
  const auto png_overwrite_allowed =
      server->call_tool("analyze_wav", {{"path", small_wav}, {"spectrogram", png}, {"overwrite", true}});
  REQUIRE_FALSE(png_overwrite_allowed.is_error);
  CHECK(slurp(png) == png_bytes);

  const std::string outside_patch_path = outside + "/readable.json";
  spit(outside_patch_path, input);
  const auto loaded_outside = server->call_tool("load_patch", {{"path", outside_patch_path}});
  REQUIRE_FALSE(loaded_outside.is_error);
  CHECK(loaded_outside.payload["ok"] == true);
  const auto rendered_outside_patch = server->call_tool(
      "render_patch", {{"patch", outside_patch_path}, {"seconds", 0.01}, {"out", server->path("readable.wav")}});
  REQUIRE_FALSE(rendered_outside_patch.is_error);
  const std::string outside_wav = outside + "/outside.wav";
  spit(outside_wav, slurp(small_wav));
  const auto analyzed_outside = server->call_tool("analyze_wav", {{"path", outside_wav}});
  REQUIRE_FALSE(analyzed_outside.is_error);
  CHECK(analyzed_outside.payload["num_frames"].get<int>() > 0);

  const auto missing_patch = server->call_tool("load_patch", {{"path", outside + "/missing.json"}});
  CHECK_FALSE(missing_patch.is_error);
  CHECK(missing_patch.payload["ok"] == false);
  CHECK(missing_patch.payload["error"].is_string());
  const auto missing_wav = server->call_tool("analyze_wav", {{"path", outside + "/missing.wav"}});
  CHECK(missing_wav.is_error);
  CHECK(missing_wav.payload["ok"] == false);
  CHECK(missing_wav.payload["error"].is_string());
  const auto missing_render_patch = server->call_tool(
      "render_patch",
      {{"patch", outside + "/missing.json"}, {"seconds", 0.01}, {"out", server->path("missing_input.wav")}});
  CHECK(missing_render_patch.is_error);
  CHECK(missing_render_patch.payload["ok"] == false);
  CHECK(missing_render_patch.payload["error"].is_string());
  CHECK_FALSE(server->request("ping").contains("error"));
}

TEST_CASE("mcp: --root and PMO_MCP_ROOT choose the write root") {
  const std::string base = make_temp_dir();
  const std::string cwd = base + "/cwd";
  const std::string root = base + "/root";
  const std::string env_root = base + "/envroot";
  std::filesystem::create_directories(cwd);
  std::filesystem::create_directories(root);
  std::filesystem::create_directories(env_root);
  const std::string input = test_patch_text();

  {
    ServerOptions options;
    options.cwd = cwd;
    options.args = {"--root", root};
    auto server = std::make_unique<Server>(options);
    server->handshake();
    const auto absolute = server->call_tool("save_patch", {{"path", root + "/ok.json"}, {"patch", input}});
    REQUIRE_FALSE(absolute.is_error);
    CHECK(absolute.payload["ok"] == true);
    CHECK(std::filesystem::exists(root + "/ok.json"));
    const auto relative =
        server->call_tool("save_patch", {{"path", "relative.json"}, {"patch", input}});
    REQUIRE_FALSE(relative.is_error);
    CHECK(std::filesystem::exists(root + "/relative.json"));
    const Json outside =
        server->call_error("save_patch", {{"path", cwd + "/outside.json"}, {"patch", input}});
    CHECK(outside["code"] == -32602);
    CHECK_FALSE(std::filesystem::exists(cwd + "/outside.json"));
  }

  {
    ServerOptions options;
    options.cwd = cwd;
    options.env = {"PMO_MCP_ROOT=" + env_root};
    auto server = std::make_unique<Server>(options);
    server->handshake();
    const auto saved =
        server->call_tool("save_patch", {{"path", env_root + "/env.json"}, {"patch", input}});
    REQUIRE_FALSE(saved.is_error);
    CHECK(saved.payload["ok"] == true);
    CHECK(std::filesystem::exists(env_root + "/env.json"));
    const Json outside =
        server->call_error("save_patch", {{"path", cwd + "/env_outside.json"}, {"patch", input}});
    CHECK(outside["code"] == -32602);
    CHECK_FALSE(std::filesystem::exists(cwd + "/env_outside.json"));
  }
}

TEST_CASE("mcp: render_patch rejects out-of-range numeric arguments with -32602") {
  auto server = std::make_unique<Server>();
  server->handshake();

  const std::string input = test_patch_text();
  const std::string out = server->path("bounded.wav");
  auto invalid = [&](Json args) {
    args["patch"] = input;
    args["out"] = out;
    const Json error = server->call_error("render_patch", args);
    CHECK(error["code"] == -32602);
    CHECK_FALSE(error["message"].get<std::string>().empty());
    return error["message"].get<std::string>();
  };

  const std::string too_long = invalid({{"seconds", 1e6}});
  CHECK(too_long.find("600") != std::string::npos);
  invalid({{"seconds", 600.5}});
  invalid({{"seconds", 0}});
  const std::string bad_rate = invalid({{"rate", 1e9}});
  CHECK(bad_rate.find("rate") != std::string::npos);
  invalid({{"rate", 100}});
  invalid({{"rate", 0}});
  const std::string bad_tempo = invalid({{"tempo", 1e9}});
  CHECK(bad_tempo.find("tempo") != std::string::npos);
  invalid({{"tempo", 0}});
  invalid({{"seed", -1}});
  invalid({{"seed", 1.5}});
  CHECK_FALSE(std::filesystem::exists(out));
  CHECK_FALSE(server->request("ping").contains("error"));
}

TEST_CASE("mcp: malformed requests, unknown methods and unknown tools return JSON-RPC errors") {
  auto server = std::make_unique<Server>();
  server->handshake();

  server->send_raw("not json");
  const Json parse_error = server->read_json();
  REQUIRE(parse_error.contains("jsonrpc"));
  CHECK(parse_error["jsonrpc"] == "2.0");
  REQUIRE(parse_error.contains("id"));
  CHECK(parse_error["id"].is_null());
  REQUIRE(parse_error.contains("error"));
  REQUIRE(parse_error["error"].is_object());
  CHECK(parse_error["error"]["code"] == -32700);
  CHECK(parse_error["error"]["message"].is_string());

  server->send_json({{"jsonrpc", "2.0"}, {"id", 17}, {"method", 42}});
  const Json invalid_type = server->read_json();
  REQUIRE(invalid_type.contains("id"));
  CHECK(invalid_type["id"] == 17);
  REQUIRE(invalid_type.contains("error"));
  CHECK(invalid_type["error"]["code"] == -32600);

  server->send_json({{"jsonrpc", "1.0"}, {"id", 18}, {"method", "ping"}});
  const Json invalid_version = server->read_json();
  REQUIRE(invalid_version.contains("id"));
  CHECK(invalid_version["id"] == 18);
  REQUIRE(invalid_version.contains("error"));
  CHECK(invalid_version["error"]["code"] == -32600);

  server->send_json({{"jsonrpc", "2.0"}, {"id", 19}, {"method", "no/such/method"}});
  const Json unknown_method = server->read_json();
  REQUIRE(unknown_method.contains("id"));
  CHECK(unknown_method["id"] == 19);
  REQUIRE(unknown_method.contains("error"));
  CHECK(unknown_method["error"]["code"] == -32601);

  server->send_json({{"jsonrpc", "2.0"},
                     {"id", 20},
                     {"method", "tools/call"},
                     {"params", {{"name", "no_such_tool"}, {"arguments", Json::object()}}}});
  const Json unknown_tool = server->read_json();
  REQUIRE(unknown_tool.contains("id"));
  CHECK(unknown_tool["id"] == 20);
  REQUIRE(unknown_tool.contains("error"));
  CHECK(unknown_tool["error"]["code"] == -32602);

  server->send_json({{"jsonrpc", "2.0"},
                     {"id", 21},
                     {"method", "tools/call"},
                     {"params", {{"name", "render_patch"}, {"arguments", "not an object"}}}});
  const Json bad_arguments = server->read_json();
  REQUIRE(bad_arguments.contains("id"));
  CHECK(bad_arguments["id"] == 21);
  REQUIRE(bad_arguments.contains("error"));
  CHECK(bad_arguments["error"]["code"] == -32602);

  server->send_json({{"jsonrpc", "2.0"}, {"id", 22}, {"method", "tools/call"}});
  const Json missing_params = server->read_json();
  REQUIRE(missing_params.contains("id"));
  CHECK(missing_params["id"] == 22);
  REQUIRE(missing_params.contains("error"));
  CHECK(missing_params["error"]["code"] == -32602);

  server->notify("notifications/unknown_event", {{"value", 1}});
  const Json pong = server->request("ping");
  REQUIRE_FALSE(pong.contains("error"));
  REQUIRE(pong.contains("result"));
  CHECK(pong["result"].is_object());
}

TEST_CASE("mcp: fuzzed lines never crash or hang the server") {
  auto server = std::make_unique<Server>();
  server->handshake();

  std::mt19937_64 rng(0x56C0FFEEull);
  const std::vector<std::string> seeds = {
      R"({"jsonrpc":"2.0","id":9001,"method":"ping"})",
      R"({"jsonrpc":"2.0","id":9002,"method":"tools/list"})",
      R"({"jsonrpc":"2.0","id":9003,"method":"tools/call","params":{"name":"list_modules","arguments":{}}})",
      R"({"jsonrpc":"2.0","id":9004,"method":"initialize","params":{}})",
      R"({)",
      R"([])",
      R"(null)",
      R"("text")",
      R"({"jsonrpc":"2.0","method":"notifications/initialized"})"};
  const std::string alphabet =
      "{}[]\",:0123456789abcdefghijklmnopqrstuvwxyz ABCDEFGHIJKLMNOPQRSTUVWXYZ_-./\\\t";

  size_t responses = 0;
  for (int i = 0; i < 350; ++i) {
    std::string line;
    if (i % 2 == 0) {
      line = seeds[size_t(rng() % seeds.size())];
      const int edits = 1 + int(rng() % 6);
      for (int edit = 0; edit < edits; ++edit) {
        const int op = int(rng() % 3);
        if (op == 0 && !line.empty()) {
          line.erase(size_t(rng() % line.size()), 1);
        } else if (op == 1) {
          line.insert(line.begin() + std::ptrdiff_t(rng() % (line.size() + 1)),
                      alphabet[size_t(rng() % alphabet.size())]);
        } else if (!line.empty()) {
          line[size_t(rng() % line.size())] = alphabet[size_t(rng() % alphabet.size())];
        }
      }
    } else {
      const size_t length = size_t(rng() % 96);
      line.reserve(length);
      for (size_t k = 0; k < length; ++k)
        line.push_back(alphabet[size_t(rng() % alphabet.size())]);
    }
    server->send_raw(line);
    const int ping_id = 1000000 + i;
    server->send_json({{"jsonrpc", "2.0"}, {"id", ping_id}, {"method", "ping"}});
    bool got_pong = false;
    while (!got_pong) {
      const Json response = server->read_json();
      REQUIRE(response.contains("jsonrpc"));
      CHECK(response["jsonrpc"] == "2.0");
      REQUIRE(response.contains("id"));
      REQUIRE(response.contains("result") != response.contains("error"));
      if (response.contains("error")) {
        REQUIRE(response["error"].is_object());
        REQUIRE(response["error"].contains("code"));
        CHECK(response["error"]["code"].is_number_integer());
      }
      if (response["id"] == ping_id) {
        got_pong = true;
        REQUIRE(response.contains("result"));
        CHECK(response["result"].is_object());
      }
      ++responses;
    }
  }
  CHECK(responses >= 350);

  const auto listed = server->call_tool("list_modules", Json::object());
  REQUIRE_FALSE(listed.is_error);
  REQUIRE(listed.payload.contains("modules"));
  CHECK(listed.payload["modules"].size() == pmo::Registry::global().entries().size());
  CHECK(server->shutdown() == 0);
}

TEST_CASE("mcp: the server has no network socket") {
  auto server = std::make_unique<Server>();
  server->handshake();
  const auto listed = server->call_tool("list_modules", Json::object());
  REQUIRE_FALSE(listed.is_error);
  CHECK_FALSE(has_socket_fd(server->pid()));
  CHECK(server->shutdown() == 0);
}
