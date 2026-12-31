#include "wire/byte_reader.h"

#include <cstddef>
#include <cstdint>
#include <string_view>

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

bool ByteReader::CheckAvailableBytes(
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

bool ByteReader::ReadPrefixU16(
    size_t& start,
    uint16_t& value
) noexcept {
  start = position_;
  const uint64_t raw = ReadBigEndian(2);
  if (!ok_) {
    return false;
  }
  value = static_cast<uint16_t>(raw);
  return true;
}

uint64_t ByteReader::ReadBigEndian(
    size_t byte_count
) noexcept {
  if (!CheckAvailableBytes(byte_count)) {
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

base::UInt128 ByteReader::ReadU128() noexcept {
  if (!CheckAvailableBytes(16)) {
    return {};
  }
  const uint64_t high = ReadBigEndian(8);
  const uint64_t low = ReadBigEndian(8);
  return {high, low};
}

std::string_view ByteReader::ReadStringBigEndian() noexcept {
  size_t start = 0;
  uint16_t length = 0;
  if (!ReadPrefixU16(start, length)) {
    return {};
  }
  if (!CheckAvailableBytes(length)) {
    position_ = start;
    return {};
  }
  const std::string_view value(
      reinterpret_cast<const char*>(data_.data() + position_), length
  );
  position_ += length;
  return value;
}

uint8_t ByteReader::PeekU8() noexcept {
  if (!CheckAvailableBytes(1)) {
    return 0;
  }
  return std::to_integer<uint8_t>(data_[position_]);
}

size_t ByteReader::ReadCount(
    CountLimits limits
) noexcept {
  if (limits.min_element_bytes == 0) {
    ok_ = false;
    return 0;
  }
  size_t start = 0;
  uint16_t raw_count = 0;
  if (!ReadPrefixU16(start, raw_count)) {
    return 0;
  }
  const size_t count = raw_count;
  const size_t remaining_bytes = data_.size() - position_;
  const bool exceeds_remaining =
      count > remaining_bytes / limits.min_element_bytes;
  if (count > limits.max_count || exceeds_remaining) {
    ok_ = false;
    position_ = start;
    return 0;
  }
  return count;
}

void ByteReader::Skip(
    size_t count
) noexcept {
  if (!CheckAvailableBytes(count)) {
    return;
  }
  position_ += count;
}

}  // namespace mkgl::pkqgo::wire
