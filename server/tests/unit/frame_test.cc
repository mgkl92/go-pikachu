#include "wire/frame.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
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
using mkgl::pkqgo::wire::FrameLimits;

constexpr FrameLimits kClientLimits{FrameDirection::kClientToServer};
constexpr FrameLimits kServerLimits{FrameDirection::kServerToClient};

std::vector<std::byte> MakeBytes(
    std::initializer_list<uint8_t> values
) {
  std::vector<std::byte> bytes;
  bytes.reserve(values.size());
  for (const uint8_t value : values) {
    bytes.push_back(static_cast<std::byte>(value));
  }
  return bytes;
}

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
    FrameLimits limits,
    const std::vector<Frame>& frames
) {
  std::vector<std::byte> stream;
  for (const Frame& frame : frames) {
    auto encoded = EncodeFrame(frame, limits);
    EXPECT_TRUE(encoded.ok());
    if (!encoded.ok()) {
      return stream;
    }
    stream.insert(stream.end(), (*encoded).begin(), (*encoded).end());
  }
  return stream;
}

std::vector<Frame> FeedInChunks(
    FrameLimits limits,
    const std::vector<std::byte>& stream,
    const std::vector<size_t>& chunks
) {
  FrameDecoder decoder(limits);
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
  frame.payload = MakeBytes({0xaa, 0xbb});
  const auto encoded = EncodeFrame(frame, kClientLimits);
  ASSERT_TRUE(encoded.ok());
  EXPECT_EQ(*encoded, MakeBytes({0x00, 0x07, 0x00, 0x12, 0x34, 0xaa, 0xbb}));
}

TEST(FrameTest, EncodesServerToClientFrame) {
  Frame frame;
  frame.command = 0x5678;
  frame.payload = MakeBytes({0xde, 0xad, 0xbe, 0xef});
  const auto encoded = EncodeFrame(frame, kServerLimits);
  ASSERT_TRUE(encoded.ok());
  EXPECT_EQ(
      *encoded,
      MakeBytes(
          {0x00, 0x00, 0x00, 0x0b, 0x00, 0x56, 0x78, 0xde, 0xad, 0xbe, 0xef}
      )
  );
}

TEST(FrameTest, DecodesRoundTripForBothDirections) {
  for (const FrameLimits& limits : {kClientLimits, kServerLimits}) {
    Frame frame;
    frame.command = 0x0102;
    frame.payload = MakeBytes({0x01, 0x02, 0x03});
    const auto encoded = EncodeFrame(frame, limits);
    ASSERT_TRUE(encoded.ok());
    const auto decoded = DecodeFrame(*encoded, limits);
    ASSERT_TRUE(decoded.ok());
    EXPECT_EQ((*decoded).command, frame.command);
    EXPECT_EQ((*decoded).payload, frame.payload);
  }
}

TEST(FrameTest, RejectsInvalidHeadersAndLengths) {
  const auto client_control =
      DecodeFrame(MakeBytes({0x00, 0x05, 0x01, 0x00, 0x01}), kClientLimits);
  EXPECT_FALSE(client_control.ok());
  EXPECT_EQ(client_control.error().code(), ErrorCode::kInvalidArgument);

  const auto server_control = DecodeFrame(
      MakeBytes({0x00, 0x00, 0x00, 0x07, 0x01, 0x00, 0x01}), kServerLimits
  );
  EXPECT_FALSE(server_control.ok());
  EXPECT_EQ(server_control.error().code(), ErrorCode::kInvalidArgument);

  const auto short_client =
      DecodeFrame(MakeBytes({0x00, 0x04, 0x00, 0x00, 0x00}), kClientLimits);
  EXPECT_FALSE(short_client.ok());

  const auto oversized_server = DecodeFrame(
      MakeBytes({0x00, 0x00, 0x00, 0x11, 0x00, 0x00, 0x01}),
      FrameLimits{FrameDirection::kServerToClient, 16}
  );
  EXPECT_FALSE(oversized_server.ok());
  EXPECT_EQ(oversized_server.error().code(), ErrorCode::kInvalidArgument);

  Frame small;
  small.payload.assign(6, std::byte{0x00});
  const auto too_large =
      EncodeFrame(small, FrameLimits{FrameDirection::kClientToServer, 10});
  EXPECT_FALSE(too_large.ok());
  EXPECT_EQ(too_large.error().code(), ErrorCode::kInvalidArgument);

  Frame boundary;
  boundary.payload.assign(5, std::byte{0x00});
  const auto fits =
      EncodeFrame(boundary, FrameLimits{FrameDirection::kClientToServer, 10});
  EXPECT_TRUE(fits.ok());
}

TEST(FrameTest, RejectsClientFrameExceedingU16Length) {
  Frame frame;
  frame.payload.assign(65531, std::byte{0x00});
  const auto encoded = EncodeFrame(frame, kClientLimits);
  EXPECT_FALSE(encoded.ok());
  EXPECT_EQ(encoded.error().code(), ErrorCode::kInvalidArgument);
}

TEST(FrameTest, RejectsTruncatedAndTrailingBytes) {
  Frame frame;
  frame.command = 0x1234;
  frame.payload = MakeBytes({0xaa, 0xbb});
  const auto encoded = EncodeFrame(frame, kClientLimits);
  ASSERT_TRUE(encoded.ok());

  const auto truncated =
      DecodeFrame(std::span<const std::byte>(*encoded).first(6), kClientLimits);
  EXPECT_FALSE(truncated.ok());
  EXPECT_EQ(truncated.error().code(), ErrorCode::kInvalidArgument);

  std::vector<std::byte> trailing = *encoded;
  trailing.push_back(std::byte{0x00});
  const auto with_trailing = DecodeFrame(trailing, kClientLimits);
  EXPECT_FALSE(with_trailing.ok());
  EXPECT_EQ(with_trailing.error().code(), ErrorCode::kInvalidArgument);
}

TEST(FrameTest, AcceptsFrameAtExactMaximumSize) {
  Frame frame;
  frame.command = 0x0007;
  frame.payload = MakeBytes({0x01, 0x02, 0x03});
  const FrameLimits limits{FrameDirection::kClientToServer, 8};
  const auto encoded = EncodeFrame(frame, limits);
  ASSERT_TRUE(encoded.ok());
  EXPECT_EQ((*encoded).size(), 8);

  const auto decoded = DecodeFrame(*encoded, limits);
  ASSERT_TRUE(decoded.ok());
  EXPECT_EQ((*decoded).command, frame.command);
  EXPECT_EQ((*decoded).payload, frame.payload);

  FrameDecoder decoder(limits);
  const auto feed_result = decoder.Feed(*encoded);
  ASSERT_TRUE(feed_result.ok());
  ASSERT_EQ((*feed_result).size(), 1);
  EXPECT_EQ((*feed_result)[0].command, frame.command);
  EXPECT_EQ((*feed_result)[0].payload, frame.payload);
}

TEST(FrameTest, RejectsShortLengthAndOversizeInStream) {
  FrameDecoder client_decoder(kClientLimits);
  const auto short_result =
      client_decoder.Feed(MakeBytes({0x00, 0x04, 0x00, 0x00, 0x00}));
  EXPECT_FALSE(short_result.ok());
  EXPECT_EQ(short_result.error().code(), ErrorCode::kInvalidArgument);

  const FrameLimits small_client{FrameDirection::kClientToServer, 8};
  FrameDecoder small_decoder(small_client);
  const auto oversized_result =
      small_decoder.Feed(MakeBytes({0x00, 0x09, 0x00, 0x00, 0x01}));
  EXPECT_FALSE(oversized_result.ok());
  EXPECT_EQ(oversized_result.error().code(), ErrorCode::kInvalidArgument);
}

TEST(FrameTest, RejectsFrameAboveDefaultMaximumFromHeader) {
  FrameDecoder decoder(kServerLimits);
  const auto result =
      decoder.Feed(MakeBytes({0x00, 0x04, 0x00, 0x01, 0x00, 0x00, 0x01}));
  EXPECT_FALSE(result.ok());
  EXPECT_EQ(result.error().code(), ErrorCode::kInvalidArgument);
}

TEST(FrameTest, DecodingIsIndependentOfChunkBoundaries) {
  const std::vector<Frame> expected = MakeFrames(100);
  for (const FrameLimits& limits : {kClientLimits, kServerLimits}) {
    const std::vector<std::byte> stream = EncodeFrames(limits, expected);
    const std::vector<std::vector<size_t>> patterns = {
        {1},
        {stream.size()},
        {4},
    };
    for (const std::vector<size_t>& pattern : patterns) {
      ExpectSameFrames(FeedInChunks(limits, stream, pattern), expected);
    }
  }
}

TEST(FrameTest, WaitsForCompleteHeaderAndPayload) {
  Frame frame;
  frame.command = 0x4242;
  frame.payload = MakeBytes({0xaa, 0xbb});
  const auto encoded = EncodeFrame(frame, kClientLimits);
  ASSERT_TRUE(encoded.ok());

  FrameDecoder decoder(kClientLimits);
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
