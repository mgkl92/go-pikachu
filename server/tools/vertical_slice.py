#!/usr/bin/env python3
"""MVP acceptance test: 登录 -> 角色 -> 精灵 -> 战斗 -> 结算 -> 道具 -> 存档/重放.

Wire format (reversed from libgame.so):
  [u16 BE total_len][u8 flag][u16 BE cmd][payload]
  response cmd = request cmd + 1, all integers big-endian.
"""
import socket
import struct
import sys

CMD_VERSION = 0x300D
CMD_LOGIN = 0x2711
CMD_ROLE_INFO = 0x2775
CMD_GER_INFO = 0x28A1
CMD_GER_DETAIL = 0x28B0
CMD_BATTLE_PROGRESS = 0x27D9
CMD_BATTLE_INFO = 0x27DB
CMD_BATTLE_CHALLENGE = 0x27DE
CMD_ITEM_BAG = 0x2969
CMD_ITEM_USE = 0x2979
CMD_GER_POS_LIST = 0x28AB
CMD_NANM_OPEN = 0x3071
CMD_NANM_FIGHT = 0x308F
CMD_NANM_LAST_INFO = 0x307B
CMD_NANM_LAST_INFO_IGNORE = 0x307C
CMD_NANM_LAST_INFO_WIN = 0x307D
CMD_NANM_GET_REWARD = 0x30A4
CMD_MIRAGE_GERLIST = 0x4DBD
CMD_REPLAY = 0xF003
EXP_POTION = 32128
FORMATION_GEM = 3503
FORMATION_GEM_POS = 33
# Port 12381 is the demo server the phone talks to; its database carries the
# curated state. Test scripts must never write there (that is how dozens of
# vsi*/guest_* roles ended up in data/pkq.db).
LIVE_PORT = 12381


def refuse_live_port(*ports):
    for port in ports:
        if int(port) == LIVE_PORT:
            raise SystemExit(
                f"refusing to run against port {LIVE_PORT} (the phone's server); "
                "start a throwaway server on another port")


STAGE_ID = 1001


class Client:
    def __init__(self, port: int, timeout: float = 10.0):
        self.sock = socket.create_connection(("127.0.0.1", port), timeout=timeout)
        self.sock.settimeout(timeout)
        self.pushes: list[Response] = []

    def close(self):
        self.sock.close()

    def _read_exact(self, n: int) -> bytes:
        data = b""
        while len(data) < n:
            chunk = self.sock.recv(n - len(data))
            if not chunk:
                raise ConnectionError("server closed")
            data += chunk
        return data

    def _read_response(self) -> "Response":
        # The client sends [u16 len][u8 flag][u16 cmd] but accepts replies in
        # [u32 len][u8 kind][u16 cmd] form, so the server emits the latter.
        head = self._read_exact(2)
        if head == b"\x00\x00":
            total = struct.unpack(">I", head + self._read_exact(2))[0]
            body = self._read_exact(total - 4)
            kind = body[0]
            resp_cmd = struct.unpack(">H", body[1:3])[0]
            assert kind == 0, f"kind must be 0 (plain), got {kind}"
            return Response(resp_cmd, body[3:])
        total = struct.unpack(">H", head)[0]
        rest = self._read_exact(total - 2)
        flag, resp_cmd = struct.unpack(">BH", rest[:3])
        assert flag == 0, f"flag must be 0, got {flag}"
        return Response(resp_cmd, rest[3:])

    def call(self, cmd: int, payload: bytes = b"") -> dict:
        body = bytes([0]) + struct.pack(">H", cmd) + payload
        self.sock.sendall(struct.pack(">H", 2 + len(body)) + body)
        response = self._read_response()
        # The loading protocol has server-initiated frames that have no matching
        # request (0x2984 full bag, 0x296D item equipment, 0x3B67 team fight
        # power). They may arrive between request/reply pairs; buffer them
        # instead of failing the call.
        while response.cmd in (0x2984, 0x296D, 0x3B67, 0x3084, 0x308B):
            self.pushes.append(response)
            response = self._read_response()
        # cs_ger_info is the known non-adjacent pair: the client registers 0x28BB
        # for request 0x28A1 (see ResponseCommandFor in include/pkq/frame.hpp).
        # cs_nanm_last_info is answered with 0x307C (no record) or 0x307D (record)
        # because the client dispatches on the frame cmd, not on request+1.
        if cmd == CMD_NANM_LAST_INFO:
            assert response.cmd in (CMD_NANM_LAST_INFO_IGNORE,
                                    CMD_NANM_LAST_INFO_WIN), \
                f"response cmd 0x{response.cmd:04x} is not a last-info frame"
            return response
        expected = 0x28BB if cmd == 0x28A1 else (cmd + 1) & 0xFFFF
        assert response.cmd == expected, \
            f"response cmd 0x{response.cmd:04x} != expected 0x{expected:04x}"
        return response


class Response:
    __slots__ = ("cmd", "payload")

    def __init__(self, cmd: int, payload: bytes):
        self.cmd = cmd
        self.payload = payload


class Reader:
    def __init__(self, data: bytes):
        self.data = data
        self.pos = 0

    def u8(self) -> int:
        value = self.data[self.pos]
        self.pos += 1
        return value

    def u16(self) -> int:
        value = struct.unpack_from(">H", self.data, self.pos)[0]
        self.pos += 2
        return value

    def u32(self) -> int:
        value = struct.unpack_from(">I", self.data, self.pos)[0]
        self.pos += 4
        return value

    def u64(self) -> int:
        value = struct.unpack_from(">Q", self.data, self.pos)[0]
        self.pos += 8
        return value

    def u128(self) -> int:
        value = int.from_bytes(self.data[self.pos:self.pos + 16], "big")
        self.pos += 16
        return value

    def string(self) -> str:
        length = self.u16()
        value = self.data[self.pos:self.pos + length].decode("utf-8")
        self.pos += length
        return value


def read_ger_record(r: "Reader") -> dict:
    """Consume one 31-field spirit record (GerData::copyData)."""
    rec = {}
    rec["ger_id"] = r.u64(); rec["type_id"] = r.u16(); rec["star"] = r.u16(); rec["level"] = r.u16()
    rec["attack"] = r.u64(); rec["hp"] = r.u64()
    r.u128()                       # fight power
    rec["exp"] = r.u64()
    r.u16(); r.u16()
    r.u64(); r.u64(); r.u128(); r.u64(); r.u64()   # 11,12,13,14,15
    r.u16(); r.u8(); r.u32(); r.u8(); r.u16(); r.u32(); r.u16(); r.u8()
    r.u32(); r.u32(); r.u32(); r.u32(); r.u8(); r.u8(); r.u64(); r.u16()
    return rec


def panel_damage(client: "Client") -> int:
    """Read the role's own accumulated damage from the 0x3084 push of nanm_open."""
    client.pushes.clear()
    client.call(CMD_NANM_OPEN)
    client.call(CMD_BATTLE_PROGRESS)  # flush the pushes cs_nanm_open queued
    sync = next((p for p in client.pushes if p.cmd == 0x3084), None)
    return Reader(sync.payload).u64() if sync is not None else 0


def role_snapshot(client: "Client") -> dict:
    """Parse the 62-field cs_role_info snapshot.

    TK_RoleData::sc_role_info writes the fields in the reverse of the order the
    server emits them, so this mirrors WriteRoleSnapshot(). Keep this the only
    copy: persistence_check reads energy and stage progress from it too.
    """
    r = Reader(client.call(CMD_ROLE_INFO).payload)
    snap = {}
    snap["code"] = r.u8()
    snap["uid"] = r.u32(); snap["name"] = r.string(); snap["sex"] = r.u8()
    snap["desc"] = r.string(); snap["unnamed"] = r.u32()
    snap["level"] = r.u16(); snap["coin"] = r.u64(); snap["gold"] = r.u64()
    snap["gold_used"] = r.u32(); snap["gold_pay"] = r.u8()
    r.u16(); r.u32(); r.u32(); r.u16(); r.u8(); r.u8(); r.u8(); r.u8(); r.u16(); r.u16()
    snap["clan"] = r.u32(); snap["exp"] = r.u16(); snap["reputation"] = r.u64()
    snap["gold_boune"] = r.u32()
    snap["vip"] = r.u32(); snap["energy"] = r.u32()
    r.u16(); r.u16(); r.u16(); r.u8(); r.u8(); r.u8(); r.u8()
    r.u16(); r.u16(); r.u8(); r.u32(); r.u16(); r.u16(); r.u32(); r.u32(); r.u8(); r.u8()
    r.u16(); r.u32(); r.u32(); r.u32(); r.u16(); r.u16(); r.u32(); r.u32()
    snap["first_ger"] = r.u16()
    r.u32(); r.u32(); r.u32(); r.u32()
    r.u8()
    r.u32(); r.u32(); r.u32(); r.u32()
    snap["stage"] = r.u32()
    return snap


def read_gold(client: "Client") -> int:
    """Parse just far enough into cs_role_info to read the 金币 field.

    WriteRoleSnapshot maps client field 7 (setCoin) to role.gold and field 8
    (setGold) to role.diamond, so the value the bag shows as 金币 is setCoin.
    """
    r = Reader(client.call(CMD_ROLE_INFO).payload)
    r.u8(); r.u32(); r.string(); r.u8(); r.string(); r.u32()
    r.u16()            # level
    return r.u64()     # setCoin == role.gold


def battle_progress(client: "Client") -> tuple[list[tuple[int, int, int, int]], list[int],
                                               list[tuple[int, int, int, int]]]:
    """Parse sc_battle_progress: three lists and no status byte.

    The first list holds every cleared chapter plus the one unlocked next (the
    frontier), each as (type, chapterId, dungeonId, dungeonCount). The second
    holds the full-star dungeon ids, the third one (chapterId, totalScore,
    rewardState, hasBossReward) per chapter that has a rating.
    """
    r = Reader(client.call(CMD_BATTLE_PROGRESS).payload)
    rows = [(r.u8(), r.u16(), r.u16(), r.u16()) for _ in range(r.u16())]
    perfect = [r.u16() for _ in range(r.u16())]
    rewards = [(r.u16(), r.u16(), r.u16(), r.u8()) for _ in range(r.u16())]
    return rows, perfect, rewards


def step(name: str, condition: bool, detail: str = "") -> bool:
    mark = "PASS" if condition else "FAIL"
    print(f"  [{mark}] {name}{(' — ' + detail) if detail else ''}")
    return condition


def run(port: int, account: str) -> bool:
    failures = 0
    client = Client(port)

    # 1. version
    r = Reader(client.call(CMD_VERSION).payload)
    # The client's 12302 handler reads one UINT8 result and only proceeds when it
    # is non-zero; the level cap follows as u16.
    result = r.u8()
    max_level = r.u16()
    failures += not step("cs_version", result != 0, f"result={result} maxLevel={max_level}")

    # 2. login
    name = account.encode()
    r = Reader(client.call(CMD_LOGIN, struct.pack(">H", len(name)) + name).payload)
    code = r.u16()          # real layout: u16 code
    r.u8(); r.u8(); r.u8()  # flag1..3
    token = r.string()
    role_id = r.u64()
    role_name = r.string()
    level, exp = r.u16(), r.u32()
    gold, diamond = r.u64(), r.u64()
    energy, highest, ger_count = r.u16(), r.u32(), r.u16()
    failures += not step("cs_account_login", code == 1 and role_id > 0 and len(token) == 32,
                         f"role={role_id} name={role_name} token={token[:8]}…")
    failures += not step("initial state", level == 1 and energy == 120 and ger_count >= 1,
                         f"level={level} energy={energy} gers={ger_count}")

    # 3. role info
    # 62-field snapshot, order reversed from TK_RoleData::sc_role_info.
    snap = role_snapshot(client)
    code = snap["code"]
    name_real = snap["name"]
    level, exp, highest = snap["level"], snap["exp"], snap["stage"]
    coin, gold, energy, first_ger = snap["coin"], snap["gold"], snap["energy"], snap["first_ger"]
    failures += not step("cs_role_info (62 fields)",
                         code == 0 and level == 1 and coin == 0 and gold == 0
                         and energy == 120 and first_ger == 5020,
                         f"uid={snap['uid']} name={name_real} lv={level} coin={coin} "
                         f"gold={gold} vip={snap['vip']} energy={energy} "
                         f"firstGer={first_ger} stage={highest}")

    # 4. ger list
    # TK_GerManager::sc_ger_info @0x1eaf2c8 reads u16 a, u16 b, u16 count with no
    # leading result byte; the old server wrote one and every field shifted.
    r = Reader(client.call(CMD_GER_INFO).payload)
    r.u16(); r.u16()   # real prefix: a, b
    count = r.u16()
    first = None
    for _ in range(count):
        rec = read_ger_record(r)
        if first is None:
            first = rec
    failures += not step("cs_ger_info (31-field record)", count >= 1,
                         f"count={count} uid={first['ger_id'] if first else '?'} "
                         f"type={first['type_id'] if first else '?'} "
                         f"star={first['star'] if first else '?'} lv={first['level'] if first else '?'}")

    # 4b. fielded-ger list: TK_TeamData::sc_ger_pos_list @0x1e80b14 reads a u16
    # flag; non-zero means one record follows (u64 uid, u8 slot, u16 sub-count),
    # then saved_tag u8, u8 and the icon block (u16 count + 2 bytes per icon).
    # Answering only two bytes left saved_tag and the icons past the end of the
    # body, so the client never learned which spirit is fielded.
    r = Reader(client.call(CMD_GER_POS_LIST).payload)
    flag = r.u16()
    pos_uid = pos_slot = None
    gem_uid = 0
    if flag != 0:
        pos_uid = r.u64()
        pos_slot = r.u8()
        # Per-slot equipment list: u16 count + one u64 item uid each. The gem
        # only shows up here after sc_item_equip gave it position 33.
        for _ in range(r.u16()):
            gem_uid = r.u64()
    r.u16()   # extra count
    saved_tag = r.u8()
    r.u8()
    icon_count = r.u16()
    failures += not step("cs_ger_pos_list (flag + fielded ger + formation gem + icons)",
                         flag == 1 and pos_uid == first["ger_id"] and pos_slot == 1
                         and gem_uid == FORMATION_GEM
                         and saved_tag == 0 and icon_count == 0,
                         f"flag={flag} uid={pos_uid} pos={pos_slot} gem={gem_uid} "
                         f"tag={saved_tag} icons={icon_count}")

    # 4c. shadow-team ger list: PM_TeamShadowManager::sc_miriage_gerlist
    # @0x1bfd810 reads a single u16 count and jumps straight to the epilogue when
    # it is zero. This command used to answer with an empty body, so the client
    # read past the buffer, invented a non-zero count and then looked up garbage
    # ger uids -- the source of the 121 "ger instance not exist" log lines.
    r = Reader(client.call(CMD_MIRAGE_GERLIST).payload)
    mirage_count = r.u16()
    failures += not step("cs_mirage_gerlist (u16 count only)", mirage_count == 0,
                         f"count={mirage_count}")

    # 5. ger detail (slot index)
    # TK_GerManager::sc_ger_detail @0x1eaf8c0 starts with the u64 uid (no
    # leading result byte either).
    r = Reader(client.call(CMD_GER_DETAIL, struct.pack(">Q", 0)).payload)
    ger_id = r.u64(); r.u16()
    rec = read_ger_record(r)
    need = r.u32()
    failures += not step("cs_ger_detail (31-field record)",
                         rec["attack"] > 0 and rec["hp"] > 0,
                         f"uid={rec['ger_id']} type={rec['type_id']} star={rec['star']} "
                         f"lv={rec['level']} atk={rec['attack']} hp={rec['hp']} next={need}")

    # 6. battle progress. The reply is three lists and no status byte; the
    # client derives "highest cleared chapter" as frontier - 1, because the list
    # holds every cleared chapter plus the one that is unlocked next.
    rows, perfect, rewards = battle_progress(client)
    frontier_before = max([c[1] for c in rows], default=0)
    highest_before = max(frontier_before - 1000 - 1, 0)
    failures += not step("cs_battle_progress",
                         len(rows) >= 1 and frontier_before == 1001 + highest_before,
                         f"frontier={frontier_before} highest={highest_before} "
                         f"rows={len(rows)} perfect={len(perfect)} rewards={len(rewards)}")

    # 7. battle info
    r = Reader(client.call(CMD_BATTLE_INFO, struct.pack(">I", STAGE_ID)).payload)
    code = r.u8()
    r.u16()  # real prefix
    stage_id, stage_name = r.u32(), r.string()
    need_level, reward_exp, reward_gold = r.u32(), r.u32(), r.u32()
    enemy_name, enemy_level, enemy_hp, enemy_atk = r.string(), r.u16(), r.u32(), r.u32()
    failures += not step("cs_battle_info", code == 0,
                         f"stage={stage_id} {stage_name} enemy={enemy_name} lv{enemy_level} hp={enemy_hp}")

    # 8. battle challenge
    r = Reader(client.call(CMD_BATTLE_CHALLENGE, struct.pack(">I", STAGE_ID)).payload)
    code = r.u8()
    if code != 0:
        failures += not step("cs_battle_challenge", False, f"error code {code}")
        client.close()
        return failures == 0
    r.u16()  # real prefix
    stage_id, seed, win = r.u32(), r.u64(), r.u8()
    exp_gain, gold_gain, log_count = r.u32(), r.u32(), r.u16()
    log = []
    for _ in range(log_count):
        log.append((r.u8(), r.u8(), r.u32(), r.u32()))
    failures += not step("cs_battle_challenge", log_count > 0,
                         f"seed={seed} win={win} exp={exp_gain} gold={gold_gain} rounds={log_count}")

    # 9. replay determinism
    request = struct.pack(">I", STAGE_ID) + struct.pack(">Q", seed)
    r1 = Reader(client.call(CMD_REPLAY, request).payload)
    code1 = r1.u8(); r1.u64(); win1 = r1.u8(); n1 = r1.u16()
    log1 = [(r1.u8(), r1.u8(), r1.u32(), r1.u32()) for _ in range(n1)]
    r2 = Reader(client.call(CMD_REPLAY, request).payload)
    code2 = r2.u8(); r2.u64(); win2 = r2.u8(); n2 = r2.u16()
    log2 = [(r2.u8(), r2.u8(), r2.u32(), r2.u32()) for _ in range(n2)]
    failures += not step("same seed replays identically",
                         code1 == 0 and code2 == 0 and win1 == win2 and log1 == log2,
                         f"rounds={n1} win={win1}")

    # 10. progress advanced (if won)
    rows_after, perfect_after, rewards_after = battle_progress(client)
    frontier_after = max([c[1] for c in rows_after], default=0)
    highest_after = max(frontier_after - 1000 - 1, 0)
    if win:
        failures += not step("progress advanced", highest_after >= highest_before,
                             f"highest {highest_before} -> {highest_after}, "
                             f"frontier {frontier_before} -> {frontier_after}")

    # 10b. star rating. BattleStars scores the HP the team kept (>=80% three
    # stars, >=40% two, otherwise one), the rating is persisted in stage_clear
    # and comes back as the perfect list plus PM_ChapterRewardState.totalScore.
    # Chapter 1 spawns the table's own 阿柏蛇 (attack 13), so the starter keeps
    # nearly all of its HP and the first clear is a clean three stars.
    enemy_hits = [entry for entry in log if entry[1] == 1]
    player_hp_left = enemy_hits[-1][3] if enemy_hits else rec["hp"]
    stars = 0
    if win:
        if player_hp_left * 100 >= rec["hp"] * 80:
            stars = 3
        elif player_hp_left * 100 >= rec["hp"] * 40:
            stars = 2
        else:
            stars = 1
    failures += not step(
        "stage_clear stars (chapter 1 is a clean 3-star clear)",
        win and stars == 3 and perfect_after == [STAGE_ID]
        and rewards_after == [(STAGE_ID, 3, 0, 0)],
        f"win={win} hp={player_hp_left}/{rec['hp']} stars={stars} "
        f"perfect={perfect_after} rewards={rewards_after}")

    # 11. item bag
    # The reply to cs_item_bag is sc_item_bag itself (0x296A), so the body starts
    # with its u16 pair and continues with the sc_item_new count and one
    # ItemData::ReadFromItemSteam(b=1) record per item - 38 bytes, not 48: the
    # three trailing u16 of the old record shifted the next one.
    r = Reader(client.call(CMD_ITEM_BAG).payload)
    a = r.u16(); b = r.u16(); item_count = r.u16()
    items = []
    for _ in range(item_count):
        uid = r.u64()
        item_id = r.u16(); r.u16(); r.u8(); count = r.u32()
        r.u32(); r.u32(); r.u8(); r.u8(); r.u8(); r.u16()
        r.u16(); r.u16(); r.u16(); r.u16(); r.u64()
        items.append((item_id, count))
    potions = next((c for i, c in items if i == EXP_POTION), 0)
    gems = next((c for i, c in items if i == FORMATION_GEM), 0)
    failures += not step("cs_item_bag (a/b pair + 38-byte records)",
                         b == 1 and potions > 0 and gems > 0,
                         f"a={a} b={b} items={items}")

    # 12. use exp potion on slot 0
    request = struct.pack(">IIQ", EXP_POTION, 1, 0)
    r = Reader(client.call(CMD_ITEM_USE, request).payload)
    code = r.u8()
    r.u64()   # real layout: u64
    gained = r.u32()
    r = Reader(client.call(CMD_GER_DETAIL, struct.pack(">Q", 0)).payload)
    r.u64(); r.u16()
    rec2 = read_ger_record(r)
    new_level, new_exp = rec2["level"], rec2["exp"]
    failures += not step("cs_item_use", code == 0 and gained > 0,
                         f"+{gained} exp -> lv{new_level} exp={new_exp}")

    # 13. sc_item_equip push: the only frame that carries ItemData+0x48, the
    # equipment position PM_DataHelper::getItemDataByPos(team, 33) resolves.
    equip = next((p for p in client.pushes if p.cmd == 0x296D), None)
    if equip is None:
        failures += not step("sc_item_equip push", False, "no 0x296D frame")
    else:
        er = Reader(equip.payload)
        equip_count = er.u16()
        equip_uid = er.u64()
        equip_id = er.u16(); er.u16(); er.u8()
        equip_ger = er.u64()
        equip_pos = er.u8()
        failures += not step("sc_item_equip push (formation gem at pos 33)",
                             equip_count == 1 and equip_uid == FORMATION_GEM
                             and equip_id == FORMATION_GEM and equip_ger == first["ger_id"]
                             and equip_pos == FORMATION_GEM_POS,
                             f"count={equip_count} uid={equip_uid} id={equip_id} "
                             f"ger={equip_ger} pos={equip_pos}")

    # 14. world boss: a fight adds damage and the next panel open reports it.
    # cs_nanm_fight -> 0x3090 reads u8 result, u16 prefix, u16 fighter count.
    r = Reader(client.call(CMD_NANM_FIGHT).payload)
    fight_result = r.u8()
    r.u16()
    fighters = r.u16()
    failures += not step("cs_nanm_fight (win packet)",
                         fight_result == 1 and fighters == 3,
                         f"result={fight_result} fighters={fighters}")

    # cs_nanm_open -> 0x3072; the panel's accumulated damage arrives as a
    # separate 0x3084 push whose payload is the u64 TK_EventManager::sc_nanm_hp_sync
    # stores at state+0x50 (the node's handler then renders "%lld/%lld" with +0x40).
    r = Reader(client.call(CMD_NANM_OPEN).payload)
    state = r.u8()
    boss = r.u32()
    boss_hp = r.u64()
    level = r.u16()
    r.u8(); r.u16(); r.u8()
    r.u32()
    r.u8()
    failures += not step("cs_nanm_open (prepare phase + boss card)",
                         state == 2 and boss > 0 and boss_hp > 0 and level > 0,
                         f"state={state} boss={boss} hp={boss_hp} lv={level}")

    client.call(CMD_BATTLE_PROGRESS)  # flush the pushes cs_nanm_open queued
    sync = next((p for p in client.pushes if p.cmd == 0x3084), None)
    total = Reader(sync.payload).u64() if sync is not None else 0
    # The fight damage now comes from the battle engine (player team vs the boss
    # at kNanmBossLevel), so the check pins the value instead of the old magic
    # 123456: the panel, the report and the rank row all carry this same number.
    failures += not step("sc_nanm_hp_sync push (accumulated damage)",
                         sync is not None and total > 0,
                         f"0x3084={'yes' if sync else 'no'} total={total}")
    rank_push = next((p for p in client.pushes if p.cmd == 0x308B), None)
    cur_rank = Reader(rank_push.payload).u16() if rank_push is not None else 0
    # 0x308B is a bare u16: TK_EventManager::sc_nanm_rank_sync writes it into the
    # role data and the panel re-renders 当前排名 from there. The board is
    # persisted, so a second run on the same db still lists the earlier roles and
    # the value is not necessarily 1; the exact number is pinned below against
    # the report rows that arrive a few frames later.
    failures += not step("sc_nanm_rank_sync push (当前排名)",
                         rank_push is not None and cur_rank >= 1, f"rank={cur_rank}")

    # 17. 战报: cs_nanm_last_info is answered with 0x307D because one fight is on
    # record. TK_EventManager::sc_nanm_last_info_win fills TK_EventLastReport,
    # which is the ranking the report node renders.
    last = client.call(CMD_NANM_LAST_INFO)
    failures += not step("cs_nanm_last_info (win record)",
                         last.cmd == CMD_NANM_LAST_INFO_WIN,
                         f"cmd=0x{last.cmd:04x}")
    if last.cmd == CMD_NANM_LAST_INFO_WIN:
        r = Reader(last.payload)
        boss_lv, boss_id, boss_hp = r.u16(), r.u32(), r.u64()
        row_count = r.u16()
        all_rows = [(r.string(), r.u64()) for _ in range(row_count)]
        lucky, interval = r.u16(), r.u32()
        # The leaderboard is persisted since M7, so a server that has been used
        # before still carries other roles. The check therefore pins the caller's
        # own row instead of "row_count == 1": exactly one row with this name and
        # the damage the panel reported. 0x307D puts the last hitter in the first
        # cell (the caller just fought) and the contribution ranking, damage
        # descending with ties by name, in every cell after it - only that tail is
        # sorted, so the whole frame must not be compared as one sorted list.
        mine = [row for row in all_rows if row[0] == name_real]
        # 1 + the roles that out-damage the caller. Every role on the board is in
        # the frame as long as there are at most ten of them (the test uses six).
        want_rank = 1 + sum(1 for row_name, harm in all_rows
                            if row_name != name_real and harm > total)
        failures += not step(
            "sc_nanm_last_info_win (boss card + ranking row)",
            boss_lv == 10 and boss_id == 5020 and boss_hp == 1000000
            and mine == [(name_real, total)]
            and all_rows[0][0] == name_real
            and all_rows[1:] == sorted(all_rows[1:], key=lambda row: (-row[1], row[0]))
            and interval == 3600,
            f"lv={boss_lv} boss={boss_id} hp={boss_hp} rows={all_rows} "
            f"lucky={lucky} interval={interval}")
        failures += not step("sc_nanm_rank_sync (当前排名 matches the board)",
                             cur_rank == want_rank,
                             f"rank={cur_rank} want={want_rank}")

    # 18. 领奖: TK_NodeNanMan::OnGetRewardClick sends cs_nanm_get_reward (0x30A4)
    # and waits for 0x30A5, whose payload is a u8 status followed by a u16 count
    # of reward-icon records (see World::OnNanmGetReward).
    before_gold = read_gold(client)
    r = Reader(client.call(CMD_NANM_GET_REWARD).payload)
    status, icons = r.u8(), r.u16()
    icon_type, icon_amount = (r.u8(), r.u32()) if icons else (0, 0)
    failures += not step("cs_nanm_get_reward (claim + 金币 icon)",
                         status == 1 and icons == 1 and icon_type == 1
                         and icon_amount == 5000,
                         f"status={status} icons={icons} "
                         f"type={icon_type} amount={icon_amount}")
    after_gold = read_gold(client)
    failures += not step("claim granted the world-boss reward",
                         after_gold - before_gold == 5000,
                         f"gold {before_gold} -> {after_gold}")
    r = Reader(client.call(CMD_NANM_GET_REWARD).payload)
    again, again_icons = r.u8(), r.u16()
    now_gold = read_gold(client)
    failures += not step("claim is idempotent",
                         again == 1 and again_icons == 0 and now_gold == after_gold,
                         f"status={again} icons={again_icons} "
                         f"gold {after_gold} -> {now_gold}")

    # 19. 贡献榜: on the device the first row of 0x307D lands on 最后一击 and the
    # following rows fill 贡献第一..第十 in wire order (verified with
    # PKQ_NANM_REPORT_DEMO). The server therefore sends the most recent fighter
    # first, then the damage ranking descending. Two extra accounts prove both
    # halves: _c fights twice (top damage and last hitter) and _b once.
    def login_extra(name: str) -> "Client":
        extra = Client(port)
        extra.call(CMD_VERSION)
        raw = name.encode()
        head = Reader(extra.call(CMD_LOGIN, struct.pack(">H", len(raw)) + raw).payload)
        head.u16(); head.u8(); head.u8(); head.u8(); head.string(); head.u64()
        return extra

    rank_b = login_extra(account + "_b")
    rank_b.call(CMD_NANM_FIGHT)
    rank_c = login_extra(account + "_c")
    rank_c.call(CMD_NANM_FIGHT)
    rank_c.call(CMD_NANM_FIGHT)
    damage_b = panel_damage(rank_b)
    damage_c = panel_damage(rank_c)
    last = client.call(CMD_NANM_LAST_INFO)
    r = Reader(last.payload)
    r.u16(); r.u32(); r.u64()
    rows = [(r.string(), r.u64()) for _ in range(r.u16())]
    lucky = [r.string() for _ in range(r.u16())]
    interval = r.u32()
    # 最后一击 is the most recent fighter (_c) and the rest follows in
    # damage-desc/name-asc order. Rows left over from earlier runs are allowed
    # (the leaderboard is persisted); the two rows this run owns must be present
    # with the values each role reports for itself.
    names = [name for name, _ in rows]
    failures += not step(
        "sc_nanm_last_info_win (最后一击 + 贡献榜 order)",
        rows[:1] == [(account + "_c", damage_c)]
        and rows[1:] == sorted(rows[1:], key=lambda row: (-row[1], row[0]))
        and (name_real, total) in rows and (account + "_b", damage_b) in rows
        and len(names) == len(set(names))
        and not ({name_real, account + "_b", account + "_c"} & set(lucky))
        and interval == 3600,
        f"rows={rows} lucky={lucky}")
    # The panel's 当前排名 must follow the same ranking: only _c out-damages the
    # original role, so it drops from 1 to 2.
    client.pushes.clear()
    client.call(CMD_NANM_OPEN)
    client.call(CMD_BATTLE_PROGRESS)  # flush the pushes cs_nanm_open queued
    rank_push = next((p for p in client.pushes if p.cmd == 0x308B), None)
    rank = Reader(rank_push.payload).u16() if rank_push is not None else 0
    # Same formula the server applies, derived from the report rows (which hold
    # at most 11 entries, so the check is exact while the board is small).
    want_rank = 1 + sum(1 for name, harm in rows if name != name_real and harm > total)
    failures += not step("sc_nanm_rank_sync (当前排名 follows the ranking)",
                         rank == want_rank, f"rank={rank} want={want_rank}")
    rank_b.close()
    rank_c.close()

    client.close()
    print(f"\n{'ALL CHECKS PASSED' if failures == 0 else str(failures) + ' CHECK(S) FAILED'}")
    return failures == 0


def main() -> int:
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 12380
    refuse_live_port(port)
    account = sys.argv[2] if len(sys.argv) > 2 else "tester"
    return 0 if run(port, account) else 1


if __name__ == "__main__":
    raise SystemExit(main())
