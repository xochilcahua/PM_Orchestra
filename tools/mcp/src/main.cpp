// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/mcp/server.h>

#include <csignal>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <string>

#if defined(_WIN32)
#include <fcntl.h>
#include <io.h>
#endif

int main(int argc, char** argv) {
#if defined(_WIN32)
  _setmode(_fileno(stdin), _O_BINARY);
  _setmode(_fileno(stdout), _O_BINARY);
#else
  std::signal(SIGPIPE, SIG_IGN);
#endif
  std::ios::sync_with_stdio(false);
  std::cin.tie(nullptr);
  std::string root;
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--root") {
      if (i + 1 >= argc) {
        std::cerr << "pmo-mcp: --root needs a directory\n";
        return 2;
      }
      root = argv[++i];
    } else if (arg.rfind("--root=", 0) == 0) {
      root = arg.substr(7);
    } else {
      std::cerr << "pmo-mcp: unknown argument " << arg << "\n";
      return 2;
    }
  }
  if (root.empty()) {
    const char* env_root = std::getenv("PMO_MCP_ROOT");
    if (env_root && *env_root) root = env_root;
  }
  try {
    return pmo::mcp::run(std::cin, std::cout, root);
  } catch (const std::exception& error) {
    std::cerr << "pmo-mcp: " << error.what() << "\n";
    return 1;
  }
}
