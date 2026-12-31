#ifndef PKQGO_SERVER_SRC_WIRE_BYTE_READER_H_
#define PKQGO_SERVER_SRC_WIRE_BYTE_READER_H_

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

#include "base/uint128.h"

namespace mkgl::pkqgo::wire {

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
  std::string_view ReadStrBe() noexcept;
  uint8_t PeekU8() noexcept;
  size_t ReadCount(
      size_t min_element_bytes,
      size_t max_count
  ) noexcept;
  void Skip(
      size_t count
  ) noexcept;

private:
  bool CheckAvailable(
      size_t count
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
