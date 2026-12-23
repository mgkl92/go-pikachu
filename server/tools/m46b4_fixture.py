#!/usr/bin/env python3
"""M46b-4 6v6 battle fixture encoder and sc_battle_challenge splicer.

The fixture is a real sc_fight_request body (12 p_fighter records + action
stream + win byte) that covers every action shape needed by the M46b-4 device
regression:

  * player slots 1..6 and enemy slots -1..-6 (wire 0xFF..0xFA)
  * two turn markers (actionID 10)
  * six attack actions (actionID 21) per side
  * six enemy hurts (actionID 51) with flags 0x20, plus one lethal hurt with
    0x30 (reel + death bit) on slot -6
  * five player hurts (actionID 51) in round two
  * a positive HP delta heal (actionID 2, +250)
  * fight_buff_show actionID 1157 twice on the same unit, +0x20 = 1 then 3,
    so modifyFighterBuff shows buffId 1 and the layer count moving to 3

The client's TK_NetStructFight::structDatas prepends every wire p_action onto
the play chain, so its head is the last wire action.  The encoder therefore
writes the logical action list in reverse: the client plays turn 1 before turn
2, the lethal hurt before the heal and the 1-stack buff before the 3-stack buff.

`python3 tools/m46b4_fixture.py --check` prints the scenario and validates the
wire layout without touching a device.
"""
import argparse
import struct
import sys

# Wire slot is a signed byte; write it as the two's complement u8.
def _u8(v: int) -> bytes:
    return struct.pack(">B", v & 0xFF)


def _u16(v: int) -> bytes:
    return struct.pack(">H", v & 0xFFFF)


def _u32(v: int) -> bytes:
    return struct.pack(">I", v & 0xFFFFFFFF)


def _u64(v: int) -> bytes:
    return struct.pack(">Q", v & 0xFFFFFFFFFFFFFFFF)


def signed_varint_selector(value: int) -> int:
    if value == 0:
        return 0
    for nbytes in range(2, 8):
        limit = 1 << (nbytes * 8 - 1)
        if -limit <= value < limit:
            return nbytes - 1
    return 7


def _signed_varint(value: int) -> bytes:
    selector = signed_varint_selector(value)
    if selector == 0:
        return b""
    nbytes = selector + 1
    return (value & ((1 << (nbytes * 8)) - 1)).to_bytes(nbytes, "big")


def encode_actor(uid: int, type_id: int, slot: int, hp: int, max_hp: int,
                 attack: int, speed: int, pos1: int, pos2: int, camp: int,
                 extra: int, field_a: int = 0, field_b: int = 0,
                 harm: int = 0) -> bytes:
    return b"".join([
        _u64(uid), _u16(type_id), _u8(slot),
        _u64(hp), _u64(max_hp), _u64(attack), _u64(speed),
        _u16(pos1), _u16(pos2),
        _u8(camp), _u8(field_a), _u8(field_b),
        _u32(harm), _u64(extra),
    ])


def encode_action(action_id: int, target: int = 0, hp_delta: int = 0,
                  secondary: int = 0, flags=None, ext=None,
                  target_list=None) -> bytes:
    control1 = (abs(target) & 0x1F) << 2
    if target < 0:
        control1 |= 0x80
    if ext is not None:
        control1 |= 0x02
    if flags is not None:
        control1 |= 0x01

    targets = list(target_list or [])
    if len(targets) == 1:
        target_selector = 1
    elif len(targets) > 1:
        target_selector = 2
    else:
        target_selector = 0
    hp_selector = signed_varint_selector(hp_delta)
    secondary_selector = signed_varint_selector(secondary)
    control2 = ((target_selector << 6) | (hp_selector << 3)
                | secondary_selector)

    out = _u16(action_id) + _u8(control1) + _u8(control2)
    if ext is not None:
        out += _u8(ext)
    if flags is not None:
        out += _u16(flags)
    if target_selector == 1:
        out += _u8(targets[0])
    elif target_selector == 2:
        out += _u8(len(targets)) + b"".join(_u8(t) for t in targets)
    out += _signed_varint(hp_delta)
    out += _signed_varint(secondary)
    return out


# Scenario tables are shared with the docs and the proxy dump summary.
PLAYER_MAX_HP = [1000, 1500, 1800, 2100, 2400, 2700]
PLAYER_HP = [800, 1000, 1600, 1900, 2200, 2500]
ENEMY_MAX_HP = [1000, 1100, 1200, 1300, 1400, 1500]
PLAYER_TYPES = [2010, 2020, 2030, 2040, 2050, 2060]
ENEMY_TYPES = [3010, 3020, 3030, 3040, 3050, 3060]
PLAYER_DAMAGE = [180, 260, 340, 420, 500, 1500]
ENEMY_DAMAGE = [20, 30, 40, 50, 60, 70]
PLAYER_ATTACK = [300, 320, 340, 360, 380, 400]
PLAYER_SPEED = [210, 220, 230, 240, 250, 260]
ENEMY_ATTACK = [200, 210, 220, 230, 240, 250]
ENEMY_SPEED = [110, 120, 130, 140, 150, 160]

HEAL_ACTION_ID = 2
HEAL_AMOUNT = 250
BUFF_ACTION_ID = 1157
BUFF_STACKS = [1, 3]


def make_fighters() -> list[dict]:
    fighters = []
    for i in range(6):
        slot = i + 1
        fighters.append({
            "uid": 1001 + i, "type_id": PLAYER_TYPES[i], "slot": slot,
            "hp": PLAYER_HP[i], "max_hp": PLAYER_MAX_HP[i],
            "attack": PLAYER_ATTACK[i], "speed": PLAYER_SPEED[i],
            "pos1": slot, "pos2": slot, "camp": 0,
            "extra": PLAYER_DAMAGE[i],
        })
    for i in range(6):
        slot = -(i + 1)
        fighters.append({
            "uid": 2001 + i, "type_id": ENEMY_TYPES[i], "slot": slot,
            "hp": ENEMY_MAX_HP[i], "max_hp": ENEMY_MAX_HP[i],
            "attack": ENEMY_ATTACK[i], "speed": ENEMY_SPEED[i],
            "pos1": 6 + i + 1, "pos2": 6 + i + 1, "camp": 1,
            "extra": ENEMY_DAMAGE[i],
        })
    return fighters


def make_actions() -> list[dict]:
    actions = []

    def add(action_id, target=0, hp_delta=0, flags=None, note=""):
        action = {"action_id": action_id, "target": target,
                  "hp_delta": hp_delta, "secondary": 0}
        if flags is not None:
            action["flags"] = flags
        if note:
            action["note"] = note
        actions.append(action)

    # Round 1: every player slot attacks, then every enemy slot is hurt. Slot
    # -6 takes a lethal hit with the death bit set.
    add(10, note="turn 1")
    for slot in range(1, 7):
        add(21, target=slot, note=f"player {slot} attack")
    for i in range(6):
        lethal = (i == 5)
        add(51, target=-(i + 1), hp_delta=-PLAYER_DAMAGE[i],
            flags=0x30 if lethal else 0x20,
            note=f"enemy {i + 1} hurt{' (death)' if lethal else ''}")

    # Round 2: the five surviving enemies counter-attack player slots 1..5.
    add(10, note="turn 2")
    for i in range(5):
        add(21, target=-(i + 1), note=f"enemy {i + 1} attack")
    for i in range(5):
        add(51, target=i + 1, hp_delta=-ENEMY_DAMAGE[i], flags=0x20,
            note=f"player {i + 1} hurt")

    # Heal and buff on player slot 2: positive +0x20 first as a plain heal, then
    # two fight_buff_show actions that both hit modifyFighterBuff (layer 1 -> 3).
    add(HEAL_ACTION_ID, target=2, hp_delta=HEAL_AMOUNT, note="heal +250")
    for stacks in BUFF_STACKS:
        add(BUFF_ACTION_ID, target=2, hp_delta=stacks,
            note=f"buff 1157 stacks={stacks}")
    return actions


def encode_fight_block(win: bool) -> bytes:
    fighters = make_fighters()
    actions = make_actions()
    out = [_u16(len(fighters))]
    for f in fighters:
        out.append(encode_actor(
            f["uid"], f["type_id"], f["slot"], f["hp"], f["max_hp"],
            f["attack"], f["speed"], f["pos1"], f["pos2"], f["camp"],
            f["extra"]))
    out.append(_u32(len(actions)))
    # structDatas prepends each wire action, so wire order is the reverse of
    # playback order.
    for a in reversed(actions):
        out.append(encode_action(
            a["action_id"], a["target"], a["hp_delta"], a["secondary"],
            a.get("flags")))
    out.append(_u8(1 if win else 0))
    return b"".join(out)


def fight_block_end(payload: bytes) -> int:
    """Return the offset one past `win` for a status=1 sc_battle_challenge payload."""
    if len(payload) < 4 or payload[0] != 1:
        raise ValueError("not a status=1 battle payload")
    pos = 3  # status + u16 dungeon
    count = struct.unpack_from(">H", payload, pos)[0]
    pos += 2 + count * 62
    action_count = struct.unpack_from(">I", payload, pos)[0]
    pos += 4
    for _ in range(action_count):
        if pos + 4 > len(payload):
            raise ValueError("truncated action header")
        _action_id = struct.unpack_from(">H", payload, pos)[0]
        pos += 2
        control1 = payload[pos]
        pos += 1
        control2 = payload[pos]
        pos += 1
        if control1 & 0x02:
            pos += 1
        if control1 & 0x01:
            pos += 2
        target_selector = (control2 >> 6) & 0x03
        if target_selector == 1:
            pos += 1
        elif target_selector == 2:
            if pos >= len(payload):
                raise ValueError("truncated target list")
            n = payload[pos]
            pos += 1 + n
        elif target_selector == 3:
            raise ValueError("unsupported target selector 3")
        hp_selector = (control2 >> 3) & 0x07
        secondary_selector = control2 & 0x07
        if hp_selector:
            pos += hp_selector + 1
        if secondary_selector:
            pos += secondary_selector + 1
    pos += 1  # win byte
    if pos > len(payload):
        raise ValueError("fight block runs past payload")
    return pos


def splice_battle_payload(payload: bytes, win: bool) -> bytes:
    end = fight_block_end(payload)
    return payload[:3] + encode_fight_block(win) + payload[end:]


def scenario_summary(win: bool) -> dict:
    return {
        "win": win,
        "fighters": len(make_fighters()),
        "actions": len(make_actions()),
        "heal": {"action": HEAL_ACTION_ID, "target": 2, "delta": HEAL_AMOUNT},
        "buff": {"action": BUFF_ACTION_ID, "target": 2,
                 "stacks": BUFF_STACKS, "buffId": 1},
        "lethal": {"target": -6, "flags": 0x30, "delta": -PLAYER_DAMAGE[-1]},
        "player_extra": PLAYER_DAMAGE,
        "enemy_extra": ENEMY_DAMAGE,
    }


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--win", type=int, default=1, choices=(0, 1))
    args = parser.parse_args()
    block = encode_fight_block(bool(args.win))
    if args.check:
        print("scenario", scenario_summary(bool(args.win)))
        print("fight_block_bytes", len(block))
        # Round-trip through our own reader.
        count = struct.unpack_from(">H", block, 0)[0]
        assert count == 12, count
        pos = 2 + 12 * 62
        acount = struct.unpack_from(">I", block, pos)[0]
        assert acount == len(make_actions()), (acount, len(make_actions()))
        # Make sure the fixture can replace an existing small fight block.
        sample = b"\x01\x75\x31" + encode_fight_block(True) + b"\x00\x01"
        spliced = splice_battle_payload(sample, False)
        assert spliced[:3] == b"\x01\x75\x31"
        assert spliced.endswith(b"\x00\x01")
        assert splice_battle_payload(sample, True) == sample
        print("CHECK OK")
    else:
        sys.stdout.buffer.write(block)
    return 0


if __name__ == "__main__":
    sys.exit(main())
