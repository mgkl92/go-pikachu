// Big-endian reader/writer for the wire payloads.
//
// Every integer is big-endian and every variable-length field is
// [u16 length][UTF-8 bytes] with no terminator.
#ifndef MGKL_PKQGO_WIRE_CODEC_H_
#define MGKL_PKQGO_WIRE_CODEC_H_

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace mgkl {

class Writer {
 public:
  void U8(
      uint8_t value
  );
  void U16(
      uint16_t value
  );
  void U32(
      uint32_t value
  );
  void U64(
      uint64_t value
  );
  void Str(
      std::string_view value
  );
  void Raw(
      std::span<const uint8_t> bytes
  );

  [[nodiscard]] const std::vector<uint8_t>& bytes() const {
    return bytes_;
  }
  [[nodiscard]] size_t size() const {
    return bytes_.size();
  }

 private:
  std::vector<uint8_t> bytes_;
};

// Every read is bounds checked: a short or hostile payload must not be able to
// read past the buffer, and the caller decides what a failed read means.
class Reader {
 public:
  explicit Reader(
      std::span<const uint8_t> data
  ) : data_(data) {}

  bool U8(
      uint8_t* value
  );
  bool U16(
      uint16_t* value
  );
  bool U32(
      uint32_t* value
  );
  bool U64(
      uint64_t* value
  );
  bool Str(
      std::string* value
  );
  bool Bytes(
      std::span<uint8_t> out
  );

  [[nodiscard]] size_t remaining() const {
    return data_.size() - pos_;
  }
  [[nodiscard]] size_t consumed() const {
    return pos_;
  }

 private:
  bool Take(
      size_t count,
      std::span<const uint8_t>* out
  );

  std::span<const uint8_t> data_;
  size_t pos_ = 0;
};

}  // namespace mgkl

#endif  // MGKL_PKQGO_WIRE_CODEC_H_
