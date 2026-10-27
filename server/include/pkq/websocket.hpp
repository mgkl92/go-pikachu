// Minimal RFC 6455 server-side codec: handshake accept key, frame encode/decode.
//
// The gateway carries the identical game frame ([u16 BE len][u8 flag][u16 BE cmd]
// [payload]) inside binary WebSocket messages, so the front end reuses the same
// wire format as the TCP client.
#ifndef PKQ_WEBSOCKET_HPP_
#define PKQ_WEBSOCKET_HPP_

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace pkq {

// WebSocket opcodes (RFC 6455 §5.2).
inline constexpr uint8_t kWsOpContinuation = 0x0;
inline constexpr uint8_t kWsOpText = 0x1;
inline constexpr uint8_t kWsOpBinary = 0x2;
inline constexpr uint8_t kWsOpClose = 0x8;
inline constexpr uint8_t kWsOpPing = 0x9;
inline constexpr uint8_t kWsOpPong = 0xA;

// RFC 6455 §5.5: control frames may not be fragmented and carry <= 125 bytes.
inline constexpr size_t kWsMaxControlPayload = 125;

struct WsFrame {
  uint8_t opcode = 0;
  bool fin = true;
  std::vector<uint8_t> payload;
};

// SHA-1 digest of `data` encoded as base64 (used by the handshake below).
std::string Sha1Base64(std::string_view data);
std::string Base64Encode(std::span<const uint8_t> data);

// RFC 6455 §4.2.2: base64(sha1(client_key + GUID)).
std::string WebSocketAcceptKey(std::string_view client_key);

// Encodes an unmasked (server -> client) frame.
std::vector<uint8_t> EncodeWsFrame(uint8_t opcode, std::span<const uint8_t> payload);

// Decodes one frame from the front of `data`. Client frames must be masked; the
// mask is stripped. Returns false when `data` holds less than a whole frame or
// the frame violates the protocol; `*consumed` is only written on success.
bool DecodeWsFrame(std::span<const uint8_t> data, size_t* consumed, WsFrame* out);

// Extracts a header value (case-insensitive name) from a raw HTTP request head.
bool HttpHeaderValue(std::string_view head, std::string_view name, std::string* out);

// Returns the request target of the request line, e.g. "/ws" for
// "GET /ws HTTP/1.1".
std::string HttpRequestTarget(std::string_view head);

}  // namespace pkq

#endif  // PKQ_WEBSOCKET_HPP_
