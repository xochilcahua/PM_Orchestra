// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace pmo::expression_block {

inline constexpr size_t kMaxExprBytes = 256;
inline constexpr size_t kMaxExprDepth = 16;
inline constexpr size_t kMaxInstrs = 64;
inline constexpr size_t kMaxConsts = 16;
inline constexpr size_t kMaxStack = 16;

enum class Op : uint8_t {
  Const,
  Var,
  Neg,
  Add,
  Sub,
  Mul,
  Div,
  Mod,
  Pow,
  Lt,
  Le,
  Gt,
  Ge,
  Eq,
  Ne,
  Abs,
  Sqrt,
  Floor,
  Exp2,
  Log2,
  Sin,
  Cos,
  TanPi,
  Tanh,
  Atan,
  NoteToFreq,
  DbToGain,
  Min,
  Max,
  Select,
};

struct Instr {
  Op op = Op::Const;
  uint8_t arg = 0;
  uint16_t pad = 0;
};

static_assert(sizeof(Instr) == 4);

struct Program {
  std::array<Instr, kMaxInstrs> code{};
  std::array<float, kMaxConsts> consts{};
  uint8_t count = 0;
  uint8_t const_count = 0;
  uint8_t max_stack = 0;
  uint64_t revision = 0;
};

struct CompileError {
  std::string message;
  int column = 0;
};

struct CompileResult {
  std::optional<Program> program;
  CompileError error;
  bool ok() const { return program.has_value(); }
};

CompileResult compile_formula(std::string_view text);

}
