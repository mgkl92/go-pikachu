#ifndef PKQGO_SERVER_SRC_WIRE_FRAME_H_
#define PKQGO_SERVER_SRC_WIRE_FRAME_H_

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "base/result.h"

namespace mkgl::pkqgo::wire {

inline constexpr size_t kClientToServerHeaderSize = 5;
inline constexpr size_t kServerToClientHeaderSize = 7;
inline constexpr size_t kDefaultMaxFrameBytes = 256 * 1024;

// The protocol calls the reserved header byte `flag` for client-to-server
// frames and `kind` for server-to-client frames. Both directions validate it
// as a single zero `control` byte in this implementation.
enum class FrameDirection {
  kClientToServer,
  kServerToClient,
};

struct FrameLimits {
  FrameDirection direction;
  size_t max_frame_bytes = kDefaultMaxFrameBytes;
};

struct Frame {
  uint16_t command = 0;
  std::vector<std::byte> payload;
};

base::Result<std::vector<std::byte>> EncodeFrame(
    const Frame& frame,
    FrameLimits limits
);

base::Result<Frame> DecodeFrame(
    std::span<const std::byte> bytes,
    FrameLimits limits
);

class FrameDecoder {
public:
  explicit FrameDecoder(
      FrameLimits limits
  );
  FrameDecoder(
      const FrameDecoder&
  ) = default;
  FrameDecoder& operator=(
      const FrameDecoder&
  ) = default;
  FrameDecoder(
      FrameDecoder&&
  ) = default;
  FrameDecoder& operator=(
      FrameDecoder&&
  ) = default;

  // A malformed header or unsupported control byte makes Feed return an error,
  // discard frames decoded earlier in the same call, and leave this decoder in
  // a terminal failed state.
  base::Result<std::vector<Frame>> Feed(
      std::span<const std::byte> bytes
  );

private:
  void CompactBuffer();

  FrameLimits limits_;
  std::vector<std::byte> buffer_;
  size_t read_offset_ = 0;
};

}  // namespace mkgl::pkqgo::wire

#endif  // PKQGO_SERVER_SRC_WIRE_FRAME_H_
