// Big-endian packet buffer compatible with the client's SerBuffer.
#ifndef PKQ_SER_BUFFER_HPP_
#define PKQ_SER_BUFFER_HPP_

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace pkq {

// Mirrors SerBuffer semantics reversed from libgame.so:
//   WriteBegin()  appends a 2-byte placeholder for the total length.
//   WriteEnd()    patches the first two bytes with the total buffer size (BE).
//   Write*()      append big-endian scalars; WriteBytes() prefixes a u16 length.
class SerBuffer {
 public:
  SerBuffer() = default;

  // --- write side ---
  void WriteBegin();
  void WriteEnd();
  void WriteU8(uint8_t value);
  void WriteU16(uint16_t value);
  void WriteU32(uint32_t value);
  void WriteU64(uint64_t value);
  // Length-prefixed (u16) blob writer: this is the wire's `string` encoding, not a
  // raw append. Use WriteU8/WriteU16/... to lay out a struct field by field.
  void WriteBytes(std::span<const uint8_t> bytes);
  void WriteString(std::string_view text);

  // --- read side (return false on underflow) ---
  bool ReadU8(uint8_t* out);
  bool ReadU16(uint16_t* out);
  bool ReadU32(uint32_t* out);
  bool ReadU64(uint64_t* out);
  bool ReadBytes(std::span<uint8_t> out);
  bool ReadString(std::string* out);
  bool Skip(size_t count);

  [[nodiscard]] std::span<const uint8_t> data() const { return {bytes_}; }
  [[nodiscard]] std::vector<uint8_t>& raw() { return bytes_; }
  [[nodiscard]] size_t size() const { return bytes_.size(); }
  [[nodiscard]] size_t readable() const { return bytes_.size() - read_pos_; }
  [[nodiscard]] bool eof() const { return read_pos_ >= bytes_.size(); }
  void ResetRead() { read_pos_ = 0; }
  void Reset();

 private:
  std::vector<uint8_t> bytes_;
  size_t read_pos_ = 0;
  size_t begin_pos_ = 0;  // offset of the length placeholder
};

}  // namespace pkq

#endif  // PKQ_SER_BUFFER_HPP_
