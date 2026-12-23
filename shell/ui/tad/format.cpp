// SPDX-License-Identifier: GPL-3.0-or-later
#include <tad/format.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>

namespace pmo::ui {

namespace {

double js_round(double v) { return std::floor(v + 0.5); }

std::string to_fixed(double v, int digits) {
  char buf[64];
  std::snprintf(buf, sizeof buf, "%.*f", digits, v);
  return buf;
}

std::string upper(std::string s) {
  for (char& c : s)
    if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
  return s;
}

std::string trim(std::string_view s) {
  while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
  while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
  return std::string(s);
}

bool read_decimal(std::string_view s, size_t& pos, double& out) {
  size_t p = pos;
  while (p < s.size() && std::isspace(static_cast<unsigned char>(s[p]))) ++p;
  const size_t start = p;
  if (p < s.size() && (s[p] == '+' || s[p] == '-')) ++p;
  size_t digits = 0;
  while (p < s.size() && std::isdigit(static_cast<unsigned char>(s[p]))) {
    ++p;
    ++digits;
  }
  if (p < s.size() && s[p] == '.') {
    ++p;
    while (p < s.size() && std::isdigit(static_cast<unsigned char>(s[p]))) {
      ++p;
      ++digits;
    }
  }
  if (digits == 0) return false;
  const std::string token(s.substr(start, p - start));
  out = std::strtod(token.c_str(), nullptr);
  pos = p;
  while (pos < s.size() && std::isspace(static_cast<unsigned char>(s[pos]))) ++pos;
  return true;
}

double parse_float_prefix(std::string_view s) {
  double v = 0.0;
  size_t pos = 0;
  if (!read_decimal(s, pos, v)) return std::numeric_limits<double>::quiet_NaN();
  return v;
}

bool match_decimal_whole(std::string_view s, double& num, std::string_view& suffix) {
  size_t pos = 0;
  if (!read_decimal(s, pos, num)) return false;
  suffix = s.substr(pos);
  return true;
}

std::string strip_unit_tokens(std::string_view s) {
  static const char* kTokens[] = {"db", "hz", "khz", "st", "ct", "x", "%", "oct", ":1", "/s"};
  std::string out;
  size_t i = 0;
  while (i < s.size()) {
    bool matched = false;
    for (const char* tok : kTokens) {
      const size_t n = std::char_traits<char>::length(tok);
      if (s.compare(i, n, tok) == 0) {
        i += n;
        matched = true;
        break;
      }
    }
    if (!matched) out.push_back(s[i++]);
  }
  return out;
}

}

double semitones_to_hz(double semitones) { return 440.0 * std::pow(2.0, (semitones - 69.0) / 12.0); }

double hz_to_semitones(double hz) {
  const double clamped = std::max(0.5, hz);
  return 69.0 + 12.0 * std::log2(clamped / 440.0);
}

std::string format_hz(double hz) {
  if (std::fabs(hz) >= 1000.0) return to_fixed(hz / 1000.0, 2) + " KHZ";
  if (std::fabs(hz) >= 100.0) return to_fixed(hz, 1) + " HZ";
  return to_fixed(hz, 2) + " HZ";
}

std::string format_sec(double sec) {
  if (sec == 0.0) return "0 MS";
  if (std::fabs(sec) < 1.0) {
    const double ms = sec * 1000.0;
    return (ms < 10.0 ? to_fixed(ms, 1) : std::to_string(static_cast<long long>(js_round(ms)))) + " MS";
  }
  return (std::fabs(sec) >= 10.0 ? to_fixed(sec, 1) : to_fixed(sec, 2)) + " S";
}

std::string format_spec_value(double value, const ValueSpec& spec) {
  if (spec.type == "choice") {
    if (!spec.choices.empty()) {
      const int idx = std::clamp(int(js_round(value)), 0, int(spec.choices.size()) - 1);
      return upper(spec.choices[size_t(idx)]);
    }
    return upper(to_fixed(value, 2));
  }
  const double num = value;
  if (std::isnan(num)) return "NAN";
  if (spec.id == "color" && spec.min == 0.0 && spec.max == 3.0) {
    static const char* kNames[] = {"VIOLET", "WHITE", "PINK", "BROWN"};
    const int idx = std::clamp(int(js_round(num)), 0, 3);
    return to_fixed(num, 2) + " (" + kNames[idx] + ")";
  }
  if (spec.unit == "Semitones" && spec.display_unit == "Hz") return format_hz(semitones_to_hz(num));
  if (spec.display_unit == "Hz") return format_hz(num);
  if (spec.unit == "Seconds" || spec.display_unit == "s / ms") return format_sec(num);
  if (spec.display_unit == "dB") return to_fixed(num, 1) + " DB";
  if (spec.display_unit == "semitones") return std::to_string(static_cast<long long>(js_round(num))) + " ST";
  if (spec.display_unit == "cents") return std::to_string(static_cast<long long>(js_round(num))) + " CT";
  if (spec.display_unit == "x") return to_fixed(num, 2) + " X";
  if (spec.display_unit == ": 1") return to_fixed(num, 1) + ":1";
  if (spec.display_unit == "per second")
    return (num >= 1000.0 ? to_fixed(num / 1000.0, 1) + "K" : std::to_string(static_cast<long long>(js_round(num)))) + " /S";
  if (spec.display_unit == "octaves") return to_fixed(num, 2) + " OCT";
  if (spec.display_unit == "cycle") return std::to_string(static_cast<long long>(js_round(num * 100.0))) + " %";
  if (spec.type == "int") return std::to_string(static_cast<long long>(js_round(num)));
  if (spec.display_unit == "%") return std::to_string(static_cast<long long>(js_round(num))) + " %";
  if (spec.display_unit.empty() || spec.display_unit == "-") return to_fixed(num, 2);
  return to_fixed(num, 2) + " " + upper(spec.display_unit);
}

double parse_user_typed_value(std::string_view raw, const ValueSpec& spec) {
  const std::string s = trim(raw);
  std::string lower;
  lower.reserve(s.size());
  for (char c : s) lower.push_back(char(std::tolower(static_cast<unsigned char>(c))));
  const double nan = std::numeric_limits<double>::quiet_NaN();
  if (lower.empty()) return nan;
  if (spec.type == "choice") {
    const std::string needle = trim(lower);
    for (size_t i = 0; i < spec.choices.size(); ++i) {
      const std::string option = trim(spec.choices[i]);
      std::string lower_option;
      lower_option.reserve(option.size());
      for (char c : option) lower_option.push_back(char(std::tolower(static_cast<unsigned char>(c))));
      if (lower_option == needle) return double(i);
    }
    double numeric = 0.0;
    size_t pos = 0;
    if (read_decimal(lower, pos, numeric)) {
      const std::string rest = trim(std::string_view(lower).substr(pos));
      if (rest.empty()) return numeric;
    }
    return nan;
  }
  if (spec.id == "color" && spec.min == 0.0 && spec.max == 3.0) {
    double num = 0.0;
    size_t pos = 0;
    if (!read_decimal(lower, pos, num)) return nan;
    const std::string rest = trim(std::string_view(lower).substr(pos));
    if (rest.empty()) return num;
    if (rest.front() == '(' && rest.back() == ')') return num;
    if (rest == "violet" || rest == "white" || rest == "pink" || rest == "brown") return num;
    return nan;
  }
  auto matched = [&](double& num, std::string_view& suffix) {
    return match_decimal_whole(lower, num, suffix);
  };
  auto normalize_suffix = [](std::string_view suffix) {
    std::string out;
    for (char c : suffix) {
      if (c == ' ' || c == '\t') continue;
      out.push_back(char(std::tolower(static_cast<unsigned char>(c))));
    }
    return out;
  };
  if (spec.unit == "Seconds" || spec.display_unit == "s / ms") {
    double num = 0.0;
    std::string_view suffix;
    if (!matched(num, suffix)) return nan;
    const std::string tail = normalize_suffix(suffix);
    if (tail == "ms") return num / 1000.0;
    if (tail.empty() || tail == "s") return num;
    return nan;
  }
  if (spec.unit == "Semitones" && spec.display_unit == "Hz") {
    double num = 0.0;
    std::string_view suffix;
    if (!matched(num, suffix)) return nan;
    const std::string tail = normalize_suffix(suffix);
    if (tail == "khz" || tail == "k") return hz_to_semitones(num * 1000.0);
    if (tail == "hz" || tail == "h" || tail.empty()) return hz_to_semitones(num);
    return nan;
  }
  if (spec.display_unit == "Hz") {
    double num = 0.0;
    std::string_view suffix;
    if (!matched(num, suffix)) return nan;
    const std::string tail = normalize_suffix(suffix);
    if (tail.empty() || tail == "hz" || tail == "h") return num;
    if (tail == "khz" || tail == "k") return num * 1000.0;
    return nan;
  }
  if (spec.display_unit == "per second") {
    double num = 0.0;
    std::string_view suffix;
    if (!matched(num, suffix)) return nan;
    const std::string tail = normalize_suffix(suffix);
    if (tail.empty() || tail == "/s") return num;
    if (tail == "k/s" || tail == "k") return num * 1000.0;
    return nan;
  }
  if (spec.display_unit == "dB") {
    double num = 0.0;
    std::string_view suffix;
    if (!matched(num, suffix)) return nan;
    const std::string tail = normalize_suffix(suffix);
    if (tail.empty() || tail == "db") return num;
    return nan;
  }
  if (spec.display_unit == "semitones") {
    double num = 0.0;
    std::string_view suffix;
    if (!matched(num, suffix)) return nan;
    const std::string tail = normalize_suffix(suffix);
    if (tail.empty() || tail == "st") return num;
    return nan;
  }
  if (spec.display_unit == "cents") {
    double num = 0.0;
    std::string_view suffix;
    if (!matched(num, suffix)) return nan;
    const std::string tail = normalize_suffix(suffix);
    if (tail.empty() || tail == "ct") return num;
    return nan;
  }
  if (spec.display_unit == "x") {
    double num = 0.0;
    std::string_view suffix;
    if (!matched(num, suffix)) return nan;
    const std::string tail = normalize_suffix(suffix);
    if (tail.empty() || tail == "x") return num;
    return nan;
  }
  if (spec.display_unit == ": 1") {
    double num = 0.0;
    std::string_view suffix;
    if (!matched(num, suffix)) return nan;
    const std::string tail = normalize_suffix(suffix);
    if (tail.empty() || tail == ":1") return num;
    return nan;
  }
  if (spec.display_unit == "octaves") {
    double num = 0.0;
    std::string_view suffix;
    if (!matched(num, suffix)) return nan;
    const std::string tail = normalize_suffix(suffix);
    if (tail.empty() || tail == "oct") return num;
    return nan;
  }
  if (spec.display_unit == "%" || spec.display_unit == "cycle") {
    double num = 0.0;
    std::string_view suffix;
    if (!matched(num, suffix)) return nan;
    const std::string tail = normalize_suffix(suffix);
    if (tail.empty() || tail == "%") return num;
    return nan;
  }
  if (spec.display_unit == "bits or factor") {
    double num = 0.0;
    std::string_view suffix;
    if (!matched(num, suffix)) return nan;
    const std::string tail = normalize_suffix(suffix);
    if (tail.empty() || tail == "bitsorfactor") return num;
    return nan;
  }
  double num = 0.0;
  std::string_view suffix;
  if (!matched(num, suffix)) return nan;
  const std::string tail = normalize_suffix(suffix);
  if (tail.empty()) return num;
  if (tail == "k" || tail == "khz") return num * 1000.0;
  if (tail == "db" || tail == "hz" || tail == "st" || tail == "ct" || tail == "x" || tail == "%" ||
      tail == "oct" || tail == ":1" || tail == "/s" || tail == "ms" || tail == "s" || tail == "bitsorfactor")
    return num;
  return nan;
}

double val_to_norm(double val, double min, double max, Taper taper, bool centred) {
  if (max <= min) return 0.0;
  const double clamped = std::clamp(val, min, max);
  if (taper == Taper::Fine) {
    if (min > 0.0 && max / min >= 10.0) return std::log(clamped / min) / std::log(max / min);
    if (centred && min < 0.0 && max > 0.0) {
      const double half = std::max(std::fabs(min), std::fabs(max));
      const double sign = clamped < 0.0 ? -1.0 : 1.0;
      return 0.5 + 0.5 * sign * std::pow(std::fabs(clamped) / half, 0.45);
    }
    if (min == 0.0 && max > 0.0) return std::pow(clamped / max, 0.35);
  }
  return (clamped - min) / (max - min);
}

double norm_to_val(double norm, double min, double max, Taper taper, bool centred) {
  const double u = std::clamp(norm, 0.0, 1.0);
  if (taper == Taper::Fine) {
    if (min > 0.0 && max / min >= 10.0) return min * std::pow(max / min, u);
    if (centred && min < 0.0 && max > 0.0) {
      const double half = std::max(std::fabs(min), std::fabs(max));
      const double d = (u - 0.5) * 2.0;
      const double sign = d < 0.0 ? -1.0 : 1.0;
      return std::clamp(sign * std::pow(std::fabs(d), 1.0 / 0.45) * half, min, max);
    }
    if (min == 0.0 && max > 0.0) return std::pow(u, 1.0 / 0.35) * max;
  }
  return min + u * (max - min);
}

}
