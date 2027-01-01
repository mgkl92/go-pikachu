#include <charconv>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include <gtest/gtest.h>

#include "base/result.h"
#include "wire/byte_reader.h"
#include "wire/byte_writer.h"
#include "wire/frame.h"

namespace {

using mkgl::pkqgo::base::ErrorCode;
using mkgl::pkqgo::base::Result;
using mkgl::pkqgo::base::UInt128;
using mkgl::pkqgo::wire::ByteReader;
using mkgl::pkqgo::wire::ByteWriter;
using mkgl::pkqgo::wire::DecodeFrame;
using mkgl::pkqgo::wire::EncodeFrame;
using mkgl::pkqgo::wire::Frame;
using mkgl::pkqgo::wire::FrameDirection;
using mkgl::pkqgo::wire::FrameLimits;

constexpr size_t kExpectedVectorCount = 18;

enum class VectorKind {
  kU8,
  kU16,
  kU32,
  kU64,
  kU128,
  kString,
  kFrame,
  kFrameInvalid,
  kUnknown,
};

const std::string_view kKindNames[] = {
    "u8",
    "u16",
    "u32",
    "u64",
    "u128",
    "string",
    "frame",
    "frame_invalid",
};

VectorKind ParseKind(
    std::string_view kind
) {
  for (size_t i = 0; i < std::size(kKindNames); ++i) {
    if (kKindNames[i] == kind) {
      return static_cast<VectorKind>(i);
    }
  }
  return VectorKind::kUnknown;
}

std::string LoadFixture() {
  std::ifstream input(PKQGO_WIRE_VECTORS_PATH, std::ios::binary);
  EXPECT_TRUE(input.is_open());
  return std::string(std::istreambuf_iterator<char>(input), {});
}

// The generated fixture keeps flat objects one per line with plain string
// values; this constrained layout avoids a JSON dependency in the test.
std::string ParseStringField(
    std::string_view line,
    std::string_view key
) {
  const std::string prefix = "\"" + std::string(key) + "\": \"";
  const size_t start = line.find(prefix);
  EXPECT_NE(start, std::string_view::npos) << key << " in " << line;
  if (start == std::string_view::npos) {
    return {};
  }
  const size_t value_start = start + prefix.size();
  const size_t value_end = line.find('"', value_start);
  EXPECT_NE(value_end, std::string_view::npos) << key << " in " << line;
  if (value_end == std::string_view::npos) {
    return {};
  }
  return std::string(line.substr(value_start, value_end - value_start));
}

uint64_t ParseHex(
    std::string_view hex
) {
  uint64_t value = 0;
  const std::from_chars_result result =
      std::from_chars(hex.data(), hex.data() + hex.size(), value, 16);
  EXPECT_TRUE(result.ec == std::errc() && result.ptr == hex.data() + hex.size())
      << "invalid hex: " << hex;
  return value;
}

std::vector<std::byte> HexBytes(
    std::string_view hex
) {
  EXPECT_EQ(hex.size() % 2, 0u);
  std::vector<std::byte> bytes;
  bytes.reserve(hex.size() / 2);
  for (size_t i = 0; i + 1 < hex.size(); i += 2) {
    unsigned int value = 0;
    const char* first = hex.data() + i;
    const std::from_chars_result result =
        std::from_chars(first, first + 2, value, 16);
    EXPECT_TRUE(result.ec == std::errc() && result.ptr == first + 2)
        << "invalid hex: " << hex;
    bytes.push_back(static_cast<std::byte>(value));
  }
  return bytes;
}

using ScalarWriter = void (*)(ByteWriter&, uint64_t);
using ScalarReader = uint64_t (*)(ByteReader&);

struct ScalarCodec {
  VectorKind kind;
  ScalarWriter write;
  ScalarReader read;
};

const ScalarCodec kScalarCodecs[] = {
    {VectorKind::kU8,
     [](ByteWriter& writer, uint64_t value) {
       writer.WriteU8(static_cast<uint8_t>(value));
     },
     [](ByteReader& reader) -> uint64_t { return reader.ReadU8(); }},
    {VectorKind::kU16,
     [](ByteWriter& writer, uint64_t value) {
       writer.WriteU16(static_cast<uint16_t>(value));
     },
     [](ByteReader& reader) -> uint64_t { return reader.ReadU16(); }},
    {VectorKind::kU32,
     [](ByteWriter& writer, uint64_t value) {
       writer.WriteU32(static_cast<uint32_t>(value));
     },
     [](ByteReader& reader) -> uint64_t { return reader.ReadU32(); }},
    {VectorKind::kU64,
     [](ByteWriter& writer, uint64_t value) { writer.WriteU64(value); },
     [](ByteReader& reader) -> uint64_t { return reader.ReadU64(); }},
};

const ScalarCodec* FindScalarCodec(
    VectorKind kind
) {
  for (const ScalarCodec& codec : kScalarCodecs) {
    if (codec.kind == kind) {
      return &codec;
    }
  }
  return nullptr;
}

void CheckScalar(
    VectorKind kind,
    const std::string& value_hex,
    const std::vector<std::byte>& bytes
) {
  ByteWriter writer;
  if (kind == VectorKind::kU128) {
    EXPECT_EQ(value_hex.size(), 32u);
    const UInt128 value{
        ParseHex(value_hex.substr(0, 16)),
        ParseHex(value_hex.substr(16, 16)),
    };
    writer.WriteU128(value);
    ByteReader reader(bytes);
    const UInt128 decoded = reader.ReadU128();
    EXPECT_EQ(decoded.high, value.high);
    EXPECT_EQ(decoded.low, value.low);
    EXPECT_TRUE(reader.ok());
    EXPECT_EQ(reader.remaining(), 0);
  } else {
    const ScalarCodec* codec = FindScalarCodec(kind);
    ASSERT_NE(codec, nullptr) << "unknown scalar kind";
    const uint64_t value = ParseHex(value_hex);
    codec->write(writer, value);
    ByteReader reader(bytes);
    EXPECT_EQ(codec->read(reader), value);
    EXPECT_TRUE(reader.ok());
    EXPECT_EQ(reader.remaining(), 0);
  }
  EXPECT_EQ(writer.TakeBytes(), bytes);
}

void CheckString(
    std::string_view line,
    const std::vector<std::byte>& bytes
) {
  const std::string text = ParseStringField(line, "text");
  ByteWriter writer;
  ASSERT_TRUE(writer.WriteStringBigEndian(text).ok());
  EXPECT_EQ(writer.TakeBytes(), bytes);
  ByteReader reader(bytes);
  EXPECT_EQ(reader.ReadStringBigEndian(), text);
  EXPECT_TRUE(reader.ok());
  EXPECT_EQ(reader.remaining(), 0);
}

FrameLimits ParseFrameLimits(
    std::string_view line
) {
  const std::string direction_name = ParseStringField(line, "direction");
  const bool is_client = direction_name == "c2s";
  EXPECT_TRUE(is_client || direction_name == "s2c");
  return FrameLimits{is_client ? FrameDirection::kClientToServer
                               : FrameDirection::kServerToClient};
}

void CheckFrame(
    std::string_view line,
    const std::vector<std::byte>& bytes
) {
  Frame frame;
  frame.command =
      static_cast<uint16_t>(ParseHex(ParseStringField(line, "command_hex")));
  frame.payload = HexBytes(ParseStringField(line, "payload_hex"));
  const FrameLimits limits = ParseFrameLimits(line);
  const Result<std::vector<std::byte>> encoded = EncodeFrame(frame, limits);
  ASSERT_TRUE(encoded.ok());
  EXPECT_EQ(*encoded, bytes);
  const Result<Frame> decoded = DecodeFrame(bytes, limits);
  ASSERT_TRUE(decoded.ok());
  EXPECT_EQ((*decoded).command, frame.command);
  EXPECT_EQ((*decoded).payload, frame.payload);
}

void CheckInvalidFrame(
    std::string_view line,
    const std::vector<std::byte>& bytes
) {
  const Result<Frame> decoded = DecodeFrame(bytes, ParseFrameLimits(line));
  ASSERT_FALSE(decoded.ok());
  EXPECT_EQ(decoded.error().code(), ErrorCode::kInvalidArgument);
}

void CheckVector(
    std::string_view line,
    VectorKind kind,
    std::string_view kind_name,
    const std::vector<std::byte>& bytes
) {
  switch (kind) {
    case VectorKind::kU8:
    case VectorKind::kU16:
    case VectorKind::kU32:
    case VectorKind::kU64:
    case VectorKind::kU128:
      CheckScalar(kind, ParseStringField(line, "value_hex"), bytes);
      break;
    case VectorKind::kString:
      CheckString(line, bytes);
      break;
    case VectorKind::kFrame:
      CheckFrame(line, bytes);
      break;
    case VectorKind::kFrameInvalid:
      CheckInvalidFrame(line, bytes);
      break;
    case VectorKind::kUnknown:
      FAIL() << "unknown vector kind: " << kind_name;
      break;
  }
}

TEST(WireVectorsTest, MatchesGoldenFixture) {
  const std::string content = LoadFixture();
  EXPECT_NE(
      content.find("\"schema\": \"pkqgo-wire-vectors-v1\""), std::string::npos
  );
  std::istringstream lines(content);
  std::string line;
  size_t vector_count = 0;
  while (std::getline(lines, line)) {
    if (line.find("\"kind\":") == std::string::npos) {
      continue;
    }
    ++vector_count;
    const std::string name = ParseStringField(line, "name");
    const std::string kind_name = ParseStringField(line, "kind");
    SCOPED_TRACE(name);
    const std::vector<std::byte> bytes =
        HexBytes(ParseStringField(line, "hex"));
    CheckVector(line, ParseKind(kind_name), kind_name, bytes);
  }
  EXPECT_EQ(vector_count, kExpectedVectorCount);
}

}  // namespace
