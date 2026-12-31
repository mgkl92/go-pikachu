#include "wire/byte_reader.h"
#include "wire/byte_writer.h"
#include "wire/frame.h"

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

namespace {

using mkgl::pkqgo::base::UInt128;
using mkgl::pkqgo::wire::ByteReader;
using mkgl::pkqgo::wire::ByteWriter;
using mkgl::pkqgo::wire::DecodeFrame;
using mkgl::pkqgo::wire::EncodeFrame;
using mkgl::pkqgo::wire::Frame;
using mkgl::pkqgo::wire::FrameDirection;
using mkgl::pkqgo::wire::FrameLimits;

std::string LoadFixture() {
  std::ifstream input(PKQGO_WIRE_VECTORS_PATH, std::ios::binary);
  EXPECT_TRUE(input.is_open());
  return std::string(std::istreambuf_iterator<char>(input), {});
}

// Fixture schema: flat objects, one per line, all values plain strings with
// no JSON escape sequences.
std::string Field(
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
  const auto result =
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
    const auto result = std::from_chars(first, first + 2, value, 16);
    EXPECT_TRUE(result.ec == std::errc() && result.ptr == first + 2)
        << "invalid hex: " << hex;
    bytes.push_back(static_cast<std::byte>(value));
  }
  return bytes;
}

void CheckScalar(
    const std::string& kind,
    const std::string& value_hex,
    const std::vector<std::byte>& bytes
) {
  ByteWriter writer;
  if (kind == "u8") {
    const uint64_t value = ParseHex(value_hex);
    writer.WriteU8(static_cast<uint8_t>(value));
    ByteReader reader(bytes);
    EXPECT_EQ(reader.ReadU8(), value);
    EXPECT_TRUE(reader.ok());
    EXPECT_EQ(reader.remaining(), 0);
  } else if (kind == "u16") {
    const uint64_t value = ParseHex(value_hex);
    writer.WriteU16(static_cast<uint16_t>(value));
    ByteReader reader(bytes);
    EXPECT_EQ(reader.ReadU16(), value);
    EXPECT_TRUE(reader.ok());
    EXPECT_EQ(reader.remaining(), 0);
  } else if (kind == "u32") {
    const uint64_t value = ParseHex(value_hex);
    writer.WriteU32(static_cast<uint32_t>(value));
    ByteReader reader(bytes);
    EXPECT_EQ(reader.ReadU32(), value);
    EXPECT_TRUE(reader.ok());
    EXPECT_EQ(reader.remaining(), 0);
  } else if (kind == "u64") {
    const uint64_t value = ParseHex(value_hex);
    writer.WriteU64(value);
    ByteReader reader(bytes);
    EXPECT_EQ(reader.ReadU64(), value);
    EXPECT_TRUE(reader.ok());
    EXPECT_EQ(reader.remaining(), 0);
  } else if (kind == "u128") {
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
    FAIL() << "unknown scalar kind: " << kind;
  }
  EXPECT_EQ(writer.TakeBytes(), bytes);
}

void CheckFrame(
    std::string_view line,
    const std::vector<std::byte>& bytes
) {
  const std::string direction_name = Field(line, "direction");
  const bool is_client = direction_name == "c2s";
  EXPECT_TRUE(is_client || direction_name == "s2c");
  Frame frame;
  frame.command = static_cast<uint16_t>(ParseHex(Field(line, "command_hex")));
  frame.payload = HexBytes(Field(line, "payload_hex"));
  const FrameLimits limits{is_client ? FrameDirection::kClientToServer
                                     : FrameDirection::kServerToClient};
  const auto encoded = EncodeFrame(frame, limits);
  ASSERT_TRUE(encoded.ok());
  EXPECT_EQ(*encoded, bytes);
  const auto decoded = DecodeFrame(bytes, limits);
  ASSERT_TRUE(decoded.ok());
  EXPECT_EQ((*decoded).command, frame.command);
  EXPECT_EQ((*decoded).payload, frame.payload);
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
    const std::string name = Field(line, "name");
    const std::string kind = Field(line, "kind");
    SCOPED_TRACE(name);
    const std::vector<std::byte> bytes = HexBytes(Field(line, "hex"));
    if (kind == "string") {
      const std::string text = Field(line, "text");
      ByteWriter writer;
      ASSERT_TRUE(writer.WriteStringBigEndian(text).ok());
      EXPECT_EQ(writer.TakeBytes(), bytes);
      ByteReader reader(bytes);
      EXPECT_EQ(reader.ReadStringBigEndian(), text);
      EXPECT_TRUE(reader.ok());
      EXPECT_EQ(reader.remaining(), 0);
    } else if (kind == "frame") {
      CheckFrame(line, bytes);
    } else {
      CheckScalar(kind, Field(line, "value_hex"), bytes);
    }
  }
  EXPECT_GE(vector_count, 17u);
}

}  // namespace
