// Wire encoding for TK_NetStructFight::structDatas battle replays.
#ifndef PKQ_FIGHT_CODEC_HPP_
#define PKQ_FIGHT_CODEC_HPP_

#include <cstdint>
#include <vector>

#include "pkq/ser_buffer.hpp"

namespace pkq {

// One p_fighter record. The wire fields are written in the same order as
// structDatas @0x01e9b334; `slot` is signed (`1..10` player, `-1..-10` enemy),
// `harm` is the spirit effect id (not damage; keep 0), and `extra` is the
// damage contribution sorted by TK_SceneGame::intert*FighterInteam.
struct FightActorWire {
  uint64_t uid = 0;
  uint16_t type_id = 0;
  int8_t slot = 1;
  uint64_t hp = 0;
  uint64_t max_hp = 0;
  uint64_t attack = 0;
  uint64_t speed = 0;
  uint16_t pos1 = 0;
  uint16_t pos2 = 0;
  uint8_t camp = 0;
  uint8_t field_a = 0;
  uint8_t field_b = 0;
  uint32_t harm = 0;   // p_fighter+0x48: must stay 0 for normal spirits
  uint64_t extra = 0;  // p_fighter+0x40: settlement damage contribution
};

// One p_action record. `target` addresses the scene node: positive slots are
// players, negative slots are enemies. `hp_delta` maps to p_action+0x20 (the
// signed HP delta applied to that node), `secondary_delta` to +0x28, `flags`
// to +0x30, and `target_list` to the selector-1/2 byte block at +0x10.
struct FightActionWire {
  uint16_t action_id = 0;
  int8_t target = 0;
  bool has_ext = false;
  uint8_t ext = 0;
  bool has_flags = false;
  uint16_t flags = 0;
  int64_t hp_delta = 0;
  int64_t secondary_delta = 0;
  std::vector<int8_t> target_list;
};

class FightFrameEncoder {
 public:
  // Writes one 62-byte p_fighter payload (the client's struct is 0x60 bytes;
  // the remaining offsets are derived/padding fields).
  static void WriteActor(SerBuffer* out, const FightActorWire& actor);

  // Writes one variable-length p_action payload.
  static void WriteAction(SerBuffer* out, const FightActionWire& action);

  // Writes the complete sc_fight_request body consumed by structDatas:
  // u16 fighterCount + fighters + u32 actionCount + actions + u8 win.
  static void WriteFightRequest(SerBuffer* out,
                                const std::vector<FightActorWire>& fighters,
                                const std::vector<FightActionWire>& actions,
                                bool win);
};

// The selector byte used by the signed 2..8 byte big-endian varint encoding
// (`complete64BitCode @0x01e9b254`). Exposed for tests and encoders.
uint8_t SignedVarintSelector(int64_t value);

}  // namespace pkq

#endif  // PKQ_FIGHT_CODEC_HPP_
