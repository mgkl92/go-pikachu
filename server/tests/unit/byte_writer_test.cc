#include "wire/byte_reader.h"
#include "wire/byte_writer.h"

#include <cstddef>
#include <string>
#include <vector>

#include <gtest/gtest.h>

namespace {

using mkgl::pkqgo::base::ErrorCode;
using mkgl::pkqgo::base::Status;
using mkgl::pkqgo::base::UInt128;
using mkgl::pkqgo::wire::ByteReader;
using mkgl::pkqgo::wire::ByteWriter;

void WriteScalarSample(
    ByteWriter& writer
) {
  writer.WriteU8(0x7f);
  writer.WriteU16(0x1234);
  writer.WriteU32(0x89abcdef);
  writer.WriteU64(0x0123456789abcdef);
  writer.WriteU128(
      UInt128{
          .high = 0x1122334455667788ULL,
          .low = 0x99aabbccddeeff00ULL,
      }
  );
}

TEST(ByteWriterTest, WritesGoldenBigEndianBytes) {
  ByteWriter writer;
  WriteScalarSample(writer);
  const Status status = writer.WriteStringBigEndian("hello");
  ASSERT_TRUE(status.ok());

  const std::vector<std::byte> expected = {
      std::byte{0x7f}, std::byte{0x12}, std::byte{0x34}, std::byte{0x89},
      std::byte{0xab}, std::byte{0xcd}, std::byte{0xef}, std::byte{0x01},
      std::byte{0x23}, std::byte{0x45}, std::byte{0x67}, std::byte{0x89},
      std::byte{0xab}, std::byte{0xcd}, std::byte{0xef}, std::byte{0x11},
      std::byte{0x22}, std::byte{0x33}, std::byte{0x44}, std::byte{0x55},
      std::byte{0x66}, std::byte{0x77}, std::byte{0x88}, std::byte{0x99},
      std::byte{0xaa}, std::byte{0xbb}, std::byte{0xcc}, std::byte{0xdd},
      std::byte{0xee}, std::byte{0xff}, std::byte{0x00}, std::byte{0x00},
      std::byte{0x05}, std::byte{0x68}, std::byte{0x65}, std::byte{0x6c},
      std::byte{0x6c}, std::byte{0x6f},
  };
  EXPECT_EQ(writer.TakeBytes(), expected);
}

TEST(ByteWriterTest, RoundTripsWithByteReader) {
  ByteWriter writer;
  writer.Reserve(128);
  WriteScalarSample(writer);
  const Status status = writer.WriteStringBigEndian("hello");
  ASSERT_TRUE(status.ok());

  const std::vector<std::byte> bytes = writer.TakeBytes();
  ByteReader reader(bytes);
  EXPECT_EQ(reader.ReadU8(), 0x7f);
  EXPECT_EQ(reader.ReadU16(), 0x1234);
  EXPECT_EQ(reader.ReadU32(), 0x89abcdef);
  EXPECT_EQ(reader.ReadU64(), 0x0123456789abcdef);
  const UInt128 read = reader.ReadU128();
  EXPECT_EQ(read.high, 0x1122334455667788ULL);
  EXPECT_EQ(read.low, 0x99aabbccddeeff00ULL);
  EXPECT_EQ(reader.ReadStringBigEndian(), "hello");
  EXPECT_TRUE(reader.ok());
  EXPECT_EQ(reader.remaining(), 0);
}

TEST(ByteWriterTest, WritesEmptyStringPrefix) {
  ByteWriter writer;
  const Status status = writer.WriteStringBigEndian("");
  ASSERT_TRUE(status.ok());
  const std::vector<std::byte> expected = {
      std::byte{0x00},
      std::byte{0x00},
  };
  EXPECT_EQ(writer.TakeBytes(), expected);
}

TEST(ByteWriterTest, RejectsStringLongerThanU16) {
  ByteWriter writer;
  writer.WriteU8(0xaa);
  const std::string oversized(65536, 'x');
  const Status status = writer.WriteStringBigEndian(oversized);
  EXPECT_FALSE(status.ok());
  EXPECT_EQ(status.code(), ErrorCode::kInvalidArgument);
  const std::vector<std::byte> bytes = writer.TakeBytes();
  ASSERT_EQ(bytes.size(), 1);
  EXPECT_EQ(bytes[0], std::byte{0xaa});
}

TEST(ByteWriterTest, AcceptsMaximumLengthString) {
  ByteWriter writer;
  const std::string maximum(65535, 'z');
  const Status status = writer.WriteStringBigEndian(maximum);
  ASSERT_TRUE(status.ok());
  const std::vector<std::byte> bytes = writer.TakeBytes();
  ASSERT_EQ(bytes.size(), 65537);
  EXPECT_EQ(bytes[0], std::byte{0xff});
  EXPECT_EQ(bytes[1], std::byte{0xff});
  EXPECT_EQ(bytes[2], std::byte{0x7a});
  EXPECT_EQ(bytes.back(), std::byte{0x7a});
}

TEST(ByteWriterTest, WritesUtf8StringLengthInBytes) {
  ByteWriter writer;
  const Status status = writer.WriteStringBigEndian("中文");
  ASSERT_TRUE(status.ok());
  const std::vector<std::byte> expected = {
      std::byte{0x00},
      std::byte{0x06},
      std::byte{0xe4},
      std::byte{0xb8},
      std::byte{0xad},
      std::byte{0xe6},
      std::byte{0x96},
      std::byte{0x87},
  };
  EXPECT_EQ(writer.TakeBytes(), expected);
}

TEST(ByteWriterTest, ReserveKeepsWritesIntact) {
  ByteWriter writer;
  writer.Reserve(1024);
  writer.WriteU16(0x1234);
  const std::vector<std::byte> expected = {
      std::byte{0x12},
      std::byte{0x34},
  };
  EXPECT_EQ(writer.TakeBytes(), expected);
}

TEST(ByteWriterTest, TakeBytesEmptiesBufferForReuse) {
  ByteWriter writer;
  writer.WriteU16(0x1234);
  const std::vector<std::byte> first = {
      std::byte{0x12},
      std::byte{0x34},
  };
  EXPECT_EQ(writer.TakeBytes(), first);
  writer.WriteU16(0x5678);
  const std::vector<std::byte> second = {
      std::byte{0x56},
      std::byte{0x78},
  };
  EXPECT_EQ(writer.TakeBytes(), second);
}

}  // namespace
