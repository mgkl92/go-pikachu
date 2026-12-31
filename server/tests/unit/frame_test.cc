#include "wire/frame.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include <gtest/gtest.h>

namespace {

using mkgl::pkqgo::base::ErrorCode;
using mkgl::pkqgo::wire::DecodeFrame;
using mkgl::pkqgo::wire::EncodeFrame;
using mkgl::pkqgo::wire::Frame;
using mkgl::pkqgo::wire::FrameDecoder;
using mkgl::pkqgo::wire::FrameDirection;

void ExpectSameFrames(
    const std::vector<Frame>& actual,
    const std::vector<Frame>& expected
) {
  ASSERT_EQ(actual.size(), expected.size());
  for (size_t i = 0; i < expected.size(); ++i) {
    EXPECT_EQ(actual[i].command, expected[i].command) << "frame " << i;
    EXPECT_EQ(actual[i].payload, expected[i].payload) << "frame " << i;
  }
}

std::vector<Frame> MakeFrames(
    size_t count
) {
  std::vector<Frame> frames;
  frames.reserve(count);
  for (size_t i = 0; i < count; ++i) {
    Frame frame;
    frame.command = static_cast<uint16_t>(0x1000 + i);
    for (size_t j = 0; j < i % 4; ++j) {
      frame.payload.push_back(static_cast<std::byte>((i + j) & 0xff));
    }
    frames.push_back(std::move(frame));
  }
  return frames;
}

std::vector<std::byte> EncodeFrames(
    FrameDirection direction,
    const std::vector<Frame>& frames
) {
  std::vector<std::byte> stream;
  for (const Frame& frame : frames) {
    auto encoded = EncodeFrame(direction, frame);
    EXPECT_TRUE(encoded.ok());
    if (!encoded.ok()) {
      return stream;
    }
    stream.insert(stream.end(), (*encoded).begin(), (*encoded).end());
  }
  return stream;
}

std::vector<Frame> FeedInChunks(
    FrameDirection direction,
    const std::vector<std::byte>& stream,
    const std::vector<size_t>& chunks
) {
  FrameDecoder decoder(direction);
  std::vector<Frame> frames;
  size_t offset = 0;
  size_t chunk_index = 0;
  while (offset < stream.size()) {
    const size_t chunk_size =
        std::min(chunks[chunk_index % chunks.size()], stream.size() - offset);
    const auto result = decoder.Feed(
        std::span<const std::byte>(stream).subspan(offset, chunk_size)
    );
    EXPECT_TRUE(result.ok());
    if (!result.ok()) {
      return frames;
    }
    for (const Frame& frame : *result) {
      frames.push_back(frame);
    }
    offset += chunk_size;
    ++chunk_index;
  }
  return frames;
}

TEST(FrameTest, EncodesClientToServerFrame) {
  Frame frame;
  frame.command = 0x1234;
  frame.payload = {std::byte{0xaa}, std::byte{0xbb}};
  const auto encoded = EncodeFrame(FrameDirection::kClientToServer, frame);
  ASSERT_TRUE(encoded.ok());
  const std::vector<std::byte> expected = {
      std::byte{0x00},
      std::byte{0x07},
      std::byte{0x00},
      std::byte{0x12},
      std::byte{0x34},
      std::byte{0xaa},
      std::byte{0xbb},
  };
  EXPECT_EQ(*encoded, expected);
}

TEST(FrameTest, EncodesServerToClientFrame) {
  Frame frame;
  frame.command = 0x5678;
  frame.payload = {
      std::byte{0xde}, std::byte{0xad}, std::byte{0xbe}, std::byte{0xef}};
  const auto encoded = EncodeFrame(FrameDirection::kServerToClient, frame);
  ASSERT_TRUE(encoded.ok());
  const std::vector<std::byte> expected = {
      std::byte{0x00},
      std::byte{0x00},
      std::byte{0x00},
      std::byte{0x0b},
      std::byte{0x00},
      std::byte{0x56},
      std::byte{0x78},
      std::byte{0xde},
      std::byte{0xad},
      std::byte{0xbe},
      std::byte{0xef},
  };
  EXPECT_EQ(*encoded, expected);
}

TEST(FrameTest, DecodesRoundTripForBothDirections) {
  for (FrameDirection direction :
       {FrameDirection::kClientToServer, FrameDirection::kServerToClient}) {
    Frame frame;
    frame.command = 0x0102;
    frame.payload = {std::byte{0x01}, std::byte{0x02}, std::byte{0x03}};
    const auto encoded = EncodeFrame(direction, frame);
    ASSERT_TRUE(encoded.ok());
    const auto decoded = DecodeFrame(direction, *encoded);
    ASSERT_TRUE(decoded.ok());
    EXPECT_EQ((*decoded).command, frame.command);
    EXPECT_EQ((*decoded).payload, frame.payload);
  }
}

TEST(FrameTest, RejectsInvalidHeadersAndLengths) {
  Frame frame;
  frame.command = 0x0001;

  const std::vector<std::byte> bad_client_control = {std::byte{0x00},
                                                     std::byte{0x05},
                                                     std::byte{0x01},
                                                     std::byte{0x00},
                                                     std::byte{0x01}};
  auto client_control =
      DecodeFrame(FrameDirection::kClientToServer, bad_client_control);
  EXPECT_FALSE(client_control.ok());
  EXPECT_EQ(client_control.error().code(), ErrorCode::kInvalidArgument);

  const std::vector<std::byte> bad_server_control = {std::byte{0x00},
                                                     std::byte{0x00},
                                                     std::byte{0x00},
                                                     std::byte{0x07},
                                                     std::byte{0x01},
                                                     std::byte{0x00},
                                                     std::byte{0x01}};
  auto server_control =
      DecodeFrame(FrameDirection::kServerToClient, bad_server_control);
  EXPECT_FALSE(server_control.ok());
  EXPECT_EQ(server_control.error().code(), ErrorCode::kInvalidArgument);

  const std::vector<std::byte> short_client = {std::byte{0x00},
                                               std::byte{0x04},
                                               std::byte{0x00},
                                               std::byte{0x00},
                                               std::byte{0x00}};
  auto short_client_result =
      DecodeFrame(FrameDirection::kClientToServer, short_client);
  EXPECT_FALSE(short_client_result.ok());

  const std::vector<std::byte> oversized_server_header = {std::byte{0x00},
                                                          std::byte{0x00},
                                                          std::byte{0x00},
                                                          std::byte{0x11},
                                                          std::byte{0x00},
                                                          std::byte{0x00},
                                                          std::byte{0x01}};
  FrameDecoder decoder(FrameDirection::kServerToClient, 16);
  auto oversized = decoder.Feed(oversized_server_header);
  EXPECT_FALSE(oversized.ok());
  EXPECT_EQ(oversized.error().code(), ErrorCode::kInvalidArgument);

  Frame small;
  small.payload.assign(6, std::byte{0x00});
  auto too_large = EncodeFrame(FrameDirection::kClientToServer, small, 10);
  EXPECT_FALSE(too_large.ok());
  EXPECT_EQ(too_large.error().code(), ErrorCode::kInvalidArgument);

  Frame boundary;
  boundary.payload.assign(5, std::byte{0x00});
  auto fits = EncodeFrame(FrameDirection::kClientToServer, boundary, 10);
  EXPECT_TRUE(fits.ok());
}

TEST(FrameTest, RejectsClientFrameExceedingU16Length) {
  Frame frame;
  frame.payload.assign(65531, std::byte{0x00});
  const auto encoded = EncodeFrame(FrameDirection::kClientToServer, frame);
  EXPECT_FALSE(encoded.ok());
  EXPECT_EQ(encoded.error().code(), ErrorCode::kInvalidArgument);
}

TEST(FrameStreamTest, RejectsFrameAboveDefaultMaximumFromHeader) {
  FrameDecoder decoder(FrameDirection::kServerToClient);
  const std::vector<std::byte> header = {std::byte{0x00},
                                         std::byte{0x04},
                                         std::byte{0x00},
                                         std::byte{0x01},
                                         std::byte{0x00},
                                         std::byte{0x00},
                                         std::byte{0x01}};
  const auto result = decoder.Feed(header);
  EXPECT_FALSE(result.ok());
  EXPECT_EQ(result.error().code(), ErrorCode::kInvalidArgument);
}

TEST(FrameTest, RejectsTruncatedAndTrailingBytes) {
  Frame frame;
  frame.command = 0x1234;
  frame.payload = {std::byte{0xaa}, std::byte{0xbb}};
  const auto encoded = EncodeFrame(FrameDirection::kClientToServer, frame);
  ASSERT_TRUE(encoded.ok());

  const auto truncated = DecodeFrame(
      FrameDirection::kClientToServer,
      std::span<const std::byte>(*encoded).first(6)
  );
  EXPECT_FALSE(truncated.ok());
  EXPECT_EQ(truncated.error().code(), ErrorCode::kInvalidArgument);

  std::vector<std::byte> trailing = *encoded;
  trailing.push_back(std::byte{0x00});
  const auto with_trailing =
      DecodeFrame(FrameDirection::kClientToServer, trailing);
  EXPECT_FALSE(with_trailing.ok());
  EXPECT_EQ(with_trailing.error().code(), ErrorCode::kInvalidArgument);
}

TEST(FrameStreamTest, DecodingIsIndependentOfChunkBoundaries) {
  const std::vector<Frame> expected = MakeFrames(100);
  for (FrameDirection direction :
       {FrameDirection::kClientToServer, FrameDirection::kServerToClient}) {
    const std::vector<std::byte> stream = EncodeFrames(direction, expected);
    const std::vector<std::vector<size_t>> patterns = {
        {1},
        {stream.size()},
        {4},
    };
    for (const std::vector<size_t>& pattern : patterns) {
      const std::vector<Frame> actual =
          FeedInChunks(direction, stream, pattern);
      ExpectSameFrames(actual, expected);
    }
  }
}

TEST(FrameStreamTest, WaitsForCompleteHeaderAndPayload) {
  Frame frame;
  frame.command = 0x4242;
  frame.payload = {std::byte{0xaa}, std::byte{0xbb}};
  const auto encoded = EncodeFrame(FrameDirection::kClientToServer, frame);
  ASSERT_TRUE(encoded.ok());

  FrameDecoder decoder(FrameDirection::kClientToServer);
  const auto first =
      decoder.Feed(std::span<const std::byte>(*encoded).first(4));
  ASSERT_TRUE(first.ok());
  EXPECT_TRUE((*first).empty());

  const auto second =
      decoder.Feed(std::span<const std::byte>(*encoded).subspan(4, 1));
  ASSERT_TRUE(second.ok());
  EXPECT_TRUE((*second).empty());

  const auto third =
      decoder.Feed(std::span<const std::byte>(*encoded).subspan(5));
  ASSERT_TRUE(third.ok());
  ASSERT_EQ((*third).size(), 1);
  EXPECT_EQ((*third)[0].command, frame.command);
  EXPECT_EQ((*third)[0].payload, frame.payload);
}

}  // namespace
