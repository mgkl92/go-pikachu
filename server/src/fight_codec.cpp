#include "pkq/fight_codec.hpp"

#include <algorithm>

namespace pkq {
namespace {

void AppendSignedVarint(SerBuffer* out, int64_t value) {
  const uint8_t selector = SignedVarintSelector(value);
  if (selector == 0) return;
  const int bytes = selector + 1;
  const uint64_t bits = static_cast<uint64_t>(value);
  for (int i = bytes - 1; i >= 0; --i) {
    out->WriteU8(static_cast<uint8_t>((bits >> (i * 8)) & 0xFF));
  }
}

}  // namespace

uint8_t SignedVarintSelector(int64_t value) {
  if (value == 0) return 0;
  for (int bytes = 2; bytes < 8; ++bytes) {
    const __int128 limit = static_cast<__int128>(1) << (bytes * 8 - 1);
    if (value >= -limit && value < limit) {
      return static_cast<uint8_t>(bytes - 1);
    }
  }
  return 7;
}

void FightFrameEncoder::WriteActor(SerBuffer* out, const FightActorWire& actor) {
  out->WriteU64(actor.uid);
  out->WriteU16(actor.type_id);
  out->WriteU8(static_cast<uint8_t>(actor.slot));
  out->WriteU64(actor.hp);
  out->WriteU64(actor.max_hp);
  out->WriteU64(actor.attack);
  out->WriteU64(actor.speed);
  out->WriteU16(actor.pos1);
  out->WriteU16(actor.pos2);
  out->WriteU8(actor.camp);
  out->WriteU8(actor.field_a);
  out->WriteU8(actor.field_b);
  out->WriteU32(actor.harm);
  out->WriteU64(actor.extra);
}

void FightFrameEncoder::WriteAction(SerBuffer* out, const FightActionWire& action) {
  out->WriteU16(action.action_id);

  const int target_value = action.target;
  const int magnitude = target_value < 0 ? -target_value : target_value;
  uint8_t control1 = static_cast<uint8_t>((magnitude & 0x1F) << 2);
  if (target_value < 0) control1 |= 0x80;
  if (action.has_ext) control1 |= 0x02;
  if (action.has_flags) control1 |= 0x01;
  out->WriteU8(control1);

  const size_t target_count = std::min<size_t>(action.target_list.size(), 8);
  uint8_t target_selector = 0;
  if (target_count == 1) {
    target_selector = 1;
  } else if (target_count > 1) {
    target_selector = 2;
  }
  const uint8_t hp_selector = SignedVarintSelector(action.hp_delta);
  const uint8_t secondary_selector = SignedVarintSelector(action.secondary_delta);
  const uint8_t control2 = static_cast<uint8_t>(
      (target_selector << 6) | (hp_selector << 3) | secondary_selector);
  out->WriteU8(control2);

  if (action.has_ext) out->WriteU8(action.ext);
  if (action.has_flags) out->WriteU16(action.flags);

  if (target_selector == 1) {
    out->WriteU8(static_cast<uint8_t>(action.target_list[0]));
  } else if (target_selector == 2) {
    out->WriteU8(static_cast<uint8_t>(target_count));
    for (size_t i = 0; i < target_count; ++i) {
      out->WriteU8(static_cast<uint8_t>(action.target_list[i]));
    }
  }

  AppendSignedVarint(out, action.hp_delta);
  AppendSignedVarint(out, action.secondary_delta);
}

void FightFrameEncoder::WriteFightRequest(SerBuffer* out,
                                          const std::vector<FightActorWire>& fighters,
                                          const std::vector<FightActionWire>& actions,
                                          bool win) {
  out->WriteU16(static_cast<uint16_t>(fighters.size()));
  for (const FightActorWire& fighter : fighters) {
    WriteActor(out, fighter);
  }
  out->WriteU32(static_cast<uint32_t>(actions.size()));
  for (const FightActionWire& action : actions) {
    WriteAction(out, action);
  }
  out->WriteU8(win ? 1 : 0);
}

}  // namespace pkq
