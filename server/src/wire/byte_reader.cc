#include "wire/byte_reader.h"

#include <cstddef>
#include <cstdint>

namespace mkgl::pkqgo::wire {

ByteReader::ByteReader(
    std::span<const std::byte> data
) noexcept : data_(data) {}

bool ByteReader::ok() const noexcept {
  return ok_;
}

size_t ByteReader::position() const noexcept {
  return position_;
}

size_t ByteReader::remaining() const noexcept {
  return data_.size() - position_;
}

bool ByteReader::CheckAvailable(
    size_t count
) noexcept {
  if (!ok_) {
    return false;
  }
  if (count > data_.size() - position_) {
    ok_ = false;
    return false;
  }
  return true;
}

uint64_t ByteReader::ReadBigEndian(
    size_t byte_count
) noexcept {
  if (!CheckAvailable(byte_count)) {
    return 0;
  }
  uint64_t value = 0;
  for (size_t i = 0; i < byte_count; ++i) {
    const uint64_t byte = std::to_integer<uint8_t>(data_[position_ + i]);
    value = (value << 8) | byte;
  }
  position_ += byte_count;
  return value;
}

uint8_t ByteReader::ReadU8() noexcept {
  return static_cast<uint8_t>(ReadBigEndian(1));
}

uint16_t ByteReader::ReadU16() noexcept {
  return static_cast<uint16_t>(ReadBigEndian(2));
}

uint32_t ByteReader::ReadU32() noexcept {
  return static_cast<uint32_t>(ReadBigEndian(4));
}

uint64_t ByteReader::ReadU64() noexcept {
  return ReadBigEndian(8);
}

void ByteReader::Skip(
    size_t count
) noexcept {
  if (!CheckAvailable(count)) {
    return;
  }
  position_ += count;
}

}  // namespace mkgl::pkqgo::wire
