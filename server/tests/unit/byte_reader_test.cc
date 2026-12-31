#include "wire/byte_reader.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

#include <gtest/gtest.h>

namespace {

using mkgl::pkqgo::base::UInt128;
using mkgl::pkqgo::wire::ByteReader;
using mkgl::pkqgo::wire::CountLimits;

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

TEST(ByteReaderTest, ReadsU128HighAndLowWithoutLoss) {
  const std::array<std::byte, 16> bytes = {
      std::byte{0x01},
      std::byte{0x02},
      std::byte{0x03},
      std::byte{0x04},
      std::byte{0x05},
      std::byte{0x06},
      std::byte{0x07},
      std::byte{0x08},
      std::byte{0x09},
      std::byte{0x0a},
      std::byte{0x0b},
      std::byte{0x0c},
      std::byte{0x0d},
      std::byte{0x0e},
      std::byte{0x0f},
      std::byte{0x10},
  };
  ByteReader reader(bytes);

  const UInt128 value = reader.ReadU128();
  EXPECT_EQ(value.high, 0x0102030405060708ULL);
  EXPECT_EQ(value.low, 0x090a0b0c0d0e0f10ULL);
  EXPECT_TRUE(reader.ok());
  EXPECT_EQ(reader.position(), 16);
}

TEST(ByteReaderTest, ReadU128TruncationFailsWithoutMoving) {
  const auto bytes = MakeSample();
  ByteReader reader(bytes);

  const UInt128 value = reader.ReadU128();
  EXPECT_EQ(value.high, 0);
  EXPECT_EQ(value.low, 0);
  EXPECT_FALSE(reader.ok());
  EXPECT_EQ(reader.position(), 0);
  EXPECT_EQ(reader.remaining(), 15);
}

TEST(ByteReaderTest, ReadStringBigEndianReturnsZeroCopyView) {
  const std::array<std::byte, 12> bytes = {
      std::byte{0x00},
      std::byte{0x05},
      std::byte{0x68},
      std::byte{0x65},
      std::byte{0x6c},
      std::byte{0x6c},
      std::byte{0x6f},
      std::byte{0x00},
      std::byte{0x03},
      std::byte{0x61},
      std::byte{0x62},
      std::byte{0x63},
  };
  ByteReader reader(bytes);

  const std::string_view first = reader.ReadStringBigEndian();
  EXPECT_EQ(first, "hello");
  EXPECT_EQ(first.data(), reinterpret_cast<const char*>(bytes.data() + 2));
  EXPECT_EQ(reader.position(), 7);

  const std::string_view second = reader.ReadStringBigEndian();
  EXPECT_EQ(second, "abc");
  EXPECT_EQ(reader.position(), 12);
  EXPECT_TRUE(reader.ok());
  EXPECT_EQ(reader.remaining(), 0);
}

TEST(ByteReaderTest, ReadStringBigEndianHandlesEmptyString) {
  const std::array<std::byte, 2> bytes = {
      std::byte{0x00},
      std::byte{0x00},
  };
  ByteReader reader(bytes);

  const std::string_view value = reader.ReadStringBigEndian();
  EXPECT_TRUE(value.empty());
  EXPECT_TRUE(reader.ok());
  EXPECT_EQ(reader.position(), 2);
}

TEST(ByteReaderTest, ReadStringBigEndianTruncationSetsStickyError) {
  const std::array<std::byte, 5> bytes = {
      std::byte{0x00},
      std::byte{0x05},
      std::byte{0x61},
      std::byte{0x62},
      std::byte{0x63},
  };
  ByteReader reader(bytes);

  EXPECT_TRUE(reader.ReadStringBigEndian().empty());
  EXPECT_FALSE(reader.ok());
  EXPECT_EQ(reader.position(), 0);
  EXPECT_EQ(reader.remaining(), 5);
}

TEST(ByteReaderTest, PeekU8DoesNotMovePosition) {
  const std::array<std::byte, 2> bytes = {
      std::byte{0x2a},
      std::byte{0x2b},
  };
  ByteReader reader(bytes);

  EXPECT_EQ(reader.PeekU8(), 0x2a);
  EXPECT_EQ(reader.PeekU8(), 0x2a);
  EXPECT_EQ(reader.position(), 0);
  EXPECT_EQ(reader.remaining(), 2);
  EXPECT_TRUE(reader.ok());

  EXPECT_EQ(reader.ReadU8(), 0x2a);
  EXPECT_EQ(reader.PeekU8(), 0x2b);
  EXPECT_EQ(reader.position(), 1);
  EXPECT_EQ(reader.ReadU8(), 0x2b);

  EXPECT_EQ(reader.PeekU8(), 0);
  EXPECT_FALSE(reader.ok());
  EXPECT_EQ(reader.position(), 2);
}

TEST(ByteReaderTest, ReadCountAcceptsValidCount) {
  const std::array<std::byte, 6> bytes = {
      std::byte{0x00},
      std::byte{0x02},
      std::byte{0x11},
      std::byte{0x22},
      std::byte{0x33},
      std::byte{0x44},
  };
  ByteReader reader(bytes);

  EXPECT_EQ(
      reader.ReadCount(CountLimits{.min_element_bytes = 2, .max_count = 10}), 2
  );
  EXPECT_TRUE(reader.ok());
  EXPECT_EQ(reader.position(), 2);
  EXPECT_EQ(reader.remaining(), 4);
}

TEST(ByteReaderTest, ReadCountRejectsMalformedLargeCount) {
  const std::array<std::byte, 6> bytes = {
      std::byte{0xff},
      std::byte{0xff},
      std::byte{0x11},
      std::byte{0x22},
      std::byte{0x33},
      std::byte{0x44},
  };
  ByteReader reader(bytes);

  EXPECT_EQ(
      reader.ReadCount(
          CountLimits{.min_element_bytes = 1, .max_count = 100000}
      ),
      0
  );
  EXPECT_FALSE(reader.ok());
  EXPECT_EQ(reader.position(), 0);
  EXPECT_EQ(reader.remaining(), 6);
  EXPECT_EQ(reader.ReadU8(), 0);
  EXPECT_EQ(reader.position(), 0);
}

TEST(ByteReaderTest, ReadCountRejectsExceedingMaxCount) {
  const std::array<std::byte, 2> bytes = {
      std::byte{0x00},
      std::byte{0x05},
  };
  ByteReader reader(bytes);

  EXPECT_EQ(
      reader.ReadCount(CountLimits{.min_element_bytes = 1, .max_count = 4}), 0
  );
  EXPECT_FALSE(reader.ok());
  EXPECT_EQ(reader.position(), 0);
}

TEST(ByteReaderTest, ReadCountRejectsInsufficientRemainingBytes) {
  const std::array<std::byte, 5> bytes = {
      std::byte{0x00},
      std::byte{0x02},
      std::byte{0x11},
      std::byte{0x22},
      std::byte{0x33},
  };
  ByteReader reader(bytes);

  EXPECT_EQ(
      reader.ReadCount(CountLimits{.min_element_bytes = 2, .max_count = 10}), 0
  );
  EXPECT_FALSE(reader.ok());
  EXPECT_EQ(reader.position(), 0);
}

TEST(ByteReaderTest, ReadCountAllowsZero) {
  const std::array<std::byte, 2> bytes = {
      std::byte{0x00},
      std::byte{0x00},
  };
  ByteReader reader(bytes);

  EXPECT_EQ(
      reader.ReadCount(CountLimits{.min_element_bytes = 4, .max_count = 10}), 0
  );
  EXPECT_TRUE(reader.ok());
  EXPECT_EQ(reader.position(), 2);
}

TEST(ByteReaderTest, ReadStringBigEndianRejectsTruncatedLengthPrefix) {
  const std::array<std::byte, 1> bytes = {
      std::byte{0x00},
  };
  ByteReader reader(bytes);

  EXPECT_TRUE(reader.ReadStringBigEndian().empty());
  EXPECT_FALSE(reader.ok());
  EXPECT_EQ(reader.position(), 0);
  EXPECT_EQ(reader.remaining(), 1);
}

TEST(ByteReaderTest, ReadCountRejectsTruncatedPrefix) {
  const std::array<std::byte, 1> bytes = {
      std::byte{0x00},
  };
  ByteReader reader(bytes);

  const CountLimits limits{.min_element_bytes = 2, .max_count = 10};
  EXPECT_EQ(reader.ReadCount(limits), 0);
  EXPECT_FALSE(reader.ok());
  EXPECT_EQ(reader.position(), 0);
  EXPECT_EQ(reader.remaining(), 1);
}

TEST(ByteReaderTest, ReadCountRejectsZeroMinElementBytes) {
  const std::array<std::byte, 2> bytes = {
      std::byte{0x00},
      std::byte{0x01},
  };
  ByteReader reader(bytes);

  const CountLimits limits{.min_element_bytes = 0, .max_count = 10};
  EXPECT_EQ(reader.ReadCount(limits), 0);
  EXPECT_FALSE(reader.ok());
  EXPECT_EQ(reader.position(), 0);
}

}  // namespace
