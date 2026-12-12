#include "role/level_curve.h"

#include <charconv>
#include <fstream>
#include <string_view>
#include <utility>

namespace mgkl {
namespace {

std::string Trim(
    std::string_view text
) {
  size_t begin = 0;
  size_t end = text.size();
  auto is_space = [](char c) { return c == ' ' || c == '\t' || c == '\r'; };
  while (begin < end && is_space(text[begin])) ++begin;
  while (end > begin && is_space(text[end - 1])) --end;
  return std::string(text.substr(begin, end - begin));
}

bool ParseU64(
    const std::string& text,
    uint64_t* value
) {
  const auto parsed = std::from_chars(text.data(), text.data() + text.size(), *value);
  return parsed.ec == std::errc{} && parsed.ptr == text.data() + text.size();
}

}  // namespace

bool LevelCurve::Load(
    const std::string& path,
    std::string* err
) {
  std::ifstream file(path);
  if (!file) {
    *err = "cannot open level curve: " + path;
    return false;
  }

  exp_to_next_.clear();
  std::string line;
  int line_number = 0;
  while (std::getline(file, line)) {
    ++line_number;
    const std::string trimmed = Trim(line);
    if (trimmed.empty() || trimmed[0] == '#') continue;

    const size_t bar = trimmed.find('|');
    if (bar == std::string::npos) {
      *err = "level curve line " + std::to_string(line_number) + ": expected level|exp";
      return false;
    }

    uint64_t level = 0;
    uint64_t exp = 0;
    if (!ParseU64(Trim(trimmed.substr(0, bar)), &level) ||
        !ParseU64(Trim(trimmed.substr(bar + 1)), &exp)) {
      *err = "level curve line " + std::to_string(line_number) + ": invalid number";
      return false;
    }
    if (level != exp_to_next_.size() + 1) {
      *err = "level curve line " + std::to_string(line_number) + ": expected level " +
             std::to_string(exp_to_next_.size() + 1) + ", got " + std::to_string(level);
      return false;
    }
    if (exp == 0) {
      *err = "level curve line " + std::to_string(line_number) + ": exp must be positive";
      return false;
    }
    if (!exp_to_next_.empty() && exp <= exp_to_next_.back()) {
      *err = "level curve line " + std::to_string(line_number) + ": exp must increase";
      return false;
    }
    exp_to_next_.push_back(exp);
  }

  if (exp_to_next_.empty()) {
    *err = "level curve has no levels: " + path;
    return false;
  }
  return true;
}

uint64_t LevelCurve::ExpToNext(
    uint16_t level
) const {
  if (level == 0 || level > exp_to_next_.size()) return 0;
  return exp_to_next_[level - 1];
}

}  // namespace mgkl
