#ifndef PKQGO_SERVER_SRC_WIRE_BYTE_READER_H_
#define PKQGO_SERVER_SRC_WIRE_BYTE_READER_H_

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

#include "base/uint128.h"

namespace mkgl::pkqgo::wire {

struct CountLimits {
  size_t min_element_bytes = 1;
  size_t max_count = 0;
};

class ByteReader {
public:
  explicit ByteReader(
      std::span<const std::byte> data
  ) noexcept;
  ByteReader(
      const ByteReader&
  ) = default;
  ByteReader& operator=(
      const ByteReader&
  ) = default;
  ByteReader(
      ByteReader&&
  ) = default;
  ByteReader& operator=(
      ByteReader&&
  ) = default;

  bool ok() const noexcept;
  size_t position() const noexcept;
  size_t remaining() const noexcept;

  uint8_t ReadU8() noexcept;
  uint16_t ReadU16() noexcept;
  uint32_t ReadU32() noexcept;
  uint64_t ReadU64() noexcept;
  base::UInt128 ReadU128() noexcept;
  // Returned view aliases the input buffer and must not outlive it.
  std::string_view ReadStringBigEndian() noexcept;
  // Views the next byte without advancing; EOF sets the sticky error.
  uint8_t PeekU8() noexcept;
  // Reads a u16 BE count with minimum-element and hard-limit checks.
  size_t ReadCount(
      CountLimits limits
  ) noexcept;
  void Skip(
      size_t count
  ) noexcept;

private:
  bool CheckAvailableBytes(
      size_t count
  ) noexcept;
  bool ReadPrefixU16(
      size_t& start,
      uint16_t& value
  ) noexcept;
  uint64_t ReadBigEndian(
      size_t byte_count
  ) noexcept;

  // Non-owning view; the buffer must outlive this reader.
  std::span<const std::byte> data_;
  size_t position_ = 0;
  bool ok_ = true;
};

}  // namespace mkgl::pkqgo::wire

#endif  // PKQGO_SERVER_SRC_WIRE_BYTE_READER_H_
