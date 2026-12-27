// SPDX-License-Identifier: GPL-3.0-or-later
#include "expression.h"

#include <nlohmann/json.hpp>

#include <atomic>
#include <stdexcept>
#include <string>

namespace pmo::expression_block {
namespace {

std::atomic<uint64_t> g_expression_revision{0};

}

const Program& default_program() {
  static const Program prog = [] {
    const CompileResult res = compile_formula("a");
    Program p = *res.program;
    p.revision = 0;
    return p;
  }();
  return prog;
}

std::shared_ptr<const Program> load_expression_data(const Json& data, const Setup&) {
  if (!data.is_object()) {
    throw std::runtime_error("expression: data must be an object");
  }
  if (!data.contains("expr") || !data.at("expr").is_string()) {
    throw std::runtime_error("expression: expr must be a string");
  }
  const std::string expr = data.at("expr").get<std::string>();
  const CompileResult res = compile_formula(expr);
  if (!res.ok()) {
    throw std::runtime_error("expression at col " + std::to_string(res.error.column + 1) + ": " +
                             res.error.message);
  }
  auto prog = std::make_shared<Program>(*res.program);
  prog->revision = ++g_expression_revision;
  return prog;
}

PMO_MODULE(Expression);

}
