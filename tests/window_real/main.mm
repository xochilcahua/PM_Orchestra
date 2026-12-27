// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

#include "aim.h"
#include "rig.h"

#include <signal.h>
#include <unistd.h>

#include <cstring>

std::string g_format;

int main(int argc, char** argv) {
  @autoreleasepool {
    signal(SIGPIPE, SIG_IGN);
    for (int i = 1; i < argc; ++i) {
      if (std::strncmp(argv[i], "--format=", 9) == 0) g_format = argv[i] + 9;
      if (std::strcmp(argv[i], "--aim") == 0) return serve_layouts(PMO_WINDOW_ASSETS);
    }
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 55 * NSEC_PER_SEC), dispatch_get_global_queue(0, 0), ^{
      std::fputs("window_real: time limit reached\n", stderr);
      _exit(3);
    });
    start_app();
    doctest::Context context(argc, argv);
    const int result = context.run();
    std::fflush(nullptr);
    return result;
  }
}
