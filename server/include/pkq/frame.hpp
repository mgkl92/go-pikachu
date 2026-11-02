// The two directions use different headers (reversed from libgame.so).
//
//   client -> server: [u16 BE total_len][u8 flag][u16 BE cmd][payload]
//   server -> client: [u32 BE total_len][u8 kind][u16 BE cmd][payload]
//
// The client's recv thread (0x112a744 in libgame.so) reads a 32-bit big-endian
// total length from the first four bytes, then a kind byte, then the command id;
// its send path builds the 16-bit header above. A server reply in the send-side
// layout is read as a bogus multi-hundred-kilobyte length, the body read stalls
// with EAGAIN (the client logs "error get <that number>") and the frame never
// reaches the dispatcher.
#ifndef PKQ_FRAME_HPP_
#define PKQ_FRAME_HPP_

#include <cstdint>
#include <span>
#include <vector>

namespace pkq {

inline constexpr size_t kHeaderSize = 5;      // len(2) + flag(1) + cmd(2)
inline constexpr uint16_t kMaxFrameSize = 0xFFFF;

// Server -> client header: len(4) + kind(1) + cmd(2).
inline constexpr size_t kResponseHeaderSize = 7;
// kind 0 = plain body; kind 1 = zlib body ([u32 BE raw size][deflate data]).
inline constexpr uint8_t kResponseKindPlain = 0;

struct Frame {
  uint8_t flag = 0;
  uint16_t cmd = 0;
  std::vector<uint8_t> payload;
};

// Response command id is normally request command id + 1, but the client's
// request object stores the id it actually waits for, and a few pairs are not
// consecutive. `TK_GerManager::cs_ger_info` sends 0x28A1 and registers 0x28BB
// for `sc_ger_info`; answering 0x28A2 leaves that callback (and the loading
// scene's index counter) waiting forever.
inline constexpr uint16_t ResponseCommandFor(uint16_t request_cmd) {
  if (request_cmd == 0x28A1) return 0x28BB;
  return static_cast<uint16_t>(request_cmd + 1);
}

// Encodes a frame with the client -> server header.
std::vector<uint8_t> EncodeFrame(const Frame& frame);

// Encodes a frame with the server -> client header. `total_len` counts itself.
std::vector<uint8_t> EncodeResponseFrame(const Frame& frame);

// `packet` is a complete frame including the 2-byte length prefix.
bool DecodeFrame(std::span<const uint8_t> packet, Frame* out);

// Reads the total length from the first two bytes.
bool PeekFrameLength(std::span<const uint8_t> first_bytes, uint16_t* length);

}  // namespace pkq

#endif  // PKQ_FRAME_HPP_
