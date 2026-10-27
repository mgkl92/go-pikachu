#include "pkq/frame.hpp"

namespace pkq {

std::vector<uint8_t> EncodeFrame(const Frame& frame) {
  const auto total = static_cast<uint16_t>(kHeaderSize + frame.payload.size());
  std::vector<uint8_t> out;
  out.reserve(total);
  out.push_back(static_cast<uint8_t>(total >> 8));
  out.push_back(static_cast<uint8_t>(total & 0xFF));
  out.push_back(frame.flag);
  out.push_back(static_cast<uint8_t>(frame.cmd >> 8));
  out.push_back(static_cast<uint8_t>(frame.cmd & 0xFF));
  out.insert(out.end(), frame.payload.begin(), frame.payload.end());
  return out;
}

std::vector<uint8_t> EncodeResponseFrame(const Frame& frame) {
  const auto total = static_cast<uint32_t>(kResponseHeaderSize + frame.payload.size());
  std::vector<uint8_t> out;
  out.reserve(total);
  out.push_back(static_cast<uint8_t>((total >> 24) & 0xFF));
  out.push_back(static_cast<uint8_t>((total >> 16) & 0xFF));
  out.push_back(static_cast<uint8_t>((total >> 8) & 0xFF));
  out.push_back(static_cast<uint8_t>(total & 0xFF));
  out.push_back(kResponseKindPlain);
  out.push_back(static_cast<uint8_t>(frame.cmd >> 8));
  out.push_back(static_cast<uint8_t>(frame.cmd & 0xFF));
  out.insert(out.end(), frame.payload.begin(), frame.payload.end());
  return out;
}

bool PeekFrameLength(std::span<const uint8_t> first_bytes, uint16_t* length) {
  if (first_bytes.size() < 2) return false;
  *length = static_cast<uint16_t>((static_cast<uint16_t>(first_bytes[0]) << 8) | first_bytes[1]);
  return true;
}

bool DecodeFrame(std::span<const uint8_t> packet, Frame* out) {
  uint16_t total = 0;
  if (!PeekFrameLength(packet, &total)) return false;
  if (total < kHeaderSize || packet.size() < total) return false;
  out->flag = packet[2];
  out->cmd = static_cast<uint16_t>((static_cast<uint16_t>(packet[3]) << 8) | packet[4]);
  out->payload.assign(packet.begin() + static_cast<std::ptrdiff_t>(kHeaderSize),
                      packet.begin() + static_cast<std::ptrdiff_t>(total));
  return true;
}

}  // namespace pkq
