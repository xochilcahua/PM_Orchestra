// SPDX-License-Identifier: GPL-3.0-or-later
#include "formula.h"

#include <cmath>
#include <cstring>
#include <vector>

namespace pmo::expression_block {
namespace {

enum class TokenKind : uint8_t {
  End,
  Number,
  Ident,
  Plus,
  Minus,
  Star,
  Slash,
  Percent,
  Caret,
  LParen,
  RParen,
  Comma,
  Question,
  Colon,
  Lt,
  Le,
  Gt,
  Ge,
  Eq,
  Ne,
};

struct Token {
  TokenKind kind = TokenKind::End;
  int col = 0;
  float number = 0.0f;
  std::string_view text;
};

bool is_space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
bool is_digit(char c) { return c >= '0' && c <= '9'; }
bool is_ident_start(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}
bool is_ident_char(char c) { return is_ident_start(c) || is_digit(c); }

double pow10_pos(int exp) {
  static constexpr double kTable[] = {1e1, 1e2, 1e4, 1e8, 1e16, 1e32, 1e64, 1e128, 1e256};
  double result = 1.0;
  int e = exp;
  for (size_t i = 0; i < 9 && e > 0; ++i) {
    if ((e & 1) != 0) result *= kTable[i];
    e >>= 1;
  }
  return result;
}

bool parse_number_token(std::string_view text, size_t& pos, float& out_val, CompileError& err) {
  const size_t start = pos;
  double mantissa = 0.0;
  int frac_digits = 0;
  bool seen_digit = false;
  while (pos < text.size() && is_digit(text[pos])) {
    seen_digit = true;
    mantissa = mantissa * 10.0 + double(text[pos] - '0');
    ++pos;
  }
  if (pos < text.size() && text[pos] == '.') {
    ++pos;
    while (pos < text.size() && is_digit(text[pos])) {
      seen_digit = true;
      mantissa = mantissa * 10.0 + double(text[pos] - '0');
      ++frac_digits;
      ++pos;
    }
  }
  if (!seen_digit) {
    err = {"invalid number", int(start)};
    return false;
  }
  int exp_val = 0;
  bool exp_neg = false;
  if (pos < text.size() && (text[pos] == 'e' || text[pos] == 'E')) {
    const size_t exp_pos = pos;
    ++pos;
    if (pos < text.size() && (text[pos] == '+' || text[pos] == '-')) {
      exp_neg = text[pos] == '-';
      ++pos;
    }
    if (pos >= text.size() || !is_digit(text[pos])) {
      err = {"invalid exponent", int(exp_pos)};
      return false;
    }
    while (pos < text.size() && is_digit(text[pos])) {
      if (exp_val < 1000) exp_val = exp_val * 10 + int(text[pos] - '0');
      ++pos;
    }
  }
  const int net_exp = (exp_neg ? -exp_val : exp_val) - frac_digits;
  double val = mantissa;
  if (val != 0.0) {
    if (net_exp > 308) {
      err = {"number is out of range", int(start)};
      return false;
    }
    if (net_exp < -340) {
      val = 0.0;
    } else if (net_exp > 0) {
      val *= pow10_pos(net_exp);
    } else if (net_exp < 0) {
      int rem = -net_exp;
      if (rem > 256) {
        val /= pow10_pos(256);
        rem -= 256;
      }
      val /= pow10_pos(rem);
    }
  }
  const float f = float(val);
  if (!std::isfinite(f)) {
    err = {"number is out of range", int(start)};
    return false;
  }
  out_val = f;
  return true;
}

bool lex(std::string_view text, std::vector<Token>& tokens, CompileError& err) {
  if (text.empty()) {
    err = {"empty formula", 0};
    return false;
  }
  if (text.size() > kMaxExprBytes) {
    err = {"formula exceeds 256 bytes", int(kMaxExprBytes)};
    return false;
  }
  for (size_t i = 0; i < text.size(); ++i) {
    const unsigned char c = static_cast<unsigned char>(text[i]);
    if (c >= 128) {
      err = {"non-ASCII character", int(i)};
      return false;
    }
    if (c < 32 && !is_space(char(c))) {
      err = {"invalid control character", int(i)};
      return false;
    }
  }
  size_t pos = 0;
  while (pos < text.size()) {
    const char c = text[pos];
    if (is_space(c)) {
      ++pos;
      continue;
    }
    const int col = int(pos);
    if (is_digit(c) || c == '.') {
      float val = 0.0f;
      if (!parse_number_token(text, pos, val, err)) return false;
      tokens.push_back({TokenKind::Number, col, val, {}});
      continue;
    }
    if (is_ident_start(c)) {
      const size_t start = pos;
      while (pos < text.size() && is_ident_char(text[pos])) ++pos;
      tokens.push_back({TokenKind::Ident, col, 0.0f, text.substr(start, pos - start)});
      continue;
    }
    switch (c) {
      case '+':
        tokens.push_back({TokenKind::Plus, col, 0.0f, {}});
        ++pos;
        break;
      case '-':
        tokens.push_back({TokenKind::Minus, col, 0.0f, {}});
        ++pos;
        break;
      case '*':
        tokens.push_back({TokenKind::Star, col, 0.0f, {}});
        ++pos;
        break;
      case '/':
        tokens.push_back({TokenKind::Slash, col, 0.0f, {}});
        ++pos;
        break;
      case '%':
        tokens.push_back({TokenKind::Percent, col, 0.0f, {}});
        ++pos;
        break;
      case '^':
        tokens.push_back({TokenKind::Caret, col, 0.0f, {}});
        ++pos;
        break;
      case '(':
        tokens.push_back({TokenKind::LParen, col, 0.0f, {}});
        ++pos;
        break;
      case ')':
        tokens.push_back({TokenKind::RParen, col, 0.0f, {}});
        ++pos;
        break;
      case ',':
        tokens.push_back({TokenKind::Comma, col, 0.0f, {}});
        ++pos;
        break;
      case '?':
        tokens.push_back({TokenKind::Question, col, 0.0f, {}});
        ++pos;
        break;
      case ':':
        tokens.push_back({TokenKind::Colon, col, 0.0f, {}});
        ++pos;
        break;
      case '<':
        if (pos + 1 < text.size() && text[pos + 1] == '=') {
          tokens.push_back({TokenKind::Le, col, 0.0f, {}});
          pos += 2;
        } else {
          tokens.push_back({TokenKind::Lt, col, 0.0f, {}});
          ++pos;
        }
        break;
      case '>':
        if (pos + 1 < text.size() && text[pos + 1] == '=') {
          tokens.push_back({TokenKind::Ge, col, 0.0f, {}});
          pos += 2;
        } else {
          tokens.push_back({TokenKind::Gt, col, 0.0f, {}});
          ++pos;
        }
        break;
      case '=':
        if (pos + 1 < text.size() && text[pos + 1] == '=') {
          tokens.push_back({TokenKind::Eq, col, 0.0f, {}});
          pos += 2;
        } else {
          err = {"unexpected '=' (use '==')", col};
          return false;
        }
        break;
      case '!':
        if (pos + 1 < text.size() && text[pos + 1] == '=') {
          tokens.push_back({TokenKind::Ne, col, 0.0f, {}});
          pos += 2;
        } else {
          err = {"unexpected '!' (use '!=')", col};
          return false;
        }
        break;
      default:
        err = {"unexpected character", col};
        return false;
    }
  }
  if (tokens.empty()) {
    err = {"empty formula", 0};
    return false;
  }
  tokens.push_back({TokenKind::End, int(text.size()), 0.0f, {}});
  return true;
}

int find_var(std::string_view name) {
  if (name == "a") return 0;
  if (name == "b") return 1;
  if (name == "c") return 2;
  if (name == "d") return 3;
  if (name == "x") return 4;
  if (name == "y") return 5;
  return -1;
}

bool find_const(std::string_view name, float& value) {
  if (name == "pi") {
    value = 3.14159265f;
    return true;
  }
  if (name == "tau") {
    value = 6.28318531f;
    return true;
  }
  if (name == "ln2") {
    value = 0.69314718f;
    return true;
  }
  if (name == "e") {
    value = 2.71828175f;
    return true;
  }
  return false;
}

struct FuncInfo {
  std::string_view name;
  Op op;
  int arity;
};

constexpr FuncInfo kFuncs[] = {
    {"abs", Op::Abs, 1},
    {"sqrt", Op::Sqrt, 1},
    {"floor", Op::Floor, 1},
    {"exp2", Op::Exp2, 1},
    {"log2", Op::Log2, 1},
    {"sin", Op::Sin, 1},
    {"cos", Op::Cos, 1},
    {"tan_pi", Op::TanPi, 1},
    {"tanh", Op::Tanh, 1},
    {"atan", Op::Atan, 1},
    {"note_to_freq", Op::NoteToFreq, 1},
    {"db_to_gain", Op::DbToGain, 1},
    {"min", Op::Min, 2},
    {"max", Op::Max, 2},
    {"select", Op::Select, 3},
};

const FuncInfo* find_func(std::string_view name) {
  for (const FuncInfo& f : kFuncs) {
    if (f.name == name) return &f;
  }
  return nullptr;
}

class Compiler {
 public:
  explicit Compiler(const std::vector<Token>& tokens) : tokens_(tokens) {}

  bool run(Program& out, CompileError& err) {
    err_ = &err;
    if (!parse_ternary(0)) return false;
    if (peek().kind != TokenKind::End) {
      return fail(peek().col, "unexpected trailing token");
    }
    if (stack_ != 1) {
      return fail(0, "invalid expression stack state");
    }
    out = prog_;
    return true;
  }

 private:
  const std::vector<Token>& tokens_;
  size_t pos_ = 0;
  Program prog_{};
  int stack_ = 0;
  CompileError* err_ = nullptr;

  const Token& peek() const { return tokens_[pos_]; }
  const Token& advance() { return tokens_[pos_++]; }

  bool fail(int col, std::string msg) {
    *err_ = {std::move(msg), col};
    return false;
  }

  bool enter_depth(int depth, int col) {
    if (depth > int(kMaxExprDepth)) return fail(col, "nesting depth exceeds 16");
    return true;
  }

  bool emit(Op op, uint8_t arg, int col) {
    if (prog_.count >= kMaxInstrs) return fail(col, "program exceeds 64 instructions");
    int delta = 0;
    switch (op) {
      case Op::Const:
      case Op::Var:
        delta = 1;
        break;
      case Op::Neg:
      case Op::Abs:
      case Op::Sqrt:
      case Op::Floor:
      case Op::Exp2:
      case Op::Log2:
      case Op::Sin:
      case Op::Cos:
      case Op::TanPi:
      case Op::Tanh:
      case Op::Atan:
      case Op::NoteToFreq:
      case Op::DbToGain:
        delta = 0;
        break;
      case Op::Add:
      case Op::Sub:
      case Op::Mul:
      case Op::Div:
      case Op::Mod:
      case Op::Pow:
      case Op::Lt:
      case Op::Le:
      case Op::Gt:
      case Op::Ge:
      case Op::Eq:
      case Op::Ne:
      case Op::Min:
      case Op::Max:
        delta = -1;
        break;
      case Op::Select:
        delta = -2;
        break;
    }
    const int next_stack = stack_ + delta;
    if (next_stack < 1) return fail(col, "invalid expression");
    if (next_stack > int(kMaxStack)) return fail(col, "stack depth exceeds 16");
    prog_.code[prog_.count++] = {op, arg, 0};
    stack_ = next_stack;
    if (uint8_t(stack_) > prog_.max_stack) prog_.max_stack = uint8_t(stack_);
    return true;
  }

  bool emit_const(float value, int col) {
    uint32_t target_bits = 0;
    std::memcpy(&target_bits, &value, sizeof(target_bits));
    for (uint8_t i = 0; i < prog_.const_count; ++i) {
      uint32_t bits = 0;
      std::memcpy(&bits, &prog_.consts[i], sizeof(bits));
      if (bits == target_bits) return emit(Op::Const, i, col);
    }
    if (prog_.const_count >= kMaxConsts) return fail(col, "too many constants (max 16)");
    const uint8_t idx = prog_.const_count++;
    prog_.consts[idx] = value;
    return emit(Op::Const, idx, col);
  }

  bool parse_ternary(int depth) {
    if (!enter_depth(depth, peek().col)) return false;
    if (!parse_compare(depth)) return false;
    if (peek().kind == TokenKind::Question) {
      const int qcol = advance().col;
      if (!parse_ternary(depth + 1)) return false;
      if (peek().kind != TokenKind::Colon) return fail(peek().col, "missing ':'");
      advance();
      if (!parse_ternary(depth + 1)) return false;
      if (!emit(Op::Select, 0, qcol)) return false;
    }
    return true;
  }

  bool parse_compare(int depth) {
    if (!parse_add(depth)) return false;
    for (;;) {
      Op op = Op::Lt;
      switch (peek().kind) {
        case TokenKind::Lt:
          op = Op::Lt;
          break;
        case TokenKind::Le:
          op = Op::Le;
          break;
        case TokenKind::Gt:
          op = Op::Gt;
          break;
        case TokenKind::Ge:
          op = Op::Ge;
          break;
        case TokenKind::Eq:
          op = Op::Eq;
          break;
        case TokenKind::Ne:
          op = Op::Ne;
          break;
        default:
          return true;
      }
      const int col = advance().col;
      if (!parse_add(depth)) return false;
      if (!emit(op, 0, col)) return false;
    }
  }

  bool parse_add(int depth) {
    if (!parse_mul(depth)) return false;
    for (;;) {
      Op op = Op::Add;
      if (peek().kind == TokenKind::Plus) {
        op = Op::Add;
      } else if (peek().kind == TokenKind::Minus) {
        op = Op::Sub;
      } else {
        return true;
      }
      const int col = advance().col;
      if (!parse_mul(depth)) return false;
      if (!emit(op, 0, col)) return false;
    }
  }

  bool parse_mul(int depth) {
    if (!parse_unary(depth)) return false;
    for (;;) {
      Op op = Op::Mul;
      if (peek().kind == TokenKind::Star) {
        op = Op::Mul;
      } else if (peek().kind == TokenKind::Slash) {
        op = Op::Div;
      } else if (peek().kind == TokenKind::Percent) {
        op = Op::Mod;
      } else {
        return true;
      }
      const int col = advance().col;
      if (!parse_unary(depth)) return false;
      if (!emit(op, 0, col)) return false;
    }
  }

  bool parse_unary(int depth) {
    if (!enter_depth(depth, peek().col)) return false;
    if (peek().kind == TokenKind::Plus) {
      advance();
      return parse_unary(depth + 1);
    }
    if (peek().kind == TokenKind::Minus) {
      const int col = advance().col;
      if (!parse_unary(depth + 1)) return false;
      return emit(Op::Neg, 0, col);
    }
    return parse_power(depth);
  }

  bool parse_power(int depth) {
    if (!parse_primary(depth)) return false;
    if (peek().kind == TokenKind::Caret) {
      const int col = advance().col;
      if (!parse_unary(depth + 1)) return false;
      return emit(Op::Pow, 0, col);
    }
    return true;
  }

  bool parse_primary(int depth) {
    if (!enter_depth(depth, peek().col)) return false;
    const Token tok = peek();
    if (tok.kind == TokenKind::Number) {
      advance();
      return emit_const(tok.number, tok.col);
    }
    if (tok.kind == TokenKind::LParen) {
      advance();
      if (!parse_ternary(depth + 1)) return false;
      if (peek().kind != TokenKind::RParen) return fail(peek().col, "missing ')'");
      advance();
      return true;
    }
    if (tok.kind == TokenKind::Ident) {
      advance();
      if (peek().kind == TokenKind::LParen) {
        const FuncInfo* fn = find_func(tok.text);
        if (!fn) {
          if (find_var(tok.text) >= 0) return fail(tok.col, "variable is not callable");
          float dummy = 0.0f;
          if (find_const(tok.text, dummy)) return fail(tok.col, "constant is not callable");
          return fail(tok.col, "unknown function");
        }
        advance();
        int args = 0;
        if (peek().kind != TokenKind::RParen) {
          for (;;) {
            if (!parse_ternary(depth + 1)) return false;
            ++args;
            if (peek().kind == TokenKind::Comma) {
              advance();
              continue;
            }
            break;
          }
        }
        if (peek().kind != TokenKind::RParen) return fail(peek().col, "missing ')'");
        advance();
        if (args != fn->arity) return fail(tok.col, "wrong number of arguments");
        return emit(fn->op, 0, tok.col);
      }
      const int var_idx = find_var(tok.text);
      if (var_idx >= 0) return emit(Op::Var, uint8_t(var_idx), tok.col);
      float cval = 0.0f;
      if (find_const(tok.text, cval)) return emit_const(cval, tok.col);
      if (find_func(tok.text) != nullptr) return fail(tok.col, "expected '(' after function name");
      return fail(tok.col, "unknown name");
    }
    if (tok.kind == TokenKind::End) return fail(tok.col, "unexpected end of formula");
    return fail(tok.col, "expected expression");
  }
};

}

CompileResult compile_formula(std::string_view text) {
  CompileResult result;
  std::vector<Token> tokens;
  if (!lex(text, tokens, result.error)) return result;
  Compiler compiler(tokens);
  Program prog;
  if (!compiler.run(prog, result.error)) return result;
  result.program = prog;
  return result;
}

}
