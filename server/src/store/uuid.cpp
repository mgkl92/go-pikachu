#include "store/uuid.h"

#include <SQLiteCpp/SQLiteCpp.h>
#include <sodium.h>

#include <algorithm>
#include <cstring>

namespace mgkl {

bool Uuid::IsZero() const {
  return std::all_of(bytes.begin(), bytes.end(), [](uint8_t byte) { return byte == 0; });
}

std::string Uuid::ToHex() const {
  std::array<char, 33> hex{};
  sodium_bin2hex(hex.data(), hex.size(), bytes.data(), bytes.size());
  return std::string(hex.data(), 32);
}

std::optional<Uuid> Uuid::FromHex(
    std::string_view text
) {
  if (text.size() != 32) return std::nullopt;

  Uuid uuid;
  size_t decoded_len = 0;
  const char* end = nullptr;
  if (sodium_hex2bin(
          uuid.bytes.data(),
          uuid.bytes.size(),
          text.data(),
          text.size(),
          nullptr,
          &decoded_len,
          &end
      ) != 0) {
    return std::nullopt;
  }
  if (decoded_len != uuid.bytes.size() || end != text.data() + text.size()) {
    return std::nullopt;
  }
  return uuid;
}

std::optional<Uuid> Uuid::Generate() {
  Uuid uuid;
  randombytes_buf(uuid.bytes.data(), uuid.bytes.size());
  return uuid;
}

void BindUuid(
    SQLite::Statement* statement,
    int index,
    const Uuid& uuid
) {
  statement->bind(index, uuid.bytes.data(), static_cast<int>(uuid.bytes.size()));
}

std::optional<Uuid> ColumnUuid(
    const SQLite::Column& column
) {
  if (column.getBytes() != 16) return std::nullopt;
  const void* blob = column.getBlob();
  if (blob == nullptr) return std::nullopt;
  Uuid uuid;
  std::memcpy(uuid.bytes.data(), blob, uuid.bytes.size());
  return uuid;
}

}  // namespace mgkl
