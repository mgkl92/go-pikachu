#include "pkq/ser_buffer.hpp"

#include <algorithm>

namespace pkq {
namespace {

void AppendU16(std::vector<uint8_t>* out, uint16_t value) {
  out->push_back(static_cast<uint8_t>(value >> 8));
  out->push_back(static_cast<uint8_t>(value & 0xFF));
}

void AppendU32(std::vector<uint8_t>* out, uint32_t value) {
  for (int shift = 24; shift >= 0; shift -= 8) {
    out->push_back(static_cast<uint8_t>((value >> shift) & 0xFF));
  }
}

uint16_t DecodeU16(std::span<const uint8_t> bytes, size_t pos) {
  return static_cast<uint16_t>((static_cast<uint16_t>(bytes[pos]) << 8) | bytes[pos + 1]);
}

}  // namespace

void SerBuffer::WriteBegin() {
  begin_pos_ = bytes_.size();
  AppendU16(&bytes_, 1);  // placeholder, mirrors the client's initial value
}

void SerBuffer::WriteEnd() {
  const auto total = static_cast<uint16_t>(bytes_.size());
  if (bytes_.size() < 2 || begin_pos_ + 1 >= bytes_.size()) {
    return;
  }
  bytes_[begin_pos_] = static_cast<uint8_t>(total >> 8);
  bytes_[begin_pos_ + 1] = static_cast<uint8_t>(total & 0xFF);
}

void SerBuffer::WriteU8(uint8_t value) { bytes_.push_back(value); }

void SerBuffer::WriteU16(uint16_t value) { AppendU16(&bytes_, value); }

void SerBuffer::WriteU32(uint32_t value) { AppendU32(&bytes_, value); }

void SerBuffer::WriteU64(uint64_t value) {
  for (int shift = 56; shift >= 0; shift -= 8) {
    bytes_.push_back(static_cast<uint8_t>((value >> shift) & 0xFF));
  }
}

void SerBuffer::WriteBytes(std::span<const uint8_t> bytes) {
  AppendU16(&bytes_, static_cast<uint16_t>(bytes.size()));
  bytes_.insert(bytes_.end(), bytes.begin(), bytes.end());
}

void SerBuffer::WriteString(std::string_view text) {
  WriteBytes(std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(text.data()), text.size()));
}

bool SerBuffer::ReadU8(uint8_t* out) {
  if (readable() < 1) return false;
  *out = bytes_[read_pos_++];
  return true;
}

bool SerBuffer::ReadU16(uint16_t* out) {
  if (readable() < 2) return false;
  *out = DecodeU16(bytes_, read_pos_);
  read_pos_ += 2;
  return true;
}

bool SerBuffer::ReadU32(uint32_t* out) {
  if (readable() < 4) return false;
  uint32_t value = 0;
  for (int i = 0; i < 4; ++i) value = (value << 8) | bytes_[read_pos_ + static_cast<size_t>(i)];
  read_pos_ += 4;
  *out = value;
  return true;
}

bool SerBuffer::ReadU64(uint64_t* out) {
  if (readable() < 8) return false;
  uint64_t value = 0;
  for (int i = 0; i < 8; ++i) value = (value << 8) | bytes_[read_pos_ + static_cast<size_t>(i)];
  read_pos_ += 8;
  *out = value;
  return true;
}

bool SerBuffer::ReadBytes(std::span<uint8_t> out) {
  if (readable() < out.size()) return false;
  std::copy_n(bytes_.begin() + static_cast<std::ptrdiff_t>(read_pos_), out.size(), out.begin());
  read_pos_ += out.size();
  return true;
}

bool SerBuffer::ReadString(std::string* out) {
  uint16_t length = 0;
  if (!ReadU16(&length)) return false;
  if (readable() < length) return false;
  out->assign(bytes_.begin() + static_cast<std::ptrdiff_t>(read_pos_),
              bytes_.begin() + static_cast<std::ptrdiff_t>(read_pos_ + length));
  read_pos_ += length;
  return true;
}

bool SerBuffer::Skip(size_t count) {
  if (readable() < count) return false;
  read_pos_ += count;
  return true;
}

void SerBuffer::Reset() {
  bytes_.clear();
  read_pos_ = 0;
  begin_pos_ = 0;
}

}  // namespace pkq
