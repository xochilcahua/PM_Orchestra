// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/denormals.h>
#include <pmo/testing/module_rig.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include "block_checks.h"
#include "expression/expression.h"
#include "module_checks.h"

using namespace pmot::block_checks;
using namespace pmot::module_checks;
using pmo::Json;
using pmo::expression_block::Expression;
using pmo::expression_block::ExpressionScalar;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;

namespace {

constexpr float kSr = 48000.0f;
constexpr int kBlock = 16;
constexpr double kPi = 3.14159265358979323846;
constexpr double kTau = 6.28318530717958647692;
constexpr double kLn2 = 0.69314718055994530942;
constexpr double kE = 2.71828182845904523536;

struct Ids {
  int a = find_inlet<Expression>("a");
  int b = find_inlet<Expression>("b");
  int c = find_inlet<Expression>("c");
  int d = find_inlet<Expression>("d");
  int out = find_outlet<Expression>("out");
  int x = find_param<Expression>("x");
  int y = find_param<Expression>("y");
};

Json expr_json(const std::string& expr) { return Json{{"expr", expr}}; }

template <class M = Expression>
RigResult run_expr(const Ids& ids, const std::string* expr, const LaneSignals* a,
                   const LaneSignals* b, const LaneSignals* c, const LaneSignals* d,
                   const LaneSignals& x, const LaneSignals& y, int lanes, int block = kBlock,
                   float sr = kSr) {
  ModuleRig rig =
      ModuleRig::of<M>(RigConfig{.lanes = lanes, .block = block, .sample_rate = sr, .seed = 530});
  if (a) rig.set_inlet(ids.a, *a);
  if (b) rig.set_inlet(ids.b, *b);
  if (c) rig.set_inlet(ids.c, *c);
  if (d) rig.set_inlet(ids.d, *d);
  rig.set_param(ids.x, x);
  rig.set_param(ids.y, y);
  if (expr) rig.set_data(expr_json(*expr).dump());
  return rig.run(int(x[0].size()));
}

float eval_one(const Ids& ids, const std::string& expr, float a, float b, float c, float d,
               float x, float y) {
  const LaneSignals sa = const_lanes(1, kBlock, a);
  const LaneSignals sb = const_lanes(1, kBlock, b);
  const LaneSignals sc = const_lanes(1, kBlock, c);
  const LaneSignals sd = const_lanes(1, kBlock, d);
  const LaneSignals sx = const_lanes(1, kBlock, x);
  const LaneSignals sy = const_lanes(1, kBlock, y);
  const RigResult r = run_expr(ids, &expr, &sa, &sb, &sc, &sd, sx, sy, 1);
  return r.outlets[size_t(ids.out)][0][0];
}

std::string load_error_of(const Json& j) {
  const auto entry = pmo::entry_of<Expression>();
  REQUIRE(entry.load != nullptr);
  try {
    auto ptr = entry.load(j, pmo::Setup{kSr, kBlock});
    (void)ptr;
  } catch (const std::exception& e) {
    return std::string(e.what());
  }
  return {};
}

void expect_expr_error_col(const std::string& expr, int expected_col_1based, const char* label) {
  const std::string msg = load_error_of(expr_json(expr));
  const std::string prefix = "expression at col " + std::to_string(expected_col_1based) + ": ";
  CAPTURE(label);
  CAPTURE(expr);
  CAPTURE(msg);
  CAPTURE(prefix);
  CHECK(!msg.empty());
  CHECK(msg.rfind(prefix, 0) == 0);
  CHECK(msg.size() > prefix.size());
}

void expect_expr_error_col_range(const std::string& expr, int min_col, int max_col,
                                 const char* label) {
  const std::string msg = load_error_of(expr_json(expr));
  const std::string head = "expression at col ";
  CAPTURE(label);
  CAPTURE(expr);
  CAPTURE(msg);
  REQUIRE(msg.rfind(head, 0) == 0);
  const size_t colon = msg.find(':', head.size());
  REQUIRE(colon != std::string::npos);
  const int col = std::stoi(msg.substr(head.size(), colon - head.size()));
  CAPTURE(col);
  CHECK(col >= min_col);
  CHECK(col <= max_col);
  CHECK(msg.size() > colon + 2);
}

struct Vars {
  double a, b, c, d, x, y;
};

struct EvalOut {
  double value = 0.0;
  bool risky = false;
};

double ref_mod(double a, double b, bool& risky) {
  if (std::fabs(b) < 1e-2) {
    risky = true;
    return 0.0;
  }
  const double q = a / b;
  const double fl = std::floor(q);
  if (std::fabs(q - std::round(q)) < 1e-3) risky = true;
  double rem = a - b * fl;
  if ((b > 0.0 && (rem < 0.0 || rem >= b)) || (b < 0.0 && (rem > 0.0 || rem <= b))) rem = 0.0;
  return finite_ref(rem);
}

double ref_pow(double a, double b, bool& risky) {
  if (std::fabs(b) < 1e-3) {
    risky = true;
    return 1.0;
  }
  if (std::fabs(a) < 1e-3) {
    risky = true;
    return 0.0;
  }
  const double l = b * std::log2(std::fabs(a));
  if (std::fabs(l) > 14.0) risky = true;
  double s = 1.0;
  if (a < 0.0) {
    const double rb = std::round(b);
    if (std::fabs(b - rb) < 1e-3) {
      if (std::fabs(b - rb) > 0.0) risky = true;
      s = (std::llround(rb) % 2 == 0) ? 1.0 : -1.0;
    } else {
      s = -1.0;
    }
  }
  return finite_ref(s * std::exp2(std::clamp(l, -126.0, 127.0)));
}

struct AstNode {
  int kind = 0;
  std::string text;
  double literal = 0.0;
  std::vector<AstNode> kids;
};

AstNode make_random_ast(pmot::XorShift& rng, int depth, int& budget, int& const_budget) {
  auto pick = [&](uint32_t n) { return int(rng.next() % n); };
  if (depth <= 0 || budget <= 3) {
    const int leaf = pick(10);
    if (leaf < 6) {
      static const char* kVars[6] = {"a", "b", "c", "d", "x", "y"};
      budget -= 1;
      return AstNode{0, kVars[leaf], 0.0, {}};
    }
    if (leaf < 8 && const_budget > 0) {
      static const char* kConsts[4] = {"pi", "tau", "ln2", "e"};
      const int ci = pick(4);
      budget -= 1;
      const_budget -= 1;
      return AstNode{1, kConsts[ci], 0.0, {}};
    }
    if (const_budget > 0) {
      const double v = double(int(rng.next() % 41) - 20) * 0.25;
      budget -= 1;
      const_budget -= 1;
      return AstNode{2, "", v, {}};
    }
    budget -= 1;
    return AstNode{0, "a", 0.0, {}};
  }

  const int form = pick(10);
  if (form < 2) {
    budget -= 1;
    AstNode n;
    n.kind = 3;
    n.text = (pick(2) == 0) ? "-" : "+";
    n.kids.push_back(make_random_ast(rng, depth - 1, budget, const_budget));
    return n;
  }
  if (form < 5) {
    static const char* kUnary[12] = {"abs", "sqrt", "floor", "exp2", "log2", "sin",
                                     "cos", "tan_pi", "tanh", "atan", "note_to_freq", "db_to_gain"};
    budget -= 1;
    AstNode n;
    n.kind = 4;
    n.text = kUnary[pick(12)];
    n.kids.push_back(make_random_ast(rng, depth - 1, budget, const_budget));
    return n;
  }
  if (form < 8 && budget >= 5) {
    static const char* kBin[14] = {"+", "-", "*", "/", "%", "^", "<",
                                   "<=", ">", ">=", "==", "!=", "min", "max"};
    budget -= 1;
    AstNode n;
    n.kind = 5;
    n.text = kBin[pick(14)];
    n.kids.push_back(make_random_ast(rng, depth - 1, budget, const_budget));
    n.kids.push_back(make_random_ast(rng, depth - 1, budget, const_budget));
    return n;
  }
  if (budget >= 7) {
    budget -= 2;
    AstNode n;
    n.kind = 6;
    n.text = (pick(2) == 0) ? "?:" : "select";
    n.kids.push_back(make_random_ast(rng, depth - 1, budget, const_budget));
    n.kids.push_back(make_random_ast(rng, depth - 1, budget, const_budget));
    n.kids.push_back(make_random_ast(rng, depth - 1, budget, const_budget));
    return n;
  }
  budget -= 1;
  return AstNode{0, "b", 0.0, {}};
}

std::string format_ast(const AstNode& n) {
  if (n.kind == 0 || n.kind == 1) return n.text;
  if (n.kind == 2) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.2f", n.literal);
    return n.literal < 0.0 ? "(" + std::string(buf) + ")" : std::string(buf);
  }
  if (n.kind == 3) return "(" + n.text + "(" + format_ast(n.kids[0]) + "))";
  if (n.kind == 4) return n.text + "(" + format_ast(n.kids[0]) + ")";
  if (n.kind == 5) {
    if (n.text == "min" || n.text == "max")
      return n.text + "(" + format_ast(n.kids[0]) + ", " + format_ast(n.kids[1]) + ")";
    return "(" + format_ast(n.kids[0]) + " " + n.text + " " + format_ast(n.kids[1]) + ")";
  }
  if (n.text == "select") {
    return "select(" + format_ast(n.kids[0]) + ", " + format_ast(n.kids[1]) + ", " +
           format_ast(n.kids[2]) + ")";
  }
  return "(" + format_ast(n.kids[0]) + " ? " + format_ast(n.kids[1]) + " : " +
         format_ast(n.kids[2]) + ")";
}

EvalOut eval_ast(const AstNode& n, const Vars& v) {
  EvalOut r;
  if (n.kind == 0) {
    if (n.text == "a") r.value = finite_ref(v.a);
    else if (n.text == "b") r.value = finite_ref(v.b);
    else if (n.text == "c") r.value = finite_ref(v.c);
    else if (n.text == "d") r.value = finite_ref(v.d);
    else if (n.text == "x") r.value = finite_ref(v.x);
    else r.value = finite_ref(v.y);
    return r;
  }
  if (n.kind == 1) {
    if (n.text == "pi") r.value = kPi;
    else if (n.text == "tau") r.value = kTau;
    else if (n.text == "ln2") r.value = kLn2;
    else r.value = kE;
    return r;
  }
  if (n.kind == 2) {
    r.value = n.literal;
    return r;
  }
  if (n.kind == 3) {
    EvalOut c0 = eval_ast(n.kids[0], v);
    r.risky = c0.risky;
    r.value = (n.text == "-") ? -c0.value : c0.value;
    return r;
  }
  if (n.kind == 4) {
    EvalOut c0 = eval_ast(n.kids[0], v);
    r.risky = c0.risky;
    const double u = c0.value;
    if (n.text == "abs") {
      r.value = std::fabs(u);
    } else if (n.text == "sqrt") {
      if (std::fabs(u) < 1e-3) r.risky = true;
      r.value = u < 0.0 ? 0.0 : std::sqrt(u);
    } else if (n.text == "floor") {
      if (std::fabs(u - std::round(u)) < 1e-3) r.risky = true;
      r.value = std::floor(u);
    } else if (n.text == "exp2") {
      if (u > 15.0 || u < -15.0) r.risky = true;
      r.value = finite_ref(std::exp2(std::clamp(u, -126.0, 127.0)));
    } else if (n.text == "log2") {
      if (std::fabs(u) < 1e-3) r.risky = true;
      r.value = u <= 0.0 ? 0.0 : finite_ref(std::log2(u));
    } else if (n.text == "sin") {
      if (std::fabs(u) > 100.0) r.risky = true;
      r.value = std::sin(u);
    } else if (n.text == "cos") {
      if (std::fabs(u) > 100.0) r.risky = true;
      r.value = std::cos(u);
    } else if (n.text == "tan_pi") {
      if (std::fabs(u) > 0.44) r.risky = true;
      const double cl = std::clamp(u, -0.4999, 0.4999);
      r.value = finite_ref(std::tan(kPi * cl));
    } else if (n.text == "tanh") {
      r.value = std::tanh(u);
    } else if (n.text == "atan") {
      r.value = std::atan(u);
    } else if (n.text == "note_to_freq") {
      if (u > 120.0 || u < -40.0) r.risky = true;
      r.value = finite_ref(440.0 * std::exp2((u - 69.0) / 12.0));
    } else {
      if (u > 60.0 || u < -100.0) r.risky = true;
      r.value = finite_ref(std::pow(10.0, u / 20.0));
    }
    return r;
  }
  if (n.kind == 5) {
    EvalOut c0 = eval_ast(n.kids[0], v);
    EvalOut c1 = eval_ast(n.kids[1], v);
    r.risky = c0.risky || c1.risky;
    const double lhs = c0.value;
    const double rhs = c1.value;
    if (n.text == "+") r.value = finite_ref(lhs + rhs);
    else if (n.text == "-") r.value = finite_ref(lhs - rhs);
    else if (n.text == "*") r.value = finite_ref(lhs * rhs);
    else if (n.text == "/") {
      if (std::fabs(rhs) < 1e-2) {
        r.risky = true;
        r.value = rhs == 0.0 ? 0.0 : finite_ref(lhs / rhs);
      } else {
        r.value = finite_ref(lhs / rhs);
      }
    } else if (n.text == "%") {
      r.value = ref_mod(lhs, rhs, r.risky);
    } else if (n.text == "^") {
      r.value = ref_pow(lhs, rhs, r.risky);
    } else if (n.text == "min") {
      r.value = std::min(lhs, rhs);
    } else if (n.text == "max") {
      r.value = std::max(lhs, rhs);
    } else {
      if (std::fabs(lhs - rhs) < 1e-3 * std::max(1.0, std::fabs(lhs) + std::fabs(rhs)))
        r.risky = true;
      if (n.text == "<") r.value = lhs < rhs ? 1.0 : 0.0;
      else if (n.text == "<=") r.value = lhs <= rhs ? 1.0 : 0.0;
      else if (n.text == ">") r.value = lhs > rhs ? 1.0 : 0.0;
      else if (n.text == ">=") r.value = lhs >= rhs ? 1.0 : 0.0;
      else if (n.text == "==") r.value = lhs == rhs ? 1.0 : 0.0;
      else r.value = lhs != rhs ? 1.0 : 0.0;
    }
    if (std::fabs(r.value) >= 5.0e5) r.risky = true;
    return r;
  }
  EvalOut c0 = eval_ast(n.kids[0], v);
  EvalOut c1 = eval_ast(n.kids[1], v);
  EvalOut c2 = eval_ast(n.kids[2], v);
  r.risky = c0.risky || c1.risky || c2.risky;
  if (std::fabs(c0.value - 0.5) < 1e-3) r.risky = true;
  r.value = c0.value > 0.5 ? c1.value : c2.value;
  return r;
}

}

TEST_CASE("expression: ports, group, Parameter ranges, defaults and Curves match spec") {
  const Ids ids;
  CHECK(std::string(Expression::info.type) == "expression");
  CHECK(std::string(Expression::info.group) == "Math");
  CHECK(Expression::info.inlets.size() == 4);
  CHECK(Expression::info.outlets.size() == 1);
  CHECK(Expression::info.params.size() == 2);
  CHECK(std::string(Expression::info.inlets[size_t(ids.a)].label) == "A");
  CHECK(std::string(Expression::info.inlets[size_t(ids.b)].label) == "B");
  CHECK(std::string(Expression::info.inlets[size_t(ids.c)].label) == "C");
  CHECK(std::string(Expression::info.inlets[size_t(ids.d)].label) == "D");
  CHECK(std::string(Expression::info.outlets[size_t(ids.out)].label) == "Out");

  const auto& x = Expression::info.params[size_t(ids.x)];
  CHECK(std::string(x.label) == "X");
  CHECK(x.min == -100.0f);
  CHECK(x.max == 100.0f);
  CHECK(x.def == 0.0f);
  CHECK(x.unit == pmo::Unit::Plain);
  CHECK(x.curve == pmo::Curve::two_sided(1.0f));

  const auto& y = Expression::info.params[size_t(ids.y)];
  CHECK(std::string(y.label) == "Y");
  CHECK(y.min == -100.0f);
  CHECK(y.max == 100.0f);
  CHECK(y.def == 0.0f);
  CHECK(y.unit == pmo::Unit::Plain);
  CHECK(y.curve == pmo::Curve::two_sided(1.0f));
}

TEST_CASE("expression: all ten worked examples from the spec") {
  const Ids ids;
  const float nan_v = std::numeric_limits<float>::quiet_NaN();

  require_close_abs(eval_one(ids, "a", 0.5f, 0, 0, 0, 0, 0), 0.5, 1e-6);
  require_close_abs(eval_one(ids, "a + b * c", 1, 2, 3, 0, 0, 0), 7.0, 1e-6);
  require_close_abs(eval_one(ids, "-2 ^ 2", 0, 0, 0, 0, 0, 0), -4.0, 1e-5);
  require_close_abs(eval_one(ids, "2 ^ 3 ^ 2", 0, 0, 0, 0, 0, 0), 512.0, 1e-3);
  require_close_abs(eval_one(ids, "a / b", 5, 0, 0, 0, 0, 0), 0.0, 1e-6);
  require_close_abs(eval_one(ids, "a % b", -1, 3, 0, 0, 0, 0), 2.0, 1e-6);
  require_close_abs(eval_one(ids, "a % b", -1, 0, 0, 0, 0, 0), 0.0, 1e-6);
  require_close_abs(eval_one(ids, "log2(a) + sqrt(b)", 0, -4, 0, 0, 0, 0), 0.0, 1e-6);
  require_close_abs(eval_one(ids, "a > 0.5 ? b : c", 1, 10, 20, 0, 0, 0), 10.0, 1e-6);
  require_close_abs(eval_one(ids, "a > 0.5 ? b : c", 0, 10, 20, 0, 0, 0), 20.0, 1e-6);
  require_close_abs(eval_one(ids, "note_to_freq(69) * db_to_gain(0)", 0, 0, 0, 0, 0, 0), 440.0,
                    1e-3);
  require_close_abs(eval_one(ids, "sin(pi * 0.5) + a", nan_v, 0, 0, 0, 0, 0), 1.0, 1e-6);
}

TEST_CASE("expression: table of 90 formulas with independently computed values") {
  const Ids ids;
  struct Row {
    const char* expr;
    float a, b, c, d, x, y;
    double expected;
    double tol;
  };
  const std::vector<Row> rows = {
      {"0", 0, 0, 0, 0, 0, 0, 0.0, 1e-6},
      {"42.25", 0, 0, 0, 0, 0, 0, 42.25, 1e-6},
      {"a", 1.25f, 0, 0, 0, 0, 0, 1.25, 1e-6},
      {"b", 0, -2.5f, 0, 0, 0, 0, -2.5, 1e-6},
      {"c", 0, 0, 3.75f, 0, 0, 0, 3.75, 1e-6},
      {"d", 0, 0, 0, -4.5f, 0, 0, -4.5, 1e-6},
      {"x", 0, 0, 0, 0, 12.5f, 0, 12.5, 1e-6},
      {"y", 0, 0, 0, 0, 0, -19.25f, -19.25, 1e-6},
      {"pi", 0, 0, 0, 0, 0, 0, kPi, 1e-6},
      {"tau", 0, 0, 0, 0, 0, 0, kTau, 1e-6},
      {"ln2", 0, 0, 0, 0, 0, 0, kLn2, 1e-6},
      {"e", 0, 0, 0, 0, 0, 0, kE, 1e-6},
      {"+a", -3.5f, 0, 0, 0, 0, 0, -3.5, 1e-6},
      {"-a", 3.5f, 0, 0, 0, 0, 0, -3.5, 1e-6},
      {"--a", 3.5f, 0, 0, 0, 0, 0, 3.5, 1e-6},
      {"-+a", 3.5f, 0, 0, 0, 0, 0, -3.5, 1e-6},
      {"+-a", 3.5f, 0, 0, 0, 0, 0, -3.5, 1e-6},
      {"---a", 3.5f, 0, 0, 0, 0, 0, -3.5, 1e-6},
      {"a + b", 1.5f, 2.25f, 0, 0, 0, 0, 3.75, 1e-6},
      {"a - b", 1.5f, 2.25f, 0, 0, 0, 0, -0.75, 1e-6},
      {"a - b - c", 10, 3, 2, 0, 0, 0, 5.0, 1e-6},
      {"a * b", -2.5f, 4.0f, 0, 0, 0, 0, -10.0, 1e-6},
      {"a / b", 7.5f, 2.5f, 0, 0, 0, 0, 3.0, 1e-6},
      {"a / b / c", 24, 3, 2, 0, 0, 0, 4.0, 1e-6},
      {"a / 0", 9, 0, 0, 0, 0, 0, 0.0, 1e-6},
      {"a % b", 7, 3, 0, 0, 0, 0, 1.0, 1e-6},
      {"a % b", -7, 3, 0, 0, 0, 0, 2.0, 1e-6},
      {"a % b", 7, -3, 0, 0, 0, 0, -2.0, 1e-6},
      {"a % b", -7, -3, 0, 0, 0, 0, -1.0, 1e-6},
      {"a % b", 6, 3, 0, 0, 0, 0, 0.0, 1e-6},
      {"a % 0", 6, 0, 0, 0, 0, 0, 0.0, 1e-6},
      {"(a + b) * c", 1, 2, 3, 0, 0, 0, 9.0, 1e-6},
      {"a * b + c * d", 2, 3, 4, 5, 0, 0, 26.0, 1e-6},
      {"(-2) ^ 2", 0, 0, 0, 0, 0, 0, 4.0, 1e-5},
      {"-(2 ^ 2)", 0, 0, 0, 0, 0, 0, -4.0, 1e-5},
      {"(2 ^ 3) ^ 2", 0, 0, 0, 0, 0, 0, 64.0, 1e-4},
      {"2 ^ -2", 0, 0, 0, 0, 0, 0, 0.25, 1e-5},
      {"0 ^ 0", 0, 0, 0, 0, 0, 0, 1.0, 1e-6},
      {"(-5) ^ 0", 0, 0, 0, 0, 0, 0, 1.0, 1e-6},
      {"0 ^ 3", 0, 0, 0, 0, 0, 0, 0.0, 1e-6},
      {"(-4) ^ 0.5", 0, 0, 0, 0, 0, 0, -2.0, 1e-5},
      {"3 ^ 4", 0, 0, 0, 0, 0, 0, 81.0, 1e-4},
      {"a < b", 1, 2, 0, 0, 0, 0, 1.0, 1e-6},
      {"a < b", 2, 2, 0, 0, 0, 0, 0.0, 1e-6},
      {"a <= b", 2, 2, 0, 0, 0, 0, 1.0, 1e-6},
      {"a <= b", 3, 2, 0, 0, 0, 0, 0.0, 1e-6},
      {"a > b", 3, 2, 0, 0, 0, 0, 1.0, 1e-6},
      {"a > b", 2, 2, 0, 0, 0, 0, 0.0, 1e-6},
      {"a >= b", 2, 2, 0, 0, 0, 0, 1.0, 1e-6},
      {"a >= b", 1, 2, 0, 0, 0, 0, 0.0, 1e-6},
      {"a == b", 2.5f, 2.5f, 0, 0, 0, 0, 1.0, 1e-6},
      {"a == b", 2.5f, 2.6f, 0, 0, 0, 0, 0.0, 1e-6},
      {"a != b", 2.5f, 2.6f, 0, 0, 0, 0, 1.0, 1e-6},
      {"a != b", 2.5f, 2.5f, 0, 0, 0, 0, 0.0, 1e-6},
      {"1 < 2 < 3", 0, 0, 0, 0, 0, 0, 1.0, 1e-6},
      {"2 < 3 < 1", 0, 0, 0, 0, 0, 0, 0.0, 1e-6},
      {"0.5 ? 10 : 20", 0, 0, 0, 0, 0, 0, 20.0, 1e-6},
      {"0.51 ? 10 : 20", 0, 0, 0, 0, 0, 0, 10.0, 1e-6},
      {"0 ? 1 : 1 ? 2 : 3", 0, 0, 0, 0, 0, 0, 2.0, 1e-6},
      {"1 ? 10 : 0 ? 20 : 30", 0, 0, 0, 0, 0, 0, 10.0, 1e-6},
      {"0 ? 10 : 0 ? 20 : 30", 0, 0, 0, 0, 0, 0, 30.0, 1e-6},
      {"1 ? 5 : 1 / 0", 0, 0, 0, 0, 0, 0, 5.0, 1e-6},
      {"0 ? log2(-1) : 7", 0, 0, 0, 0, 0, 0, 7.0, 1e-6},
      {"abs(-3.5)", 0, 0, 0, 0, 0, 0, 3.5, 1e-6},
      {"abs(3.5)", 0, 0, 0, 0, 0, 0, 3.5, 1e-6},
      {"sqrt(9)", 0, 0, 0, 0, 0, 0, 3.0, 1e-6},
      {"sqrt(2)", 0, 0, 0, 0, 0, 0, std::sqrt(2.0), 1e-6},
      {"sqrt(-9)", 0, 0, 0, 0, 0, 0, 0.0, 1e-6},
      {"floor(2.7)", 0, 0, 0, 0, 0, 0, 2.0, 1e-6},
      {"floor(-2.3)", 0, 0, 0, 0, 0, 0, -3.0, 1e-6},
      {"exp2(3)", 0, 0, 0, 0, 0, 0, 8.0, 1e-5},
      {"exp2(-2)", 0, 0, 0, 0, 0, 0, 0.25, 1e-5},
      {"log2(8)", 0, 0, 0, 0, 0, 0, 3.0, 1e-5},
      {"log2(0.25)", 0, 0, 0, 0, 0, 0, -2.0, 1e-5},
      {"log2(-3)", 0, 0, 0, 0, 0, 0, 0.0, 1e-6},
      {"sin(0)", 0, 0, 0, 0, 0, 0, 0.0, 1e-6},
      {"sin(pi)", 0, 0, 0, 0, 0, 0, 0.0, 1e-5},
      {"cos(0)", 0, 0, 0, 0, 0, 0, 1.0, 1e-6},
      {"cos(pi)", 0, 0, 0, 0, 0, 0, -1.0, 1e-5},
      {"tan_pi(0.25)", 0, 0, 0, 0, 0, 0, 1.0, 1e-5},
      {"tan_pi(-0.125)", 0, 0, 0, 0, 0, 0, -std::tan(kPi * 0.125), 1e-5},
      {"tanh(1)", 0, 0, 0, 0, 0, 0, std::tanh(1.0), 1e-5},
      {"tanh(-2)", 0, 0, 0, 0, 0, 0, std::tanh(-2.0), 1e-5},
      {"atan(1)", 0, 0, 0, 0, 0, 0, kPi * 0.25, 1e-5},
      {"atan(-1)", 0, 0, 0, 0, 0, 0, -kPi * 0.25, 1e-5},
      {"note_to_freq(57)", 0, 0, 0, 0, 0, 0, 220.0, 1e-3},
      {"note_to_freq(81)", 0, 0, 0, 0, 0, 0, 880.0, 1e-2},
      {"db_to_gain(6)", 0, 0, 0, 0, 0, 0, std::pow(10.0, 6.0 / 20.0), 1e-4},
      {"db_to_gain(-20)", 0, 0, 0, 0, 0, 0, 0.1, 1e-5},
      {"min(a, b)", 3, -5, 0, 0, 0, 0, -5.0, 1e-6},
      {"max(a, b)", 3, -5, 0, 0, 0, 0, 3.0, 1e-6},
      {"select(0.5, 10, 20)", 0, 0, 0, 0, 0, 0, 20.0, 1e-6},
      {"select(0.6, 10, 20)", 0, 0, 0, 0, 0, 0, 10.0, 1e-6},
      {"a * sin(b) + c", 2.0f, float(kPi * 0.5), 0.5f, 0, 0, 0, 2.5, 1e-5},
      {"sin(a)^2 + cos(a)^2", 1.23f, 0, 0, 0, 0, 0, 1.0, 1e-5},
      {"max(min(a, 1), -1)", 3.5f, 0, 0, 0, 0, 0, 1.0, 1e-6},
      {"a * (1 - c) + b * c", 2, 10, 0.25f, 0, 0, 0, 4.0, 1e-6},
      {"note_to_freq(69 + x) * db_to_gain(y)", 0, 0, 0, 0, 12.0f, -6.0f,
       880.0 * std::pow(10.0, -6.0 / 20.0), 1e-2},
  };
  REQUIRE(rows.size() >= 80);
  for (size_t i = 0; i < rows.size(); ++i) {
    const Row& row = rows[i];
    const float actual = eval_one(ids, row.expr, row.a, row.b, row.c, row.d, row.x, row.y);
    const char* expr_str = row.expr;
    CAPTURE(i);
    CAPTURE(expr_str);
    require_close_abs(actual, row.expected, row.tol);
  }
}

TEST_CASE("expression: every compile error reports its column and JSON errors are rejected") {
  const auto entry = pmo::entry_of<Expression>();
  REQUIRE(entry.load != nullptr);

  {
    Json ok = expr_json("a + 1");
    ok["unknown_key"] = 999;
    CHECK(entry.load(ok, pmo::Setup{kSr, kBlock}) != nullptr);
  }

  for (const Json& bad_json : {Json::object(), Json{{"other", "a"}}, Json::array(), Json(123),
                               Json("a"), Json{{"expr", 123}}, Json{{"expr", nullptr}},
                               Json{{"expr", true}}}) {
    const std::string msg = load_error_of(bad_json);
    CAPTURE(msg);
    CHECK(!msg.empty());
    CHECK(msg.rfind("expression", 0) == 0);
  }

  expect_expr_error_col("", 1, "empty string");
  expect_expr_error_col_range("   ", 1, 4, "whitespace only");
  expect_expr_error_col_range(std::string(256, ' ') + "a", 1, 257, "over 256 bytes");
  expect_expr_error_col(std::string("a + ") + "\xC3\xA9", 5, "non-ASCII byte");
  expect_expr_error_col("a @ b", 3, "bad token @");
  expect_expr_error_col("a $ b", 3, "bad token $");
  expect_expr_error_col("a & b", 3, "bad token &");
  expect_expr_error_col("a ! b", 3, "lone !");
  expect_expr_error_col("a = b", 3, "lone =");
  expect_expr_error_col("a + z", 5, "unknown variable");
  expect_expr_error_col("1 + foo(a)", 5, "unknown function");
  expect_expr_error_col_range("  sin()", 3, 7, "unary 0 args");
  expect_expr_error_col_range("  sin(a, b)", 3, 11, "unary 2 args");
  expect_expr_error_col_range("  min(a)", 3, 8, "binary 1 arg");
  expect_expr_error_col_range("  min(a, b, c)", 3, 14, "binary 3 args");
  expect_expr_error_col_range("  select(a, b)", 3, 14, "ternary 2 args");
  expect_expr_error_col_range("  select(a, b, c, d)", 3, 20, "ternary 4 args");
  expect_expr_error_col("(a + b", 7, "missing )");
  expect_expr_error_col("sin(a", 6, "missing call )");
  expect_expr_error_col("a ? b", 6, "missing :");
  expect_expr_error_col("a b", 3, "trailing identifier");
  expect_expr_error_col("1 + 2 )", 7, "trailing )");
  expect_expr_error_col("a + b : c", 7, "stray :");
}

TEST_CASE("expression: limits hit exactly and exceeded by one") {
  const Ids ids;
  const auto entry = pmo::entry_of<Expression>();
  REQUIRE(entry.load != nullptr);

  SUBCASE("length 256 passes, 257 throws") {
    const std::string ok256 = std::string(255, ' ') + "a";
    REQUIRE(ok256.size() == 256);
    require_close_abs(eval_one(ids, ok256, 3.25f, 0, 0, 0, 0, 0), 3.25, 1e-6);

    const std::string bad257 = std::string(256, ' ') + "a";
    REQUIRE(bad257.size() == 257);
    expect_expr_error_col_range(bad257, 1, 257, "257 bytes");
  }

  SUBCASE("16 distinct constants passes, 17 throws") {
    std::string ok16 = "a";
    for (int i = 1; i <= 16; ++i) ok16 += " + " + std::to_string(i);
    require_close_abs(eval_one(ids, ok16, 1.0f, 0, 0, 0, 0, 0), 137.0, 1e-4);

    const std::string bad17 = ok16 + " + 17";
    expect_expr_error_col_range(bad17, 1, int(bad17.size()) + 1, "17 constants");
  }

  SUBCASE("64 VM instructions passes, 65 throws") {
    std::string sum32 = "a";
    for (int i = 1; i < 32; ++i) sum32 += "+a";
    const std::string ok64 = "abs(" + sum32 + ")";
    require_close_abs(eval_one(ids, ok64, -0.5f, 0, 0, 0, 0, 0), 16.0, 1e-4);

    const std::string bad65 = "abs(" + ok64 + ")";
    expect_expr_error_col_range(bad65, 1, int(bad65.size()) + 1, "65 instructions");
  }

  SUBCASE("stack depth 16 passes, 17 throws") {
    std::string ok16 = "a";
    for (int i = 1; i < 16; ++i) ok16 += "^a";
    require_close_abs(eval_one(ids, ok16, 1.0f, 0, 0, 0, 0, 0), 1.0, 1e-5);

    const std::string bad17 = ok16 + "^a";
    expect_expr_error_col_range(bad17, 1, int(bad17.size()) + 1, "stack depth 17");
  }

  SUBCASE("nesting depth boundary at 16 passes and +1 throws") {
    int max_ok = 0;
    for (int d = 1; d <= 18; ++d) {
      const std::string s = std::string(size_t(d), '(') + "a" + std::string(size_t(d), ')');
      if (load_error_of(expr_json(s)).empty())
        max_ok = d;
      else
        break;
    }
    CAPTURE(max_ok);
    CHECK(max_ok >= 15);
    CHECK(max_ok <= 16);
    const std::string ok_s =
        std::string(size_t(max_ok), '(') + "a" + std::string(size_t(max_ok), ')');
    require_close_abs(eval_one(ids, ok_s, 2.5f, 0, 0, 0, 0, 0), 2.5, 1e-6);
    const std::string bad_s =
        std::string(size_t(max_ok + 1), '(') + "a" + std::string(size_t(max_ok + 1), ')');
    expect_expr_error_col_range(bad_s, 1, int(bad_s.size()) + 1, "nesting depth overflow");
  }
}

TEST_CASE("expression: random formulas match independent double-precision evaluator") {
  const Ids ids;
  constexpr int kFrames = 32;
  const LaneSignals sa = random_lane_signals(1, kFrames, -3.0f, 3.0f, 9101);
  const LaneSignals sb = random_lane_signals(1, kFrames, -3.0f, 3.0f, 9102);
  const LaneSignals sc = random_lane_signals(1, kFrames, -3.0f, 3.0f, 9103);
  const LaneSignals sd = random_lane_signals(1, kFrames, -3.0f, 3.0f, 9104);
  const LaneSignals sx = random_lane_signals(1, kFrames, -4.0f, 4.0f, 9105);
  const LaneSignals sy = random_lane_signals(1, kFrames, -4.0f, 4.0f, 9106);

  pmot::XorShift rng(20261226ull);
  int checked_formulas = 0;
  int checked_samples = 0;

  for (int trial = 0; trial < 120; ++trial) {
    int budget = 24;
    int const_budget = 8;
    const AstNode root = make_random_ast(rng, 4, budget, const_budget);
    const std::string expr = format_ast(root);
    if (expr.size() > 256) continue;
    if (!load_error_of(expr_json(expr)).empty()) continue;

    const RigResult r = run_expr(ids, &expr, &sa, &sb, &sc, &sd, sx, sy, 1);
    require_finite_bounded(r);
    const auto& out = r.outlets[size_t(ids.out)][0];
    ++checked_formulas;

    for (int i = 0; i < kFrames; ++i) {
      const Vars v{double(sa[0][size_t(i)]), double(sb[0][size_t(i)]), double(sc[0][size_t(i)]),
                   double(sd[0][size_t(i)]), double(sx[0][size_t(i)]), double(sy[0][size_t(i)])};
      const EvalOut exp = eval_ast(root, v);
      if (exp.risky) continue;
      ++checked_samples;
      CAPTURE(trial);
      CAPTURE(expr);
      CAPTURE(i);
      require_close_rel(out[size_t(i)], exp.value, 2e-3, 1e-3);
    }
  }
  CHECK(checked_formulas >= 80);
  CHECK(checked_samples >= 500);
}

TEST_CASE("expression: default formula when data is absent, and connected vs unconnected Inlets") {
  const Ids ids;
  constexpr int kFrames = 64;
  const LaneSignals sa = const_lanes(1, kFrames, 2.5f);
  const LaneSignals sb = const_lanes(1, kFrames, 3.0f);
  const LaneSignals sx = const_lanes(1, kFrames, 1.0f);
  const LaneSignals sy = const_lanes(1, kFrames, 0.5f);

  const RigResult r_def = run_expr(ids, nullptr, &sa, nullptr, nullptr, nullptr, sx, sy, 1);
  for (int i = 0; i < kFrames; ++i)
    require_close_abs(r_def.outlets[size_t(ids.out)][0][size_t(i)], 2.5, 1e-6);

  const std::string sum = "a + 2 * b + 4 * c + 8 * d + x + y";
  const RigResult r_unconn = run_expr(ids, &sum, nullptr, nullptr, nullptr, nullptr, sx, sy, 1);
  require_close_abs(r_unconn.outlets[size_t(ids.out)][0][0], 1.5, 1e-6);

  const RigResult r_part = run_expr(ids, &sum, &sa, &sb, nullptr, nullptr, sx, sy, 1);
  require_close_abs(r_part.outlets[size_t(ids.out)][0][0], 2.5 + 6.0 + 1.5, 1e-6);
}

TEST_CASE("expression: live data swap crossfades over 5 ms without clicks") {
  const Ids ids;
  const auto entry = pmo::entry_of<Expression>();
  REQUIRE(entry.load != nullptr);

  auto data_a = entry.load(expr_json("10"), pmo::Setup{kSr, kBlock});
  auto data_b = entry.load(expr_json("20"), pmo::Setup{kSr, kBlock});
  REQUIRE(data_a != nullptr);
  REQUIRE(data_b != nullptr);

  std::unique_ptr<pmo::ModuleInstance> inst = entry.make(1);
  inst->prepare(pmo::Setup{kSr, kBlock});
  inst->reset(0, pmo::kAllLanes);

  std::vector<pmo::f4> zero_b(kBlock, pmo::f4(0.0f));
  std::vector<pmo::f4> out_b(kBlock, pmo::f4(0.0f));

  const int n_in = int(Expression::info.inlets.size());
  const int n_p = int(Expression::info.params.size());
  const int n_o = int(Expression::info.outlets.size());
  std::vector<const pmo::f4*> in_ptrs(static_cast<size_t>(n_in), zero_b.data());
  std::vector<const pmo::f4*> p_ptrs(static_cast<size_t>(n_p), zero_b.data());
  std::vector<pmo::f4*> out_ptrs(static_cast<size_t>(n_o), out_b.data());
  std::unique_ptr<bool[]> conn(new bool[size_t(n_in)]);
  for (int i = 0; i < n_in; ++i) conn[size_t(i)] = true;
  std::vector<pmo::LaneBits> steady(static_cast<size_t>(n_p), 0);
  pmo::Rng rngs[4];
  pmo::Transport tr;
  pmo::GroupSignals sig;
  sig.frames = kBlock;
  sig.inlets = in_ptrs.data();
  sig.connected = conn.get();
  sig.params = p_ptrs.data();
  sig.steady = steady.data();
  sig.outlets = out_ptrs.data();
  sig.rngs = rngs;
  sig.transport = &tr;

  constexpr int kSwapFrame = 256;
  constexpr int kTotal = 1024;
  std::vector<float> rendered(static_cast<size_t>(kTotal), 0.0f);
  const pmo::DenormalGuard guard;
  for (int base = 0; base < kTotal; base += kBlock) {
    sig.data = base < kSwapFrame ? data_a.get() : data_b.get();
    inst->process(0, 1, sig);
    for (int p = 0; p < n_p; ++p) steady[size_t(p)] = pmo::kAllLanes;
    for (int i = 0; i < kBlock; ++i) rendered[size_t(base + i)] = out_b[size_t(i)][0];
  }

  require_clean(rendered);
  require_close_abs(rendered[0], 10.0, 1e-5);
  require_close_abs(rendered[size_t(kSwapFrame - 1)], 10.0, 1e-5);
  double max_step = 0.0;
  for (int i = kSwapFrame; i < kSwapFrame + 260; ++i) {
    const double step = std::fabs(double(rendered[size_t(i)]) - double(rendered[size_t(i - 1)]));
    max_step = std::max(max_step, step);
  }
  const double allowed = 10.0 / 240.0 + 0.05;
  CAPTURE(max_step);
  CAPTURE(allowed);
  CHECK(max_step <= allowed);
  require_close_abs(rendered[size_t(kSwapFrame + 120)], 15.0, 0.25);
  require_close_abs(rendered[size_t(kSwapFrame + 300)], 20.0, 1e-4);
}

TEST_CASE("expression: audio-rate movement of X and Y evaluates per frame") {
  const Ids ids;
  constexpr int kFrames = 512;
  const std::string expr = "x * 0.5 - y * 0.25 + a";
  const LaneSignals sa = sine_lanes(1, kFrames, 220.0, kSr, 1.0);
  const LaneSignals sx = sweep_lanes(1, kFrames, -100.0f, 100.0f);
  const LaneSignals sy = sweep_lanes(1, kFrames, -100.0f, 100.0f);
  const RigResult r = run_expr(ids, &expr, &sa, nullptr, nullptr, nullptr, sx, sy, 1);
  require_finite_bounded(r);
  const auto& out = r.outlets[size_t(ids.out)][0];
  for (int i = 0; i < kFrames; ++i) {
    const double exp =
        double(sx[0][size_t(i)]) * 0.5 - double(sy[0][size_t(i)]) * 0.25 + double(sa[0][size_t(i)]);
    CAPTURE(i);
    require_close_abs(out[size_t(i)], exp, 1e-4);
  }
}

TEST_CASE("expression: bad samples on all four Inlets stay finite within 1e6 and recover") {
  const Ids ids;
  constexpr int kFrames = 128;
  const std::string expr = "a + b + c + d + 1";
  const LaneSignals zero = const_lanes(1, kFrames, 0.0f);
  for (int which = 0; which < 4; ++which) {
    for (float bad : bad_inlet_values()) {
      LaneSignals sa = const_lanes(1, kFrames, 0.5f);
      LaneSignals sb = const_lanes(1, kFrames, 0.5f);
      LaneSignals sc = const_lanes(1, kFrames, 0.5f);
      LaneSignals sd = const_lanes(1, kFrames, 0.5f);
      for (int i = 0; i < 16; ++i) {
        if (which == 0) sa[0][size_t(i)] = bad;
        else if (which == 1) sb[0][size_t(i)] = bad;
        else if (which == 2) sc[0][size_t(i)] = bad;
        else sd[0][size_t(i)] = bad;
      }
      const RigResult r = run_expr(ids, &expr, &sa, &sb, &sc, &sd, zero, zero, 1);
      require_finite_bounded(r);
      for (int i = 32; i < kFrames; ++i) {
        CAPTURE(which);
        CAPTURE(bad);
        CAPTURE(i);
        require_close_abs(r.outlets[size_t(ids.out)][0][size_t(i)], 3.0, 1e-5);
      }
    }
  }
}

TEST_CASE("expression: power operator with negative base, zero base, and audio-rate per-Lane exponents") {
  const Ids ids;

  SUBCASE("negative base with whole exponents -8 .. 8 gives exact products") {
    for (int e = -8; e <= 8; ++e) {
      const float actual2 = eval_one(ids, "a ^ b", -2.0f, float(e), 0, 0, 0, 0);
      const float expected2 = float(std::pow(-2.0, double(e)));
      CAPTURE(e);
      CHECK(pmot::bits(actual2) == pmot::bits(expected2));
    }
    double prod = 1.0;
    for (int e = 0; e <= 8; ++e) {
      const float actual3 = eval_one(ids, "a ^ b", -3.0f, float(e), 0, 0, 0, 0);
      const float expected3 = float(prod);
      CAPTURE(e);
      CHECK(pmot::bits(actual3) == pmot::bits(expected3));
      prod *= -3.0;
    }
    for (int e = -8; e <= -1; ++e) {
      const float actual3 = eval_one(ids, "a ^ b", -3.0f, float(e), 0, 0, 0, 0);
      const double expected3 = std::pow(-3.0, double(e));
      CAPTURE(e);
      require_close_rel(actual3, expected3, 1e-6, 1e-7);
    }
  }

  SUBCASE("negative base with larger whole exponents and fractional exponents") {
    require_close_rel(eval_one(ids, "a ^ b", -2.0f, 9.0f, 0, 0, 0, 0), -512.0, 1e-4, 1e-4);
    require_close_rel(eval_one(ids, "a ^ b", -2.0f, 10.0f, 0, 0, 0, 0), 1024.0, 1e-4, 1e-4);
    require_close_rel(eval_one(ids, "a ^ b", -2.0f, 12.0f, 0, 0, 0, 0), 4096.0, 1e-4, 1e-4);
    require_close_rel(eval_one(ids, "a ^ b", -2.0f, -9.0f, 0, 0, 0, 0), -1.0 / 512.0, 1e-4, 1e-6);
    require_close_rel(eval_one(ids, "a ^ b", -2.0f, -10.0f, 0, 0, 0, 0), 1.0 / 1024.0, 1e-4, 1e-6);
    require_close_rel(eval_one(ids, "a ^ b", -2.0f, 0.5f, 0, 0, 0, 0), -std::sqrt(2.0), 1e-5, 1e-5);
    require_close_rel(eval_one(ids, "a ^ b", -2.0f, 1.5f, 0, 0, 0, 0), -2.0 * std::sqrt(2.0), 1e-5,
                      1e-5);
    require_close_rel(eval_one(ids, "a ^ b", -2.0f, -0.5f, 0, 0, 0, 0), -1.0 / std::sqrt(2.0), 1e-5,
                      1e-5);
    require_close_rel(eval_one(ids, "a ^ b", -2.0f, 2.5f, 0, 0, 0, 0), -4.0 * std::sqrt(2.0), 1e-5,
                      1e-5);
  }

  SUBCASE("zero base across zero, positive, negative, whole and fractional exponents") {
    CHECK(pmot::bits(eval_one(ids, "a ^ b", 0.0f, 0.0f, 0, 0, 0, 0)) == pmot::bits(1.0f));
    for (float e : {1.0f, 2.0f, 3.0f, -1.0f, -2.0f, 0.5f, -0.5f, 9.0f, -9.0f}) {
      CAPTURE(e);
      CHECK(eval_one(ids, "a ^ b", 0.0f, e, 0, 0, 0, 0) == 0.0f);
    }
  }

  SUBCASE("audio-rate exponent sweeping through whole numbers differs per Lane, scalar and SIMD bit-exact") {
    constexpr int kFrames = 256;
    const std::string expr = "a ^ b";
    const LaneSignals sa = const_per_lane({-2.0f, -1.5f, -3.0f, -0.5f}, kFrames);
    LaneSignals sb(4, std::vector<float>(size_t(kFrames), 0.0f));
    for (int l = 0; l < 4; ++l) {
      for (int i = 0; i < kFrames; ++i) {
        const int idx = (i + l * 37) % 128;
        sb[size_t(l)][size_t(i)] = -8.0f + float(idx) * 0.125f;
      }
    }
    const LaneSignals zero = const_lanes(4, kFrames, 0.0f);
    const RigResult rs = run_expr<ExpressionScalar>(ids, &expr, &sa, &sb, nullptr, nullptr, zero,
                                                    zero, 4);
    const RigResult rv = run_expr<Expression>(ids, &expr, &sa, &sb, nullptr, nullptr, zero, zero, 4);
    require_finite_bounded(rv);
    require_bit_exact_all(rs, rv);
    for (int i = 0; i < 128; i += 8) {
      const int e = -8 + i / 8;
      const float expected = float(std::pow(-2.0, double(e)));
      CAPTURE(e);
      CHECK(pmot::bits(rv.outlets[size_t(ids.out)][0][size_t(i)]) == pmot::bits(expected));
    }
  }
}

TEST_CASE("expression: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes") {
  const Ids ids;
  constexpr int kFrames = 512;
  const std::string expr = "(a > b ? sin(c * pi) : cos(d * pi)) + (x / (abs(y) + 1)) % 3";
  for (int lanes : {1, 4, 5, 16}) {
    const LaneSignals sa = random_lane_signals(lanes, kFrames, -5.0f, 5.0f, 9501);
    const LaneSignals sb = random_lane_signals(lanes, kFrames, -5.0f, 5.0f, 9502);
    const LaneSignals sc = random_lane_signals(lanes, kFrames, -2.0f, 2.0f, 9503);
    const LaneSignals sd = random_lane_signals(lanes, kFrames, -2.0f, 2.0f, 9504);
    const LaneSignals sx = random_lane_signals(lanes, kFrames, -50.0f, 50.0f, 9505);
    const LaneSignals sy = random_lane_signals(lanes, kFrames, -50.0f, 50.0f, 9506);
    const RigResult rs = run_expr<ExpressionScalar>(ids, &expr, &sa, &sb, &sc, &sd, sx, sy, lanes);
    const RigResult rv = run_expr<Expression>(ids, &expr, &sa, &sb, &sc, &sd, sx, sy, lanes);
    CAPTURE(lanes);
    require_bit_exact_all(rs, rv);
  }
}

TEST_CASE("expression: block sizes 1 and 64 give bit-identical output") {
  const Ids ids;
  constexpr int kFrames = 512;
  const std::string expr = "a * sin(b) + select(c > 0, d ^ 2, sqrt(abs(x)) + y)";
  const LaneSignals sa = random_lane_signals(4, kFrames, -2.0f, 2.0f, 9601);
  const LaneSignals sb = random_lane_signals(4, kFrames, -3.0f, 3.0f, 9602);
  const LaneSignals sc = random_lane_signals(4, kFrames, -1.0f, 1.0f, 9603);
  const LaneSignals sd = random_lane_signals(4, kFrames, -2.0f, 2.0f, 9604);
  const LaneSignals sx = random_lane_signals(4, kFrames, -10.0f, 10.0f, 9605);
  const LaneSignals sy = random_lane_signals(4, kFrames, -10.0f, 10.0f, 9606);
  const RigResult r1 = run_expr(ids, &expr, &sa, &sb, &sc, &sd, sx, sy, 4, 1);
  const RigResult r64 = run_expr(ids, &expr, &sa, &sb, &sc, &sd, sx, sy, 4, 64);
  require_bit_exact_all(r1, r64);
}

TEST_CASE("expression: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical") {
  check_reset_one_lane_leaves_others_bit_identical<Expression>();
}

TEST_CASE("expression: long run remains exact with zero drift") {
  const Ids ids;
  constexpr int kFrames = 96000;
  const std::string expr = "a * 2 + x - y";
  const LaneSignals sa = sine_lanes(1, kFrames, 100.0, kSr, 0.5);
  const LaneSignals sx = const_lanes(1, kFrames, 3.0f);
  const LaneSignals sy = const_lanes(1, kFrames, 1.5f);
  const RigResult r = run_expr(ids, &expr, &sa, nullptr, nullptr, nullptr, sx, sy, 1, 64);
  require_finite_bounded(r);
  const double exp_last = double(sa[0][kFrames - 1]) * 2.0 + 1.5;
  require_close_abs(r.outlets[size_t(ids.out)][0][kFrames - 1], exp_last, 1e-5);
}

TEST_CASE("expression: CPU bench at 48 kHz, block 16, 16 Lanes is within budget") {
  const Ids ids;
  constexpr int kFrames = 48000;
  ModuleRig rig =
      ModuleRig::of<Expression>(RigConfig{.lanes = 16, .block = kBlock, .sample_rate = kSr});
  rig.set_inlet(ids.a, sine_lanes(16, kFrames, 220.0, kSr, 1.0));
  rig.set_inlet(ids.b, sine_lanes(16, kFrames, 110.0, kSr, 1.0));
  rig.set_inlet(ids.c, const_lanes(16, kFrames, 0.25f));
  rig.set_inlet(ids.d, const_lanes(16, kFrames, 0.5f));
  rig.set_param(ids.x, const_lanes(16, kFrames, 1.0f));
  rig.set_param(ids.y, const_lanes(16, kFrames, 0.5f));
  rig.set_data(expr_json("a * sin(b) + c * x + y").dump());
  check_bench_budget(rig, 1.0, "expression");
}
