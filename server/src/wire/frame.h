// Frame codec. Two different headers, and the asymmetry is not a typo:
//
//   C -> S: [u16 BE total][u8 flag][u16 BE cmd][payload]
//   S -> C: [u32 BE total][u8 kind][u16 BE cmd][payload]
//
// Both lengths include their own header, so a client frame is at least 5 bytes
// and a server frame at least 7.
#ifndef MGKL_PKQGO_WIRE_FRAME_H_
#define MGKL_PKQGO_WIRE_FRAME_H_

#include <cstdint>
#include <span>
#include <vector>

namespace mgkl {

inline constexpr uint8_t kFrameFlagPlain = 0x00;
inline constexpr uint8_t kFrameKindPlain = 0x00;
inline constexpr size_t kClientHeaderBytes = 5;
inline constexpr size_t kServerHeaderBytes = 7;
// A busy panel (a bag page, the 图鉴 book) is tens of kilobytes. Anything above
// this is not a frame, and refusing it here keeps a bad length from turning
// into a huge allocation.
inline constexpr uint32_t kMaxFrameBytes = 256 * 1024;

struct Frame {
  uint16_t cmd = 0;
  std::vector<uint8_t> payload;
};

enum class DecodeStatus { kOk, kNeedMore, kBad };

std::vector<uint8_t> EncodeServerFrame(
    uint16_t cmd,
    std::span<const uint8_t> payload
);

// Decodes one client frame from the front of `data`. On kOk, `consumed` is the
// number of bytes the frame used and the caller may try again on the rest.
DecodeStatus DecodeClientFrame(
    std::span<const uint8_t> data,
    Frame* out,
    size_t* consumed
);

}  // namespace mgkl

#endif  // MGKL_PKQGO_WIRE_FRAME_H_
