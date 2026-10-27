#include "pkq/websocket.hpp"

#include <array>
#include <cstring>

namespace pkq {
namespace {

constexpr char kBase64Alphabet[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

constexpr std::string_view kHandshakeGuid = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";

uint32_t RotateLeft(uint32_t value, int bits) {
  return (value << bits) | (value >> (32 - bits));
}

std::array<uint8_t, 20> Sha1(std::string_view text) {
  uint32_t h0 = 0x67452301, h1 = 0xEFCDAB89, h2 = 0x98BADCFE, h3 = 0x10325476,
           h4 = 0xC3D2E1F0;

  std::vector<uint8_t> message(text.begin(), text.end());
  const uint64_t bit_length = static_cast<uint64_t>(message.size()) * 8;
  message.push_back(0x80);
  while (message.size() % 64 != 56) message.push_back(0x00);
  for (int shift = 56; shift >= 0; shift -= 8) {
    message.push_back(static_cast<uint8_t>(bit_length >> shift));
  }

  for (size_t chunk = 0; chunk < message.size(); chunk += 64) {
    std::array<uint32_t, 80> w{};
    for (size_t i = 0; i < 16; ++i) {
      const uint8_t* p = message.data() + chunk + i * 4;
      w[i] = (static_cast<uint32_t>(p[0]) << 24) | (static_cast<uint32_t>(p[1]) << 16) |
             (static_cast<uint32_t>(p[2]) << 8) | static_cast<uint32_t>(p[3]);
    }
    for (size_t i = 16; i < 80; ++i) {
      w[i] = RotateLeft(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    }

    uint32_t a = h0, b = h1, c = h2, d = h3, e = h4;
    for (size_t i = 0; i < 80; ++i) {
      uint32_t f = 0, k = 0;
      if (i < 20) {
        f = (b & c) | (~b & d);
        k = 0x5A827999;
      } else if (i < 40) {
        f = b ^ c ^ d;
        k = 0x6ED9EBA1;
      } else if (i < 60) {
        f = (b & c) | (b & d) | (c & d);
        k = 0x8F1BBCDC;
      } else {
        f = b ^ c ^ d;
        k = 0xCA62C1D6;
      }
      const uint32_t temp = RotateLeft(a, 5) + f + e + k + w[i];
      e = d;
      d = c;
      c = RotateLeft(b, 30);
      b = a;
      a = temp;
    }
    h0 += a;
    h1 += b;
    h2 += c;
    h3 += d;
    h4 += e;
  }

  std::array<uint8_t, 20> digest{};
  const std::array<uint32_t, 5> words{h0, h1, h2, h3, h4};
  for (size_t i = 0; i < words.size(); ++i) {
    digest[i * 4 + 0] = static_cast<uint8_t>(words[i] >> 24);
    digest[i * 4 + 1] = static_cast<uint8_t>(words[i] >> 16);
    digest[i * 4 + 2] = static_cast<uint8_t>(words[i] >> 8);
    digest[i * 4 + 3] = static_cast<uint8_t>(words[i]);
  }
  return digest;
}

bool EqualsIgnoreCase(std::string_view lhs, std::string_view rhs) {
  if (lhs.size() != rhs.size()) return false;
  for (size_t i = 0; i < lhs.size(); ++i) {
    const auto a = static_cast<unsigned char>(lhs[i]);
    const auto b = static_cast<unsigned char>(rhs[i]);
    const auto lower = [](unsigned char c) {
      return static_cast<unsigned char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
    };
    if (lower(a) != lower(b)) return false;
  }
  return true;
}

std::string_view TrimView(std::string_view text) {
  while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) text.remove_prefix(1);
  while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r')) {
    text.remove_suffix(1);
  }
  return text;
}

}  // namespace

std::string Base64Encode(std::span<const uint8_t> data) {
  std::string out;
  out.reserve((data.size() + 2) / 3 * 4);
  size_t i = 0;
  for (; i + 2 < data.size(); i += 3) {
    const uint32_t triple = (static_cast<uint32_t>(data[i]) << 16) |
                            (static_cast<uint32_t>(data[i + 1]) << 8) |
                            static_cast<uint32_t>(data[i + 2]);
    out.push_back(kBase64Alphabet[(triple >> 18) & 0x3F]);
    out.push_back(kBase64Alphabet[(triple >> 12) & 0x3F]);
    out.push_back(kBase64Alphabet[(triple >> 6) & 0x3F]);
    out.push_back(kBase64Alphabet[triple & 0x3F]);
  }
  if (i + 1 == data.size()) {
    const uint32_t triple = static_cast<uint32_t>(data[i]) << 16;
    out.push_back(kBase64Alphabet[(triple >> 18) & 0x3F]);
    out.push_back(kBase64Alphabet[(triple >> 12) & 0x3F]);
    out.push_back('=');
    out.push_back('=');
  } else if (i + 2 == data.size()) {
    const uint32_t triple = (static_cast<uint32_t>(data[i]) << 16) |
                            (static_cast<uint32_t>(data[i + 1]) << 8);
    out.push_back(kBase64Alphabet[(triple >> 18) & 0x3F]);
    out.push_back(kBase64Alphabet[(triple >> 12) & 0x3F]);
    out.push_back(kBase64Alphabet[(triple >> 6) & 0x3F]);
    out.push_back('=');
  }
  return out;
}

std::string Sha1Base64(std::string_view data) {
  const auto digest = Sha1(data);
  return Base64Encode(std::span<const uint8_t>(digest.data(), digest.size()));
}

std::string WebSocketAcceptKey(std::string_view client_key) {
  std::string material(client_key);
  material.append(kHandshakeGuid);
  return Sha1Base64(material);
}

std::vector<uint8_t> EncodeWsFrame(uint8_t opcode, std::span<const uint8_t> payload) {
  std::vector<uint8_t> out;
  out.reserve(payload.size() + 10);
  out.push_back(static_cast<uint8_t>(0x80 | (opcode & 0x0F)));
  if (payload.size() < 126) {
    out.push_back(static_cast<uint8_t>(payload.size()));
  } else if (payload.size() <= 0xFFFF) {
    out.push_back(126);
    out.push_back(static_cast<uint8_t>(payload.size() >> 8));
    out.push_back(static_cast<uint8_t>(payload.size()));
  } else {
    out.push_back(127);
    for (int shift = 56; shift >= 0; shift -= 8) {
      out.push_back(static_cast<uint8_t>(static_cast<uint64_t>(payload.size()) >> shift));
    }
  }
  out.insert(out.end(), payload.begin(), payload.end());
  return out;
}

bool DecodeWsFrame(std::span<const uint8_t> data, size_t* consumed, WsFrame* out) {
  if (data.size() < 2) return false;
  const bool fin = (data[0] & 0x80) != 0;
  const uint8_t opcode = static_cast<uint8_t>(data[0] & 0x0F);
  const bool masked = (data[1] & 0x80) != 0;
  uint64_t length = data[1] & 0x7F;
  size_t offset = 2;

  if (length == 126) {
    if (data.size() < offset + 2) return false;
    length = (static_cast<uint64_t>(data[offset]) << 8) | data[offset + 1];
    offset += 2;
  } else if (length == 127) {
    if (data.size() < offset + 8) return false;
    length = 0;
    for (int i = 0; i < 8; ++i) length = (length << 8) | data[offset + i];
    offset += 8;
  }

  if ((opcode & 0x08) != 0 && (length > kWsMaxControlPayload || !fin)) return false;

  uint8_t mask[4] = {0, 0, 0, 0};
  if (masked) {
    if (data.size() < offset + 4) return false;
    std::memcpy(mask, data.data() + offset, 4);
    offset += 4;
  }

  if (data.size() < offset + length) return false;

  out->fin = fin;
  out->opcode = opcode;
  out->payload.assign(data.begin() + static_cast<std::ptrdiff_t>(offset),
                      data.begin() + static_cast<std::ptrdiff_t>(offset + length));
  if (masked) {
    for (size_t i = 0; i < out->payload.size(); ++i) {
      out->payload[i] = static_cast<uint8_t>(out->payload[i] ^ mask[i % 4]);
    }
  }
  *consumed = offset + static_cast<size_t>(length);
  return true;
}

bool HttpHeaderValue(std::string_view head, std::string_view name, std::string* out) {
  size_t pos = head.find("\r\n");
  if (pos == std::string_view::npos) return false;
  pos += 2;
  while (pos < head.size()) {
    const size_t end = head.find("\r\n", pos);
    if (end == std::string_view::npos) break;
    const std::string_view line = head.substr(pos, end - pos);
    pos = end + 2;
    if (line.empty()) break;
    const size_t colon = line.find(':');
    if (colon == std::string_view::npos) continue;
    if (!EqualsIgnoreCase(TrimView(line.substr(0, colon)), name)) continue;
    out->assign(TrimView(line.substr(colon + 1)));
    return true;
  }
  return false;
}

std::string HttpRequestTarget(std::string_view head) {
  const size_t eol = head.find("\r\n");
  const std::string_view line = head.substr(0, eol == std::string_view::npos ? head.size() : eol);
  const size_t first_space = line.find(' ');
  if (first_space == std::string_view::npos) return {};
  const size_t second_space = line.find(' ', first_space + 1);
  const std::string_view target =
      second_space == std::string_view::npos
          ? line.substr(first_space + 1)
          : line.substr(first_space + 1, second_space - first_space - 1);
  return std::string(target);
}

}  // namespace pkq
