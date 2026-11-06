#include "pkq/tables.hpp"

#include <cctype>

namespace pkq {
namespace {

std::string_view Trim(std::string_view text) {
  while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front())) != 0) {
    text.remove_prefix(1);
  }
  while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())) != 0) {
    text.remove_suffix(1);
  }
  return text;
}

std::vector<std::string> SplitTab(std::string_view line) {
  std::vector<std::string> cells;
  size_t start = 0;
  while (true) {
    const size_t pos = line.find('\t', start);
    const std::string_view cell =
        pos == std::string_view::npos ? line.substr(start) : line.substr(start, pos - start);
    cells.emplace_back(Trim(cell));
    if (pos == std::string_view::npos) break;
    start = pos + 1;
  }
  return cells;
}

}  // namespace

std::vector<uint8_t> DecodeXb(std::span<const uint8_t> encoded) {
  std::vector<uint8_t> out(encoded.size());
  for (size_t i = 0; i < encoded.size(); ++i) {
    const uint8_t value = encoded[i];
    out[i] = static_cast<uint8_t>((((value << 4) | (value >> 4)) & 0xFF) ^ 0x1A);
  }
  return out;
}

int TsvTable::ColumnIndex(std::string_view name) const {
  for (size_t i = 0; i < header.size(); ++i) {
    if (header[i] == name) return static_cast<int>(i);
  }
  return -1;
}

TsvTable ParseTsv(std::string_view text) {
  TsvTable table;
  bool have_header = false;
  size_t start = 0;
  while (start < text.size()) {
    size_t end = text.find_first_of("\r\n", start);
    if (end == std::string_view::npos) end = text.size();
    const std::string_view line = text.substr(start, end - start);
    for (size_t i = end; i < text.size() && (text[i] == '\r' || text[i] == '\n'); ++i) start = i + 1;
    if (end >= text.size()) start = text.size();

    if (Trim(line).empty()) continue;
    if (!have_header) {
      table.header = SplitTab(line);
      have_header = true;
      continue;
    }
    // The second non-empty line describes column types (INT/STRING); skip it once.
    if (table.rows.empty() && line.find("INT") != std::string_view::npos &&
        line.find('\t') != std::string_view::npos &&
        line.find_first_not_of("INTSTRING\t ") == std::string_view::npos) {
      continue;
    }
    table.rows.push_back(SplitTab(line));
  }
  return table;
}

const std::string* XmlRow::Get(std::string_view name) const {
  for (const auto& [key, value] : attributes) {
    if (key == name) return &value;
  }
  return nullptr;
}

std::vector<XmlRow> ParseXmlRows(std::string_view text, std::string_view row_tag) {
  std::vector<XmlRow> rows;
  const std::string open = "<" + std::string(row_tag);
  size_t pos = 0;
  while ((pos = text.find(open, pos)) != std::string_view::npos) {
    // The container element shares the row tag as a prefix (`<Dungeons>` vs
    // `<Dungeon ...>`): without a delimiter check it parses as an empty row and
    // becomes rows.front().
    const size_t after = pos + open.size();
    if (after < text.size() && text[after] != ' ' && text[after] != '\t' &&
        text[after] != '\r' && text[after] != '\n' && text[after] != '>' &&
        text[after] != '/') {
      pos = after;
      continue;
    }
    const size_t tag_end = text.find('>', pos);
    if (tag_end == std::string_view::npos) break;
    const std::string_view tag = text.substr(pos, tag_end - pos);
    XmlRow row;
    size_t cursor = 0;
    while (true) {
      const size_t eq = tag.find('=', cursor);
      if (eq == std::string_view::npos) break;
      // Some tables write `ID = "30001"` and some `id="1001"`: skip the space
      // before the '=' or the name scan starts on it and comes back empty.
      size_t name_end = eq;
      while (name_end > 0 && std::isspace(static_cast<unsigned char>(tag[name_end - 1])) != 0) {
        --name_end;
      }
      size_t name_start = name_end;
      while (name_start > 0 && (std::isalnum(static_cast<unsigned char>(tag[name_start - 1])) != 0 ||
                                tag[name_start - 1] == '_')) {
        --name_start;
      }
      const size_t quote = tag.find('"', eq);
      if (quote == std::string_view::npos) break;
      const size_t quote_end = tag.find('"', quote + 1);
      if (quote_end == std::string_view::npos) break;
      row.attributes.emplace_back(
          std::string(Trim(tag.substr(name_start, name_end - name_start))),
          std::string(tag.substr(quote + 1, quote_end - quote - 1)));
      cursor = quote_end + 1;
    }
    rows.push_back(std::move(row));
    pos = tag_end;
  }
  return rows;
}

}  // namespace pkq
