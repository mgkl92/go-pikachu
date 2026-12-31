#include "wire/byte_reader.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include <gtest/gtest.h>

namespace {

using mkgl::pkqgo::wire::ByteReader;

std::array<std::byte, 15> MakeSample() {
  return {
      std::byte{0x12},
      std::byte{0x34},
      std::byte{0x56},
      std::byte{0x78},
      std::byte{0x9a},
      std::byte{0xbc},
      std::byte{0xde},
      std::byte{0x01},
      std::byte{0x23},
      std::byte{0x45},
      std::byte{0x67},
      std::byte{0x89},
      std::byte{0xab},
      std::byte{0xcd},
      std::byte{0xef},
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
      std::byte{0x01},
      std::byte{0x02},
      std::byte{0x03},
      std::byte{0x04},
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
  EXPECT_FALSE(reader.ok());
  EXPECT_EQ(reader.position(), failure_position);
  EXPECT_EQ(reader.remaining(), prefix - failure_position);
}

INSTANTIATE_TEST_SUITE_P(
    ByteReaderTruncation,
    ByteReaderTruncationTest,
    testing::Range<size_t>(0, 15)
);

}  // namespace
