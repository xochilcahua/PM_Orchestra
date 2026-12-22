// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <string>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace pmo_test {

inline std::vector<std::string> split_args(const std::string& text) {
  std::vector<std::string> out;
  std::string token;
  bool quoted = false;
  bool have = false;
  for (char c : text) {
    if (c == '"') {
      quoted = !quoted;
      have = true;
      continue;
    }
    if (!quoted && (c == ' ' || c == '\t' || c == '\n' || c == '\r')) {
      if (have) {
        out.push_back(token);
        token.clear();
        have = false;
      }
      continue;
    }
    token.push_back(c);
    have = true;
  }
  if (have) out.push_back(token);
  return out;
}

inline long long current_process_id() {
#if defined(_WIN32)
  return static_cast<long long>(GetCurrentProcessId());
#else
  return static_cast<long long>(getpid());
#endif
}

inline int run_process(const std::vector<std::string>& args,
                       const std::string& out_path = "/dev/null",
                       const std::string& err_path = "/dev/null") {
  if (args.empty()) return -1;
#if defined(_WIN32)
  auto widen = [](const std::string& text) {
    std::wstring wide;
    if (text.empty()) return wide;
    const int n = MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0);
    if (n <= 0) return wide;
    wide.resize(size_t(n));
    MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), wide.data(), n);
    return wide;
  };
  auto quote = [](const std::wstring& arg) {
    if (!arg.empty() && arg.find_first_of(L" \t\n\v\"") == std::wstring::npos) return arg;
    std::wstring out;
    out.push_back(L'"');
    for (size_t i = 0; i < arg.size();) {
      size_t backslashes = 0;
      while (i < arg.size() && arg[i] == L'\\') {
        ++i;
        ++backslashes;
      }
      if (i == arg.size()) {
        out.append(backslashes * 2, L'\\');
        break;
      }
      if (arg[i] == L'"') {
        out.append(backslashes * 2 + 1, L'\\');
        out.push_back(L'"');
        ++i;
      } else {
        out.append(backslashes, L'\\');
        out.push_back(arg[i]);
        ++i;
      }
    }
    out.push_back(L'"');
    return out;
  };
  std::wstring command_line;
  for (const std::string& arg : args) {
    if (!command_line.empty()) command_line.push_back(L' ');
    command_line += quote(widen(arg));
  }
  SECURITY_ATTRIBUTES security{sizeof(security), nullptr, TRUE};
  auto open_redirect = [&](const std::string& path, bool write) -> HANDLE {
    if (path.empty()) return GetStdHandle(write ? STD_ERROR_HANDLE : STD_OUTPUT_HANDLE);
    const bool null_device = path == "/dev/null" || path == "NUL" || path == "nul";
    const std::wstring wide = null_device ? std::wstring(L"NUL") : widen(path);
    return CreateFileW(wide.c_str(), write ? GENERIC_WRITE : GENERIC_READ,
                       null_device ? (FILE_SHARE_READ | FILE_SHARE_WRITE) : FILE_SHARE_READ,
                       &security, null_device ? OPEN_EXISTING : CREATE_ALWAYS,
                       FILE_ATTRIBUTE_NORMAL, nullptr);
  };
  const bool output_created = !out_path.empty();
  const bool error_created = !err_path.empty();
  HANDLE input = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &security,
                             OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  HANDLE output = open_redirect(out_path, true);
  HANDLE error = open_redirect(err_path, true);
  if (input == INVALID_HANDLE_VALUE || output == INVALID_HANDLE_VALUE || error == INVALID_HANDLE_VALUE) {
    if (input != INVALID_HANDLE_VALUE) CloseHandle(input);
    if (output != INVALID_HANDLE_VALUE) CloseHandle(output);
    if (error != INVALID_HANDLE_VALUE) CloseHandle(error);
    return -1;
  }
  STARTUPINFOW startup{};
  startup.cb = sizeof(startup);
  startup.dwFlags = STARTF_USESTDHANDLES;
  startup.hStdInput = input;
  startup.hStdOutput = output;
  startup.hStdError = error;
  PROCESS_INFORMATION process{};
  const std::wstring exe = widen(args.front());
  const BOOL created = CreateProcessW(exe.c_str(), command_line.data(), nullptr, nullptr, TRUE,
                                      CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process);
  CloseHandle(input);
  if (output_created) CloseHandle(output);
  if (error_created) CloseHandle(error);
  if (created) {
    WaitForSingleObject(process.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return int(code);
  }
  return -1;
#else
  const pid_t pid = fork();
  if (pid < 0) return -1;
  if (pid == 0) {
    const auto redirect = [](const std::string& path, int fd) {
      if (path.empty()) return;
      const int opened = open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
      if (opened < 0) _exit(127);
      if (dup2(opened, fd) < 0) _exit(127);
      if (opened != fd) close(opened);
    };
    redirect(out_path, STDOUT_FILENO);
    redirect(err_path, STDERR_FILENO);
    std::vector<char*> argv;
    argv.reserve(args.size() + 1);
    for (const std::string& arg : args) argv.push_back(const_cast<char*>(arg.c_str()));
    argv.push_back(nullptr);
    execvp(argv[0], argv.data());
    _exit(127);
  }
  int status = 0;
  while (waitpid(pid, &status, 0) < 0) {
    if (errno != EINTR) return -1;
  }
  if (WIFEXITED(status)) return WEXITSTATUS(status);
  if (WIFSIGNALED(status)) return 128 + WTERMSIG(status);
  return -1;
#endif
}

}
