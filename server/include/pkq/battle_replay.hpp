// Conversion from a resolved BattleTeam battle into the sc_fight_request wire
// payload (p_fighter records + p_action stream). Kept separate from the legacy
// 1v1 writer in world.cpp so the M46 6v6 path can be tested independently.
#ifndef PKQ_BATTLE_REPLAY_HPP_
#define PKQ_BATTLE_REPLAY_HPP_

#include <vector>

#include "pkq/battle.hpp"
#include "pkq/fight_codec.hpp"
#include "pkq/ser_buffer.hpp"

namespace pkq {

struct TeamReplayFrame {
  std::vector<FightActorWire> fighters;
  std::vector<FightActionWire> actions;
  bool win = false;
};

// Builds one replay frame from the pre-battle rosters and a ResolveTeamBattle
// result. Every living/dead roster member gets a p_fighter record; each log hit
// becomes an attack action (target = attacker slot) followed by a hurt action
// (target = defender slot, flags 0x20/0x30, negative signed HP delta).
TeamReplayFrame BuildTeamReplay(const BattleTeam& player, const BattleTeam& enemy,
                                const BattleResult& result);

// Appends the complete structDatas payload for `frame`.  The action stream is
// written in reverse logical order because structDatas builds its play chain by
// prepending each decoded wire action.
void WriteTeamReplay(SerBuffer* out, const TeamReplayFrame& frame);

}  // namespace pkq

#endif  // PKQ_BATTLE_REPLAY_HPP_
