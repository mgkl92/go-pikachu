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

bool ByteReader::Ensure(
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

template <typename UInt>
UInt ByteReader::ReadBigEndian() noexcept {
  if (!Ensure(sizeof(UInt))) {
    return 0;
  }
  UInt value = 0;
  for (size_t i = 0; i < sizeof(UInt); ++i) {
    const UInt byte = std::to_integer<UInt>(data_[position_ + i]);
    value = static_cast<UInt>((value << 8) | byte);
  }
  position_ += sizeof(UInt);
  return value;
}

uint8_t ByteReader::ReadU8() noexcept {
  return ReadBigEndian<uint8_t>();
}

uint16_t ByteReader::ReadU16() noexcept {
  return ReadBigEndian<uint16_t>();
}

uint32_t ByteReader::ReadU32() noexcept {
  return ReadBigEndian<uint32_t>();
}

uint64_t ByteReader::ReadU64() noexcept {
  return ReadBigEndian<uint64_t>();
}

void ByteReader::Skip(
    size_t count
) noexcept {
  if (!Ensure(count)) {
    return;
  }
  position_ += count;
}

}  // namespace mkgl::pkqgo::wire
