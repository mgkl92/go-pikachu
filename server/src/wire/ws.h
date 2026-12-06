// RFC 6455 server side, just enough for one client: the HTTP upgrade and the
// binary/close/ping frames. Text frames are accepted and treated as binary
// because the game payload is never text.
#ifndef MGKL_PKQGO_WIRE_WS_H_
#define MGKL_PKQGO_WIRE_WS_H_

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace mgkl {

inline constexpr uint8_t kWsOpContinuation = 0x0;
inline constexpr uint8_t kWsOpText = 0x1;
inline constexpr uint8_t kWsOpBinary = 0x2;
inline constexpr uint8_t kWsOpClose = 0x8;
inline constexpr uint8_t kWsOpPing = 0x9;
inline constexpr uint8_t kWsOpPong = 0xA;

struct WsFrame {
  bool fin = true;
  uint8_t opcode = kWsOpBinary;
  std::vector<uint8_t> payload;
};

// True when the buffered bytes open with an HTTP request line. Lets one port
// serve both raw game frames and WebSocket clients.
bool LooksLikeHttpRequest(
    std::span<const uint8_t> data
);

// Returns true once the complete request header is buffered. `header_bytes` is
// how much of `data` the header used; `response` is the 101 reply to write.
bool BuildUpgradeResponse(
    std::span<const uint8_t> data,
    size_t* header_bytes,
    std::string* response
);

enum class WsReadStatus { kOk, kNeedMore, kBad };

WsReadStatus ReadWsFrame(
    std::span<const uint8_t> data,
    WsFrame* out,
    size_t* consumed
);

std::vector<uint8_t> EncodeWsFrame(
    uint8_t opcode,
    std::span<const uint8_t> payload
);

}  // namespace mgkl

#endif  // MGKL_PKQGO_WIRE_WS_H_
