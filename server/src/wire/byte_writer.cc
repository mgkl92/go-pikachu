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

void ByteWriter::WriteBigEndian(
    uint64_t value,
    size_t byte_count
) {
  for (size_t i = byte_count; i > 0; --i) {
    const size_t shift = (i - 1) * 8;
    const uint8_t byte = static_cast<uint8_t>((value >> shift) & 0xff);
    buffer_.push_back(static_cast<std::byte>(byte));
  }
}

void ByteWriter::WriteU8(
    uint8_t value
) {
  WriteBigEndian(value, 1);
}

void ByteWriter::WriteU16(
    uint16_t value
) {
  WriteBigEndian(value, 2);
}

void ByteWriter::WriteU32(
    uint32_t value
) {
  WriteBigEndian(value, 4);
}

void ByteWriter::WriteU64(
    uint64_t value
) {
  WriteBigEndian(value, 8);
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
  return std::move(buffer_);
}

}  // namespace mkgl::pkqgo::wire
