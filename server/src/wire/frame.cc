#include "wire/frame.h"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <utility>
#include <vector>

#include "base/result.h"
#include "wire/byte_reader.h"
#include "wire/byte_writer.h"

namespace mkgl::pkqgo::wire {

namespace {

struct FrameLayout {
  size_t header_size;
  uint64_t max_total_size;
};

constexpr FrameLayout GetFrameLayout(
    FrameDirection direction
) {
  if (direction == FrameDirection::kClientToServer) {
    return FrameLayout{
        kClientToServerHeaderSize,
        std::numeric_limits<uint16_t>::max(),
    };
  }
  return FrameLayout{
      kServerToClientHeaderSize,
      std::numeric_limits<uint32_t>::max(),
  };
}

struct ParsedHeader {
  size_t total_size = 0;
  uint16_t command = 0;
};

base::Result<ParsedHeader> ParseHeader(
    std::span<const std::byte> bytes,
    FrameLimits limits
) {
  const FrameLayout layout = GetFrameLayout(limits.direction);
  if (bytes.size() < layout.header_size) {
    return base::Result<ParsedHeader>(base::Status(
        base::ErrorCode::kInvalidArgument, "truncated frame header"
    ));
  }
  ByteReader reader(bytes.first(layout.header_size));
  const uint64_t total = limits.direction == FrameDirection::kClientToServer
                             ? reader.ReadU16()
                             : reader.ReadU32();
  const uint8_t control = reader.ReadU8();
  const uint16_t command = reader.ReadU16();
  if (!reader.ok()) {
    return base::Result<ParsedHeader>(base::Status(
        base::ErrorCode::kInvalidArgument, "truncated frame header"
    ));
  }
  if (total < layout.header_size) {
    return base::Result<ParsedHeader>(base::Status(
        base::ErrorCode::kInvalidArgument, "frame length smaller than header"
    ));
  }
  if (total > limits.max_frame_bytes) {
    return base::Result<ParsedHeader>(base::Status(
        base::ErrorCode::kInvalidArgument, "frame length exceeds maximum"
    ));
  }
  // The client flag and server kind share one reserved zero control byte.
  if (control != 0) {
    return base::Result<ParsedHeader>(base::Status(
        base::ErrorCode::kInvalidArgument,
        "reserved frame control byte must be zero"
    ));
  }
  return base::Result<ParsedHeader>(ParsedHeader{static_cast<size_t>(total),
                                                 command});
}

}  // namespace

base::Result<std::vector<std::byte>> EncodeFrame(
    const Frame& frame,
    FrameLimits limits
) {
  const FrameLayout layout = GetFrameLayout(limits.direction);
  if (frame.payload.size() > limits.max_frame_bytes ||
      layout.header_size > limits.max_frame_bytes - frame.payload.size()) {
    return base::Result<std::vector<std::byte>>(base::Status(
        base::ErrorCode::kInvalidArgument, "frame exceeds maximum size"
    ));
  }
  const size_t total_size = layout.header_size + frame.payload.size();
  if (static_cast<uint64_t>(total_size) > layout.max_total_size) {
    return base::Result<std::vector<std::byte>>(base::Status(
        base::ErrorCode::kInvalidArgument, "frame exceeds length field limit"
    ));
  }

  ByteWriter writer;
  writer.Reserve(total_size);
  if (limits.direction == FrameDirection::kClientToServer) {
    writer.WriteU16(static_cast<uint16_t>(total_size));
  } else {
    writer.WriteU32(static_cast<uint32_t>(total_size));
  }
  writer.WriteU8(0);
  writer.WriteU16(frame.command);

  std::vector<std::byte> bytes = writer.TakeBytes();
  bytes.insert(bytes.end(), frame.payload.begin(), frame.payload.end());
  return base::Result<std::vector<std::byte>>(std::move(bytes));
}

base::Result<Frame> DecodeFrame(
    std::span<const std::byte> bytes,
    FrameLimits limits
) {
  const FrameLayout layout = GetFrameLayout(limits.direction);
  auto header = ParseHeader(bytes, limits);
  if (!header.ok()) {
    return base::Result<Frame>(header.error());
  }
  const ParsedHeader& parsed = *header;
  if (bytes.size() < parsed.total_size) {
    return base::Result<Frame>(base::Status(
        base::ErrorCode::kInvalidArgument, "truncated frame payload"
    ));
  }
  if (bytes.size() > parsed.total_size) {
    return base::Result<Frame>(base::Status(
        base::ErrorCode::kInvalidArgument, "trailing bytes after frame"
    ));
  }

  Frame frame;
  frame.command = parsed.command;
  const auto payload = bytes.subspan(layout.header_size);
  frame.payload.assign(payload.begin(), payload.end());
  return base::Result<Frame>(std::move(frame));
}

FrameDecoder::FrameDecoder(
    FrameLimits limits
) : limits_(limits) {}

base::Result<std::vector<Frame>> FrameDecoder::Feed(
    std::span<const std::byte> bytes
) {
  buffer_.insert(buffer_.end(), bytes.begin(), bytes.end());
  const size_t header_size = GetFrameLayout(limits_.direction).header_size;
  std::vector<Frame> frames;
  while (buffer_.size() - read_offset_ >= header_size) {
    const std::span<const std::byte> buffer_span(buffer_);
    auto header =
        ParseHeader(buffer_span.subspan(read_offset_, header_size), limits_);
    if (!header.ok()) {
      return base::Result<std::vector<Frame>>(header.error());
    }
    const size_t total_size = (*header).total_size;
    if (buffer_.size() - read_offset_ < total_size) {
      break;
    }
    const auto frame_span = buffer_span.subspan(read_offset_, total_size);
    auto frame = DecodeFrame(frame_span, limits_);
    if (!frame.ok()) {
      return base::Result<std::vector<Frame>>(frame.error());
    }
    frames.push_back(std::move(*frame));
    read_offset_ += total_size;
  }
  CompactBuffer();
  return base::Result<std::vector<Frame>>(std::move(frames));
}

void FrameDecoder::CompactBuffer() {
  if (read_offset_ == buffer_.size()) {
    buffer_.clear();
    read_offset_ = 0;
    return;
  }
  if (read_offset_ > 0) {
    buffer_.erase(
        buffer_.begin(),
        buffer_.begin() + static_cast<std::ptrdiff_t>(read_offset_)
    );
    read_offset_ = 0;
  }
}

}  // namespace mkgl::pkqgo::wire
