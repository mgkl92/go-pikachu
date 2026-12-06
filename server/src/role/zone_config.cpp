#include "role/zone_config.h"

#include <cctype>
#include <charconv>
#include <fstream>
#include <sstream>
#include <utility>

namespace mgkl {
namespace {

std::string Trim(
    std::string_view text
) {
  size_t begin = 0;
  size_t end = text.size();
  while (begin < end && std::isspace(static_cast<unsigned char>(text[begin])) != 0) ++begin;
  while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1])) != 0) --end;
  return std::string(text.substr(begin, end - begin));
}

bool ParseActive(
    std::string_view text,
    bool* active
) {
  if (text == "1" || text == "true" || text == "active") {
    *active = true;
    return true;
  }
  if (text == "0" || text == "false" || text == "inactive") {
    *active = false;
    return true;
  }
  return false;
}

}  // namespace

bool ZoneConfig::Load(
    const std::string& path,
    std::string* err
) {
  std::ifstream file(path);
  if (!file) {
    *err = "cannot open zone config: " + path;
    return false;
  }

  zones_.clear();
  std::string line;
  int line_number = 0;
  while (std::getline(file, line)) {
    ++line_number;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    const std::string trimmed = Trim(line);
    if (trimmed.empty() || trimmed[0] == '#') continue;

    std::vector<std::string> fields;
    std::stringstream stream(trimmed);
    std::string field;
    while (std::getline(stream, field, '|')) fields.push_back(Trim(field));
    if (fields.size() != 4) {
      *err = "zone config line " + std::to_string(line_number) + ": expected id|key|name|active";
      return false;
    }

    Zone zone;
    const auto parsed =
        std::from_chars(fields[0].data(), fields[0].data() + fields[0].size(), zone.id);
    if (parsed.ec != std::errc{} || parsed.ptr != fields[0].data() + fields[0].size() ||
        zone.id == 0) {
      *err = "zone config line " + std::to_string(line_number) + ": invalid id";
      return false;
    }
    if (!ParseActive(fields[3], &zone.active)) {
      *err = "zone config line " + std::to_string(line_number) + ": invalid active flag";
      return false;
    }
    zone.key = fields[1];
    zone.name = fields[2];
    if (zone.key.empty() || zone.name.empty()) {
      *err = "zone config line " + std::to_string(line_number) + ": empty key or name";
      return false;
    }
    for (const Zone& existing : zones_) {
      if (existing.id == zone.id) {
        *err = "zone config line " + std::to_string(line_number) + ": duplicate id";
        return false;
      }
    }
    zones_.push_back(std::move(zone));
  }

  if (zones_.empty()) {
    *err = "zone config has no zones: " + path;
    return false;
  }
  return true;
}

const Zone* ZoneConfig::Find(
    uint32_t id
) const {
  for (const Zone& zone : zones_) {
    if (zone.id == id) return &zone;
  }
  return nullptr;
}

}  // namespace mgkl
