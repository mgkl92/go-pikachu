#include "wire/byte_reader.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include <gtest/gtest.h>

namespace {

using mkgl::pkqgo::wire::ByteReader;

constexpr std::byte Byte(
    uint8_t value
) noexcept {
  return static_cast<std::byte>(value);
}

std::array<std::byte, 15> MakeSample() {
  return {
      Byte(0x12),
      Byte(0x34),
      Byte(0x56),
      Byte(0x78),
      Byte(0x9a),
      Byte(0xbc),
      Byte(0xde),
      Byte(0x01),
      Byte(0x23),
      Byte(0x45),
      Byte(0x67),
      Byte(0x89),
      Byte(0xab),
      Byte(0xcd),
      Byte(0xef),
  };
}

TEST(ByteReaderTest, ReadsBigEndianValues) {
  const auto bytes = MakeSample();
  ByteReader reader(bytes);

  EXPECT_TRUE(reader.ok());
  EXPECT_EQ(reader.position(), 0);
  EXPECT_EQ(reader.remaining(), 15);
  EXPECT_EQ(reader.ReadU8(), 0x12);
  EXPECT_EQ(reader.ReadU16(), 0x3456);
  EXPECT_EQ(reader.ReadU32(), 0x789abcde);
  EXPECT_EQ(reader.ReadU64(), 0x0123456789abcdefULL);
  EXPECT_TRUE(reader.ok());
  EXPECT_EQ(reader.position(), 15);
  EXPECT_EQ(reader.remaining(), 0);
}

TEST(ByteReaderTest, SkipMovesPositionAndRejectsOversize) {
  const std::array<std::byte, 4> bytes = {
      Byte(0x01),
      Byte(0x02),
      Byte(0x03),
      Byte(0x04),
  };
  ByteReader reader(bytes);

  reader.Skip(2);
  EXPECT_TRUE(reader.ok());
  EXPECT_EQ(reader.position(), 2);
  EXPECT_EQ(reader.remaining(), 2);

  reader.Skip(3);
  EXPECT_FALSE(reader.ok());
  EXPECT_EQ(reader.position(), 2);
  EXPECT_EQ(reader.remaining(), 2);
  EXPECT_EQ(reader.ReadU16(), 0);
  EXPECT_EQ(reader.position(), 2);
}

TEST(ByteReaderTest, EmptyReaderFailsReadsWithoutMoving) {
  const std::span<const std::byte> empty;
  ByteReader reader(empty);

  EXPECT_TRUE(reader.ok());
  EXPECT_EQ(reader.position(), 0);
  EXPECT_EQ(reader.remaining(), 0);
  EXPECT_EQ(reader.ReadU8(), 0);
  EXPECT_FALSE(reader.ok());
  EXPECT_EQ(reader.position(), 0);
}

class ByteReaderTruncationTest : public testing::TestWithParam<size_t> {};

TEST_P(ByteReaderTruncationTest, StickyErrorAndSafeReads) {
  const auto bytes = MakeSample();
  const size_t prefix = GetParam();
  ByteReader reader(std::span<const std::byte>(bytes).first(prefix));

  reader.ReadU8();
  reader.ReadU16();
  reader.ReadU32();
  reader.ReadU64();

  ASSERT_FALSE(reader.ok());
  EXPECT_LE(reader.position(), prefix);
  const size_t failure_position = reader.position();
  EXPECT_EQ(reader.ReadU8(), 0);
  EXPECT_EQ(reader.ReadU16(), 0);
  EXPECT_EQ(reader.ReadU32(), 0);
  EXPECT_EQ(reader.ReadU64(), 0);
  reader.Skip(1);
  EXPECT_EQ(reader.position(), failure_position);
  EXPECT_EQ(reader.remaining(), prefix - failure_position);
}

INSTANTIATE_TEST_SUITE_P(
    ByteReaderTruncation,
    ByteReaderTruncationTest,
    testing::Range<size_t>(0, 15)
);

}  // namespace
