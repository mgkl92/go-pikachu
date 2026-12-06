#include "wire/frame.h"

namespace mgkl {
namespace {

uint16_t ReadU16(
    const uint8_t* bytes
) {
  return static_cast<uint16_t>((bytes[0] << 8) | bytes[1]);
}

}  // namespace

std::vector<uint8_t> EncodeServerFrame(
    uint16_t cmd,
    std::span<const uint8_t> payload
) {
  const uint32_t total = static_cast<uint32_t>(kServerHeaderBytes + payload.size());
  std::vector<uint8_t> out;
  out.reserve(total);
  out.push_back(static_cast<uint8_t>(total >> 24));
  out.push_back(static_cast<uint8_t>(total >> 16));
  out.push_back(static_cast<uint8_t>(total >> 8));
  out.push_back(static_cast<uint8_t>(total));
  out.push_back(kFrameKindPlain);
  out.push_back(static_cast<uint8_t>(cmd >> 8));
  out.push_back(static_cast<uint8_t>(cmd));
  out.insert(out.end(), payload.begin(), payload.end());
  return out;
}

DecodeStatus DecodeClientFrame(
    std::span<const uint8_t> data,
    Frame* out,
    size_t* consumed
) {
  if (data.size() < kClientHeaderBytes) return DecodeStatus::kNeedMore;
  const uint32_t total = static_cast<uint32_t>((data[0] << 8) | data[1]);
  if (total < kClientHeaderBytes || total > kMaxFrameBytes) return DecodeStatus::kBad;
  if (data.size() < total) return DecodeStatus::kNeedMore;
  // Only the plain flag is defined so far. A fragment flag would mean this
  // frame is one slice of a larger payload, and silently treating a slice as a
  // whole frame is worse than refusing it.
  if (data[2] != kFrameFlagPlain) return DecodeStatus::kBad;
  out->cmd = ReadU16(data.data() + 3);
  out->payload.assign(data.begin() + kClientHeaderBytes, data.begin() + total);
  *consumed = total;
  return DecodeStatus::kOk;
}

}  // namespace mgkl
