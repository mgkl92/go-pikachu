#include "wire/ws.h"

#include <algorithm>
#include <array>
#include <cstring>

namespace mgkl {
namespace {

constexpr char kWebSocketGuid[] = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";

uint32_t RotateLeft(
    uint32_t value,
    int bits
) {
  return (value << bits) | (value >> (32 - bits));
}

// SHA-1 is only here because the handshake demands it (RFC 6455 §4.2.2); no
// game data goes through it.
std::array<uint8_t, 20> Sha1(
    std::span<const uint8_t> data
) {
  uint32_t h[5] = {0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u};
  std::vector<uint8_t> message(data.begin(), data.end());
  const uint64_t bit_length = static_cast<uint64_t>(data.size()) * 8;
  message.push_back(0x80);
  while (message.size() % 64 != 56) message.push_back(0x00);
  for (int i = 7; i >= 0; --i) message.push_back(static_cast<uint8_t>(bit_length >> (8 * i)));

  for (size_t chunk = 0; chunk < message.size(); chunk += 64) {
    uint32_t w[80] = {};
    for (int i = 0; i < 16; ++i) {
      w[i] = (static_cast<uint32_t>(message[chunk + i * 4]) << 24) |
             (static_cast<uint32_t>(message[chunk + i * 4 + 1]) << 16) |
             (static_cast<uint32_t>(message[chunk + i * 4 + 2]) << 8) |
             static_cast<uint32_t>(message[chunk + i * 4 + 3]);
    }
    for (int i = 16; i < 80; ++i) {
      w[i] = RotateLeft(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    }
    uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
    for (int i = 0; i < 80; ++i) {
      uint32_t f = 0;
      uint32_t k = 0;
      if (i < 20) {
        f = (b & c) | (~b & d);
        k = 0x5A827999u;
      } else if (i < 40) {
        f = b ^ c ^ d;
        k = 0x6ED9EBA1u;
      } else if (i < 60) {
        f = (b & c) | (b & d) | (c & d);
        k = 0x8F1BBCDCu;
      } else {
        f = b ^ c ^ d;
        k = 0xCA62C1D6u;
      }
      const uint32_t temp = RotateLeft(a, 5) + f + e + k + w[i];
      e = d;
      d = c;
      c = RotateLeft(b, 30);
      b = a;
      a = temp;
    }
    h[0] += a;
    h[1] += b;
    h[2] += c;
    h[3] += d;
    h[4] += e;
  }

  std::array<uint8_t, 20> digest{};
  for (int i = 0; i < 5; ++i) {
    digest[i * 4] = static_cast<uint8_t>(h[i] >> 24);
    digest[i * 4 + 1] = static_cast<uint8_t>(h[i] >> 16);
    digest[i * 4 + 2] = static_cast<uint8_t>(h[i] >> 8);
    digest[i * 4 + 3] = static_cast<uint8_t>(h[i]);
  }
  return digest;
}

std::string Base64(
    std::span<const uint8_t> data
) {
  static constexpr char kAlphabet[] =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  out.reserve((data.size() + 2) / 3 * 4);
  for (size_t i = 0; i < data.size(); i += 3) {
    const size_t left = data.size() - i;
    const uint32_t a = data[i];
    const uint32_t b = left > 1 ? data[i + 1] : 0;
    const uint32_t c = left > 2 ? data[i + 2] : 0;
    const uint32_t triple = (a << 16) | (b << 8) | c;
    out.push_back(kAlphabet[(triple >> 18) & 0x3F]);
    out.push_back(kAlphabet[(triple >> 12) & 0x3F]);
    out.push_back(left > 1 ? kAlphabet[(triple >> 6) & 0x3F] : '=');
    out.push_back(left > 2 ? kAlphabet[triple & 0x3F] : '=');
  }
  return out;
}

bool IEqualsIgnoreCase(
    std::string_view a,
    std::string_view b
) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i) {
    const auto lower = [](char c) {
      return static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    };
    if (lower(a[i]) != lower(b[i])) return false;
  }
  return true;
}

std::string Trim(
    std::string_view value
) {
  size_t begin = 0;
  size_t end = value.size();
  while (begin < end && (value[begin] == ' ' || value[begin] == '\t')) ++begin;
  while (end > begin && (value[end - 1] == ' ' || value[end - 1] == '\t' ||
                         value[end - 1] == '\r' || value[end - 1] == '\n')) {
    --end;
  }
  return std::string(value.substr(begin, end - begin));
}

// Looks up one header by name in a raw HTTP request. Header names are
// case-insensitive; values keep everything after the first colon.
bool FindHeader(
    std::string_view request,
    std::string_view name,
    std::string* value
) {
  size_t line_start = 0;
  while (line_start < request.size()) {
    size_t line_end = request.find("\r\n", line_start);
    if (line_end == std::string_view::npos) line_end = request.size();
    const std::string_view line = request.substr(line_start, line_end - line_start);
    const size_t colon = line.find(':');
    if (colon != std::string_view::npos) {
      if (IEqualsIgnoreCase(Trim(line.substr(0, colon)), name)) {
        *value = Trim(line.substr(colon + 1));
        return true;
      }
    }
    line_start = line_end + 2;
  }
  return false;
}

}  // namespace

bool LooksLikeHttpRequest(
    std::span<const uint8_t> data
) {
  static constexpr char kGet[] = "GET ";
  if (data.size() < sizeof(kGet) - 1) {
    return std::memcmp(data.data(), kGet, data.size()) == 0;
  }
  return std::memcmp(data.data(), kGet, sizeof(kGet) - 1) == 0;
}

bool BuildUpgradeResponse(
    std::span<const uint8_t> data,
    size_t* header_bytes,
    std::string* response
) {
  const std::string_view request(reinterpret_cast<const char*>(data.data()), data.size());
  const size_t end = request.find("\r\n\r\n");
  if (end == std::string_view::npos) return false;
  *header_bytes = end + 4;

  std::string key;
  if (!FindHeader(request.substr(0, end + 2), "Sec-WebSocket-Key", &key) || key.empty()) {
    return false;
  }
  std::string accept_input = key + kWebSocketGuid;
  const std::array<uint8_t, 20> digest = Sha1(
      std::span<const uint8_t>(
          reinterpret_cast<const uint8_t*>(accept_input.data()), accept_input.size()
      )
  );
  const std::string accept = Base64(digest);

  *response =
      "HTTP/1.1 101 Switching Protocols\r\n"
      "Upgrade: websocket\r\n"
      "Connection: Upgrade\r\n"
      "Sec-WebSocket-Accept: " +
      accept + "\r\n\r\n";
  return true;
}

WsReadStatus ReadWsFrame(
    std::span<const uint8_t> data,
    WsFrame* out,
    size_t* consumed
) {
  if (data.size() < 2) return WsReadStatus::kNeedMore;
  const bool fin = (data[0] & 0x80) != 0;
  const uint8_t opcode = data[0] & 0x0F;
  const bool masked = (data[1] & 0x80) != 0;
  uint64_t length = data[1] & 0x7F;
  size_t offset = 2;
  if (length == 126) {
    if (data.size() < offset + 2) return WsReadStatus::kNeedMore;
    length = (static_cast<uint64_t>(data[offset]) << 8) | data[offset + 1];
    offset += 2;
  } else if (length == 127) {
    if (data.size() < offset + 8) return WsReadStatus::kNeedMore;
    length = 0;
    for (int i = 0; i < 8; ++i) length = (length << 8) | data[offset + i];
    offset += 8;
  }
  // The server never sends more than a frame at a time, and a client that
  // announces a gigabyte is not our client.
  if (length > 4u * 1024 * 1024) return WsReadStatus::kBad;
  // RFC 6455 §5.1: every frame from a client must be masked.
  if (!masked) return WsReadStatus::kBad;
  if (data.size() < offset + 4) return WsReadStatus::kNeedMore;
  const uint8_t mask[4] = {data[offset], data[offset + 1], data[offset + 2], data[offset + 3]};
  offset += 4;
  if (data.size() < offset + length) return WsReadStatus::kNeedMore;

  out->fin = fin;
  out->opcode = opcode;
  out->payload.resize(static_cast<size_t>(length));
  for (size_t i = 0; i < length; ++i) {
    out->payload[i] = static_cast<uint8_t>(data[offset + i] ^ mask[i % 4]);
  }
  *consumed = offset + static_cast<size_t>(length);
  return WsReadStatus::kOk;
}

std::vector<uint8_t> EncodeWsFrame(
    uint8_t opcode,
    std::span<const uint8_t> payload
) {
  std::vector<uint8_t> out;
  out.reserve(payload.size() + 10);
  out.push_back(static_cast<uint8_t>(0x80 | opcode));
  if (payload.size() < 126) {
    out.push_back(static_cast<uint8_t>(payload.size()));
  } else if (payload.size() <= 0xFFFF) {
    out.push_back(126);
    out.push_back(static_cast<uint8_t>(payload.size() >> 8));
    out.push_back(static_cast<uint8_t>(payload.size()));
  } else {
    out.push_back(127);
    for (int i = 7; i >= 0; --i) {
      out.push_back(static_cast<uint8_t>(static_cast<uint64_t>(payload.size()) >> (8 * i)));
    }
  }
  out.insert(out.end(), payload.begin(), payload.end());
  return out;
}

}  // namespace mgkl
