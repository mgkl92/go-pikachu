#ifndef PKQGO_SERVER_SRC_WIRE_BYTE_WRITER_H_
#define PKQGO_SERVER_SRC_WIRE_BYTE_WRITER_H_

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

#include "base/result.h"
#include "base/uint128.h"

namespace mkgl::pkqgo::wire {

class ByteWriter {
public:
  ByteWriter() = default;
  ByteWriter(
      const ByteWriter&
  ) = default;
  ByteWriter& operator=(
      const ByteWriter&
  ) = default;
  ByteWriter(
      ByteWriter&&
  ) = default;
  ByteWriter& operator=(
      ByteWriter&&
  ) = default;

  void Reserve(
      size_t capacity
  );
  void WriteU8(
      uint8_t value
  );
  void WriteU16(
      uint16_t value
  );
  void WriteU32(
      uint32_t value
  );
  void WriteU64(
      uint64_t value
  );
  void WriteU128(
      base::UInt128 value
  );
  base::Status WriteStringBigEndian(
      std::string_view value
  );
  std::vector<std::byte> TakeBytes() noexcept;

private:
  void WriteBigEndian(
      uint64_t value,
      size_t byte_count
  );

  std::vector<std::byte> buffer_;
};

}  // namespace mkgl::pkqgo::wire

#endif  // PKQGO_SERVER_SRC_WIRE_BYTE_WRITER_H_
