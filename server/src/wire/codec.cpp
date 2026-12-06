#include "wire/codec.h"

#include <algorithm>

namespace mgkl {
namespace {

void PushBigEndian(
    std::vector<uint8_t>* out,
    uint64_t value,
    size_t width
) {
  for (size_t i = 0; i < width; ++i) {
    out->push_back(static_cast<uint8_t>(value >> (8 * (width - 1 - i))));
  }
}

}  // namespace

void Writer::U8(
    uint8_t value
) {
  bytes_.push_back(value);
}

void Writer::U16(
    uint16_t value
) {
  PushBigEndian(&bytes_, value, 2);
}

void Writer::U32(
    uint32_t value
) {
  PushBigEndian(&bytes_, value, 4);
}

void Writer::U64(
    uint64_t value
) {
  PushBigEndian(&bytes_, value, 8);
}

void Writer::Raw(
    std::span<const uint8_t> bytes
) {
  bytes_.insert(bytes_.end(), bytes.begin(), bytes.end());
}

// [u16 length][bytes]. The length is a byte count, not a character count: the
// frame format has no encoding field, and every string on this wire is UTF-8.
void Writer::Str(
    std::string_view value
) {
  U16(static_cast<uint16_t>(value.size()));
  bytes_.insert(bytes_.end(), value.begin(), value.end());
}

bool Reader::Take(
    size_t count,
    std::span<const uint8_t>* out
) {
  if (remaining() < count) return false;
  *out = data_.subspan(pos_, count);
  pos_ += count;
  return true;
}

bool Reader::U8(
    uint8_t* value
) {
  std::span<const uint8_t> bytes;
  if (!Take(1, &bytes)) return false;
  *value = bytes[0];
  return true;
}

bool Reader::U16(
    uint16_t* value
) {
  std::span<const uint8_t> bytes;
  if (!Take(2, &bytes)) return false;
  *value = static_cast<uint16_t>((bytes[0] << 8) | bytes[1]);
  return true;
}

bool Reader::U32(
    uint32_t* value
) {
  std::span<const uint8_t> bytes;
  if (!Take(4, &bytes)) return false;
  *value = (static_cast<uint32_t>(bytes[0]) << 24) | (static_cast<uint32_t>(bytes[1]) << 16) |
           (static_cast<uint32_t>(bytes[2]) << 8) | static_cast<uint32_t>(bytes[3]);
  return true;
}

bool Reader::U64(
    uint64_t* value
) {
  std::span<const uint8_t> bytes;
  if (!Take(8, &bytes)) return false;
  uint64_t result = 0;
  for (uint8_t byte : bytes) result = (result << 8) | byte;
  *value = result;
  return true;
}

bool Reader::Bytes(
    std::span<uint8_t> out
) {
  std::span<const uint8_t> bytes;
  if (!Take(out.size(), &bytes)) return false;
  std::copy(bytes.begin(), bytes.end(), out.begin());
  return true;
}

bool Reader::Str(
    std::string* value
) {
  uint16_t length = 0;
  if (!U16(&length)) return false;
  std::span<const uint8_t> bytes;
  if (!Take(length, &bytes)) return false;
  value->assign(reinterpret_cast<const char*>(bytes.data()), bytes.size());
  return true;
}

}  // namespace mgkl
