// SPDX-License-Identifier: GPL-3.0-or-later
#include "settings_isolation.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <string>

namespace {

std::string g_current_dir;

class SettingsIsolationListener final : public doctest::IReporter {
 public:
  explicit SettingsIsolationListener(const doctest::ContextOptions&) {}

  void report_query(const doctest::QueryData&) override {}
  void test_run_start() override {}
  void test_run_end(const doctest::TestRunStats&) override {}
  void test_case_start(const doctest::TestCaseData& tc) override {
    g_current_dir = pmo::test_support::fresh_settings_dir(tc.m_name);
    pmo::test_support::set_env_text("PMO_SETTINGS_DIR", g_current_dir);
    pmo::test_support::set_env_text("HOME", g_current_dir + "/home");
    pmo::test_support::set_env_text("PMO_SETTINGS_GUARD", "1");
    pmo::test_support::set_env_text("PMO_FILE_PANEL", "off");
  }
  void test_case_reenter(const doctest::TestCaseData&) override {}
  void test_case_end(const doctest::CurrentTestCaseStats&) override {
    if (!g_current_dir.empty()) {
      std::error_code ec;
      std::filesystem::remove_all(g_current_dir, ec);
      g_current_dir.clear();
    }
  }
  void test_case_exception(const doctest::TestCaseException&) override {}
  void subcase_start(const doctest::SubcaseSignature&) override {}
  void subcase_end() override {}
  void log_assert(const doctest::AssertData&) override {}
  void log_message(const doctest::MessageData&) override {}
  void test_case_skipped(const doctest::TestCaseData&) override {}
};

DOCTEST_REGISTER_LISTENER("pmo_settings_isolation", 0, SettingsIsolationListener);

}
