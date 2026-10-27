// Loader for the client's data tables (.xb obfuscated XML/TSV).
#ifndef PKQ_TABLES_HPP_
#define PKQ_TABLES_HPP_

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace pkq {

// .xb obfuscation reversed from TK_Aescypt::decrypt_stream:
//   out = nibble_swap(byte) ^ 0x1A
std::vector<uint8_t> DecodeXb(std::span<const uint8_t> encoded);

// TSV table: first line is the header, second line holds type names (INT/STRING).
struct TsvTable {
  std::vector<std::string> header;
  std::vector<std::vector<std::string>> rows;

  [[nodiscard]] int ColumnIndex(std::string_view name) const;
};

TsvTable ParseTsv(std::string_view text);

// Minimal reader for the attribute-style XML tables: `<row a="1" b="2"/>`.
struct XmlRow {
  std::vector<std::pair<std::string, std::string>> attributes;
  [[nodiscard]] const std::string* Get(std::string_view name) const;
};

std::vector<XmlRow> ParseXmlRows(std::string_view text, std::string_view row_tag);

}  // namespace pkq

#endif  // PKQ_TABLES_HPP_
