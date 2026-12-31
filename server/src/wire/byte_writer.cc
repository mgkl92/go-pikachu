#include "wire/byte_writer.h"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <string_view>
#include <utility>
#include <vector>

namespace mkgl::pkqgo::wire {

namespace {

constexpr size_t kMaxStringBytes = std::numeric_limits<uint16_t>::max();

}  // namespace

void ByteWriter::Reserve(
    size_t capacity
) {
  buffer_.reserve(capacity);
}

void ByteWriter::WriteU8(
    uint8_t value
) {
  WriteBigEndian(value);
}

void ByteWriter::WriteU16(
    uint16_t value
) {
  WriteBigEndian(value);
}

void ByteWriter::WriteU32(
    uint32_t value
) {
  WriteBigEndian(value);
}

void ByteWriter::WriteU64(
    uint64_t value
) {
  WriteBigEndian(value);
}

void ByteWriter::WriteU128(
    base::UInt128 value
) {
  WriteU64(value.high);
  WriteU64(value.low);
}

base::Status ByteWriter::WriteStringBigEndian(
    std::string_view value
) {
  if (value.size() > kMaxStringBytes) {
    return base::Status(
        base::ErrorCode::kInvalidArgument, "string length exceeds 65535 bytes"
    );
  }
  WriteU16(static_cast<uint16_t>(value.size()));
  for (const char character : value) {
    buffer_.push_back(static_cast<std::byte>(static_cast<uint8_t>(character)));
  }
  return base::Status();
}

std::vector<std::byte> ByteWriter::TakeBytes() noexcept {
  std::vector<std::byte> bytes = std::move(buffer_);
  buffer_.clear();
  return bytes;
}

}  // namespace mkgl::pkqgo::wire
