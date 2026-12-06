#ifndef MGKL_PKQGO_STORE_UUID_H_
#define MGKL_PKQGO_STORE_UUID_H_

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace SQLite {
class Column;
class Statement;
}  // namespace SQLite

namespace mgkl {

struct Uuid {
  std::array<uint8_t, 16> bytes{};

  [[nodiscard]] bool IsZero() const;
  [[nodiscard]] std::string ToHex() const;
  static std::optional<Uuid> FromHex(
      std::string_view text
  );
  static std::optional<Uuid> Generate();

  friend bool operator==(
      const Uuid& left,
      const Uuid& right
  ) {
    return left.bytes == right.bytes;
  }
  friend bool operator!=(
      const Uuid& left,
      const Uuid& right
  ) {
    return !(left == right);
  }
  friend bool operator<(
      const Uuid& left,
      const Uuid& right
  ) {
    return left.bytes < right.bytes;
  }
};

void BindUuid(
    SQLite::Statement* statement,
    int index,
    const Uuid& uuid
);
std::optional<Uuid> ColumnUuid(
    const SQLite::Column& column
);

}  // namespace mgkl

#endif  // MGKL_PKQGO_STORE_UUID_H_
