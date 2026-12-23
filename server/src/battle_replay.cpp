#include "pkq/battle_replay.hpp"

#include <algorithm>
#include <unordered_map>

namespace pkq {
namespace {

uint64_t DamageDealtBySlot(const BattleResult& result, int8_t slot) {
  uint64_t total = 0;
  for (const BattleLogEntry& entry : result.log) {
    if (entry.actor_slot == slot) total += entry.damage;
  }
  return total;
}

FightActorWire MakeWireActor(const BattleActor& actor, bool player_side,
                             const BattleResult& result) {
  FightActorWire wire;
  wire.uid = actor.uid;
  wire.type_id = static_cast<uint16_t>(actor.type_id);
  wire.slot = actor.slot;
  wire.hp = actor.max_hp;
  wire.max_hp = actor.max_hp;
  wire.attack = actor.attack;
  wire.speed = actor.speed;
  wire.pos1 = player_side ? static_cast<uint16_t>(actor.slot)
                          : static_cast<uint16_t>(0xFFFF);
  wire.pos2 = wire.pos1;
  wire.camp = actor.camp;
  wire.harm = 0;
  wire.extra = DamageDealtBySlot(result, actor.slot);
  return wire;
}

}  // namespace

TeamReplayFrame BuildTeamReplay(const BattleTeam& player, const BattleTeam& enemy,
                                const BattleResult& result) {
  TeamReplayFrame frame;
  frame.win = result.win;
  frame.fighters.reserve(player.count + enemy.count);
  for (size_t i = 0; i < player.count; ++i) {
    frame.fighters.push_back(MakeWireActor(player.members[i], true, result));
  }
  for (size_t i = 0; i < enemy.count; ++i) {
    frame.fighters.push_back(MakeWireActor(enemy.members[i], false, result));
  }

  // Track HP client-side so the hurt flags can carry the lethal bit even when
  // the log entry only records the post-hit HP.
  std::unordered_map<int, uint64_t> hp_by_slot;
  for (const FightActorWire& wire : frame.fighters) {
    hp_by_slot[wire.slot] = wire.max_hp;
  }
  uint8_t last_round = 0;
  for (const BattleLogEntry& entry : result.log) {
    if (entry.round != last_round) {
      last_round = entry.round;
      FightActionWire marker;
      marker.action_id = 10;
      frame.actions.push_back(marker);
    }
    if (entry.damage == 0 && entry.heal == 0) continue;
    if (entry.heal > 0 && entry.damage == 0) {
      // Heal primitives do not yet have a client-verified action id; emit no
      // synthetic hurt action rather than showing a negative hit.
      continue;
    }
    const int8_t attacker_slot =
        entry.actor_slot != 0 ? entry.actor_slot
                              : static_cast<int8_t>(entry.actor == 0 ? 1 : -1);
    const int8_t target_slot =
        entry.target_slot != 0
            ? entry.target_slot
            : static_cast<int8_t>(entry.actor == 0 ? -1 : 1);
    FightActionWire attack;
    attack.action_id = 21;
    attack.target = attacker_slot;
    frame.actions.push_back(attack);

    FightActionWire hurt;
    hurt.action_id = 51;
    hurt.target = target_slot;
    hurt.has_flags = true;
    uint64_t& hp = hp_by_slot[target_slot];
    const uint64_t applied = std::min<uint64_t>(entry.damage, hp);
    hp -= applied;
    const bool lethal = entry.lethal || hp == 0;
    hurt.flags = static_cast<uint16_t>(lethal ? 0x0030 : 0x0020);
    hurt.hp_delta = -static_cast<int64_t>(applied);
    frame.actions.push_back(hurt);
  }
  return frame;
}

void WriteTeamReplay(SerBuffer* out, const TeamReplayFrame& frame) {
  // TK_NetStructFight::structDatas prepends each wire p_action to its play
  // chain, so the client plays the wire stream from the last action to the
  // first.  Reverse the logical result log here so playback still runs in
  // chronological order (turn markers, attacks and hurts, heals/buffs).
  const std::vector<FightActionWire> ordered(frame.actions.rbegin(),
                                             frame.actions.rend());
  FightFrameEncoder::WriteFightRequest(out, frame.fighters, ordered,
                                       frame.win);
}

}  // namespace pkq
