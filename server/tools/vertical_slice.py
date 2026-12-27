#!/usr/bin/env python3
"""MVP acceptance test: 登录 -> 角色 -> 精灵 -> 战斗 -> 结算 -> 道具 -> 存档/重放.

Wire format (reversed from libgame.so):
  [u16 BE total_len][u8 flag][u16 BE cmd][payload]
  response cmd = request cmd + 1, all integers big-endian.
"""
import math
import os
import re
import socket
import struct
import sys
import time

# The server renders the day cards from this client table (see Catalog); the
# check reads the same file so the expected amounts follow the real data.
SIGN_XML = os.path.join(
    os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))),
    "reverse", "work", "decoded_xb", "xml", "sign")
SIGN_LOTTERY_XML = os.path.join(os.path.dirname(SIGN_XML), "sign_lottery")

# 任务 (M16) reads xml/task for the same reason: the six list sizes and each
# task's condition/rewards are the client table's, not the test's assumptions.
TASK_XML = os.path.join(os.path.dirname(SIGN_XML), "task")


def task_table() -> dict[int, dict]:
    """`xml/task` rows: id -> {type, display, condition, rewards}.

    `condition` is (type, value) of the row's single `<condition/>` and
    `rewards` is a list of (item id, count) from `<reward typeid rewardType
    value/>` (the Catalog normalises those into RewardEntry{type=1}).
    """
    with open(TASK_XML, encoding="utf-8", errors="replace") as handle:
        text = handle.read()
    rows = {}
    for match in re.finditer(r'<task ([^>]*)>(.*?)</task>', text, re.S):
        attrs = dict(re.findall(r'(\w+)="([^"]*)"', match.group(1)))
        cond = re.search(r'<condition ([^>]*)/>', match.group(2))
        cond_attrs = (dict(re.findall(r'(\w+)="([^"]*)"', cond.group(1)))
                      if cond is not None else {})
        rewards = []
        for raw in re.findall(r'<reward ([^>]*)/>', match.group(2)):
            entry = dict(re.findall(r'(\w+)="([^"]*)"', raw))
            item_id = int(entry.get('typeid') or 0)
            # `value` is normally the count, but task 64001 carries "???"; the
            # Catalog drops that row, so the test has to as well.
            raw_count = entry.get('value') or '0'
            count = int(raw_count) if raw_count.isdigit() else 0
            if item_id and count:
                rewards.append((item_id, count))
        rows[int(attrs['id'])] = {
            "type": int(attrs.get('type') or 0),
            "display": int(attrs.get('display') or 0),
            "condition": (int(cond_attrs.get('type') or 0),
                          int(cond_attrs.get('value') or 0)),
            "rewards": rewards,
        }
    return rows


GER_BOOK_XML = os.path.join(os.path.dirname(SIGN_XML), "ger_handbook")


def ger_book_table() -> dict[int, list[tuple[int, int, int, int]]]:
    """`xml/ger_handbook`: ger id -> [(row id, rank, label_id, normal_id)] in order.

    The client builds its whole 图册 from this table (initConfig @0x13cdf94), so
    the tab a spirit is listed on is the `label_id` of its rank-0 row -- the only
    row this server reports as owned.
    """
    rows: dict[int, list[tuple[int, int, int, int]]] = {}
    with open(GER_BOOK_XML, encoding="utf-8", errors="replace") as handle:
        for line in handle:
            cells = line.rstrip("\r\n").split("\t")
            if len(cells) < 5 or not cells[0].isdigit():
                continue
            row_id, ger_id, rank, normal_id, label_id = (int(cells[i]) for i in range(5))
            rows.setdefault(ger_id, []).append((row_id, rank, label_id, normal_id))
    return rows


GER_BOOK_TASK_XML = os.path.join(os.path.dirname(SIGN_XML), "ger_handbook_task")


def ger_book_tasks() -> list[tuple[int, int, int]]:
    """`xml/ger_handbook_task`: [(task id, task type, sum max)] in table order."""
    tasks = []
    with open(GER_BOOK_TASK_XML, encoding="utf-8", errors="replace") as handle:
        for line in handle:
            cells = line.rstrip("\r\n").split("\t")
            if len(cells) < 3 or not cells[0].isdigit():
                continue
            tasks.append((int(cells[0]), int(cells[1]), int(cells[2])))
    return tasks


DRAGON_BOX_XML = os.path.join(os.path.dirname(SIGN_XML), "item", "dragonBox")


def dragon_boxes() -> list[tuple[int, str, int]]:
    """`xml/item/dragonBox`: [(Id, Name, quality)] in table order.

    PM_DragonManager::initDragonBoxTemplete @0x136b460 builds the client's four
    boxes from this file, and sc_carlos_relic_info only ships the names/prices of
    the rows, so the expected strings have to come from here.
    """
    with open(DRAGON_BOX_XML, encoding="utf-8", errors="replace") as handle:
        text = handle.read()
    boxes = []
    for match in re.finditer(r'<reward ([^>]*)/>', text):
        attrs = dict(re.findall(r'(\w+)\s*=\s*"([^"]*)"', match.group(1)))
        boxes.append((int(attrs.get('Id') or 0), attrs.get('Name', ''),
                      int(attrs.get('quality') or 0)))
    return boxes


BOX_ITEM_XML = os.path.join(os.path.dirname(SIGN_XML), "item", "item")
BOX_GENERAL_XML = os.path.join(os.path.dirname(SIGN_XML), "general")
_BOX_ITEM_META = None
_BOX_GENERAL_META = None


def box_item_meta() -> dict[int, tuple[int, int]]:
    """`xml/item/item`: item id -> (Type, Star), for validating gacha rewards."""
    global _BOX_ITEM_META
    if _BOX_ITEM_META is None:
        with open(BOX_ITEM_XML, encoding="utf-8", errors="replace") as handle:
            text = handle.read()
        meta = {}
        for match in re.finditer(r"<Item\s+([^>]*)>", text):
            attrs = dict(re.findall(r"(\w+)\s*=\s*\"([^\"]*)\"", match.group(1)))
            item_id = int(attrs.get("Id") or 0)
            if item_id:
                meta[item_id] = (int(attrs.get("Type") or 0),
                                 int(attrs.get("Star") or 0))
        _BOX_ITEM_META = meta
    return _BOX_ITEM_META


def box_general_meta() -> dict[int, tuple[int, int]]:
    """`xml/general`: spirit type id -> (星, islight), for reward checks."""
    global _BOX_GENERAL_META
    if _BOX_GENERAL_META is None:
        with open(BOX_GENERAL_XML, encoding="utf-8", errors="replace") as handle:
            text = handle.read()
        meta = {}
        for match in re.finditer(r"<general\s+([^>]*)>", text):
            attrs = dict(re.findall(r"(\w+)\s*=\s*\"([^\"]*)\"", match.group(1)))
            type_id = int(attrs.get("gertypeid") or 0)
            if type_id:
                meta[type_id] = (int(attrs.get("gestar") or 0),
                                 int(attrs.get("islight") or 0))
        _BOX_GENERAL_META = meta
    return _BOX_GENERAL_META


POKEDEX_XML = os.path.join(os.path.dirname(SIGN_XML), "description", "pokedex")


def pokedex_table() -> tuple[list[tuple[int, int, int]], dict[int, set[int]]]:
    """`xml/description/pokedex` rows and the spirits of every tab.

    Returns (rows, area_gers): rows are (ger id, area, shapecount) in table order
    and area_gers maps each area (1..5) to its distinct ger ids. The server sends
    one manual unit per (area, ger), so both counts come from this file.
    """
    with open(POKEDEX_XML, encoding="utf-8", errors="replace") as handle:
        text = handle.read()
    rows = []
    area_gers: dict[int, set[int]] = {}
    for match in re.finditer(
            r'<index id="(\d+)" gerID="(\d+)" area="(\d+)" shapecount="(\d+)"', text):
        ger_id, area, shape = int(match.group(2)), int(match.group(3)), int(match.group(4))
        rows.append((ger_id, area, shape))
        area_gers.setdefault(area, set()).add(ger_id)
    return rows, area_gers


POKEDEX_REWARD_XML = os.path.join(os.path.dirname(SIGN_XML), "pokedex_reward")

# xml/pokedex_reward box ids (M17 slice 2): 1001 / 2001 need every spirit of all
# five tabs, 1002-1006 / 2002-2006 are the boxes of tab 1-5. The mapping is this
# server's model -- see M17_POKEDEX.md §2.6.
POKEDEX_BOX_ALL_NORMAL = 1001
POKEDEX_BOX_AREA_BASE = 1001  # + area (1..5)
POKEDEX_BOX_ALL_LIGHT = 2001
POKEDEX_BOX_LIGHT_BASE = 2001  # + area (1..5)
# Answer codes of 0x2D5C; only 1 is the success path the client acts on.
POKEDEX_CLAIM_OK = 1
POKEDEX_CLAIM_NOT_COMPLETE = 2
POKEDEX_CLAIM_ALREADY = 3
POKEDEX_CLAIM_UNKNOWN = 4


def pokedex_reward_table() -> dict[int, list[tuple[int, int]]]:
    """`xml/pokedex_reward` boxes: rewardid -> [(item id, count)].

    `PM_PokedexManager::initReward @0x1c8ed80` keys the table by `rewardid`, and
    the 图鉴 panel passes that id as the claim argument, so the reward rows are
    what 0x2D5C has to pay. `rewardtype="1"` is an item, like xml/sign.
    """
    with open(POKEDEX_REWARD_XML, encoding="utf-8", errors="replace") as handle:
        text = handle.read()
    boxes: dict[int, list[tuple[int, int]]] = {}
    for block in text.split("</pokereward>")[:-1]:
        head = re.search(r'<pokereward\s+rewardid\s*=\s*"(\d+)"', block)
        if head is None:
            continue
        rewards = []
        for raw in re.findall(r"<reward ([^>]*)/>", block):
            entry = dict(re.findall(r'(\w+)\s*=\s*"([^"]*)"', raw))
            item_id = int(entry.get("rewardvalue") or 0)
            count = int(entry.get("rewardnum") or 0)
            if item_id and count:
                rewards.append((item_id, count))
        boxes[int(head.group(1))] = rewards
    return boxes


def task_wire_rewards(items: list[tuple[int, int]]) -> list[tuple[int, int]]:
    """Expected (wire type, value) rows for one task's reward list.

    Same mapping as the daily-sign rewards: 20007/20008/20006 are the three
    currencies the client pins an id to, everything else is a packed 道具 row.
    """
    return [({20007: 1, 20008: 2, 20006: 3}.get(item_id, 6),
             item_id if item_id not in (20007, 20008, 20006) else count)
            for item_id, count in items]



def sign_day_price(day: int) -> int:
    """The `price` (diamonds) of one xml/sign day, read from the client table."""
    with open(SIGN_XML, encoding="utf-8", errors="replace") as handle:
        text = handle.read()
    match = re.search(r'<sign day="%d"[^>]*price="(\d+)"' % day, text)
    return int(match.group(1)) if match else 0


def sign_day_rewards(day: int) -> list[tuple[int, int]]:
    """Expected (wire type, value) for one xml/sign day.

    xml/sign rows are rewardtype=1 with an xml/item id; the wire type is the
    client's PM_RewardView kind: 1 金币/20007, 2 钻石/20008, 3 徽章/20006 and 6
    for every other item (id packed into the high 16 bits).
    """
    with open(SIGN_XML, encoding="utf-8", errors="replace") as handle:
        text = handle.read()
    match = re.search(r'<sign day="%d".*?</sign>' % day, text, re.S)
    if match is None:
        return []
    expected = []
    for value, count in re.findall(
            r'rewardvalue="(\d+)" rewardnum="(\d+)"', match.group(0)):
        item_id = int(value)
        wire_type = {20007: 1, 20008: 2, 20006: 3}.get(item_id, 6)
        expected.append((wire_type, item_id if wire_type >= 6 else int(count)))
    return expected


def sign_seven_rewards() -> list[tuple[int, int]]:
    """The 7-day box's payout: xml/sign's `<senvenreward>` rows."""
    with open(SIGN_XML, encoding="utf-8", errors="replace") as handle:
        text = handle.read()
    match = re.search(r'<senvenreward.*?</senvenreward>', text, re.S)
    if match is None:
        return []
    expected = []
    for value in re.findall(r'rewardvalue="(\d+)" rewardnum="1"', match.group(0)):
        item_id = int(value)
        wire_type = {20007: 1, 20008: 2, 20006: 3}.get(item_id, 6)
        expected.append((wire_type, item_id if wire_type >= 6 else 1))
    return expected


def sign_lottery() -> dict:
    """`xml/sign_lottery`: root exchange/bet knobs and per-typeid reward rows."""
    with open(SIGN_LOTTERY_XML, encoding="utf-8", errors="replace") as handle:
        text = handle.read()
    root = re.search(r'<lotteries\s+([^>]*)>', text)
    attrs = dict(re.findall(r'(\w+)\s*=\s*"([^"]*)"', root.group(1))) if root else {}
    levels = {}
    for match in re.finditer(
            r'<lottery\s+typeid="(\d+)"[^>]*>(.*?)</lottery>', text, re.S):
        rows = []
        for raw in re.findall(r'<reward\s+([^>]*)/>', match.group(2)):
            entry = dict(re.findall(r'(\w+)\s*=\s*"([^"]*)"', raw))
            item_id = int(entry.get('itemid') or 0)
            count = int(entry.get('num') or 0)
            if item_id and count:
                rows.append((item_id, count))
        if rows:
            levels[int(match.group(1))] = rows
    return {
        "min": int(attrs.get("min") or 0),
        "max": int(attrs.get("max") or 0),
        "ctod": float(attrs.get("ctod") or 0),
        "dtoc": float(attrs.get("dtoc") or 0),
        "levels": levels,
    }


def sign_lottery_wire_row(item_id: int, count: int) -> tuple[int, int, int]:
    """The wire p_rewardValue tuple for one xml/sign_lottery reward row."""
    wire_type = {20007: 1, 20008: 2, 20006: 3}.get(item_id, 6)
    return (wire_type, item_id if wire_type >= 6 else count, count)


def sign_month_items(month: int) -> list[int]:
    """The monthly box's items: xml/sign's `<rewardmouth mouth=N .../>` row."""
    with open(SIGN_XML, encoding="utf-8", errors="replace") as handle:
        text = handle.read()
    match = re.search(r'<rewardmouth mouth="%d"[^>]*>' % month, text)
    if match is None:
        return []
    items = []
    for key in ("itemid", "itemid1", "itemid2"):
        found = re.search(r'\b%s="(\d+)"' % key, match.group(0))
        if found is not None and int(found.group(1)) != 0:
            items.append(int(found.group(1)))
    return items

CMD_VERSION = 0x300D
CMD_LOGIN = 0x2711
CMD_ROLE_INFO = 0x2775
CMD_GER_INFO = 0x28A1
CMD_GER_DETAIL = 0x28B0
CMD_ALPHA_GER_BAG_LIST = 0x48A9
SC_ALPHA_GER_BAG_LIST = 0x48AB
CMD_ALPHA_GER_ATTR = 0x48AD
SC_ALPHA_GER_ATTR = 0x48AE
CMD_ALPHA_GER_UP_FIGHT = 0x48B1
SC_ALPHA_GER_UP_FIGHT = 0x48B2
CMD_ALPHA_GER_DOWN_FIGHT = 0x48B3
SC_ALPHA_GER_DOWN_FIGHT = 0x48B4
SC_ALPHA_GER_UPDATE = 0x48B0    # TK_GerManager::sc_alphaGer_update push
CMD_ALPHA_GER_UP_ENORMOUS_EXP = 0x48C7
SC_ALPHA_GER_UP_ENORMOUS_EXP = 0x48C8
CMD_ALPHA_EQUIP_BAG_LIST = 0x490D
SC_ALPHA_EQUIP_BAG_LIST = 0x4910
CMD_ALPHA_EQUIP_INLAY_DIAMOND = 0x4913
SC_ALPHA_EQUIP_INLAY_DIAMOND = 0x4914
CMD_ALPHA_EQUIP_UP_EQUIP = 0x4915
SC_ALPHA_EQUIP_UP_EQUIP = 0x4916
CMD_ALPHA_EQUIP_DIAMOND_REINFORCE_COST = 0x4917
SC_ALPHA_EQUIP_DIAMOND_REINFORCE_COST = 0x491A
CMD_ALPHA_EQUIP_REINFORCE_DIAMOND = 0x491B
SC_ALPHA_EQUIP_REINFORCE_DIAMOND = 0x491C
ALPHA_EQUIP_REINFORCE_OK = 0
ALPHA_EQUIP_REINFORCE_INVALID = 1
ALPHA_EQUIP_REINFORCE_LEVEL_CAP = 2
ALPHA_EQUIP_REINFORCE_NO_MATERIAL = 3
ALPHA_EQUIP_REINFORCE_FAILED = 4
CMD_ALPHA_EQUIP_ALPHA_RANK = 0x491E
SC_ALPHA_EQUIP_ALPHA_RANK = 0x491F
CMD_ALPHA_EQUIP_ALPHA_RANK_UP = 0x4920
SC_ALPHA_EQUIP_ALPHA_RANK_UP = 0x4921
CMD_ALPHA_EQUIP_DOWN_EQUIP = 0x4922
SC_ALPHA_EQUIP_DOWN_EQUIP = 0x4923
CMD_ALPHA_EQUIP_SPIRIT = 0x4925
SC_ALPHA_EQUIP_SPIRIT = 0x4926
ALPHA_EQUIP_SPIRIT_OK = 1
ALPHA_EQUIP_SPIRIT_INVALID = 2
ALPHA_EQUIP_SPIRIT_NO_MATERIAL = 3
ALPHA_EQUIP_SPIRIT_SAVE_FAILED = 4
ALPHA_SOUL_MATERIAL_MIN = 42001
ALPHA_SOUL_MATERIAL_MAX = 42012
ALPHA_EQUIP_DOWN_OK = 0
ALPHA_EQUIP_DOWN_INVALID = 1
ALPHA_EQUIP_DOWN_NO_ITEM = 2
ALPHA_EQUIP_DOWN_FAILED = 3
ALPHA_EQUIP_ALPHA_RANK_UP_OK = 1
ALPHA_EQUIP_ALPHA_RANK_UP_FAILED = 2
ALPHA_EQUIP_ALPHA_RANK_UP_INVALID = 3
ALPHA_EQUIP_ALPHA_RANK_UP_NO_MATERIAL = 4
ALPHA_EQUIP_ALPHA_RANK_UP_SAVE_FAILED = 5
ALPHA_EQUIP_ALPHA_RANK_MATERIAL = 32185
ALPHA_EQUIP_ALPHA_RANK_SCROLL = 41050
ALPHA_EQUIP_DIAMOND_REINFORCE_MATERIAL = 21225
ALPHA_EQUIP_DIAMOND_QUALITY_STARS = (2, 3, 4, 5, 7)
ALPHA_EQUIP_SWORD = 40001       # Type 125, attrs 101=750 + 103=25
ALPHA_EQUIP_SHIELD = 40003      # Type 126, attrs 102=7500 + 104=35
ALPHA_EQUIP_SWORD_2 = 40007     # Type 125 宇宙圣剑, second weapon for slot replace
ALPHA_EQUIP_CHIP = 41001        # Type 131 A 型改造芯片, no attrs
ALPHA_EQUIP_SWORD_CHIP = 41007  # Type 131 A 型改造芯片(稀有)
ALPHA_EQUIP_SHIELD_CHIP = 41003  # Type 133 C 型改造芯片, shield socket
ALPHA_EQUIP_TOTEM = 23517       # Type 139 未知图腾.R, AncientMyth slot 0x30..0x32
ALPHA_EQUIP_MINI = 17101        # Type 142 EX喷火龙, mini slot 0x36..0x41
ALPHA_EQUIP_INLAY_OK = 0
ALPHA_EQUIP_INLAY_INVALID = 1
ALPHA_EQUIP_INLAY_BAD_DIAMOND = 2
ALPHA_EQUIP_INLAY_FAILED = 3
ALPHA_EQUIP_UP_OK = 0
ALPHA_EQUIP_UP_INVALID = 1
ALPHA_EQUIP_UP_NO_ITEM = 2
ALPHA_EQUIP_UP_BAD_TYPE = 3
ALPHA_EQUIP_UP_BAD_SLOT = 4
ALPHA_EQUIP_UP_FAILED = 5
ALPHA_EQUIP_SWORD_ATTRS = [(101, 750), (103, 25)]
ALPHA_EQUIP_SHIELD_ATTRS = [(102, 7500), (104, 35)]
ALPHA_GER_TYPE = 38010          # 8-star super spirit in xml/supergeneral
ALPHA_GER_ATTR_ATTACK = 101     # copyAlphaData online attr 0x65
ALPHA_GER_ATTR_HP = 102         # copyAlphaData online attr 0x66
ALPHA_GER_ENORMOUS_MATERIAL_500 = 33115   # 38010 low material (+500 exp)
ALPHA_GER_ENORMOUS_MATERIAL_10000 = 33117  # 38010 high material (+10000 exp)
ALPHA_GER_ENORMOUS_WRONG_MATERIAL = 33118  # belongs to 38020
ALPHA_GER_ENORMOUS_MAX_LEVEL = 150
ALPHA_GER_ENORMOUS_MAX_EXP = 20232050
# cs_ger_intelligence_up_preview (0x2902) is {u64 gerUID}; 0x2903 must echo it.
CMD_GER_INTELLIGENCE_PREVIEW = 0x2902
# 批 0 成长确认：升级 0x28B6 -> 0x28B7、升星 0x28B8 -> 0x28B9.
CMD_GER_EAT = 0x28B6
CMD_GER_UP_RANK = 0x28B8
# 二转升星 (M18): 0x28F8 -> 0x28F9 {u8 status, [u64 gerUID] on status 1}.
CMD_GER_SECOND_UP_RANK = 0x28F8
# 二转换体 (M18): 0x28FC -> 0x28FD {u8 status}.
CMD_GER_SECOND_TRANSMIGRATION = 0x28FC
# 批量升星 (M18): 0x28FA -> 0x28FB {u8 status, [u64 gerUID] on status 1}.
CMD_GER_BATCH_UPRANK = 0x28FA
# 闪光升阶 (M18): 0x35E9 -> 0x35EA {u8 status, [u64 gerUID] on status 1}.
CMD_GER_PINKGER_UP_RANK = 0x35E9
# 闪光分支升阶 (M18): 0x35FD -> 0x35FE {u8 status, [u64 oldUID, u64 newUID]}.
CMD_GER_PINKGER_BRANCH_UP_RANK = 0x35FD
SC_GER_PINKGER_BRANCH_UP_RANK = 0x35FE
# 小百变怪换体 (M18): 0x47E7 -> 0x47E8 {u8 status}.
CMD_GER2_EXCHANGE = 0x47E7
# 水晶 (M18): info 0x533A -> 0x533B, uplevel 0x5335 -> 0x5336, uprank
# 0x5337 -> 0x5338. Requests {u64 gerUID} / {u8 type, u64 amount, u64 gerUID}.
CMD_GER_CRYSTAL_INFO = 0x533A
SC_GER_CRYSTAL_INFO = 0x533B
CMD_GER_CRYSTAL_UPLEVEL = 0x5335
SC_GER_CRYSTAL_UPLEVEL = 0x5336
CMD_GER_CRYSTAL_UPRANK = 0x5337
SC_GER_CRYSTAL_UPRANK = 0x5338
# 灵源装备额外属性 (M18): 0x60ED -> 0x60EE {u8 src, u64 id, u16 count,
# count x {u8 slot, u8 serverAttr, u32 value}}.
CMD_SOUL_EQUIP_EXTRA_Z_ATTR = 0x60ED
SC_SOUL_EQUIP_EXTRA_Z_ATTR = 0x60EE
# 资质确认 0x2900 -> 0x2901 {u8 status, [u64 uid, u8 lv, u64 exp]}
CMD_GER_UP_INTELLIGENCE = 0x2900
# 转生: conditions 0x27B7 -> 0x27B8 (7 x u32), confirm 0x27B5 -> 0x27B6 (u32).
CMD_ROLE_CAN_TRANSMIGRATION = 0x27B7
CMD_ROLE_DO_TRANSMIGRATION = 0x27B5
SC_ROLE_UPDATE_LEVEL = 0x277B
SC_ROLE_UPDATE_EXP = 0x277C
GER_INTELLIGENCE_ITEM = 20326   # 资质道具, ten per upgrade
GER_INTELLIGENCE_EXP_ITEM = 20327  # 资质经验道具 (+5000 万分比)
EXP_POTION_ITEM = 32128      # 经验果, the five the role is created with
CMD_BATTLE_PROGRESS = 0x27D9
CMD_BATTLE_INFO = 0x27DB
CMD_BATTLE_CHALLENGE = 0x27DE
CMD_ROLE_BUY_ENERGY = 0x2779
CMD_BATTLE_STAR_REWARD = 0x27E9
CMD_BATTLE_OBTAIN_BOSS_REWARD = 0x27F1
CMD_BATTLE_RESET_DUNGEON = 0x27EB
CMD_BATTLE_ELITE = 0x27FE
CMD_BATTLE_ELITE_GET = 0x2801
CMD_BATTLE_ELITE_REFRESH = 0x2803
CMD_BATTLE_DUNGEON_RAIDS = 0x27E6
CMD_DOJANG_INFO = 0x27F5
CMD_DOJANG_FIGHT = 0x27F7
CMD_DOJANG_HARVEST = 0x27F9
CMD_DOJANG_BUY = 0x27FB
# Tutorial state: 0x27A9 -> 0x27AA (u16), 0x2798 (u16, no reply), 0x27AB -> 0x27AC
# (u8 status). TK_TutorialManager keeps the value opaque; the client sends 189
# once the player skips the guide and reads it back on every login.
CMD_GUIDE_GET = 0x27A9
CMD_GUIDE_LOG = 0x2798
CMD_GUIDE_SET = 0x27AB
# Arena (M13): 0x2A31 is empty and 0x2A32 answers {u16 rank, u16 count, count x
# {u32 roleID, u8 isMale, u16 level, u8 title, string name, u128 fightPower,
# u16 rank, u32 head, u8 vip}, u16 bestRank}.
CMD_PVP_GET_LIST = 0x2A31
# cs_pvp_fight (0x2A34) is {u32 targetRoleID, u16 targetRank} and answers 0x2A35:
# u8 status, and on 1: u16 flag, structDatas, u16 newRank, u32 exp, u32 gold,
# u32 rewardGold.
CMD_PVP_FIGHT = 0x2A34
# Free fight (M13 13.6): 0x2A3B {u32 targetRoleID, u32 zoneOrZero} -> 0x2A3C
# {u8 status, status==1 ? structDatas}; 0x2A3D empty -> 0x2A3E {u32 needLv}.
CMD_PVP_FREE_FIGHT = 0x2A3B
CMD_PVP_GET_FREE_FIGHT_LEVEL = 0x2A3D
# PVP 前八战报 (M13 13.7): 0x2A36 empty -> 0x2A37 {u16 count, count x
# {string winner, string loser, u16 winnerRank, u16 unused, u64 uid, u32 time}};
# 0x2A39 {u64 uid} -> 0x2A3A {u8 status, status==1 ? structDatas}.
CMD_PVP_GET_FIRST_EIGHT_REPLAYS = 0x2A36
CMD_PVP_EIGHT_REPLAY = 0x2A39
# Shop: 0x29CD (no body) asks how many units of every goods the role bought,
# 0x29D0 is {u16 shopId, u16 goodsId, u16 num} and answers one status byte.
CMD_SHOP_BUY_NUM = 0x29CD
CMD_SHOP_BUY = 0x29D0
# 109 商店补齐 (TK_ShopManager / PM_ChargeInterface). cs_shop_encounter 0x29D6
# (empty) -> 0x29D7; cs_shop_refresh 0x29E0 {u16 shopId} -> 0x29E1; cs_shop_seed
# 0x29E7 (empty) -> 0x29E8; cs_shop_set_pay_type 0x29EC {u32,u32,u16 n,u32[]}
# -> 0x29ED (empty); cs_shop_family_limit_info 0x29E2 -> 0x29E3;
# cs_shop_family_lilmit_buy 0x29E4 {u8} -> 0x29E5; cs_role_newLimit_all 0x2657
# -> 0x2658; cs_activity_get_payExt_info 0x2EBC -> 0x2793 {u32 payInfoId}.
CMD_SHOP_ENCOUNTER = 0x29D6
CMD_SHOP_REFRESH = 0x29E0
CMD_SHOP_SEED = 0x29E7
CMD_SHOP_SET_PAY_TYPE = 0x29EC
CMD_SHOP_FAMILY_LIMIT_INFO = 0x29E2
CMD_SHOP_FAMILY_LIMIT_BUY = 0x29E4
CMD_ROLE_NEW_LIMIT_ALL = 0x2657
CMD_ACTIVITY_GET_PAY_EXT_INFO = 0x2EBC
SC_SHOP_ENCOUNTER = 0x29D7
SC_SHOP_REFRESH = 0x29E1
SC_SHOP_SEED = 0x29E8
SC_SHOP_SET_PAY_TYPE = 0x29ED
SC_SHOP_FAMILY_LIMIT_INFO = 0x29E3
SC_SHOP_FAMILY_LIMIT_BUY = 0x29E5
SC_ROLE_NEW_LIMIT_ALL = 0x2658
SC_ROLE_UPDATE_PAY_INFO = 0x2793
SHOP_MYSTERY_ID = 0x1A0A
SHOP_UNION_COIN_ID = 50000
SHOP_SEED_SHOP_ID = 0x1A14
SHOP_SEED_GOODS = [20050, 20051, 20052, 20053, 20054]
SHOP_UNION_REFRESH_COST = 50
SHOP_MYSTERY_REFRESH_COST = 50
# 分解炉 (115, ItemManager 0x2994/0x2997/0x2999/0x299B/0x299D). Rewards are
# reward-template rows: type 3 = badge, type 6 = packed (item_id << 16 | count).
CMD_ITEM_DECOMPOSE = 0x2994
CMD_ITEM_DECOMPOSE_BY_MONEY = 0x2997
CMD_ITEM_DECOMPOSE_AGAIN = 0x2999
CMD_ITEM_DECOMPOSE_BY_MONEY_COST = 0x299B
CMD_ITEM_DECOMPOSE_AGAIN_COST = 0x299D
SC_ITEM_DECOMPOSE = 0x2995
SC_ITEM_DECOMPOSE_BY_MONEY = 0x2998
SC_ITEM_DECOMPOSE_AGAIN = 0x299A
SC_ITEM_DECOMPOSE_BY_MONEY_COST = 0x299C
SC_ITEM_DECOMPOSE_AGAIN_COST = 0x299E
DECOMPOSE_POTION = 20036
DECOMPOSE_RESOLVE = 20037
DECOMPOSE_MAGIC_FRUIT = 20035
DECOMPOSE_MOON_STONE = 32106
DECOMPOSE_SOURCE_STONE = 34100
DECOMPOSE_DIAMOND_COST = 30
DECOMPOSE_MAX_FURNACE_ITEMS = 10
# 合成炉 (103, PM_ComposeInterface / PM_ComposeMgr). cs_combine_do 0x3391 is
# answered by 0x3392 sc_combine_fail {u8 code}; success is 0 and results arrive
# as out-of-band 0x3393 sc_combine_ger / 0x3394 sc_combine_equip pushes.
CMD_COMBINE_DO = 0x3391
SC_COMBINE_FAIL = 0x3392
SC_COMBINE_GER = 0x3393
SC_COMBINE_EQUIP = 0x3394
CMD_COMBINE_INFO = 0x3397
SC_COMBINE_INFO = 0x3398
CMD_COMBINE_MEGA_INFO = 0x3399
SC_COMBINE_MEGA_INFO = 0x339A
CMD_COMBINE_DO_MEGA = 0x339C
SC_COMBINE_DO_MEGA = 0x339D
CMD_COMBINE_DECOMPOSE_BIRDS = 0x339E
SC_COMBINE_DECOMPOSE_BIRDS = 0x339F
CMD_COMBINE_EVOLUTION = 0x33A0
SC_COMBINE_EVOLUTION = 0x33A1
CMD_GER_MIRROR_INFO = 0x28EF
SC_GER_MIRROR_INFO = 0x28F0
CMD_GER_MIRROR_CONVERT = 0x28F1
SC_GER_MIRROR_CONVERT = 0x28F2
CMD_GER_MIRROR_COMMIT = 0x28F3
SC_GER_MIRROR_COMMIT = 0x28F4
COMBINE_OK = 0
COMBINE_NIRVANA_BASE = 47150
COMBINE_NIRVANA_TARGET = 38060
COMBINE_NIRVANA_FRAGMENT = 22057
COMBINE_NIRVANA_COMPLETE = 22058
COMBINE_NIRVANA_STONE = 22056
# 扭蛋/宝箱商店 (TK_ShopManager): cs_box_shop_info 0x2EE7 lists the three cards
# {u16 id, u32 cost1, u32 cost10, u8 open, u32 discount, u32 endtime};
# cs_box_get_spirit_equip_count 0x2EEB returns nine u32 (currency items and
# costs); cs_box_free_info 0x2EEF returns the eight daily free counters;
# cs_box_free_open 0x2EF1 takes one free pull; cs_box_shop 0x2EE3 takes
# {u32 boxId, u8 mode} (0 item single, 1 diamond single, 2 diamond 10x,
# 4 item 10x). Both pull replies are {u8 status, on 1: u16 count, count x
# {u8 type, u32 value}} with types 6/7 packing id<<16|count.
CMD_BOX_SHOP = 0x2EE3
CMD_BOX_SHOP_INFO = 0x2EE7
CMD_BOX_GET_COUNT = 0x2EEB
CMD_BOX_FREE_INFO = 0x2EEF
CMD_BOX_FREE_OPEN = 0x2EF1
# 礼盒/一键开箱 (slice 2): 0x2EE1 {u16 itemId} -> 0x2EE2 and 0x2EED
# {u16 itemId, u32 count} -> 0x2EEE. Both replies are {u8 status, on 1: u16 n,
# n x {u8 type, u32 value}, u16 itemId}; status != 1 has just the status byte.
# 0x2EF4 (empty) -> 0x2EF5 is 9 x u32 (3 cards x 3 draw modes' refresh time).
CMD_BOX_ITEM = 0x2EE1
CMD_BOX_ITEM_MULTI = 0x2EED
CMD_BOX_SHOPBOXDETAIL = 0x2EF4
# 旧版扭蛋面板四条 (M27 legacy): 0x2EF6 view -> 0x2EF7, 0x2EF8 refresh -> 0x2EF9,
# 0x2EFA get -> 0x2EFB, 0x2EFC free_get -> 0x2EFD. view/refresh return the pending
# offer rows (view: status + rows; refresh: status + rows + u32 refreshTime) and
# get/free_get pay exactly those rows, answering a bare status byte.
CMD_BOX_SHOP_VIEW = 0x2EF6
CMD_BOX_SHOP_REFRESH = 0x2EF8
CMD_BOX_SHOP_GET = 0x2EFA
CMD_BOX_FREE_GET = 0x2EFC
# 传奇扭蛋 (PM_TicketInterface, M27 slice 8): info 0x2F00 -> 0x2F01 is
# {u16 costOne, u16 costTen}; shop 0x2EFE {u8 mode} -> 0x2EFF is the same
# {status, on 1: u16 count + count x {u8 type, u32 value}} shape as the other
# gachas. Success pre-pushes sc_role_update_ticket 0x27B3 {u32 ticket}.
CMD_BOX_TICKET_INFO = 0x2F00
CMD_BOX_TICKET_SHOP = 0x2EFE
SC_ROLE_UPDATE_TICKET = 0x27B3
TICKET_COST_ONE = 280
TICKET_COST_TEN = 2800
# 概率公示 (PM_RateManager): 0x5B69 -> 0x5B6B (classes), 0x5B6C -> 0x5B6F
# (groups + probability rows), 0x5B70 -> 0x5B71 (search; same group list shape
# after echoing {u16 count, u32 ids[], string keyword}).
CMD_RATE_INFO = 0x5B69
CMD_RATE_CLASS = 0x5B6C
CMD_RATE_SEARCH = 0x5B70
BOX_SPIRIT = 24001
BOX_SPIRIT_EQUIP = 24002
BOX_TRAINER_EQUIP = 24100
BOX_ITEM_SPIRIT = 20001
BOX_ITEM_SPIRIT_EQUIP = 20002
BOX_ITEM_TRAINER_EQUIP = 20039
BOX_ITEM_TYPE = 24
BOX_COIN_1000 = 21510
BOX_EQUIP_STAR1 = 11
BOX_SPIRIT_EGG_7 = 26
CMD_MAIL_UNREAD_NUM = 0x2C9C
CMD_MAIL_INFO = 0x2C89
CMD_MAIL_DRAW_REWARD = 0x2C8E
CMD_MAIL_DELETE = 0x2C90
CMD_MAIL_DRAW_ALL = 0x2CB6
CMD_MAIL_GRANT = 0xF004
CMD_ITEM_BAG = 0x2969
CMD_ITEM_USE = 0x2979
CMD_GER_POS_LIST = 0x28AB
CMD_GER_STANDUP = 0x28A7
SC_GER_STANDUP = 0x28A8
CMD_GER_MOVE_POS = 0x28A9
SC_GER_MOVE_POS = 0x28AA
CMD_GER_UNLOAD = 0x28ED
SC_GER_UNLOAD = 0x28EE
CMD_NANM_OPEN = 0x3071
CMD_NANM_FIGHT = 0x308F
CMD_NANM_LAST_INFO = 0x307B
CMD_NANM_LAST_INFO_IGNORE = 0x307C
CMD_NANM_LAST_INFO_WIN = 0x307D
CMD_NANM_GET_REWARD = 0x30A4
# cs_nanm_buff (0x3075) {u8 tier} -> 0x3076 {u8 echo, u8 status}; success pushes
# sc_nanm_buff_sync (0x3088) {u16 percent}, which is what moves 全体加攻+X%.
CMD_NANM_BUFF = 0x3075
CMD_NANM_BUFF_SYNC = 0x3088
CMD_MIRAGE_GERLIST = 0x4DBD
CMD_MIRAGE_STANDUP = 0x4DC1
CMD_MIRAGE_UNLOAD = 0x4DC3
CMD_MIRAGE_MOVE_POS = 0x4DC5
CMD_TRAINER_PROF_INFO = 0x40D9
CMD_TRAINER_PROF_UPLEVEL = 0x40DC
CMD_TRAINER_BATTLE_INFO = 0x410B
CMD_TRAINER_BATTLE_UPLEVEL = 0x410E
CMD_TRAINER_BATTLE_UNLOCK = 0x4110
# 新签到 (function type 818). 0x4206 -> 0x4207 has no status byte: it starts
# with u32 BirthDay, u32 SevenConDays, u32 HistroySignTotal, then a month list
# {u32 startTime, u32 signBitmap, u16 signedDays, u8 monthRewardClaimed}, then
# u8 TodaySignedMon, u32 LastMonSignDate, u16 monthRewardCount (plus its
# p_rewardValue rows), u16 LeftDrawCount, u16 PoolLv, u16 PoolLvUpLeftTimes and
# u32 ChipNum. 0x4208 -> 0x4209 is {u8 status, u16 n, n x p_rewardValue, u32
# chips}; status 2 is the client's 「已经签到过」 message.
CMD_DSIGN_INFO = 0x4206
CMD_DSIGN_SIGN = 0x4208
# cs_dSign_reSign (0x420A) {u32 monthStartTime, u16 day} -> 0x420B
# {u8 status, u16 n, n x p_rewardValue, u32 chips}; status 2 = 钻石不足,
# 3 = 已经补签过.
CMD_DSIGN_RESIGN = 0x420A
# Slice 3. 0x420C -> 0x420D is the 7-day box: {u8 status, u16 n, n x
# p_rewardValue} with no chips slot, and its parser returns on any status != 1.
# 0x420E -> 0x420F is the monthly box with the same shape but four statuses
# (1 paid, 2 已经领取, 3 没有该月信息, 4 签到天数不足最低奖励). 0x4210 -> 0x4211 is
# the 喂养 report: a single status byte.
CMD_DSIGN_SEVEN = 0x420C
CMD_DSIGN_MON = 0x420E
CMD_DSIGN_FEED = 0x4210
# Slice 4: 0x4212 cs_dSign_draw -> 0x4213 (pool draw), 0x4214
# cs_dSign_laohuji -> 0x4215 (slot machine), 0x4216 cs_dSign_convert_chip ->
# 0x4217 (diamond <-> chip exchange). See M15_DSIGN.md section 9.
CMD_DSIGN_DRAW = 0x4212
CMD_DSIGN_LAOHUJI = 0x4214
CMD_DSIGN_CONVERT = 0x4216
# 旧签到 (113, PM_DailyRewardDataManager): cs_sign_reward_info 0x50DD -> 0x50DE
# (no body) and cs_sign_reward 0x50E0 {u8 type, u8 signCount} -> 0x50E1.
CMD_SIGN_REWARD_INFO = 0x50DD
CMD_SIGN_REWARD = 0x50E0
# 任务 (M16): PM_TaskSystemInterface::cs_task_get_info @0x1bf99a4 (empty body)
# and cs_task_operate @0x1bf9a6c ({u8 op, u32 taskId}).
CMD_TASK_GET_INFO = 0x4E87
# 成长主线任务 (M16 slice 6, PM_SevenGrowManager): 0x4011 (empty) -> 0x4012
# {u32 taskID, u64 finish, u8 state} (always one row); 0x4013 {u32 taskID} ->
# 0x4014 {u8 status, [status == 1] u16 n + n x p_rewardValue}. Codes: 1 成功 /
# 2 任务不存在 / 3 已经领取 / 4 未完成 / 5 未开启.
CMD_MAINTASK_INFO = 0x4011
SC_MAINTASK_INFO = 0x4012
CMD_MAINTASK_DRAW = 0x4013
CMD_TASK_OPERATE = 0x4E89
# 查看他人信息 (M35): cs_ger_view_other 0x28B3 -> 0x28B4, cs_ger_view_other_dtl
# 0x28CA -> 0x28CB (shared by TK_TeamData and PM_SpriteKingInterface),
# cs_team_view_other 0x34D7 -> 0x34D8 and cs_team_view_other_dtl 0x34D9 -> 0x34DA.
CMD_GER_VIEW_OTHER = 0x28B3
CMD_GER_VIEW_OTHER_DTL = 0x28CA
CMD_TEAM_VIEW_OTHER = 0x34D7
CMD_TEAM_VIEW_OTHER_DTL = 0x34D9
# 图鉴收藏 (M17): 0x2D59 is empty and 0x2D54 takes one u8 tag (1..5).
CMD_GATHER_MANUAL_INFO = 0x2D59
CMD_GATHER_MANUAL_INFO_FOR_TAG = 0x2D54
CMD_GATHER_MANUAL_COLLECT_DRAW = 0x2D5B
# 宝典 (M20): cs_gerBook_info {u8 type, u8 1}, cs_gerBook_rank {u8 page},
# cs_gerBook_task (empty), cs_gerBook_commitTask {u16 task id}. Their reply ids
# are not request+1.
CMD_GER_BOOK_INFO = 0x5AA1
CMD_GER_BOOK_RANK = 0x5AA4
CMD_GER_BOOK_GER = 0x5AAD
CMD_GER_BOOK_TASK = 0x5AA7
CMD_GER_BOOK_COMMIT_TASK = 0x5AAA
CMD_GER_BOOK_TIME_LIMIT_INFO = 0x5AB6
CMD_GER_BOOK_TIME_LIMIT_RANK = 0x5AB8
CMD_GER_BOOK_RANK_REWARD = 0x5AAF
CMD_GER_BOOK_LIMIT_RANK_REWARD = 0x5ABC
CMD_GER_BOOK_ABILITY = 0x5AB2
# 家园 (batch 4's first self-built module). PM_HomeLandManager::onServerMsgRecv
# registers both replies as request+1.
CMD_HOME_INFO = 0x5141
SC_HOME_INFO = 0x5142
SC_HOME_TASK_INFO = 0x514C
SC_GER_POS_LIST = 0x28AC
CMD_HOME_BUILD = 0x5143
CMD_HOME_UP_STAGE = 0x5145
CMD_HOME_GET_FRIEND = 0x5149
CMD_HOME_TASK_INFO = 0x514B
CMD_HOME_TASK_OPERATE = 0x514D
CMD_HOME_BOUNTY_INFO = 0x5150
CMD_HOME_CIRRUS_INFO = 0x5152
CMD_HOME_CIRRUS_FIGHT = 0x5154
CMD_HOME_CIRRUS_OPERATE = 0x5156
CMD_HOME_EXCHANGE = 0x5159
SC_ROLE_UPDATE_HOMELAND = 0x279F
# 家园种植 (batch 4's second module). Reply ids: 0x4eed->0x4eee, 0x4ef3->0x4ef4,
# 0x4ef5->0x4ef6, 0x4ef7->0x4ef8 -- every reply is id+1 here, unlike 宝典.
CMD_HOMESTEAD_INFO = 0x4EED
CMD_HOMESTEAD_SEEDING = 0x4EF7
CMD_HOMESTEAD_HARVEST = 0x4EF5
CMD_HOMESTEAD_UPROOT = 0x4EF3
CMD_HOMESTEAD_ADD_ENERGY = 0x4EFF
CMD_HOMESTEAD_GET_LOG = 0x4F02
# 家园收尾 (A10-A14): friend home / unlock / guardian+mating / compose. Every
# pair below is request+1.
CMD_HOMESTEAD_FRIEND_INFO = 0x4EEF
CMD_HOMESTEAD_UNLOCK_MACHINE = 0x4EF1
CMD_HOMESTEAD_CHANGE_GER = 0x4EFA
CMD_HOMESTEAD_MATING = 0x4EFC
CMD_HOMESTEAD_FRIEND_LOG = 0x4F04
CMD_HOMESTEAD_COMPOSE = 0x4F09
CMD_HOMESTEAD_COMPOSE_LIST = 0x4F0B
SC_HOMESTEAD_ERROR = 0x4EEC
SC_HOMESTEAD_UPDATE_MACHINE = 0x4EF9
SC_HOMESTEAD_SYNC_MATING_COOL = 0x4F06
SC_HOMESTEAD_SYNC_GER = 0x4F07
# M53 HomeBoss: all pairs are request+1.
CMD_HOMEBOSS_INFO = 0x3D55
SC_HOMEBOSS_INFO = 0x3D56
CMD_HOMEBOSS_ATTACK = 0x3D59
SC_HOMEBOSS_ATTACK = 0x3D5A
CMD_HOMEBOSS_SELF = 0x3D5B
SC_HOMEBOSS_SELF = 0x3D5C
CMD_HOMEBOSS_BUY_TIMES = 0x3D5D
SC_HOMEBOSS_BUY_TIMES = 0x3D5E
CMD_HOMEBOSS_GET_REWARD = 0x3D5F
SC_HOMEBOSS_GET_REWARD = 0x3D60
HOME_BOSS_FIGHTS = 3
HOME_BOSS_MAX_TIMES = 3
HOME_BOSS_BUY_COSTS = [50, 80, 110]
HOME_BOSS_REWARD_ITEM = 32024
HOME_ERR_LEVEL = 3
HOME_ERR_ALREADY_UNLOCKED = 5
HOME_ERR_UNKNOWN_ROLE = 7
HOME_ERR_COOLING = 9
HOME_ERR_BAD_GER = 10
HOME_MATING_ADD = 10
# This server's ladders for the two slice-2 commands: adds per day, the harvest
# bonus one add buys (percent, rendered "%d%%" by the machine panel) and the log
# row type (1 = 收获 wording, 2 = the generic one).
HOME_ENERGY_PER_DAY = 3
HOME_ENERGY_PERCENT = 10
HOME_LOG_OTHER = 2
HOME_LOG_HARVEST = 1
HOME_SEED_ITEM = 30005        # xml/homeland Seeds/Seed[1], the coin seed
HOME_SEED_RIPE_SECONDS = 120  # kHomeSeedRipeSeconds, the server's own ladder
# sc_home_build answers this when the gold is short / the building is maxed.
HOME_BUILD_NO_GOLD = 2
HOME_BUILD_MAXED = 3
# The server's own ladder: 5000 * (level + 1) gold per level.
HOME_BUILD_GOLD_PER_LEVEL = 5000
# Server build ids are 1..8; 4 is 行政大厅 (see kHomeBuildLocalType).
HOME_BUILD_TEST_TYPE = 4
# 龙穴 (batch 4's third module). PM_DragonManager::onServerMsgRecv registers both
# replies as request+1: 0x3a0f -> 0x3a10, 0x3a11 -> 0x3a12.
CMD_DRAGON_INFO = 0x3A0F
CMD_DRAGON_WAR_INFO = 0x3A11
# The write half, also request+1: 报名 / 打岛 / 开箱 / 买次数 / 取消报名.
CMD_DRAGON_SIGN = 0x3A0D
CMD_DRAGON_ATTACK = 0x3A18
CMD_DRAGON_OPEN_BOX = 0x3A1C
CMD_DRAGON_BUY = 0x3A1F
CMD_DRAGON_UNREQUEST = 0x3A21
# 激活岛屿 / 角色详情 / 岛屿详情, all request+1. The last two are answered by
# client-side stubs (sc_carlos_relic_role_dlt @0x1368ca0 and
# sc_carlos_relic_island_detail @0x1369020 both return 1 without reading), so
# their replies are empty.
CMD_DRAGON_ACTIVE = 0x3A1A
CMD_DRAGON_ROLE_DTL = 0x3A25
CMD_DRAGON_ISLAND_DETAIL = 0x3A29
# Slice 5: 飞行/停止/聊天/历史聊天. cs_carlos_relic_talk 0x3a2b is answered by
# 0x3a2e (not +1), the other three keep the normal +1 pair.
CMD_DRAGON_MOVE = 0x3A14
CMD_DRAGON_MOVE_STOP = 0x3A16
CMD_DRAGON_TALK = 0x3A2B
CMD_DRAGON_GET_TALK = 0x3A2C
SC_DRAGON_TALK = 0x3A2E
# sc_carlos_relic_mov status: 2 shows 50000108; 0 is silent (accepted).
DRAGON_MOVE_OK = 0
DRAGON_MOVE_REFUSED = 2
# The caller's own PM_Carlos_Player row carries the 滑翔机 template (id 1,
# speed 60) from xml/item/megaaircraft and starts at the map spawn (300,420).
# Island rows carry their own map coordinates; DRAGON_TEST_ISLAND is slot 5.
DRAGON_AIRCRAFT_ID = 1
DRAGON_PLANE_SPEED = 60
DRAGON_PLANE_BLOOD = 100
DRAGON_PLANE_SPAWN_X = 300
DRAGON_PLANE_SPAWN_Y = 420
DRAGON_TEST_ISLAND_X = 480
DRAGON_TEST_ISLAND_Y = 600
# sc_carlos_relic_sign: 1 = 报名成功, 2 = 20000390 (已经报过), 3 = 50000119 (没有这个岛).
DRAGON_SIGN_OK = 1
DRAGON_SIGN_ALREADY = 2
DRAGON_SIGN_BAD_SLOT = 3
# sc_carlos_relic_attack only reads the payload for 1 (win) and 2 (lose); every
# other status is a message, which is what the refusals below use.
DRAGON_ATTACK_WIN = 1
DRAGON_ATTACK_LOSE = 2
DRAGON_ATTACK_NOT_SIGNED = 3
DRAGON_ATTACK_NO_ISLAND = 5
# sc_carlos_relic_open_reward_box: 1 = the reward list follows.
DRAGON_BOX_OK = 1
DRAGON_BOX_BAD = 0
# This server's ladders (neither xml/item/dragonmine nor dragonBox carries them).
DRAGON_BATTLES_PER_DAY = 3
DRAGON_BUY_MAX = 3
DRAGON_BUY_GOLD = 20000
DRAGON_BOX_GOLD = (50000, 20000, 10000)
DRAGON_BOX_RANK = 5
DRAGON_BOX_SLOTS = 3
DRAGON_ISLAND_MAX_HP = 100000
DRAGON_ISLAND_STATE_ACTIVE = 1
# gui_main_dragon.ccbi only owns five normal boss slots; PM_LayerDragonMain::init
# keys the island map by targID (1..5 normal, 6 大boss) and indexes the CCB arrays
# with key-1, so the wire carries six rows and targID == nature for all of them.
DRAGON_ACTIVE_ISLAND_ROWS = 6   # slots 1..5 + 大boss 6
DRAGON_NORMAL_ISLAND_SLOTS = 5
DRAGON_ZONE = 1
# The normal slot the write checks attack. It is the last normal slot so 28g's
# "every island is full" assertion can stay strict for the others on a second run
# against the same database (the shared pool keeps the damage).
DRAGON_TEST_ISLAND = 5
# 金币 per point of damage, and the three box payouts as multiples of the box's
# `quality` (5/4/3 in xml/item/dragonBox): 金币, 钻石, 徽章.
DRAGON_GOLD_PER_DAMAGE = 10
DRAGON_BOX_GOLD_PER_QUALITY = 1000
DRAGON_BOX_DIAMOND_PER_QUALITY = 10
DRAGON_BOX_BADGE_PER_QUALITY = 100

# 公会 (TK_UnionManager): loading-time info probe. 0x3405 -> 0x3406, and the wire
# flag 1 means "no union" (the client then starts cs_family_create_consume and
# cs_family_get_list). The reply is still a full PM_FamilyInfo::update.
# 110 联系GM (PM_FeedBackInterface, function type 0x6e). Both requests are
# normal +1 pairs: cs_role_suggest_open 0x2794 -> 0x2795 {u8 open}, and
# cs_role_suggest 0x2796 {string title, string content} -> 0x2797 {u8 status}
# where 0 means accepted (the client then stores FeedBackTime) and 1 refused.
CMD_ROLE_SUGGEST_OPEN = 0x2794
SC_ROLE_SUGGEST_OPEN = 0x2795
CMD_ROLE_SUGGEST = 0x2796
SC_ROLE_SUGGEST = 0x2797
CMD_FAMILY_INFO = 0x3405
# The four commands that close the loop, all answered with request+1:
#   cs_family_create 0x33fb (string name, u8 payWithDiamond) -> 0x33fc
#   cs_family_get_list 0x33f9 (u8 type, u16 start, u16 count) -> 0x33fa
#   cs_family_request_join 0x33fd (u32 familyID) -> 0x33fe
#   cs_family_leacve 0x340b (empty) -> 0x340c
# plus the cost probe 0x3409 -> 0x340a and the member page 0x3445 -> 0x3446.
CMD_FAMILY_CREATE = 0x33FB
CMD_FAMILY_GET_LIST = 0x33F9
CMD_FAMILY_CREATE_CONSUME = 0x3409
CMD_FAMILY_REQUEST_JOIN = 0x33FD
CMD_FAMILY_LEAVE = 0x340B
CMD_FAMILY_MEMBER_LIST = 0x3445
CMD_FAMILY_REQUEST_LIST = 0x340F
SC_FAMILY_REQUEST_LIST = 0x3410
CMD_FAMILY_GET_MEMBER_POWER = 0x3426
SC_FAMILY_GET_MEMBER_POWER = 0x3427
CMD_FAMILY_IMPEACH_LIST = 0x344C
SC_FAMILY_IMPEACH_LIST = 0x344D
# M38 公会管理写命令 (all request+1):
#   0x3407 kick {u32 roleID} -> 0x3408 {u8 status, on 0: u8 + family row}
#   0x340d change_notice {string} -> 0x340e {u8 status, on 0: u8 + string}
#   0x341d change_member_power {u32 roleID, u16 title} -> 0x341e {u8 status}
#   0x3434 owner_impeach {} -> 0x3435 {u8 status}
#   0x3438 change_slogan {string} -> 0x3439 {u8 status, on 0: u8 + string}
CMD_FAMILY_KICK = 0x3407
SC_FAMILY_KICK = 0x3408
CMD_FAMILY_CHANGE_NOTICE = 0x340D
SC_FAMILY_CHANGE_NOTICE = 0x340E
CMD_FAMILY_CHANGE_MEMBER_POWER = 0x341D
SC_FAMILY_CHANGE_MEMBER_POWER = 0x341E
CMD_FAMILY_OWNER_IMPEACH = 0x3434
SC_FAMILY_OWNER_IMPEACH = 0x3435
CMD_FAMILY_CHANGE_SLOGAN = 0x3438
SC_FAMILY_CHANGE_SLOGAN = 0x3439
# M39 公会申请/搜索/日志/邀请 (all request+1):
#   0x33ff cancel_join {u32 familyID} -> 0x3400 {u8 status, u8 flag, u32 familyID}
#   0x3401 agree_join {u32 roleID} -> 0x3402 {u8 status, on 0: u8 + family row}
#   0x3403 refuse_join {u32 roleID} -> 0x3404 {u8 status, on 0: u8}
#   0x3412 get_log_list {} -> 0x3413 empty body
#   0x341b search_by_family_name {raw bytes} -> 0x341c {u8 status, u16 n, n x summary}
#   0x3451 invite_request {u32 roleID} -> 0x3452 {u8 status}
CMD_FAMILY_CANCEL_JOIN = 0x33FF
SC_FAMILY_CANCEL_JOIN = 0x3400
CMD_FAMILY_AGREE_JOIN = 0x3401
SC_FAMILY_AGREE_JOIN = 0x3402
CMD_FAMILY_REFUSE_JOIN = 0x3403
SC_FAMILY_REFUSE_JOIN = 0x3404
CMD_FAMILY_GET_LOG_LIST = 0x3412
SC_FAMILY_GET_LOG_LIST = 0x3413
CMD_FAMILY_SEARCH_BY_NAME = 0x341B
SC_FAMILY_SEARCH_BY_NAME = 0x341C
CMD_FAMILY_INVITE_REQUEST = 0x3451
SC_FAMILY_INVITE_REQUEST = 0x3452
# M40 符石争夺 (PM_StoneWarData / PM_StoneWarInterface):
#   0x2a95 cs_stone_info (empty) -> 0x2a96
#   {u8 isopen, u32 protectEndTime, u16 restAttackTimes, u16 maxAttackTimes,
#    u32 nextRestTime, u16 restProtectTimes,
#    u16 count + count x (u32 targetID, u16 first, u16 second, u16 third,
#                         u16 fourth), u16 tenFightUnlockLv}
CMD_STONE_INFO = 0x2A95
SC_STONE_INFO = 0x2A96
# M41 装备升/降装 (ItemManager, adjacent request+1):
#   0x2971 cs_item_down_equip {u64 gerID, u8 pos} -> 0x2972
#   0x2973 cs_item_up_equip {u64 gerID, u8 pos, u64 itemUID, u64 oldGerID} -> 0x2974
CMD_ITEM_DOWN_EQUIP = 0x2971
SC_ITEM_DOWN_EQUIP = 0x2972
CMD_ITEM_UP_EQUIP = 0x2973
SC_ITEM_UP_EQUIP = 0x2974
# M41 一键换装 (0x2990 -> 0x2991):
#   request {u64 gerID, u8 mode} -> reply {u8 status}
CMD_ITEM_AUTO_UP_EQUIP = 0x2990
SC_ITEM_AUTO_UP_EQUIP = 0x2991
# M41 装备兑换 (0x29A2 -> 0x29A3):
#   request {u16 targetID, u16 count, count x u64 cost}
#   reply {u8 status}
CMD_ITEM_X_GET = 0x29A2
SC_ITEM_X_GET = 0x29A3
# M41 技能宝石合成 (0x5462 -> 0x5463):
#   request {u16 materialTypeID, u16 count} -> reply {u8 status}
CMD_DIAMOND_COMBINE = 0x5462
SC_DIAMOND_COMBINE = 0x5463
# M41 技能宝石批量合成 (0x5471 -> 0x5472):
#   request {u16 count, count x u64 itemUID} -> reply {u8 status}
CMD_DIAMOND_BATCH_COMBINE = 0x5471
SC_DIAMOND_BATCH_COMBINE = 0x5472
# M41 装备强化 (ItemManager, adjacent request+1):
#   0x297c cs_item_reinforce {u64 itemUID, u64 gerID}
#          -> 0x297d {u8 status, status==1: u64 itemUID, u16 level}
CMD_ITEM_REINFORCE = 0x297C
CMD_ITEM_ENCHANT = 0x299F
SC_ITEM_ENCHANT = 0x29A0
# M41 粉色装备升星 (0x5b0f -> 0x5b10):
#   request {u64 itemUID} -> reply {u8 status, status==0: u64 itemUID, u16 upStar}
CMD_ITEM_UP_STAR = 0x5B0F
SC_ITEM_UP_STAR = 0x5B10
# M41 装备升品 (0x2981 -> 0x2982):
#   request {u64 itemUID, u64 costUID, u64 itemGerID, u64 costGerID}
#   reply {u8 status, status==1: u64 itemUID, u64 costUID, u16 level, u8 rank}
CMD_ITEM_UP_RANK = 0x2981
SC_ITEM_UP_RANK = 0x2982
# M41 传奇装备锻造 (0x29ae -> 0x29af):
#   request {u64 itemUID, u64 itemGerID}
#   reply {u8 status, status==1: u64 itemUID, u16 newItemID}
CMD_ITEM_MAKE_LEGEND = 0x29AE
SC_ITEM_MAKE_LEGEND = 0x29AF
# M41 装备完美精炼 (0x29a6 -> 0x29a7):
#   request {u64 itemUID, u64 itemGerID, u16 count, count x u64 materialUID}
#   reply {u8 status, status==1: u8 newRank, u64 itemUID, u16 count,
#          count x u16 materialID}
CMD_ITEM_PFT_UPRANK = 0x29A6
SC_ITEM_PFT_UPRANK = 0x29A7
# M41 传奇锻造进阶 (0x29b0 -> 0x29b1):
#   request {u64 itemUID, u64 itemGerID}
#   reply {u8 status, status==1: u64 itemUID, u8 newLegendLevel}
CMD_LEGEND_UPRANK = 0x29B0
SC_LEGEND_UPRANK = 0x29B1
# M41 神赐锻造 (0x29b8 -> 0x29b9):
#   request {u64 itemUID, u64 itemGerID}
#   reply {u8 status, status==1: u64 itemUID, u16 newItemID}
CMD_ITEM_GOD_FORGE = 0x29B8
SC_ITEM_GOD_FORGE = 0x29B9
# M41 符文精炼升品 (0x29a8 -> 0x29a9):
#   request {u64 mainUID, u64 mainGerID, u64 costUID}
#   reply {u8 status, status==1: 38-byte ItemData record, u64 mainUID,
#          u64 costUID}
CMD_ITEM_STONE_UPRANK = 0x29A8
SC_ITEM_STONE_UPRANK = 0x29A9
# M41 符文传奇锻造 (0x29b2 -> 0x29b3):
#   request {u64 itemUID, u64 itemGerID}
#   reply {u8 status, status==1: u64 newUID, u64 oldUID, u8 pos, u64 gerID}
CMD_ITEM_STONE_LEGEND = 0x29B2
SC_ITEM_STONE_LEGEND = 0x29B3
# M41 粉色装备升品 (0x29b6 -> 0x29b7):
#   request {u64 itemUID, u64 itemGerID, u16 materialItemID, u32 materialCount}
#   reply {u8 status, status==1: u64 itemUID, u8 newRank, u32 rankOverTim}
CMD_ITEM_UP_RANK_PINK = 0x29B6
SC_ITEM_UP_RANK_PINK = 0x29B7
CMD_STONE_EAT = 0x2992
SC_STONE_EAT = 0x2993
# M41 宝物精炼 / 吞噬 (0x2989 -> 0x298a):
#   request {u64 itemUID, u64 itemGerID, u16 count, count x u64 materialUID}
#   reply {u8 status, status==1: u64 itemUID, u8 newRank, u16 newExp}
CMD_ITEM_EAT = 0x2989
SC_ITEM_EAT = 0x298A
# M41 装备退化 / 还原 (0x29a4 -> 0x29a5):
#   request {u64 itemUID, u64 itemGerID}
#   reply {u8 status, status==1: u16 rewardCount, rewardRows,
#          u64 itemUID, u8 newRank}
CMD_ITEM_DOWN_RANK = 0x29A4
SC_ITEM_DOWN_RANK = 0x29A5
SC_ITEM_REINFORCE = 0x297D
# M41 一键强化 (adjacent request+1):
#   0x297e cs_item_max_reinforce {u64 itemUID, u64 gerID}
#          -> 0x297f {u8 status, status==1: u64 itemUID, u16 count,
#                     count x u16 cumulative new level}
CMD_ITEM_MAX_REINFORCE = 0x297E
SC_ITEM_MAX_REINFORCE = 0x297F
# M41 精灵一键强化 (0x29ab -> 0x29ad):
#   request {u64 gerID, u8 mode} (mode 1 spirit gear, 2 trainer gear)
#   reply {u64 gerID, u8 status, u16 count, count x {u64 equipID,
#          u16 equipTypeID, u8 result, u16 count,
#          count x u16 level increment}}
CMD_ITEM_AUTO_MAX_REINFORCE_FOR_GER = 0x29AB
SC_ITEM_AUTO_MAX_REINFORCE_FOR_GER = 0x29AD
CMD_FAMILY_WORSHIP = 0x343A
SC_FAMILY_WORSHIP = 0x343B
CMD_FAMILY_WORSHIP_FIGHT = 0x343C
SC_FAMILY_WORSHIP_FIGHT = 0x343D
CMD_FAMILY_WORSHIP_INFO = 0x343E
SC_FAMILY_WORSHIP_INFO = 0x343F
SC_FAMILY_WORSHIP_SELF = 0x3440
SC_FAMILY_WORSHIP_REFRESH_FIGHT_REWARD = 0x3441
SC_FAMILY_WORSHIP_FAMILY = 0x3442
CMD_FAMILY_WORSHIP_LIMIT = 0x3443
SC_FAMILY_WORSHIP_LIMIT = 0x3444
# 聊天 (PM_TalkDataSource). cs_talk_world 0x3139 (u8 channel, string) -> 0x313a
# (u8 status); cs_talk_recent_list 0x3140 (u8 channel) -> 0x3141
# (u8 channel, u16 n, n x PM_TalkMessage). The history frame doubles as the
# broadcast: a send makes the server push the whole ring to every logged-in
# session, so the second account sees the line while sitting idle.
CMD_TALK_WORLD = 0x3139
CMD_TALK_LIST = 0x3140
SC_TALK_LIST = 0x3141
TALK_CHANNEL_WORLD = 1
TALK_CHANNEL_GUILD = 2
TALK_STATUS_OK = 0
TALK_STATUS_EMPTY = 2
TALK_STATUS_TOO_LONG = 3
TALK_STATUS_BAD_CHANNEL = 4
TALK_STATUS_NO_GUILD = 5
# 好友送体力 (TK_FriendManager). A friend is every other role row, so the list is
# the roster, and only the energy loop is implemented:
#   0x2db5 (u8 type) -> 0x2db6 u8 type, u16 n, n x PM_FriendRow, u8 已领, u8 上限
#   0x2ddd (u32 roleID) -> 0x2dde u8 status (1 = 送出), u32 roleID
#   0x2de0 (u16 n + n x u32) -> 0x2de1 u8 status (0 = 成功), u16 m + m x u32, u8 已领
#   0x2de5 (empty) -> 0x2de6 u8 status, u16 n + n x u32
#   0x2de3 (empty) -> 0x2de1 (the 一键领取 reuses the per-row frame)
CMD_FRIEND_GET_ADD_LIST = 0x2DBA
SC_FRIEND_GET_ADD_LIST = 0x2DBB
CMD_FRIEND_EXPLORE = 0x2DC8
SC_FRIEND_EXPLORE = 0x2DC9
CMD_TITLEBOSS_DISCOUNT_TICKET_INFO = 0x4895
SC_TITLEBOSS_DISCOUNT_TICKET_INFO = 0x4896
CMD_PUNCH_INFO = 0x5CF9
SC_PUNCH_INFO = 0x5CFA
CMD_FRIEND_GET_LIST = 0x2DB5
SC_FRIEND_GET_LIST = 0x2DB6
CMD_FRIEND_SEND_ENERGY = 0x2DDD
SC_FRIEND_SEND_ENERGY = 0x2DDE
CMD_FRIEND_GIVE_ENERGY = 0x2DE0
SC_FRIEND_GIVE_ENERGY = 0x2DE1
CMD_FRIEND_GIVE_ALL = 0x2DE3
CMD_FRIEND_SEND_ALL = 0x2DE5
SC_FRIEND_SEND_ALL = 0x2DE6
SC_FRIEND_SEND_ENERGY_ME = 0x2DDF
FRIEND_SEND_OK = 1
FRIEND_SEND_REFUSED = 2
FRIEND_SEND_NO_ROLE = 3
FRIEND_GIVE_OK = 0
FRIEND_ENERGY_PER_CLAIM = 5
FRIEND_ENERGY_LIMIT = 20
# sc_family_create / sc_family_request_join / sc_family_leacve status bytes.
FAMILY_CREATE_OK = 0
FAMILY_CREATE_ALREADY = 1
FAMILY_CREATE_BAD_NAME = 2
FAMILY_CREATE_NAME_TAKEN = 3
FAMILY_CREATE_NO_MONEY = 4
FAMILY_JOIN_OK = 0
FAMILY_JOIN_ALREADY = 1
FAMILY_LEAVE_OK = 0
FAMILY_TITLE_OWNER = 1
FAMILY_TITLE_VICE = 2
FAMILY_TITLE_MEMBER_REQUEST = 3
FAMILY_CHANGE_POWER_OK = 1
FAMILY_IMPEACH_OK = 1
# The create ladder this server quotes in 0x340a (no xml table carries it).
FAMILY_CREATE_COIN = 100000
FAMILY_CREATE_DIAMOND = 300
# 飞机战场 (PM_KarosManager): 0x39d7 -> 0x39d8 carries the plane ladder.
CMD_KAROS_INFO = 0x39D7
CMD_KAROS_PLANE_SELECT = 0x3A06
SC_KAROS_PLANE_SELECT = 0x3A07
CMD_KAROS_PLANE_CHANGE = 0x3A31
SC_KAROS_PLANE_CHANGE = 0x3A32
SC_KAROS_PLANE_STATE = 0x3A33
KAROS_PLANE_SELECT_OK = 0
KAROS_PLANE_SELECT_REJECTED = 1
KAROS_PLANE_CHANGE_OK = 1
KAROS_PLANE_CHANGE_NO_ITEM = 2
KAROS_PLANE_CHANGE_UNKNOWN_KEY = 3
KAROS_PLANE_CHANGE_OWNED = 4
KAROS_PLANE_PERMANENT_U32 = 0xFFFFFFFF
KAROS_KEY_PLANE11_7D = 20093
KAROS_KEY_PLANE8_PERM = 21040
KAROS_KEY_PLANE9_PERM = 20054
KAROS_RENTAL_7D = 7 * 24 * 3600
# 飞机装配/改装 (PM_PlaneEquipManager): 0x5b05/0x5b07/0x5b0b/0x5b0d -> +1.
CMD_PLANE_EQUIP = 0x5B05
SC_PLANE_EQUIP = 0x5B06
CMD_PLANE_DOWN_EQUIP = 0x5B07
SC_PLANE_DOWN_EQUIP = 0x5B08
CMD_PLANE_ITEM_EQUIP = 0x5B09
SC_PLANE_ITEM_EQUIP = 0x5B0A
CMD_PLANE_EQUIP_INFO = 0x5B0B
SC_PLANE_EQUIP_INFO = 0x5B0C
CMD_PLANE_EQUIP_COMPOSE = 0x5B0D
SC_PLANE_EQUIP_COMPOSE = 0x5B0E
PLANE_EQUIP_OK = 0
PLANE_EQUIP_REJECTED = 1
PLANE_EQUIP_COMPOSE_NO_GOLD = 2
PLANE_EQUIP_COMPOSE_INVALID = 3
PLANE_EQUIP_COMPOSE_NOT_ENOUGH = 4
PLANE_EQUIP_SLOTS = 4
PLANE_ITEM_A = 23201
PLANE_ITEM_B = 23202
PLANE_ITEM_C = 23203
PLANE_ITEM_D = 23204
PLANE_TARGET_A = 23301
PLANE_TARGET_B = 23302
PLANE_TARGET_C = 23303
PLANE_COMBINE_COST = 500000
# 专属装备 (PM_ExcluEquipManager): 0x27a0 flag -> 0x27a1 {u8 flag}; 0x2985
# level-up {u64 itemUID,u32 costID,u16 count} -> 0x2986 {u8 status}. Star 4/7
# sample ids: 34101 / 34401, energy stone 34100, add exp 10 per stone.
CMD_EXCLUE_EQUIP_FLAG = 0x27A0
SC_EXCLUE_EQUIP_FLAG = 0x27A1
CMD_EXCLUE_EQUIP_LEVELUP = 0x2985
SC_EXCLUE_EQUIP_LEVELUP = 0x2986
EXCLUE_EQUIP_OK = 0
EXCLUE_EQUIP_INVALID = 1
EXCLUE_EQUIP_NO_ITEM = 2
EXCLUE_EQUIP_NO_COST = 3
EXCLUE_EQUIP_MAX_LEVEL = 4
EXCLUE_EQUIP_FAILED = 5
EXCLUE_EQUIP_STAR4_ITEM = 34101
EXCLUE_EQUIP_STAR7_ITEM = 34401
EXCLUE_EQUIP_COST_ITEM = 34100
# 日常奖励面板 (TK_LayerDailyReward): 0x2af9 -> 0x2afa {u16 n, n x {u8 type,
# u8 value, u8 isGet}}; 0x2afd {u8 type} -> 0x2afe {u8 status[, u8 type,
# u8 value, u8 isGet]}. type 1 = title reward (reward_title row 0), type 2 =
# daily login reward (reward_daily row 1..30 then 31..90 loop).
CMD_DAILY_GET_LIST = 0x2AF9
SC_DAILY_GET_LIST = 0x2AFA
CMD_DAILY_DRAW = 0x2AFD
SC_DAILY_DRAW = 0x2AFE
DAILY_TYPE_TITLE = 1
DAILY_TYPE_DAILY = 2
DAILY_DRAW_OK = 1
DAILY_DRAW_INVALID = 2
DAILY_DRAW_ALREADY = 3
DAILY_DRAW_NO_CONFIG = 4
DAILY_DRAW_FAILED = 5
DAILY_TITLE_BADGE = 100
DAILY_DAY1_ITEMS = (20001, 20002)
DAILY_DAY1_COUNT = 3
DAILY_DAY1_BADGE = 1000
# Z 纯晶 (PM_ZEquipManager / PM_ZEquipRefine): 0x29c0 advance -> 0x29c1,
# 0x29c2 refine_attr and 0x29c4 refine share 0x29c3 {u8 status[, u64 itemUID,
# u16 n, n x (u8 idx, u8 serverAttr, u32 value), u8 oldSlot]}; 0x29c5 confirm
# -> 0x29c6 {u8 status}. 17401 赤金纯晶(普通) upgrades to 17501(稀有) with 5
# extra copies + 10,000,000 金币; refine costs 20134 x5 per roll (x10 = 50).
CMD_Z_EQUIP_ADVANCE = 0x29C0
SC_Z_EQUIP_ADVANCE = 0x29C1
CMD_Z_EQUIP_REFINE_ATTR = 0x29C2
CMD_Z_EQUIP_REFINE = 0x29C4
SC_Z_EQUIP_REFINE_ATTR = 0x29C3
CMD_Z_EQUIP_CONFIRM_ATTR = 0x29C5
SC_Z_EQUIP_CONFIRM_ATTR = 0x29C6
Z_EQUIP_ADVANCE_OK = 0
Z_EQUIP_ADVANCE_INVALID = 1
Z_EQUIP_ADVANCE_NO_MATERIAL = 2
Z_EQUIP_ADVANCE_NO_GOLD = 3
Z_EQUIP_ADVANCE_PENDING = 4
Z_EQUIP_ADVANCE_FAILED = 5
Z_EQUIP_ADVANCE_MALFORMED = 6
Z_EQUIP_REFINE_OK = 0
Z_EQUIP_REFINE_INVALID = 1
Z_EQUIP_REFINE_BAD_SLOT = 2
Z_EQUIP_REFINE_NO_MATERIAL = 3
Z_EQUIP_REFINE_FAILED = 4
Z_EQUIP_CONFIRM_OK = 0
Z_EQUIP_CONFIRM_INVALID = 1
Z_EQUIP_CONFIRM_FAILED = 2
Z_EQUIP_ATTR_SLOTS = 4
Z_EQUIP_ATTR_TYPES = frozenset(
    {37, 38, 39, 40, 41, 42, 57, 58, 43, 44, 45, 46, 47, 48, 59, 60})
Z_EQUIP_BASE_ITEM = 17401
Z_EQUIP_AIM_ITEM = 17501
Z_EQUIP_REFINE_ITEM = 20134
Z_EQUIP_REFINE_COST = 5
Z_EQUIP_ADVANCE_COPIES = 5
Z_EQUIP_ADVANCE_GOLD = 10_000_000
# Formation equipment (PM_FormationEquipManager): 0x46b7 refine_attr and 0x46b9
# refine share 0x46b8; 0x46ba confirm -> 0x46bb. Success/error statuses are
# shifted by one relative to Z-equip (1 success, 2 invalid item, 3 bad slot/
# pending, 4 material short, 5 failed; confirm 1/2/3).
CMD_FORMATION_EQUIP_REFINE_ATTR = 0x46B7
CMD_FORMATION_EQUIP_REFINE = 0x46B9
SC_FORMATION_EQUIP_REFINE_ATTR = 0x46B8
CMD_FORMATION_EQUIP_CONFIRM_ATTR = 0x46BA
SC_FORMATION_EQUIP_CONFIRM_ATTR = 0x46BB
FORMATION_EQUIP_OK = 1
FORMATION_EQUIP_INVALID = 2
FORMATION_EQUIP_BAD_SLOT = 3
FORMATION_EQUIP_NO_MATERIAL = 4
FORMATION_EQUIP_FAILED = 5
FORMATION_EQUIP_CONFIRM_OK = 1
FORMATION_EQUIP_CONFIRM_INVALID = 2
FORMATION_EQUIP_CONFIRM_FAILED = 3
FORMATION_EQUIP_ITEM_A = 14201  # 草灵石LV.2, SType 1, Star 2 -> 2 slots
FORMATION_EQUIP_REFINE_ITEM = 20325
FORMATION_EQUIP_REFINE_COST = 5
FORMATION_EQUIP_ATTR_SLOTS = 2
FORMATION_EQUIP_SLOT1_TYPES = frozenset({1, 7, 15, 3, 5, 21})
FORMATION_EQUIP_SLOT2_TYPES = frozenset({2, 8, 16, 4, 6, 22})
#   cs_carlos_sign 0x39d1 (empty) -> 0x39d2 (u8 status, u32 challengesLeft)
#   cs_carlos_attack 0x39e8 (u32 roleID, u32 serverID, u8 targetID) -> 0x39e9
#   cs_carlos_unrequest 0x39ff (empty) -> 0x3a00 (u8 status)
CMD_KAROS_SIGN = 0x39D1
CMD_KAROS_ATTACK = 0x39E8
CMD_KAROS_UNREQUEST = 0x39FF
KAROS_BATTLES_PER_DAY = 3
KAROS_BUY_MAX = 3
KAROS_PLANE_LEVEL = 1
# 飞机升阶/技能 (B4): 0x39d3 -> 0x39d4 u8 status (0 = success); 0x3a08 ->
# 0x3a09 u8 status (0 = success, then u8 pos + u32 useTime).
CMD_KAROS_PLANE_UPLEVEL = 0x39D3
CMD_KAROS_USE_PLANE_SKILL = 0x3A08
KAROS_UPLEVEL_OK = 0
KAROS_UPLEVEL_NO_RES = 2
KAROS_SKILL_OK = 0
KAROS_SKILL_INVALID = 2
KAROS_SKILL_PASSIVE = 3
KAROS_SKILL_COOLDOWN = 4
KAROS_SKILL_ITEM_HIDE_LV1 = 23101
KAROS_SKILL_ITEM_SHIELD_LV1 = 23102
KAROS_SKILL_ITEM_TIME_LV1 = 23106
KAROS_UPGRADE_1_GOLD = 5000000
KAROS_UPGRADE_1_DIAMOND = 1000
KAROS_AIRCRAFT_ID_2 = 2
KAROS_AIRCRAFT_SPEED_2 = 78
KAROS_SIGN_OK = 0
KAROS_SIGN_ALREADY = 5
KAROS_ATTACK_WIN = 1
KAROS_ATTACK_LOSE = 2
KAROS_ATTACK_NOT_SIGNED = 3
KAROS_ATTACK_BAD_TARGET = 5
KAROS_UNREQUEST_OK = 1
# xml/mineisland/mineresource row 2: 海洋之眼#2, resourcesize 1. The attack's
# targetID is this id (the client's PM_Carlos_Mine keeps it in a u8).
KAROS_TEST_MINE = 2
CMD_KAROS_WAR_BASE_INFO = 0x39DF
CMD_KAROS_SELF = 0x39E4
CMD_KAROS_BUY = 0x39D5
CMD_KAROS_OWN_MINE = 0x39EA
KAROS_BUY_PRICES = [100, 200, 300]
KAROS_BUY_OK = 0
KAROS_BUY_NO_DIAMOND = 1
KAROS_BUY_FULL = 2
KAROS_MINE_SPOTS = [(1, 120, 380), (2, 260, 460), (3, 400, 360), (4, 180, 220),
                    (5, 360, 160)]
KAROS_ATTACKER_POS = (120, 520)
KAROS_DEFENDER_POS = (460, 120)
KAROS_MINE_GAS = 3000
KAROS_WIN_NEED_RES = KAROS_MINE_GAS
KAROS_OWNER_MINE = 1
KAROS_PLANE_SPEED = 60
KAROS_PLANE_BLOOD = 100
KAROS_PLAYER_TYPE_ATTACKER = 1
CMD_KAROS_MOVE = 0x39E6
CMD_KAROS_MOVE_STOP = 0x39F1
SC_KAROS_SELF = 0x39E5
SC_KAROS_UPDATE = 0x39EC
KAROS_MOVE_OK = 0
KAROS_MOVE_REFUSED = 3
KAROS_MOVE_MINE = 3
KAROS_ORPHAN_MINE = 4  # 阿努比斯: flown to by the no-arrival-frame step
KAROS_GAS_PER_SECOND = 50
# The `fly` byte of a PM_Carlos_Player row is the aircraft template id of
# xml/item/megaaircraft.xml (1 = 滑翔机, speed 60), never a flight flag: the client
# resolves it through getAirCraftTempleteByID and dereferences the result.
KAROS_AIRCRAFT_ID = 1
CMD_KAROS_MINE_DETAIL = 0x39E2
# 飞机赛季排行榜: cs_carlos_rank_list 0x3a01 = u8 season (1 本赛季 / 2 上赛季),
# reply 0x3a02 = u8 status, u8 season, u32, u32, u16 n, n rows, one self row.
CMD_KAROS_RANK = 0x3A01
KAROS_RANK_SEASON_NOW = 1
KAROS_RANK_SEASON_LAST = 2
# B4 tail 3: remaining PM_KarosManager report/chat/season/reborn commands.
# 0x39f6 cs_carlos_talk -> 0x39fb is the only non-adjacent pair.
CMD_KAROS_ROLE_DTL = 0x39ED
SC_KAROS_ROLE_DTL = 0x39EE
CMD_KAROS_REPLAY = 0x39EF
SC_KAROS_REPLAY = 0x39F0
CMD_KAROS_TALK = 0x39F6
SC_KAROS_TALK = 0x39FB
CMD_KAROS_GET_TALK = 0x39F7
SC_KAROS_GET_TALK = 0x39F8
CMD_KAROS_GET_RANK = 0x39F9
SC_KAROS_GET_RANK = 0x39FA
CMD_KAROS_REBORN = 0x39FD
SC_KAROS_REBORN = 0x39FE
CMD_KAROS_SEASON_INFO = 0x3A04
SC_KAROS_SEASON_INFO = 0x3A05
KAROS_REBORN_OK = 1
KAROS_REPLAY_UNAVAILABLE = 2
# The move above goes (120, 520) -> (400, 360), i.e. 322 map units / 60 = 6 s of
# flight, and collection is measured in whole seconds.
KAROS_TRAVEL_WAIT = 7
KAROS_COLLECT_WAIT = 2
KAROS_GOLD_PER_DAMAGE = 10
KAROS_MINE_OWN_SECONDS = 60
BADGE_ITEM_ID = 20006
# Tab byte of the window's eight buttons -> xml/ger_handbook `label_id`.
GER_BOOK_TAB_TYPES = (2, 3, 4, 5, 6, 7, 0x47, 0x48)
# `status` of 0x5AAB: 0 = paid, 1/2 = message only.
GER_BOOK_CLAIM_OK = 0
GER_BOOK_CLAIM_NOT_COMPLETE = 1
GER_BOOK_CLAIM_UNKNOWN = 2
# This server's payout model (xml/ger_handbook_task has no reward column).
GER_BOOK_GOLD_PER_UNIT = 5000
GER_BOOK_DIAMOND_PER_UNIT = 10
GER_BOOK_SOURCE_CREATED = 30
# `u32` in every sc_gerBook_rank row: the zone the player is on, rendered as
# "[%d区]". One server process serves one zone, so every row says 1.
GER_BOOK_RANK_ZONE = 1
# Rows per sc_gerBook_rank page: the server's choice (the client's table scrolls
# whatever it is handed and the next-page button just asks for page+1).
GER_BOOK_RANK_PAGE_SIZE = 10
# Length of the 限时图册 season window (kGerBookLimitSeasonSeconds): one week.
GER_BOOK_LIMIT_SEASON_SECONDS = 7 * 86400
CMD_TASK_NOTIFY_CHANGE = 0x4E8C
CMD_REPLAY = 0xF003
EXP_POTION = 32128
FORMATION_GEM = 3503
FORMATION_GEM_POS = 33
# Port 12381 is the demo server the phone talks to; its database carries the
# curated state. Test scripts must never write there (that is how dozens of
# vsi*/guest_* roles ended up in data/pkq.db).
LIVE_PORT = 12381


def read_family_row(r: "Reader") -> dict:
    """Consume one PM_FamilyInfo::update row (no leading noUnion byte).

    Order from TK_UnionManager's decompiled `update`: familyID, name, level,
    createRoleID/Name, ownerRoleID/Name, curNum, activePoints, notice, member
    count + PM_FamilyMember::create rows, rank, createTime, familyScore,
    worldRank, slogan, u128 fightPower, crossRank, crossName.
    """
    row = {"familyID": r.u32(), "name": r.string(), "level": r.u16(),
           "createRole": r.u32(), "createName": r.string(),
           "ownerRole": r.u32(), "ownerName": r.string(),
           "curNum": r.u16(), "active": r.u32(), "notice": r.string()}
    row["members"] = [read_family_member_row(r) for _ in range(r.u16())]
    row["rank"] = r.u32()
    row["createTime"] = r.u32()
    row["score"] = r.u32()
    row["worldRank"] = r.u32()
    row["slogan"] = r.string()
    row["power"] = r.u128()
    row["crossRank"] = r.u32()
    row["crossName"] = r.string()
    return row


def read_family_member_row(r: "Reader") -> dict:
    """One PM_FamilyMember::create row (16 fields, 46 bytes + the name)."""
    return {"roleID": r.u32(), "name": r.string(), "contribution": r.u32(),
            "leftContributionTime": r.u32(), "userGoldTime": r.u32(),
            "title": r.u8(), "isMale": r.u8(), "online": r.u8(),
            "level": r.u16(), "power": r.u128(),
            "familyTitle": r.u8(), "joinTime": r.u32(),
            "weakContribution": r.u32(), "warShipTime": r.u8(),
            "headID": r.u32(), "offlineTime": r.u32()}


def read_family_summary_row(r: "Reader") -> dict:
    """One PM_FamilySummary::create row, the list row of 0x33fa."""
    return {"familyID": r.u32(), "name": r.string(), "ownerName": r.string(),
            "curNum": r.u16(), "level": r.u16(), "rank": r.u32(),
            "notice": r.string(), "isRequest": r.u8(), "ownerRole": r.u32(),
            "worldRank": r.u32(), "slogan": r.string(), "power": r.u128(),
            "score": r.u32(), "crossRank": r.u32(), "serverID": r.u16()}


def read_talk_row(r: "Reader") -> dict:
    """One PM_TalkMessage::read row, the body of 0x3141.

    Order from the decompiled read @0x1cf48c0, cross-checked against the
    getter offsets: u8 channel (+0x18), string roleName (+0x20), string
    message (+0x28), u8 roleTitle (+0x30), u64 timeStamp (+0x38), u32 roleID
    (+0x40), u8 familyTitle (+0x44), string familyName (+0x48), u32 head
    (+0x50), u8 isMail (+0x54), u8 vip (+0x55). The second string is the
    **message**, not familyName; `roleID` is a u32 here and `timeStamp` is
    Unix **seconds** (localtime + SocketClient::getServerTime()).
    """
    return {"channel": r.u8(), "roleName": r.string(), "text": r.string(),
            "roleTitle": r.u8(), "timestamp": r.u64(), "roleID": r.u32(),
            "familyTitle": r.u8(), "familyName": r.string(), "head": r.u32(),
            "isMail": r.u8(), "vip": r.u8()}


def read_explore_friend_row(r: "Reader") -> dict:
    """One parseExploreFriend row @0x1d7485c (shared by 0x2dbb / 0x2dc9)."""
    return {
        "roleID": r.u32(),
        "isMale": r.u8(),
        "level": r.u16(),
        "title": r.u8(),
        "name": r.string(),
        "fightPower": r.u128(),
        "logoutTime": r.u32(),
        "location": r.string(),
        "head": r.u32(),
        "canAdd": r.u8(),
    }


def friend_add_list(client: "Client") -> tuple[int, list[dict], bool]:
    """cs_friend_get_add_list (0x2DBA, empty) -> 0x2DBB parseExploreFriend.

    TK_FriendManager::parseExploreFriend @0x1d7485c reads `u16 n` then n rows
    of {u32 roleID, u8 isMale, u16 level, u8 title, string name, u128
    fightPower, u32 logoutTime, string location, u32 head, u8 canAdd}.
    """
    reply = client.call(CMD_FRIEND_GET_ADD_LIST)
    assert reply.cmd == SC_FRIEND_GET_ADD_LIST, hex(reply.cmd)
    r = Reader(reply.payload)
    count = r.u16()
    rows = [read_explore_friend_row(r) for _ in range(count)]
    return count, rows, r.pos == len(r.data)


def read_discount_ticket_row(r: "Reader") -> dict:
    """One discount ticket row read by sc_titleboss_discount_ticket_info."""
    return {
        "ticketID": r.u64(),
        "dataID": r.u32(),
        "flag": r.u32(),
        "field3": r.u32(),
        "field4": r.u32(),
        "state": r.u8(),
    }


def punch_info(
        client: "Client") -> tuple[int, int, int, list[dict], list[dict], bool]:
    """cs_punch_info (0x5CF9, empty) -> 0x5CFA.

    PM_PunchManager::sc_punch_info @0x1c94858 reads `u32 startTime, u32
    endTime, u8 fightCount, u16 n1 + {u64 roleID} rows, u16 n2 +
    {u32 monsterID, u8 p1, u8 p2, u8 visible} rows`.
    """
    reply = client.call(CMD_PUNCH_INFO)
    assert reply.cmd == SC_PUNCH_INFO, hex(reply.cmd)
    r = Reader(reply.payload)
    start_time = r.u32()
    end_time = r.u32()
    fight_count = r.u8()
    rank_count = r.u16()
    ranks = [{"roleID": r.u64()} for _ in range(rank_count)]
    icon_count = r.u16()
    icons = [{
        "monsterID": r.u32(),
        "p1": r.u8(),
        "p2": r.u8(),
        "visible": r.u8(),
    } for _ in range(icon_count)]
    return start_time, end_time, fight_count, ranks, icons, r.pos == len(r.data)


def titleboss_discount_ticket_info(
        client: "Client", selector: int = 0) -> tuple[int, list[dict], list[dict], bool]:
    """cs_titleboss_discount_ticket_info (0x4895, u32) -> 0x4896.

    PM_ThemeBossManager::sc_titleboss_discount_ticket_info @0x1d05310 reads a
    u32 scalar followed by two u16-counted lists of six-field ticket rows.
    """
    reply = client.call(CMD_TITLEBOSS_DISCOUNT_TICKET_INFO,
                        struct.pack(">I", selector))
    assert reply.cmd == SC_TITLEBOSS_DISCOUNT_TICKET_INFO, hex(reply.cmd)
    r = Reader(reply.payload)
    scalar = r.u32()
    active_count = r.u16()
    active = [read_discount_ticket_row(r) for _ in range(active_count)]
    used_count = r.u16()
    used = [read_discount_ticket_row(r) for _ in range(used_count)]
    return scalar, active, used, r.pos == len(r.data)


def friend_explore(client: "Client", query: str) -> tuple[int, list[dict], bool]:
    """cs_friend_explore (0x2DC8, SerBuffer::Write string) -> 0x2DC9.

    The client's TK_FriendManager::cs_friend_explore @0x1d72cf0 writes the
    string with SerBuffer::Write (u16 length + bytes). sc_friend_explore
    @0x1d74da0 parses the same parseExploreFriend row list as 0x2DBB.
    """
    query_bytes = query.encode()
    body = struct.pack(">H", len(query_bytes)) + query_bytes
    reply = client.call(CMD_FRIEND_EXPLORE, body)
    assert reply.cmd == SC_FRIEND_EXPLORE, hex(reply.cmd)
    r = Reader(reply.payload)
    count = r.u16()
    rows = [read_explore_friend_row(r) for _ in range(count)]
    return count, rows, r.pos == len(r.data)


def read_friend_row(r: "Reader") -> dict:
    """One PM_FriendRow, the 22 fields TK_FriendManager::parseFriend @0x1d722a8
    reads: u32 roleID, u8 isMale, u16 level, u8 title, string name, u128
    fightPower (two u64), u32 logoutTime, string location, u32 head, u32
    matingCoolSecond, u32 monsterTID, u16 rank, u8 canGiveEnergy, u8
    canSendEnergy (2 = 今天送过), u32 sendTime, u32 beginGold/endGold/
    beginBadge/endBadge, u16 chapterID, u32 monsterSkin, u16 titleID.
    """
    row = {"roleID": r.u32(), "isMale": r.u8(), "level": r.u16(), "title": r.u8(),
           "name": r.string()}
    row["fightPower"] = (r.u64() << 64) | r.u64()
    row["logoutTime"] = r.u32()
    row["location"] = r.string()
    row["head"] = r.u32()
    row["matingCoolSecond"] = r.u32()
    row["monsterTID"] = r.u32()
    row["rank"] = r.u16()
    row["canGiveEnergy"] = r.u8()
    row["canSendEnergy"] = r.u8()
    row["sendTime"] = r.u32()
    row["beginGold"] = r.u32()
    row["endGold"] = r.u32()
    row["beginBadge"] = r.u32()
    row["endBadge"] = r.u32()
    row["chapterID"] = r.u16()
    row["monsterSkin"] = r.u32()
    row["titleID"] = r.u16()
    return row


def read_karos_rank_row(r: "Reader") -> dict:
    """One PM_Carlos_RankData row of sc_carlos_rank_list 0x3a02.

    Field order from PM_Carlos_RankData::create @0x140ef58 (14 fields). The frame
    carries `u16 n` rows plus one extra row that is always the caller, so callers
    read n rows and then one more without a length prefix.
    """
    return {
        "role_id": r.u32(),
        "name": r.string(),
        "isMale": r.u8(),
        "head": r.u32(),
        "title": r.u8(),
        "level": r.u16(),
        "score": r.u64(),
        "win": r.u32(),
        "fail": r.u32(),
        "equal": r.u32(),
        "rank": r.u32(),
        "server": r.u32(),
        "plane": r.u8(),
        "vip": r.u8(),
    }


def read_karos_talk_row(r: "Reader") -> dict:
    """PM_Carlos_Talk::create @0x140e5f0: u32 roleID, string name, string data,
    u8 ext."""
    return {"role_id": r.u32(), "name": r.string(), "text": r.string(),
            "ext": r.u8()}


def read_karos_rank_dtl_row(r: "Reader") -> dict:
    """PM_Carlos_Rank_Dtl::create @0x140e2e8: u32 roleID, u32 serverID,
    u16 level, u16 get, u16 score, u16 kill, string name, u8 type."""
    return {"role_id": r.u32(), "server": r.u32(), "level": r.u16(),
            "get": r.u16(), "score": r.u16(), "kill": r.u16(),
            "name": r.string(), "type": r.u8()}


def read_karos_info(r: "Reader") -> dict:
    """PM_KarosManager::sc_carlos_info @0x140ecf8.

    u16 canBattleTime, u16 curBuyTimes, u16 buyLeft, u16 planeLevel,
    u16 n + n x u32 buy prices, u32 winNeedRes, u8 punishState, u32 punishTime.

    The u32 list is **not** a mine list: it fills PM_KarosManager+0x100, which
    getNeedGold(getCurBuyTimes) indexes with the buy counter, so it is the ladder
    the 买次数 button prints and charges (PM_LayerKarosSign::onAddClick).
    """
    info = {"battles": r.u16(), "curBuy": r.u16(), "buyLeft": r.u16(),
            "plane": r.u16()}
    info["prices"] = [r.u32() for _ in range(r.u16())]
    info["winNeed"] = r.u32()
    info["punishState"] = r.u8()
    info["punishTime"] = r.u32()
    return info


def read_plane_equip_info(r: "Reader") -> dict:
    """0x5b0c sc_plane_equip_info: u16 planes, then per plane u16 planeID,
    u16 slotCount and slotCount x {u8 slot, u8 state, u64 itemUID}."""
    out = {}
    for _ in range(r.u16()):
        plane_id = r.u16()
        slots = []
        for _ in range(r.u16()):
            slots.append((r.u8(), r.u8(), r.u64()))
        out[plane_id] = slots
    return out


def read_equip_record(r: "Reader") -> dict:
    """One ItemData::ReadFromEquipSteam(b=0) record (49 bytes + attributes)."""
    rec = {
        "uid": r.u64(), "item_id": r.u16(), "level": r.u16(), "rank": r.u8(),
        "ger_id": r.u64(), "pos": r.u8(), "rank_over_tim": r.u32(),
        "exp": r.u32(), "enchant_type": r.u8(), "enchant_level": r.u8(),
        "legend_level": r.u8(), "up_star": r.u16(),
    }
    rec["attrs"] = [(r.u8(), r.u8(), r.u32()) for _ in range(r.u16())]
    rec["mini_nature"] = r.u16()
    rec["mini_level"] = r.u16()
    rec["mini_exp"] = r.u64()
    return rec


def read_plane_item_equip(r: "Reader") -> list[dict]:
    """0x5b0a sc_plane_item_equip: same payload as 0x296d sc_item_equip."""
    return [read_equip_record(r) for _ in range(r.u16())]


def exclue_equip_flag(client: "Client") -> tuple[int, bool]:
    """cs_exclue_equip_flag (0x27a0) -> 0x27a1 {u8 flag}."""
    reply = client.call(CMD_EXCLUE_EQUIP_FLAG)
    assert reply.cmd == SC_EXCLUE_EQUIP_FLAG, hex(reply.cmd)
    r = Reader(reply.payload)
    return r.u8(), r.pos == len(r.data)


def exclue_equip_levelup(client: "Client", item_uid: int, cost_id: int,
                         count: int) -> tuple[int, bool]:
    """cs_exclue_equip_levelup (0x2985) -> 0x2986 {u8 status}."""
    reply = client.call(CMD_EXCLUE_EQUIP_LEVELUP,
                        struct.pack(">QIH", item_uid, cost_id, count))
    assert reply.cmd == SC_EXCLUE_EQUIP_LEVELUP, hex(reply.cmd)
    r = Reader(reply.payload)
    return r.u8(), r.pos == len(r.data)


def read_daily_reward_list(
        client: "Client") -> tuple[list[tuple[int, int, int]], bool]:
    """cs_daily_get_list (0x2af9) -> 0x2afa {u16 n, n x (u8 type, value, isGet)}."""
    reply = client.call(CMD_DAILY_GET_LIST)
    assert reply.cmd == SC_DAILY_GET_LIST, hex(reply.cmd)
    r = Reader(reply.payload)
    rows = [(r.u8(), r.u8(), r.u8()) for _ in range(r.u16())]
    return rows, r.pos == len(r.data)


def daily_draw(
        client: "Client", reward_type: int
) -> tuple[int, tuple[int, int, int] | None, bool]:
    """cs_daily_draw (0x2afd) -> 0x2afe. Success carries (type, value, isGet)."""
    reply = client.call(CMD_DAILY_DRAW, struct.pack(">B", reward_type))
    assert reply.cmd == SC_DAILY_DRAW, hex(reply.cmd)
    r = Reader(reply.payload)
    status = r.u8()
    data = None
    if status == DAILY_DRAW_OK:
        data = (r.u8(), r.u8(), r.u8())
    return status, data, r.pos == len(r.data)


def bag_z_attrs(client: "Client") -> dict[int, list[tuple[int, int, int]]]:
    """item id -> (slot, serverAttrType, value) rows from the full bag."""
    r = Reader(client.call(CMD_ITEM_BAG).payload)
    r.u16(); r.u16()
    out: dict[int, list[tuple[int, int, int]]] = {}
    for _ in range(r.u16()):
        r.u64()
        item_id = r.u16()
        r.u16(); r.u8(); r.u32(); r.u32(); r.u32()
        r.u8(); r.u8(); r.u8(); r.u16()
        attrs = [(r.u8(), r.u8(), r.u32()) for _ in range(r.u16())]
        skills = [(r.u16(), r.u64()) for _ in range(r.u16())]
        assert not skills, f"unexpected item skills {skills}"
        r.u16(); r.u16(); r.u64()
        out[item_id] = attrs
    assert r.pos == len(r.data), "sc_item_bag trailing bytes"
    return out


def parse_z_equip_refine_reply(
        client: "Client", cmd: int, payload: bytes
) -> tuple[int, tuple[int, list[tuple[int, int, int]], int] | None, bool]:
    reply = client.call(cmd, payload)
    assert reply.cmd == SC_Z_EQUIP_REFINE_ATTR, hex(reply.cmd)
    r = Reader(reply.payload)
    status = r.u8()
    data = None
    if status == Z_EQUIP_REFINE_OK:
        uid = r.u64()
        rows = [(r.u8(), r.u8(), r.u32()) for _ in range(r.u16())]
        slot = r.u8()
        data = (uid, rows, slot)
    return status, data, r.pos == len(r.data)


def zequip_refine_attr(
        client: "Client", item_uid: int
) -> tuple[int, tuple[int, list[tuple[int, int, int]], int] | None, bool]:
    """cs_zequip_refine_attr (0x29c2) -> 0x29c3."""
    return parse_z_equip_refine_reply(
        client, CMD_Z_EQUIP_REFINE_ATTR, struct.pack(">Q", item_uid))


def zequip_refine(
        client: "Client", item_uid: int, slot: int, count: int
) -> tuple[int, tuple[int, list[tuple[int, int, int]], int] | None, bool]:
    """cs_zequip_refine (0x29c4) -> 0x29c3."""
    return parse_z_equip_refine_reply(
        client, CMD_Z_EQUIP_REFINE, struct.pack(">QBB", item_uid, slot, count))


def zequip_confirm_attr(
        client: "Client", item_uid: int, choice: int) -> tuple[int, bool]:
    """cs_zequip_confirm_attr (0x29c5) -> 0x29c6 {u8 status}."""
    reply = client.call(CMD_Z_EQUIP_CONFIRM_ATTR,
                        struct.pack(">QB", item_uid, choice))
    assert reply.cmd == SC_Z_EQUIP_CONFIRM_ATTR, hex(reply.cmd)
    r = Reader(reply.payload)
    return r.u8(), r.pos == len(r.data)


def zequip_advance(
        client: "Client", item_uid: int, cost_uids: list[int],
        ger_id: int = 0) -> tuple[int, bool]:
    """cs_zequip_advance (0x29c0) -> 0x29c1 {u8 status}."""
    body = struct.pack(">QH", item_uid, len(cost_uids))
    body += b"".join(struct.pack(">Q", uid) for uid in cost_uids)
    body += struct.pack(">Q", ger_id)
    reply = client.call(CMD_Z_EQUIP_ADVANCE, body)
    assert reply.cmd == SC_Z_EQUIP_ADVANCE, hex(reply.cmd)
    r = Reader(reply.payload)
    return r.u8(), r.pos == len(r.data)


def parse_formation_equip_refine_reply(
        client: "Client", cmd: int, payload: bytes
) -> tuple[int, tuple[int, list[tuple[int, int, int]], int] | None, bool]:
    reply = client.call(cmd, payload)
    assert reply.cmd == SC_FORMATION_EQUIP_REFINE_ATTR, hex(reply.cmd)
    r = Reader(reply.payload)
    status = r.u8()
    data = None
    if status == FORMATION_EQUIP_OK:
        uid = r.u64()
        rows = [(r.u8(), r.u8(), r.u32()) for _ in range(r.u16())]
        slot = r.u8()
        data = (uid, rows, slot)
    return status, data, r.pos == len(r.data)


def formationequip_refine_attr(
        client: "Client", item_uid: int
) -> tuple[int, tuple[int, list[tuple[int, int, int]], int] | None, bool]:
    """cs_formationequip_refine_attr (0x46b7) -> 0x46b8."""
    return parse_formation_equip_refine_reply(
        client, CMD_FORMATION_EQUIP_REFINE_ATTR, struct.pack(">Q", item_uid))


def formationequip_refine(
        client: "Client", item_uid: int, slot: int, count: int
) -> tuple[int, tuple[int, list[tuple[int, int, int]], int] | None, bool]:
    """cs_formationequip_refine (0x46b9) -> 0x46b8."""
    return parse_formation_equip_refine_reply(
        client, CMD_FORMATION_EQUIP_REFINE,
        struct.pack(">QBB", item_uid, slot, count))


def formationequip_confirm_attr(
        client: "Client", item_uid: int, choice: int) -> tuple[int, bool]:
    """cs_formationequip_confirm_attr (0x46ba) -> 0x46bb {u8 status}."""
    reply = client.call(CMD_FORMATION_EQUIP_CONFIRM_ATTR,
                        struct.pack(">QB", item_uid, choice))
    assert reply.cmd == SC_FORMATION_EQUIP_CONFIRM_ATTR, hex(reply.cmd)
    r = Reader(reply.payload)
    return r.u8(), r.pos == len(r.data)


def read_karos_plane_state(r: "Reader") -> dict:
    """0x3a33 sc_carlos_plane_state: u16 n + n x {u8 planeID, u32 validTime},
    then u8 specialDisplayType. u32 0xFFFFFFFF is the -1 permanent sentinel the
    client stores in its std::map<signed char,int>."""
    entries = [(r.u8(), r.u32()) for _ in range(r.u16())]
    special = r.u8()
    return {"entries": entries, "special": special}


def read_carlos_mine_row(r: "Reader") -> dict:
    """PM_Carlos_Mine::update @0x140dc28: 27 bytes, positions divided by 10."""
    return {"targID": r.u8(), "owner": r.u8(), "attackerNum": r.u8(),
            "defenderNum": r.u8(), "gas": r.u32(), "nowGas": r.u32(),
            "aGas": r.u32(), "dGas": r.u32(), "ownSec": r.u32(),
            "posX": r.u16() // 10, "posY": r.u16() // 10}


def read_carlos_mine_part(r: "Reader") -> dict:
    """PM_Carlos_Mine::updatePart: the row above minus its leading targID."""
    return {"owner": r.u8(), "attackerNum": r.u8(), "defenderNum": r.u8(),
            "gas": r.u32(), "nowGas": r.u32(), "aGas": r.u32(), "dGas": r.u32(),
            "ownSec": r.u32(), "posX": r.u16() // 10, "posY": r.u16() // 10}


def read_carlos_player_part(r: "Reader") -> dict:
    """PM_Carlos_Player::updatePart: the row above minus roleID/serverID."""
    part = {"startX": r.u16() // 10, "startY": r.u16() // 10,
            "endX": r.u16() // 10, "endY": r.u16() // 10,
            "fly": r.u8(), "type": r.u8(), "targetID": r.u8(), "blood": r.u8(),
            "rebornSec": r.u32(), "name": r.string(), "startSec": r.u32(),
            "power": r.u128(), "level": r.u16(), "speed": r.u16() // 10}
    part["attrs"] = [(r.u32(), r.u32()) for _ in range(r.u16())]
    return part


def read_karos_update(payload: bytes) -> dict:
    """sc_carlos_update @0x14126b0: players (keyed) then mines (keyed)."""
    r = Reader(payload)
    players = []
    for _ in range(r.u16()):
        row = {"roleID": r.u32(), "serverID": r.u32()}
        row.update(read_carlos_player_part(r))
        players.append(row)
    mines = []
    for _ in range(r.u16()):
        row = {"targID": r.u8()}
        row.update(read_carlos_mine_part(r))
        mines.append(row)
    return {"players": players, "mines": mines,
            "done": r.pos == len(r.data)}


def read_karos_skill_row(r: "Reader") -> dict:
    """PM_Carlos_BaseSkill::update @0x140cc98: 9 bytes."""
    return {"pos": r.u8(), "skill_id": r.u16(), "use_time": r.u32(),
            "cd": r.u16()}


def read_karos_self(r: "Reader") -> tuple[dict, list[dict]]:
    """sc_carlos_self @0x140b8ac: one PM_Carlos_Player row + u16 skills."""
    plane = read_carlos_player_row(r)
    skills = [read_karos_skill_row(r) for _ in range(r.u16())]
    return plane, skills


def read_carlos_player_row(r: "Reader") -> dict:
    """PM_Carlos_Player::update @0x140c860: 16 fields plus the u32/u32 table."""
    row = {"roleID": r.u32(), "serverID": r.u32(),
           "startX": r.u16() // 10, "startY": r.u16() // 10,
           "endX": r.u16() // 10, "endY": r.u16() // 10,
           "fly": r.u8(), "type": r.u8(), "targetID": r.u8(), "blood": r.u8(),
           "rebornSec": r.u32(), "name": r.string(), "startSec": r.u32(),
           "power": r.u128(), "level": r.u16(), "speed": r.u16() // 10}
    row["attrs"] = [(r.u32(), r.u32()) for _ in range(r.u16())]
    return row


def read_karos_war_info(r: "Reader") -> dict:
    """PM_KarosManager::sc_carlos_war_base_info @0x14134e0."""
    info = {"status": r.u8(), "end": r.u32(),
            "aPos": (r.u16() // 10, r.u16() // 10),
            "dPos": (r.u16() // 10, r.u16() // 10)}
    info["mines"] = [read_carlos_mine_row(r) for _ in range(r.u16())]
    info["players"] = [read_carlos_player_row(r) for _ in range(r.u16())]
    info["bombs"] = r.u16()
    return info


def read_fight_block(r: "Reader") -> dict:
    """The structDatas block: fighters, action stream, result byte."""
    block = {"fighters": []}
    for _ in range(r.u16()):
        block["fighters"].append({
            "uid": r.u64(), "type": r.u16(), "slot": r.u8(),
            "hp": r.u64(), "maxHp": r.u64(), "attack": r.u64(),
            "speed": r.u64(), "pos": r.u16(), "pos2": r.u16(),
            "camp": r.u8(), "_1": r.u8(), "_2": r.u8(),
            "harm": r.u32(), "extra": r.u64()})
    block["actions"] = read_fight_actions(r)
    block["win"] = r.u8()
    return block


def read_reward_blob(r: "Reader") -> dict:
    """TK_RewardData::init @0x1e2c97c: five u32, item rows, ger rows."""
    out = {"coin": r.u32(), "role_exp": r.u32(), "ger_exp": r.u32(),
           "gold": r.u32(), "reputation": r.u32(), "items": [], "gers": []}
    for _ in range(r.u16()):
        out["items"].append({"type_id": r.u16(), "level": r.u16(),
                             "rank": r.u8(), "num": r.u16()})
    for _ in range(r.u16()):
        # p_ger_view stores its words verbatim and the client reads typeID from
        # the third word (+4): wire order is level, star, typeID.
        level, star, type_id = r.u16(), r.u16(), r.u16()
        out["gers"].append({"type_id": type_id, "level": level, "star": star})
    return out


def read_home_task_row(r: "Reader") -> dict:
    """PM_HomeTaskData::init @0x13f7ee0."""
    row = {"template_id": r.u32(), "quality": r.u8(), "task_level": r.u32()}
    count = r.u16()
    row["target_num"] = count
    row["targets"] = [r.u32() for _ in range(count)]
    row["timeout"] = r.u32()
    row["finish_time"] = r.u32()
    row["point"] = r.u32()
    row["reward"] = read_reward_blob(r)
    row["state"] = r.u8()
    row["role_id"] = r.u32()
    row["ger_uids"] = [r.u64() for _ in range(r.u16())]
    row["ger_types"] = [r.u32() for _ in range(r.u16())]
    row["ger_qualities"] = [r.u8() for _ in range(r.u16())]
    row["ger_levels"] = [r.u32() for _ in range(r.u16())]
    row["owner_role_id"] = r.u32()
    row["name_id"] = r.u32()
    row["role_level"] = r.u32()
    row["owner_name"] = r.string()
    row["dashou_name"] = r.string()
    return row


def read_home_cirrus_row(r: "Reader") -> dict:
    """PM_HomeCirrusData::init @0x13f6a14."""
    return {
        "cirrus_index": r.u32(),
        "need_role_level": r.u32(),
        "need_cirrus_level": r.u32(),
        "is_win": r.u8(),
        "timestamp": r.u32(),
        "ger_id": r.u64(),
        "cost_type": r.u8(),
        "reward": read_reward_blob(r),
        "need_tili": r.u32(),
        "need_gold": r.u32(),
        "ger_type": r.u32(),
        "ger_quality": r.u32(),
    }


def parse_home_task_info(payload: bytes) -> tuple[list[dict], bool]:
    r = Reader(payload)
    rows = [read_home_task_row(r) for _ in range(r.u16())]
    return rows, r.pos == len(r.data)


def home_task_info(client: "Client") -> tuple[list[dict], bool]:
    return parse_home_task_info(client.call(CMD_HOME_TASK_INFO).payload)


def home_bounty_info(client: "Client") -> tuple[list[dict], int, int, bool]:
    r = Reader(client.call(CMD_HOME_BOUNTY_INFO).payload)
    rows = [read_home_task_row(r) for _ in range(r.u16())]
    accept_num, accept_max = r.u32(), r.u32()
    return rows, accept_num, accept_max, r.pos == len(r.data)


def home_task_operate(client: "Client", op: int, template_id: int,
                      role_arg: int, ger_ids: list[int]) -> int:
    # cs_home_task_operate (0x514d) writes op u8, template u32, u16 count,
    # count x u64 (back-to-front), then the u32 role/owner id.
    body = struct.pack(">BIH", op, template_id, len(ger_ids))
    for uid in reversed(ger_ids):
        body += struct.pack(">Q", uid)
    body += struct.pack(">I", role_arg)
    return Reader(client.call(CMD_HOME_TASK_OPERATE, body).payload).u8()


def home_cirrus_info(client: "Client", role_id: int = 0) -> tuple[
        int, list[dict], bool]:
    r = Reader(client.call(CMD_HOME_CIRRUS_INFO,
                           struct.pack(">I", role_id)).payload)
    flag = r.u32()
    rows = [read_home_cirrus_row(r) for _ in range(r.u16())]
    return flag, rows, r.pos == len(r.data)


def home_cirrus_fight(client: "Client", index: int) -> tuple[int, dict | None, bool]:
    payload = client.call(CMD_HOME_CIRRUS_FIGHT,
                          struct.pack(">I", index)).payload
    r = Reader(payload)
    status = r.u8()
    if status >= 2:
        return status, None, r.pos == len(r.data)
    r.u16()
    block = read_fight_block(r)
    return status, block, r.pos == len(r.data)


def home_cirrus_operate(client: "Client", op: int, index: int,
                        ger_id: int) -> int:
    return Reader(client.call(CMD_HOME_CIRRUS_OPERATE,
                              struct.pack(">IIQ", op, index, ger_id)).payload).u8()


def home_exchange(client: "Client", first: int, second: int) -> int:
    return Reader(client.call(CMD_HOME_EXCHANGE,
                              struct.pack(">II", first, second)).payload).u8()


def home_up_stage(client: "Client") -> int:
    return Reader(client.call(CMD_HOME_UP_STAGE).payload).u8()


def ger_pos_entries(client: "Client") -> tuple[list[dict], bool]:
    """Parse sc_ger_pos_list (0x28AC) into [{uid, pos, equips}]."""
    r = Reader(client.call(CMD_GER_POS_LIST).payload)
    rows = []
    for _ in range(r.u16()):
        uid = r.u64()
        pos = r.u8()
        equips = [r.u64() for _ in range(r.u16())]
        r.u16()  # per-slot extra attributes
        rows.append({"uid": uid, "pos": pos, "equips": equips})
    r.u8()  # saved tag
    r.u8()  # team flag
    for _ in range(r.u16()):
        r.u8(); r.u8()
    return rows, r.pos == len(r.data)


def refuse_live_port(*ports):
    for port in ports:
        if int(port) == LIVE_PORT:
            raise SystemExit(
                f"refusing to run against port {LIVE_PORT} (the phone's server); "
                "start a throwaway server on another port")


# Chapter 1001 has two dungeons; chapter 1002's first dungeon needs 30002, the
# last dungeon of 1001 (xml/chapter/chapter_1001, chapter_1002).
CHAPTER_ID = 1001
CHAPTER_2_ID = 1002
DUNGEON_1 = 30001   # 阿柏蛇 lv1, the first dungeon of the game
DUNGEON_2 = 30002   # 果然翁 lv1, needs DUNGEON_1
DUNGEON_3 = 30011   # 皮宝宝 lv1, chapter 1002, needs DUNGEON_2
HARD_DUNGEON_1 = 10001  # chapter 2001, first dungeon of the hard page
ISLAND_DUNGEON_1 = 33001  # chapter 3001, first dungeon of the archipelago page
DUNGEON_COST = 1    # costenergy of these rows
# Shop rows used by the purchase step (xml/shop/shop + xml/shop/goods):
#   22001 4星武器商店 / 12001 天使权杖, 500 金币, BuyNum 1, reward item 10613
#   53001 砸蛋道具 / 53002 金锤, 80 钻石, unlimited
#   21000 公会固定商店 / 40725 金币*1M, 300 公会货币 (unmodelled currency)
#   10001 VIP礼包商店 / 30001 VIP1大礼包, 998 钻石, needVipLevel 1
#   20000 竞技场商店 / 52003 月亮精华, 30 竞技场奖章 (MoneyType 11), reward 20018
SHOP_WEAPON_ID = 22001
SHOP_GOODS_WEAPON = 12001
SHOP_GOODS_WEAPON_REWARD = 10613
SHOP_GOODS_WEAPON_PRICE = 500
SHOP_EGG_ID = 53001
SHOP_GOODS_EGG_DIAMOND = 53002
SHOP_GOODS_EGG_DIAMOND_PRICE = 80
SHOP_UNION_ID = 21000
SHOP_GOODS_UNION = 40725
SHOP_VIP_ID = 10001
SHOP_GOODS_VIP = 30001
# 竞技场商店 (ShopId 20000, xml/shop/shop). Every one of its 30 rows is priced in
# 竞技场奖章 (MoneyType 11) and the panel reaches it through
# PM_ChampionshipFunctionDialog::OnClickPvpShop -> PM_LayerCommonShop::create(20000),
# whose 购买 button sends the same cs_shop_buy this file already uses for the
# 金币/钻石 shops. Rows are (goodsId, price, reward itemId, BuyNum); the test
# takes the cheapest one the role can afford after one arena win.
SHOP_ARENA_ID = 20000
SHOP_ARENA_GOODS = ((52003, 30, 20018), (52007, 40, 20022), (52004, 75, 20019))
SHOP_ARENA_UNPAYABLE = 52030  # 暗金转生礼盒(暴鲤龙), 1,000,000 竞技场奖章
# Mail step. The item is one the other checks already consume, so a claim that
# hands out three of them cannot break any later absolute count.
MAIL_BOX = 1
MAIL_TID = 0  # tid 0 = no xml/email_system template: the client shows 系统信息
MAIL_ITEM = 32128  # 经验果
MAIL_ITEM_COUNT = 3
MAIL_ITEM_2 = 20002  # second stack, so the batch reply has to merge two items
MAIL_TEXT = "vertical slice mail"
# Kept for the callers that still talk about "the stage under test".
STAGE_ID = CHAPTER_ID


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

    def send(self, cmd: int, payload: bytes = b"") -> None:
        """Fire-and-forget: a few commands expect no reply (e.g. 0x2798)."""
        body = bytes([0]) + struct.pack(">H", cmd) + payload
        self.sock.sendall(struct.pack(">H", 2 + len(body)) + body)

    def read_push(self, cmd: int, timeout: float = 3.0) -> "Response | None":
        """Read frames that arrive without a request (server-timed pushes).

        Every other push in this protocol is written right behind the reply that
triggered it, which is why call() can just buffer whatever is not its own
        answer. A frame the server decides to send on its own clock (the 飞机 war
        map's 0x39EC while a plane collects) never has a request to ride, so it has
        to be read off the socket directly.
        """
        previous = self.sock.gettimeout()
        self.sock.settimeout(timeout)
        try:
            while True:
                response = self._read_response()
                if response.cmd == cmd:
                    return response
                self.pushes.append(response)
        except socket.timeout:
            return None
        finally:
            self.sock.settimeout(previous)

    def call(self, cmd: int, payload: bytes = b"") -> dict:
        body = bytes([0]) + struct.pack(">H", cmd) + payload
        self.sock.sendall(struct.pack(">H", 2 + len(body)) + body)
        response = self._read_response()
        # What this request's reply is called. It matters here because a few push
        # frames are also *some* command's reply (0x39E5 sc_carlos_self answers
        # cs_carlos_self 0x39e4 and is pushed by a move), so the buffering below
        # must not swallow our own answer.
        reply_cmd = {0x28A1: 0x28BB,
                     # Alpha-spirit bag list 0x48a9 answers 0x48ab (+2).
                     CMD_ALPHA_GER_BAG_LIST: SC_ALPHA_GER_BAG_LIST,
                     CMD_ALPHA_GER_UP_ENORMOUS_EXP:
                         SC_ALPHA_GER_UP_ENORMOUS_EXP,
                     CMD_ALPHA_EQUIP_BAG_LIST: SC_ALPHA_EQUIP_BAG_LIST,
                     CMD_ALPHA_EQUIP_INLAY_DIAMOND:
                         SC_ALPHA_EQUIP_INLAY_DIAMOND,
                     CMD_ALPHA_EQUIP_UP_EQUIP:
                         SC_ALPHA_EQUIP_UP_EQUIP,
                     CMD_ALPHA_EQUIP_DIAMOND_REINFORCE_COST:
                         SC_ALPHA_EQUIP_DIAMOND_REINFORCE_COST,
                     CMD_ALPHA_EQUIP_REINFORCE_DIAMOND:
                         SC_ALPHA_EQUIP_REINFORCE_DIAMOND,
                     CMD_ALPHA_EQUIP_ALPHA_RANK:
                         SC_ALPHA_EQUIP_ALPHA_RANK,
                     CMD_ALPHA_EQUIP_ALPHA_RANK_UP:
                         SC_ALPHA_EQUIP_ALPHA_RANK_UP,
                     CMD_ALPHA_EQUIP_DOWN_EQUIP:
                         SC_ALPHA_EQUIP_DOWN_EQUIP,
                     CMD_ALPHA_EQUIP_SPIRIT:
                         SC_ALPHA_EQUIP_SPIRIT,
                     CMD_GER_BOOK_INFO: 0x5AA3,
                     CMD_GER_BOOK_RANK: 0x5AA6,
                     CMD_GER_BOOK_TASK: 0x5AA9,
                     CMD_GER_BOOK_COMMIT_TASK: 0x5AAB,
                     CMD_GER_BOOK_TIME_LIMIT_RANK: 0x5ABB,
                     CMD_GER_BOOK_RANK_REWARD: 0x5AB1,
                     CMD_GER_BOOK_LIMIT_RANK_REWARD: 0x5ABD,
                     CMD_GER_BOOK_ABILITY: 0x5AB4,
                     CMD_GER_BOOK_GER: 0x5AAE,
                     CMD_HOME_INFO: 0x5142,
                     CMD_HOME_BUILD: 0x5144,
                     # 一键领取 0x2de3 shares 0x2de1 with the per-row claim.
                     CMD_FRIEND_GIVE_ALL: SC_FRIEND_GIVE_ENERGY,
                     # 招财/多倍买体力: 0x279a answers 0x279c (+2), matching
                     # ResponseCommandFor in include/pkq/frame.hpp.
                     0x279A: 0x279C,
                     # 精灵一键强化 0x29ab answers 0x29ad (+2).
                     CMD_ITEM_AUTO_MAX_REINFORCE_FOR_GER: 0x29AD,
                     # Z 纯晶精炼 0x29c4 shares 0x29c3 with refine_attr.
                     CMD_Z_EQUIP_REFINE: SC_Z_EQUIP_REFINE_ATTR,
                     # 阵型装备洗炼 0x46b9 shares 0x46b8 with refine_attr.
                     CMD_FORMATION_EQUIP_REFINE: SC_FORMATION_EQUIP_REFINE_ATTR,
                     # 喇叭最近列表 0x38a8 answers 0x38ad (sc_trumpet_recent_list).
                     CMD_TRUMPET_RECENT: 0x38AD,
                     # 概率公示: 0x5b69 -> 0x5b6b (+2), 0x5b6c -> 0x5b6f (+3).
                     CMD_RATE_INFO: 0x5B6B,
                     CMD_RATE_CLASS: 0x5B6F,
                     # 飞机聊天: cs_carlos_talk 0x39f6 answers 0x39fb.
                     CMD_KAROS_TALK: SC_KAROS_TALK,
                     # 龙穴聊天: cs_carlos_relic_talk 0x3a2b answers 0x3a2e.
                     CMD_DRAGON_TALK: SC_DRAGON_TALK,
                     # 充值扩展信息: 0x2ebc is answered by 0x2793 (not 0x2ebd).
                     CMD_ACTIVITY_GET_PAY_EXT_INFO: SC_ROLE_UPDATE_PAY_INFO,
                     # 精灵养成 (PM_RaiseManager): explicit non-adjacent pairs.
                     CMD_PET_RAISE_INFO: SC_PET_RAISE_INFO,
                     CMD_PET_RAISE_GET_PET: SC_PET_RAISE_GET_PET,
                     CMD_PET_RAISE_FREE: SC_PET_RAISE_FREE,
                     CMD_PET_RAISE_FEED: SC_PET_RAISE_FEED,
                     CMD_PET_RAISE_UPGRADE_INFO: SC_PET_RAISE_UPGRADE_INFO,
                     CMD_PET_RAISE_UPGRADE: SC_PET_RAISE_UPGRADE,
                     CMD_PET_RAISE_ALL_PET: SC_PET_RAISE_ALL_PET,
                     CMD_PET_RAISE_PET_MASTER: SC_PET_RAISE_PET_MASTER,
                     CMD_PET_RAISE_MY_PET: SC_PET_RAISE_MY_PET,
                     CMD_PET_RAISE_RANK: SC_PET_RAISE_RANK,
                     CMD_PET_RAISE_ADVENTURE: SC_PET_RAISE_ADVENTURE,
                     CMD_PET_RAISE_ADVENTURE_AWARD:
                         SC_PET_RAISE_ADVENTURE_AWARD,
                     CMD_PET_RAISE_END_REWARD: SC_PET_RAISE_END_REWARD,
                     CMD_PET_RAISE_UNLOCK_SCENE: SC_PET_RAISE_UNLOCK_SCENE,
                     CMD_PET_RAISE_REPLACE: SC_PET_RAISE_REPLACE}.get(cmd)
        if reply_cmd is None:
            reply_cmd = (cmd + 1) & 0xFFFF
        # The loading protocol has server-initiated frames that have no matching
        # request (0x2984 full bag, 0x296D item equipment, 0x3B67 team fight
        # power, the world-boss season snapshot 0x3073/0x3084/0x308B that
        # sc_nanm_open pushes so the panel's HP bar and 累计伤害 line render, and
        # 0x3088 sc_nanm_buff_sync after a 鼓舞 purchase), and 0x4E8C
        # sc_task_notify_change (M16: a daily counter moved, so the cached task
        # list changed; see step 22j).
        # They may arrive between request/reply pairs; buffer them instead of
        # failing the call.
        while response.cmd in (0x2984, 0x296D, 0x3B67, 0x3073, 0x3084, 0x308B,
                               0x277D, 0x277F, 0x2782, 0x2784, 0x27C3, 0x2975, 0x2976, 0x297B,
                               # 109 商店补齐: the five shop-only wallet pushes
                               # (公会货币/奥义结晶/荣誉/飞行石/修行积分).
                               0x2778, 0x27D8, 0x27CB, 0x27B4, 0x27C0,
                               # 转生 real rules (B5): 0x277B sc_role_update_level
                               # and 0x277C sc_role_update_exp are pre-pushed
                               # right before the 0x27B6 reply.
                               SC_ROLE_UPDATE_LEVEL, SC_ROLE_UPDATE_EXP,
                               # 传奇扭蛋: 0x27b3 sc_role_update_ticket is
                               # pre-pushed before the 0x2eff shop reply.
                               SC_ROLE_UPDATE_TICKET,
                               0x28EA, 0x3088, 0x4E8C,
                               # 404 膜拜钻石兽: 0x3440 self count, 0x3441 fight
                               # reward and 0x3442 guild pool ride behind the
                               # worship reply or the next request.
                               SC_FAMILY_WORSHIP_SELF,
                               SC_FAMILY_WORSHIP_REFRESH_FIGHT_REWARD,
                               SC_FAMILY_WORSHIP_FAMILY,
                               # 成长主线任务: 0x4014 pushes the next row as
                               # 0x4012 behind the reply, and 0x4012 is also
                               # CMD_MAINTASK_INFO's own reply (call() breaks
                               # on the reply before buffering).
                               SC_MAINTASK_INFO,
                               # 0x28BE sc_ger_del: the 资质 upgrade spends a
                               # sacrificed spirit and announces it separately.
                               0x28BE,
                               # 103 合成炉: 0x3393 sc_combine_ger and 0x3394
                               # sc_combine_equip ride behind the 0x3392 reply.
                               SC_COMBINE_GER, SC_COMBINE_EQUIP,
                               # 0x2D57 sc_gather_manual_update: a 图鉴宝箱 claim
                               # announces the box's new state (M17 slice 2).
                               0x2D57,
                               # 宝典: 0x5AAC sc_gerBook_unlock and 0x5AA3
                               # sc_gerBook_info refresh after a new spirit, and
                               # 0x5AB5 sc_gerBook_ability_lv_up when a department
                               # reaches its next 闪光 threshold. 0x5AA3 is also
                               # CMD_GER_BOOK_INFO's reply, so call() breaks on its
                               # own reply before buffering.
                               0x5AAC, 0x5AA3, 0x5AB5,
                               # 0x3A13 sc_carlos_relic_war_update: a 龙穴 attack
                               # refreshes the war map's aircraft list and the
                               # 攻打/伤害 counters behind its own reply, and 0x3A2F
                               # sc_carlos_relic_update broadcasts the shared island
                               # row to every connected session.
                               0x3A13, 0x3A2F,
                               # 0x3A33 sc_carlos_plane_state: PM_KarosManager
                               # +0x140/+0x210 state, pushed after 0x39d7/0x3a06/
                               # 0x3a31; it has no request of its own.
                               SC_KAROS_PLANE_STATE,
                               # 0x5b0c sc_plane_equip_info is pre-pushed after
                               # 0x5b05/0x5b07 so the manager map stays in sync.
                               SC_PLANE_EQUIP_INFO,
                               # 0x39E5 sc_carlos_self and 0x39EC sc_carlos_update:
                               # a 飞机 move re-sends my own plane and the craft/mine
                               # update, which is the only path that moves a sprite
                               # the war layer already has.
                               SC_KAROS_SELF, SC_KAROS_UPDATE, SC_KAROS_TALK,
                               # 龙穴聊天广播 (from another session) shares its
                               # reply id 0x3a2e, so buffer it like Karos chat.
                               SC_DRAGON_TALK,
                               # 0x3141 sc_talk_recent_list: a 世界/公会 line is
                               # broadcast on its own clock, so it can land in
                               # front of any reply (including its own request's).
                               SC_TALK_LIST,
                               # 0x2ddf sc_friend_send_energy_me: somebody sent me
                               # energy, i.e. a push with no request behind it.
                               SC_FRIEND_SEND_ENERGY_ME,
                               # 家园收尾: 0x4eec error toast, the timed
                               # 0x4ef9 ripe-plot update, and the two
                               # TK_FriendManager sync pushes (mating cooldown 0x4f06,
                               # guardian row 0x4f07).
                               SC_HOMESTEAD_ERROR, SC_HOMESTEAD_UPDATE_MACHINE,
                               SC_HOMESTEAD_SYNC_MATING_COOL,
                               SC_HOMESTEAD_SYNC_GER,
                               # 家园收尾: stage-up pushes the new sc_home_info
                               # and point pushes 0x279f before its reply;
                               # own-task operate pre-pushes 0x514c task info
                               # so the manager's mgr+0x30 list refreshes.
                               SC_HOME_INFO, SC_HOME_TASK_INFO,
                               # 合成删除上阵精灵后 pre-push 完整队伍列表 0x28ac.
                               SC_GER_POS_LIST, SC_ROLE_UPDATE_HOMELAND,
                               # M46g 奖章: sc_medal_add 0x4d66 rides behind
                               # cs_medal_get 0x4d5f.
                               0x4D66,
                               # M46i 天赋: rest-point push 0x2799 and item
                               # count pushes ride behind study/undo replies.
                               0x2799,
                               # M53 HomeBoss claim pushes refreshed 0x3D56.
                               SC_HOMEBOSS_INFO,
                               # M41 Alpha 巨化推精灵更新 0x48B0.
                               SC_ALPHA_GER_UPDATE):
            if response.cmd == reply_cmd:
                break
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
        # 宝典 (M20) is the other non-adjacent family: the client's cs_/sc_ pairs
        # skip ids it does not use (0x5AA1->0x5AA3, 0x5AA7->0x5AA9,
        # 0x5AAA->0x5AAB), matching ResponseCommandFor's table.
        expected = reply_cmd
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



def read_fight_action(r: "Reader") -> dict:
    """One action record of TK_NetStructFight::structDatas @0x1e9b6a8."""
    action_id = r.u16()
    control1 = r.u8()
    control2 = r.u8()
    magnitude = (control1 >> 2) & 0x1F
    target = -magnitude if control1 & 0x80 else magnitude
    ext = r.u8() if control1 & 2 else None
    flags = r.u16() if control1 & 1 else (control1 & 1)
    block = control2 >> 6
    if block == 1:
        r.u8()
    elif block == 2:
        length = r.u8()
        r.pos += length

    def varint(selector: int) -> int:
        if selector == 0:
            return 0
        size = selector + 1
        value = int.from_bytes(r.data[r.pos:r.pos + size], "big", signed=True)
        r.pos += size
        return value

    hp_delta = varint((control2 >> 3) & 7)
    extra = varint(control2 & 7)
    return {"id": action_id, "target": target, "flags": flags, "ext": ext,
            "hp_delta": hp_delta, "extra": extra}


def read_fight_actions(r: "Reader") -> list[dict]:
    return [read_fight_action(r) for _ in range(r.u32())]


def read_ger_record(r: "Reader") -> dict:
    """Consume one spirit record: GerData::copyData @0x1fae0a8, 16 fields.

    The order is the success path of the parser (u64 uid, then every field in
    the order the getter/setter pairs store it). 78 bytes on the wire, 86 with
    the uid -- the previous 31-field/151-byte reader came from a linear scan that
    counted the duplicated reads of the failure path, so a second spirit's record
    started 65 bytes early.
    """
    rec = {}
    rec["ger_id"] = r.u64(); rec["type_id"] = r.u16(); rec["star"] = r.u16()
    rec["level"] = r.u16()
    rec["attack"] = r.u64(); rec["hp"] = r.u64()
    rec["fight_power"] = r.u128()
    rec["exp"] = r.u64()
    r.u64()                        # gerProMean
    for _ in range(r.u16()):       # awake rows: u8, u32, u8, u16 n, n * u32
        r.u8(); r.u32(); r.u8()
        for _ in range(r.u16()):
            r.u32()
    for _ in range(r.u16()):       # damage-rate rows: u8, u32, u32
        r.u8(); r.u32(); r.u32()
    r.u32()                        # skinID
    rec["speed"] = r.u32()
    rec["artifact_level"] = r.u8()
    rec["intelligence_lv"] = r.u8()
    rec["intelligence_exp"] = r.u64()
    for _ in range(r.u16()):       # destiny rows: TK_ZItemAttribute::Read
        r.u8(); r.u8(); r.u32()
    return rec


def own_damage(frame: "Response | None") -> int:
    """Second u64 of 0x3073: the role's own accumulated damage (state+0x58)."""
    if frame is None:
        return 0
    reader = Reader(frame.payload)
    reader.u64()  # taken: the season-wide damage the HP bar renders (state+0x50)
    return reader.u64()


def panel_damage(client: "Client") -> int:
    """Read the role's own accumulated damage from the 0x3073 push of nanm_open."""
    client.pushes.clear()
    client.call(CMD_NANM_OPEN)
    client.call(CMD_BATTLE_PROGRESS)  # flush the pushes cs_nanm_open queued
    return own_damage(next((p for p in client.pushes if p.cmd == 0x3073), None))


def nanm_buff(client: "Client", tier: int) -> int:
    """cs_nanm_buff (0x3075) {u8 tier} -> 0x3076 {u8 echo, u8 status}.

    TK_EventManager::cs_nanm_buff @0x1c69a3c writes one byte and registers 0x3076;
    TK_NodeNanMan::sc_nanm_buff @0x1de6358 reads a discarded byte and then the
    status, where 1/2/3 are the three "cannot buff" texts and anything else is
    success (the panel then redraws 全体加攻 from data+0x4c).
    """
    r = Reader(client.call(CMD_NANM_BUFF, struct.pack(">B", tier)).payload)
    r.u8()
    return r.u8()


def nanm_buff_flag(client: "Client") -> int:
    """data+0x4a of sc_nanm_open: 1 = the card renders 已鼓舞, 0 = 未鼓舞."""
    r = Reader(client.call(CMD_NANM_OPEN).payload)
    r.u8()    # phase
    r.u32()   # boss ger type id
    r.u64()   # max hp
    r.u16()   # boss level
    return r.u8()


def nanm_buff_percent(client: "Client") -> int:
    """data+0x4c of sc_nanm_open (0x3072): the 全体加攻 percent the panel prints."""
    r = Reader(client.call(CMD_NANM_OPEN).payload)
    r.u8()    # phase (2 = prepare)
    r.u32()   # boss ger type id
    r.u64()   # max hp
    r.u16()   # boss level
    r.u8()    # unnamed
    return r.u16()


def nanm_buff_sync(client: "Client") -> int | None:
    """0x3088 sc_nanm_buff_sync {u16 percent}, queued behind the next reply.

    TK_EventManager::sc_nanm_buff_sync @0x1c6a3e8 stores the u16 into data+0x4c
    and TK_NodeNanMan::sc_nanm_buff_sync @0x1de6a0c re-formats it with "+%d%%",
    so this is the frame that moves the panel's 全体加攻 line.
    """
    client.call(CMD_VERSION)  # flush: pushes ride behind the next reply
    frame = next((p for p in client.pushes if p.cmd == 0x3088), None)
    return None if frame is None else Reader(frame.payload).u16()


def role_snapshot(client: "Client") -> dict:
    """Parse the 62-field cs_role_info snapshot.

    The sequence is the one TK_RoleData::sc_role_info @0x1e38450 reads, one
    SerBuffer::Read* per field, taking the success edge of every guarded read.
    The setter each field lands in (and therefore the struct offset) comes from
    the out-of-line store block the read jumps to, resolved against the dynamic
    symbol table: field 6 setLevel (+0x68), 7 setEXP (+0x70), 8 setCoin (+0x78
    金币), 9 setReputation (+0x80 徽章), 10 setGold (+0x88 钻石), 13 setVipLevel
    (+0xbc), 15 setEnergy (+0xc4), 17 setNextEnergyTime (+0xdc), 43 setUnionCoin
    (+0x94), 45 setResolveCoin (+0x98), 52 setFirstGerID (+0x1d8).

    The money slots therefore sit right behind exp; the earlier "93 field" list
    pushed them out to 66/68/72/75, past the end of the real frame, which is why
    the top bar showed 0 for 金币 and 体力.
    """
    r = Reader(client.call(CMD_ROLE_INFO).payload)
    snap = {}
    snap["uid"] = r.u32()
    snap["name"] = r.string()
    snap["sex"] = r.u8()
    snap["desc"] = r.string()
    r.u32()                                           #  5 setClan
    snap["level"] = r.u16()                           #  6
    snap["exp"] = r.u64()                             #  7
    snap["coin"] = r.u64()                            #  8 setCoin (金币)
    snap["badge"] = r.u64()                           #  9 setReputation (徽章)
    snap["gold"] = r.u32()                            # 10 setGold (钻石)
    r.u32(); r.u32()                                  # 11 setGoldBoune, 12 setGoldUsed
    snap["vip"] = r.u8()                              # 13 setVipLevel
    r.u32()                                           # 14 setGoldPay
    snap["energy"] = r.u16()                          # 15 setEnergy
    snap["energy_buy_times"] = r.u16()                # 16
    snap["next_energy_time"] = r.u32()                # 17 setNextEnergyTime
    r.u16(); r.u32()                                  # 18, 19
    snap["pvp_times"] = r.u16()                       # 20 setPVPTimes (+0xf0)
    r.u16(); r.u8(); r.u8()                           # 21..23
    r.u8(); r.u8(); r.u8(); r.u8()                    # 24..27
    r.u16(); r.u16(); r.u16()
    snap["coin_buy_times"] = r.u16()                 # 31 setCoinBuyTimes
    r.u8()                                            # 32 setWeiboCount
    r.u32(); r.u32(); r.u16(); r.u16()                # 33..36
    r.u32(); r.u32(); r.u32(); r.u8()                 # 37 setPveHasFailed, 38 setHead,
                                                      # 39 setPayInfoId, 40 bool
    r.u8(); r.u32()                                   # 41..42 (function 207 object)
    snap["union_coin"] = r.u32()                      # 43 setUnionCoin (公会货币)
    snap["talent_study_buy_times"] = r.u16()         # 44 setTalentstudyBuyTimes
    snap["resolve_coin"] = r.u32()                    # 45 setResolveCoin (奥义结晶)
    snap["honor"] = r.u32()                           # 46 setHonor
    snap["pvp_point"] = r.u32()                       # 47 setPvpPoint (+0xa0 竞技场奖章)
    r.u16(); r.u16(); r.u32()                         # 48..50
    snap["homeland_point"] = r.u32()                  # 51 setHomelandPoint (+0xb8)
    snap["first_ger"] = r.u16()                       # 52 setFirstGerID
    snap["ticket"] = r.u32()                          # 53 setTicket (+0x19c)
    snap["fly_stone"] = r.u32()                       # 54 setFlyStone (+0x1a0)
    # 55 setRoleRank is TK_RoleData+0x1a4, i.e. the 转生 rank -- NOT the arena
    # position (the panel's 当前排名 is the head of the 0x2A32 list). Filling this
    # with pvp_rank made the client believe the role had already transmigrated, so
    # it never asked for the 转生 conditions at all.
    snap["role_rank"] = r.u32()                       # 55 setRoleRank (+0x1a4)
    r.u32(); r.u8()                                   # 56, 57
    snap["practiceland_point"] = r.u32()              # 58 (+0xa4 修行积分)
    r.u32(); r.u32(); r.u32(); r.u32()                # 59..62
    snap["pos"] = r.pos
    snap["consumed"] = r.pos == len(r.data)
    return snap


def login_summary(client: "Client", account: str) -> dict:
    """Re-send cs_account_login (0x2711) and parse WriteRoleSummary.

    The real 62-field role snapshot ends at setCandyCoin, so highest_stage has no
    slot there; the login reply is the only place the client is told about it.
    Body after the header: u64 uid, string name, u16 level, u32 exp, u64 gold,
    u64 diamond, u16 energy, u32 highest_stage, u16 ger count.
    """
    name = account.encode()
    r = Reader(client.call(CMD_LOGIN, struct.pack(">H", len(name)) + name).payload)
    r.u16()  # code
    r.u8(); r.u8(); r.u8()  # flag1..3
    r.string()  # token
    snap = {}
    snap["uid"] = r.u64()
    snap["name"] = r.string()
    snap["level"] = r.u16()
    snap["exp"] = r.u32()
    snap["gold"] = r.u64()
    snap["diamond"] = r.u64()
    snap["energy"] = r.u16()
    snap["highest_stage"] = r.u32()
    snap["gers"] = r.u16()
    return snap


def read_gold(client: "Client") -> int:
    """The 金币 number the top bar shows (field 66 == TK_RoleData+0x78)."""
    return role_snapshot(client)["coin"]


def skip_item_attrs(r: "Reader") -> None:
    """Skip the u16 attribute count + (u8 slot, u8 type, u32 value) rows."""
    for _ in range(r.u16()):
        r.u8(); r.u8(); r.u32()


def skip_item_tail(r: "Reader") -> None:
    """Skip the item record tail after upStar: attrs, skills, 0x6a/0x6c/u64."""
    skip_item_attrs(r)
    for _ in range(r.u16()):
        r.u16(); r.u64()
    r.u16(); r.u16(); r.u64()


def skip_equip_attrs(r: "Reader") -> None:
    """Skip equipment attrs then the two u16 and u64 trailer."""
    skip_item_attrs(r)
    r.u16(); r.u16(); r.u64()


def parse_bag_payload(payload: bytes) -> list[tuple[int, int]]:
    """Raw (uid, item id, count) rows of a sc_item_bag/sc_item_new payload."""
    r = Reader(payload)
    r.u16(); r.u16()
    rows = []
    for _ in range(r.u16()):
        uid = r.u64()
        item_id = r.u16(); r.u16(); r.u8(); count = r.u32()
        r.u32(); r.u32(); r.u8(); r.u8(); r.u8(); r.u16()
        skip_item_tail(r)
        rows.append((uid, item_id, count))
    return rows


def bag_rows(client: "Client") -> list[tuple[int, int, int]]:
    """cs_item_bag raw (uid, item id, count) rows before aggregation."""
    return parse_bag_payload(client.call(CMD_ITEM_BAG).payload)


def bag_levels(client: "Client") -> dict[int, int]:
    """item id -> ItemData level read from the full bag record."""
    r = Reader(client.call(CMD_ITEM_BAG).payload)
    r.u16(); r.u16()
    levels: dict[int, int] = {}
    for _ in range(r.u16()):
        r.u64()
        item_id = r.u16()
        levels[item_id] = r.u16()
        r.u8(); r.u32()
        r.u32(); r.u32(); r.u8(); r.u8(); r.u8(); r.u16()
        skip_item_tail(r)
    return levels


def bag_enchants(client: "Client") -> dict[int, tuple[int, int]]:
    """item id -> (enchant type, enchant level) from ItemData+0x60/+0x61."""
    r = Reader(client.call(CMD_ITEM_BAG).payload)
    r.u16(); r.u16()
    enchants: dict[int, tuple[int, int]] = {}
    for _ in range(r.u16()):
        r.u64()
        item_id = r.u16()
        r.u16(); r.u8(); r.u32()
        r.u32(); r.u32()
        enchant_type, enchant_level = r.u8(), r.u8()
        r.u8(); r.u16()
        enchants[item_id] = (enchant_type, enchant_level)
        skip_item_tail(r)
    return enchants


def bag_up_stars(client: "Client") -> dict[int, int]:
    """item id -> ItemData+0x64 up-star level from the full bag record."""
    r = Reader(client.call(CMD_ITEM_BAG).payload)
    r.u16(); r.u16()
    up_stars: dict[int, int] = {}
    for _ in range(r.u16()):
        r.u64()
        item_id = r.u16()
        r.u16(); r.u8(); r.u32()
        r.u32(); r.u32()
        r.u8(); r.u8(); r.u8()
        up_stars[item_id] = r.u16()
        skip_item_tail(r)
    return up_stars


def bag_ranks(client: "Client") -> dict[int, int]:
    """item id -> ItemData+0x2c item rank from the full bag record."""
    r = Reader(client.call(CMD_ITEM_BAG).payload)
    r.u16(); r.u16()
    ranks: dict[int, int] = {}
    for _ in range(r.u16()):
        r.u64()
        item_id = r.u16()
        r.u16()
        ranks[item_id] = r.u8()
        r.u32(); r.u32(); r.u32()
        r.u8(); r.u8(); r.u8(); r.u16()
        skip_item_tail(r)
    return ranks


def bag_items(client: "Client") -> list[tuple[int, int]]:
    """Aggregated (item id, total count) pairs from cs_item_bag.

    Type-105 items are emitted as one 1-count row per copy (see WriteItemBag),
    so summing by item id keeps the test-level bag view stable.
    """
    totals: dict[int, int] = {}
    order: list[int] = []
    for _uid, item_id, count in bag_rows(client):
        if item_id not in totals:
            order.append(item_id)
            totals[item_id] = 0
        totals[item_id] += count
    return [(item_id, totals[item_id]) for item_id in order]


def shop_buy_num(client: "Client") -> list[tuple[int, int, int, int, int]]:
    """cs_shop_buy_num (0x29CD) -> 0x29CE.

    TK_ShopManager::sc_shop_buy_num @0x1e62cc8 reads a u16 count and then per
    record u16 shopId, u16 goodsId, u16 bought, u16 (read and dropped), u8
    refreshType; bought goes into TK_ShopGoodsItem+0x20, which is what
    shopGoodsCanBuy @0x1e61b60 compares against the table's BuyNum.
    """
    r = Reader(client.call(CMD_SHOP_BUY_NUM).payload)
    return [(r.u16(), r.u16(), r.u16(), r.u16(), r.u8()) for _ in range(r.u16())]


def shop_buy(client: "Client", shop_id: int, goods_id: int, num: int = 1) -> int:
    """cs_shop_buy (0x29D0) -> 0x29D1: a single status byte (1 = success)."""
    return Reader(
        client.call(CMD_SHOP_BUY, struct.pack(">HHH", shop_id, goods_id, num)).payload).u8()


def shop_encounter(client: "Client") -> tuple[
        list[tuple[int, int, list[int]]], int]:
    """cs_shop_encounter (0x29D6) -> 0x29D7.

    TK_ShopManager::sc_shop_encounter reads u16 count, then per row u16 shopId,
    u32 refreshsec, u16 goods count + goods ids (50000 casts to TK_MysterShopInfo);
    the trailing u32 is the union shop's coin refresh threshold.
    """
    r = Reader(client.call(CMD_SHOP_ENCOUNTER).payload)
    rows = []
    for _ in range(r.u16()):
        shop_id = r.u16()
        refresh = r.u32()
        goods = [r.u16() for _ in range(r.u16())]
        rows.append((shop_id, refresh, goods))
    threshold = r.u32()
    assert r.pos == len(r.data), f"shop_encounter left {len(r.data) - r.pos} bytes"
    return rows, threshold


def shop_refresh(client: "Client", shop_id: int) -> tuple[
        int, list[tuple[int, int, list[int]]]]:
    """cs_shop_refresh (0x29E0) -> 0x29E1: status, then on 1 one goods row."""
    r = Reader(client.call(CMD_SHOP_REFRESH, struct.pack(">H", shop_id)).payload)
    status = r.u8()
    rows = []
    if status == 1:
        for _ in range(r.u16()):
            row_shop = r.u16()
            refresh = r.u32()
            goods = [r.u16() for _ in range(r.u16())]
            rows.append((row_shop, refresh, goods))
    assert r.pos == len(r.data), f"shop_refresh left {len(r.data) - r.pos} bytes"
    return status, rows


def shop_seed(client: "Client") -> list[tuple[int, int, int, int]]:
    """cs_shop_seed (0x29E7) -> 0x29E8: (seedType, price, goodsId, harvest)."""
    r = Reader(client.call(CMD_SHOP_SEED).payload)
    rows = [(r.u16(), r.u32(), r.u32(), r.u32()) for _ in range(r.u16())]
    assert r.pos == len(r.data), f"shop_seed left {len(r.data) - r.pos} bytes"
    return rows


def shop_set_pay_type(client: "Client", pay_type: int, channel: int,
                      values: list[int]) -> tuple[int, bytes]:
    """cs_shop_set_pay_type (0x29EC): reply 0x29ED with an empty body."""
    payload = struct.pack(">IIH", pay_type, channel, len(values))
    payload += b"".join(struct.pack(">I", value) for value in values)
    reply = client.call(CMD_SHOP_SET_PAY_TYPE, payload)
    return reply.cmd, reply.payload


def shop_family_limit_info(client: "Client") -> tuple[int, list[dict]]:
    """cs_shop_family_limit_info (0x29E2) -> 0x29E3 (PM_UnionShopInfo::read)."""
    r = Reader(client.call(CMD_SHOP_FAMILY_LIMIT_INFO).payload)
    status = r.u8()
    rows = []
    for _ in range(r.u16()):
        row = {"shop_id": r.u8(), "level_limit": r.u8(),
               "buy_times_limit": r.u16(), "use_times": r.u16(),
               "cost": r.u16()}
        coin, role_exp, ger_exp, gold, reputation = (r.u32() for _ in range(5))
        items = [(r.u16(), r.u16(), r.u8(), r.u16()) for _ in range(r.u16())]
        gers = [(r.u16(), r.u16(), r.u16()) for _ in range(r.u16())]
        row["reward"] = (coin, role_exp, ger_exp, gold, reputation, items, gers)
        rows.append(row)
    assert r.pos == len(r.data), f"family_limit_info left {len(r.data) - r.pos} bytes"
    return status, rows


def shop_family_limit_buy(client: "Client", shop_id: int) -> int:
    """cs_shop_family_lilmit_buy (0x29E4) -> 0x29E5: one status byte."""
    return Reader(client.call(CMD_SHOP_FAMILY_LIMIT_BUY,
                              struct.pack(">B", shop_id)).payload).u8()


def role_new_limit_all(client: "Client") -> list[tuple[int, int, int]]:
    """cs_role_newLimit_all (0x2657) -> 0x2658: (activityId, used, limit)."""
    r = Reader(client.call(CMD_ROLE_NEW_LIMIT_ALL).payload)
    rows = [(r.u16(), r.u16(), r.u16()) for _ in range(r.u16())]
    assert r.pos == len(r.data), f"role_new_limit_all left {len(r.data) - r.pos} bytes"
    return rows


def activity_get_pay_ext_info(client: "Client") -> tuple[int, int]:
    """cs_activity_get_payExt_info (0x2EBC) -> 0x2793 {u32 payInfoId}."""
    reply = client.call(CMD_ACTIVITY_GET_PAY_EXT_INFO)
    return reply.cmd, Reader(reply.payload).u32()


def wallet_pushes(client: "Client") -> dict[int, int]:
    """Flush and read the five shop-only wallet pushes (u32 payload each)."""
    client.call(CMD_VERSION)  # flush: pushes ride behind the next reply
    cmds = (0x2778, 0x27D8, 0x27CB, 0x27B4, 0x27C0)
    out = {}
    for frame in client.pushes:
        if frame.cmd in cmds:
            out[frame.cmd] = Reader(frame.payload).u32()
    return out


def decompose_reward_rows(r: "Reader") -> list[tuple[int, int, int]]:
    """Read one reward-template list into (wire type, item id, count) rows."""
    rows = []
    inline_ids = {1: 20007, 2: 20008, 3: 20006, 4: 20005, 5: 20004}
    for _ in range(r.u16()):
        kind = r.u8()
        value = r.u32()
        if kind == 6:
            rows.append((kind, (value >> 16) & 0xFFFF, value & 0xFFFF))
        else:
            rows.append((kind, inline_ids.get(kind, 0), value))
    return rows


def decompose_bag_rewards(rows: list[tuple[int, int, int]]) -> dict[int, int]:
    """Real bag-item rewards (packed type 6 except the resolve wallet id)."""
    out: dict[int, int] = {}
    for kind, item_id, count in rows:
        if kind == 6 and item_id != DECOMPOSE_RESOLVE:
            out[item_id] = out.get(item_id, 0) + count
    return out


def item_decompose(client: "Client", entries: list[tuple[int, int]]) -> tuple[
        int, int, list[tuple[int, int, int]]]:
    """cs_item_decompose (0x2994) -> 0x2995: status, id, reward rows."""
    payload = struct.pack(">H", len(entries))
    payload += b"".join(struct.pack(">BQ", kind, uid) for kind, uid in entries)
    reply = client.call(CMD_ITEM_DECOMPOSE, payload)
    assert reply.cmd == SC_ITEM_DECOMPOSE, hex(reply.cmd)
    r = Reader(reply.payload)
    status = r.u8()
    if status != 1:
        assert r.pos == len(r.data), f"decompose fail left {len(r.data) - r.pos} bytes"
        return status, 0, []
    decompose_id = r.u64()
    rows = decompose_reward_rows(r)
    assert r.pos == len(r.data), f"decompose left {len(r.data) - r.pos} bytes"
    return status, decompose_id, rows


def item_decompose_again_cost(client: "Client") -> tuple[
        int, list[tuple[int, int, int]]]:
    """cs_item_decompose_again_cost (0x299D) -> 0x299E."""
    reply = client.call(CMD_ITEM_DECOMPOSE_AGAIN_COST)
    assert reply.cmd == SC_ITEM_DECOMPOSE_AGAIN_COST, hex(reply.cmd)
    r = Reader(reply.payload)
    status = r.u8()
    rows = decompose_reward_rows(r) if status == 1 else []
    assert r.pos == len(r.data), f"again_cost left {len(r.data) - r.pos} bytes"
    return status, rows


def item_decompose_by_money_cost(client: "Client") -> tuple[int, int]:
    """cs_item_decompose_by_money_cost (0x299B) -> 0x299C {u8, u32}."""
    reply = client.call(CMD_ITEM_DECOMPOSE_BY_MONEY_COST)
    assert reply.cmd == SC_ITEM_DECOMPOSE_BY_MONEY_COST, hex(reply.cmd)
    r = Reader(reply.payload)
    status, cost = r.u8(), r.u32()
    assert r.pos == len(r.data), f"by_money_cost left {len(r.data) - r.pos} bytes"
    return status, cost


def item_decompose_again(client: "Client", decompose_id: int) -> tuple[
        int, int, list[tuple[int, int, int]]]:
    """cs_item_decompose_again (0x2999, u64 id) -> 0x299A."""
    reply = client.call(CMD_ITEM_DECOMPOSE_AGAIN,
                        struct.pack(">Q", decompose_id))
    assert reply.cmd == SC_ITEM_DECOMPOSE_AGAIN, hex(reply.cmd)
    r = Reader(reply.payload)
    status = r.u8()
    if status != 1:
        assert r.pos == len(r.data), f"again fail left {len(r.data) - r.pos} bytes"
        return status, 0, []
    new_id = r.u64()
    rows = decompose_reward_rows(r)
    assert r.pos == len(r.data), f"again left {len(r.data) - r.pos} bytes"
    return status, new_id, rows


def item_decompose_by_money(client: "Client") -> tuple[
        int, list[tuple[int, int, int]]]:
    """cs_item_decompose_by_money (0x2997, empty) -> 0x2998."""
    reply = client.call(CMD_ITEM_DECOMPOSE_BY_MONEY)
    assert reply.cmd == SC_ITEM_DECOMPOSE_BY_MONEY, hex(reply.cmd)
    r = Reader(reply.payload)
    status = r.u8()
    rows = decompose_reward_rows(r) if status == 1 else []
    assert r.pos == len(r.data), f"by_money left {len(r.data) - r.pos} bytes"
    return status, rows


def drain_pushes(client: "Client") -> None:
    """Read every push already queued on the socket and discard it."""
    client.call(CMD_VERSION)
    client.pushes.clear()


def combine_info(client: "Client") -> tuple[int, str, list[int], list[int]]:
    """cs_combine_info (0x3397, empty) -> 0x3398."""
    reply = client.call(CMD_COMBINE_INFO)
    assert reply.cmd == SC_COMBINE_INFO, hex(reply.cmd)
    r = Reader(reply.payload)
    deadline, lucky_name = r.u32(), r.string()
    ger_stars = [r.u8() for _ in range(r.u16())]
    item_stars = [r.u8() for _ in range(r.u16())]
    assert r.pos == len(r.data), f"combine_info left {len(r.data) - r.pos} bytes"
    return deadline, lucky_name, ger_stars, item_stars


def combine_mega_info(client: "Client") -> list[dict]:
    """cs_combine_mega_info (0x3399, empty) -> 0x339A."""
    reply = client.call(CMD_COMBINE_MEGA_INFO)
    assert reply.cmd == SC_COMBINE_MEGA_INFO, hex(reply.cmd)
    r = Reader(reply.payload)
    rows = []
    for _ in range(r.u16()):
        row = {"mega": r.u16(), "config": [r.u64(), r.u64(), r.u64()],
               "items": [[r.u32() for _ in range(4)] for _ in range(r.u16())],
               "gers": [[r.u32() for _ in range(4)] for _ in range(r.u16())]}
        rows.append(row)
    assert r.pos == len(r.data), f"combine_mega_info left {len(r.data) - r.pos} bytes"
    return rows


def combine_do(client: "Client", kind: int, param2: int, param3: int,
               uids: list[int] | tuple[int, ...]) -> int:
    """cs_combine_do (0x3391) -> 0x3392 sc_combine_fail {u8 code}."""
    body = struct.pack(">BHBH", kind, param2, param3, len(uids))
    body += b"".join(struct.pack(">Q", uid) for uid in uids)
    reply = client.call(CMD_COMBINE_DO, body)
    assert reply.cmd == SC_COMBINE_FAIL, hex(reply.cmd)
    assert len(reply.payload) == 1, reply.payload.hex()
    return Reader(reply.payload).u8()


def combine_do_mega(client: "Client", mega_ger_id: int, ger_uid: int) -> int:
    """cs_combine_do_mega (0x339C) {u16 megaGerID, u64 baseUID} -> 0x339D."""
    reply = client.call(CMD_COMBINE_DO_MEGA, struct.pack(">HQ", mega_ger_id, ger_uid))
    assert reply.cmd == SC_COMBINE_DO_MEGA, hex(reply.cmd)
    assert len(reply.payload) == 1, reply.payload.hex()
    return Reader(reply.payload).u8()


def combine_decompose_birds(client: "Client", tab_type: int,
                            uids: list[int] | tuple[int, ...]) -> tuple[int, int]:
    """cs_combine_decompose_birds (0x339E) -> 0x339F {u8 status [, u16 num]}."""
    body = struct.pack(">HH", tab_type, len(uids))
    body += b"".join(struct.pack(">Q", uid) for uid in uids)
    reply = client.call(CMD_COMBINE_DECOMPOSE_BIRDS, body)
    assert reply.cmd == SC_COMBINE_DECOMPOSE_BIRDS, hex(reply.cmd)
    r = Reader(reply.payload)
    status = r.u8()
    num = r.u16() if status == 1 else 0
    assert r.pos == len(r.data), f"decompose_birds left {len(r.data) - r.pos} bytes"
    return status, num


def combine_evolution(client: "Client") -> list[tuple[int, int]]:
    """cs_combine_evolution (0x33A0, empty) -> 0x33A1 {u16 count, rows}."""
    reply = client.call(CMD_COMBINE_EVOLUTION)
    assert reply.cmd == SC_COMBINE_EVOLUTION, hex(reply.cmd)
    r = Reader(reply.payload)
    rows = [(r.u64(), r.u16()) for _ in range(r.u16())]
    assert r.pos == len(r.data), f"combine_evolution left {len(r.data) - r.pos} bytes"
    return rows


def ger_mirror_info(client: "Client") -> tuple[int, int, list[int]]:
    """cs_ger_mirror_info (0x28EF, empty) -> 0x28F0."""
    reply = client.call(CMD_GER_MIRROR_INFO)
    assert reply.cmd == SC_GER_MIRROR_INFO, hex(reply.cmd)
    r = Reader(reply.payload)
    old_uid, new_type = r.u64(), r.u16()
    costs = [r.u32() for _ in range(r.u16())]
    assert r.pos == len(r.data), f"ger_mirror_info left {len(r.data) - r.pos} bytes"
    return old_uid, new_type, costs


def ger_mirror_convert(client: "Client", ger_uid: int) -> tuple[int, int | None]:
    """cs_ger_mirror_convert (0x28F1) {u64 gerUID} -> 0x28F2."""
    reply = client.call(CMD_GER_MIRROR_CONVERT, struct.pack(">Q", ger_uid))
    assert reply.cmd == SC_GER_MIRROR_CONVERT, hex(reply.cmd)
    r = Reader(reply.payload)
    code = r.u8()
    new_type = r.u16() if code == 1 else None
    assert r.pos == len(r.data), f"ger_mirror_convert left {len(r.data) - r.pos} bytes"
    return code, new_type


def ger_mirror_commit(client: "Client", choice: int) -> int:
    """cs_ger_mirror_commit (0x28F3) {i8 choice} -> 0x28F4 {u8 code}."""
    reply = client.call(CMD_GER_MIRROR_COMMIT, struct.pack(">b", choice))
    assert reply.cmd == SC_GER_MIRROR_COMMIT, hex(reply.cmd)
    assert len(reply.payload) == 1, reply.payload.hex()
    return Reader(reply.payload).u8()


def parse_combine_ger_push(payload: bytes) -> list[tuple[int, int, int]]:
    r = Reader(payload)
    rows = [(r.u16(), r.u16(), r.u8()) for _ in range(r.u16())]
    for _ in range(r.u16()):
        r.u32(); r.u32()
    assert r.pos == len(payload), f"combine ger push left {len(payload) - r.pos} bytes"
    return rows


def parse_combine_equip_push(payload: bytes) -> list[tuple[int, int, int, int]]:
    r = Reader(payload)
    rows = [(r.u16(), r.u32(), r.u16(), r.u8()) for _ in range(r.u16())]
    for _ in range(r.u16()):
        r.u32(); r.u32()
    assert r.pos == len(payload), f"combine equip push left {len(payload) - r.pos} bytes"
    return rows


def combine_pushes(client: "Client") -> tuple[list[tuple[int, int, int]],
                                                list[tuple[int, int, int, int]]]:
    """Flush the socket and parse 0x3393 / 0x3394 result pushes."""
    client.call(CMD_VERSION)
    gers: list[tuple[int, int, int]] = []
    equips: list[tuple[int, int, int, int]] = []
    for push in client.pushes:
        if push.cmd == SC_COMBINE_GER:
            gers.extend(parse_combine_ger_push(push.payload))
        elif push.cmd == SC_COMBINE_EQUIP:
            equips.extend(parse_combine_equip_push(push.payload))
    client.pushes.clear()
    return gers, equips


def box_shop_info(client: "Client") -> list[tuple[int, int, int, int, int, int]]:
    """cs_box_shop_info (0x2EE7) -> 0x2EE8: the three gacha cards in tab order."""
    r = Reader(client.call(CMD_BOX_SHOP_INFO).payload)
    rows = [(r.u16(), r.u32(), r.u32(), r.u8(), r.u32(), r.u32())
            for _ in range(r.u16())]
    assert r.pos == len(r.data), f"box_shop_info left {len(r.data) - r.pos} bytes"
    return rows


def box_get_count(client: "Client") -> list[int]:
    """cs_box_get_spirit_equip_count (0x2EEB) -> 0x2EEC: nine u32 figures."""
    r = Reader(client.call(CMD_BOX_GET_COUNT).payload)
    values = [r.u32() for _ in range(9)]
    assert r.pos == len(r.data), f"box_get_count left {len(r.data) - r.pos} bytes"
    return values


def box_free_info(client: "Client") -> list[int]:
    """cs_box_free_info (0x2EEF) -> 0x2EF0: six used counters + two maxima."""
    r = Reader(client.call(CMD_BOX_FREE_INFO).payload)
    values = [r.u8() for _ in range(8)]
    assert r.pos == len(r.data), f"box_free_info left {len(r.data) - r.pos} bytes"
    return values


def _read_box_pull(payload: bytes) -> tuple[int, list[tuple[int, int, int]]]:
    r = Reader(payload)
    status = r.u8()
    rewards = []
    if status == 1:
        for _ in range(r.u16()):
            wire_type = r.u8()
            value = r.u32()
            if wire_type >= 6:
                rewards.append((wire_type, value >> 16, value & 0xFFFF))
            else:
                rewards.append((wire_type, 0, value))
    assert r.pos == len(r.data), f"box pull left {len(r.data) - r.pos} bytes"
    return status, rewards


def box_free_open(client: "Client", free_id: int) -> tuple[int, list[tuple[int, int, int]]]:
    """cs_box_free_open (0x2EF1) {u8 freeId} -> 0x2EF2 {status, count, rows}."""
    return _read_box_pull(client.call(CMD_BOX_FREE_OPEN, bytes([free_id])).payload)


def box_shop(client: "Client", box_id: int, mode: int) -> tuple[int, list[tuple[int, int, int]]]:
    """cs_box_shop (0x2EE3) {u32 boxId, u8 mode} -> 0x2EE4 same pull shape."""
    return _read_box_pull(
        client.call(CMD_BOX_SHOP, struct.pack(">IB", box_id, mode)).payload)


def box_ticket_info(client: "Client") -> tuple[int, int]:
    """cs_box_ticket_info (0x2F00, empty) -> 0x2F01 {u16 costOne, u16 costTen}."""
    r = Reader(client.call(CMD_BOX_TICKET_INFO).payload)
    costs = (r.u16(), r.u16())
    assert r.pos == len(r.data), f"box_ticket_info left {len(r.data) - r.pos} bytes"
    return costs


def box_ticket_shop(client: "Client", mode: int) -> tuple[int, list[tuple[int, int, int]]]:
    """cs_box_ticket_shop (0x2EFE) {u8 mode} -> 0x2EFF pull shape.

    The client's cs_box_ticket_shop @0x1d08690 writes mode with WriteUINT8 even
    though protocol.yaml tags the argument ``int``.
    """
    return _read_box_pull(
        client.call(CMD_BOX_TICKET_SHOP, bytes([mode])).payload)


def _read_box_open(payload: bytes) -> tuple[int, list[tuple[int, int, int]], int]:
    r = Reader(payload)
    status = r.u8()
    rewards = []
    item_id = 0
    if status == 1:
        for _ in range(r.u16()):
            wire_type = r.u8()
            value = r.u32()
            if wire_type >= 6:
                rewards.append((wire_type, value >> 16, value & 0xFFFF))
            else:
                rewards.append((wire_type, 0, value))
        item_id = r.u16()
    assert r.pos == len(r.data), f"box open left {len(r.data) - r.pos} bytes"
    return status, rewards, item_id


def box_item(client: "Client", item_id: int) -> tuple[int, list[tuple[int, int, int]], int]:
    """cs_box_item (0x2EE1) {u16 itemId} -> 0x2EE2 (status, rows, trailing box id)."""
    return _read_box_open(client.call(CMD_BOX_ITEM, struct.pack(">H", item_id)).payload)


def box_item_multi(client: "Client", item_id: int,
                   count: int) -> tuple[int, list[tuple[int, int, int]], int]:
    """cs_box_item_multi (0x2EED) {u16 itemId, u32 count} -> 0x2EEE."""
    return _read_box_open(
        client.call(CMD_BOX_ITEM_MULTI, struct.pack(">HI", item_id, count)).payload)


def box_shopboxdetail(client: "Client") -> list[int]:
    """cs_box_shopboxdtl (0x2EF4, empty) -> 0x2EF5: nine u32 refresh times."""
    r = Reader(client.call(CMD_BOX_SHOPBOXDETAIL).payload)
    values = [r.u32() for _ in range(9)]
    assert r.pos == len(r.data), f"box_shopboxdetail left {len(r.data) - r.pos} bytes"
    return values


def box_shop_view(client: "Client", box_id: int,
                  mode: int) -> tuple[int, list[tuple[int, int, int]]]:
    """cs_box_shop_view (0x2EF6) {u32 boxId, u8 mode} -> 0x2EF7 {status, rows}."""
    return _read_box_pull(
        client.call(CMD_BOX_SHOP_VIEW, struct.pack(">IB", box_id, mode)).payload)


def box_shop_refresh(client: "Client", box_id: int, mode: int
                     ) -> tuple[int, list[tuple[int, int, int]], int]:
    """cs_box_shop_refresh (0x2EF8) -> 0x2EF9 {status, rows, u32 refreshTime}."""
    r = Reader(client.call(CMD_BOX_SHOP_REFRESH,
                           struct.pack(">IB", box_id, mode)).payload)
    status = r.u8()
    rewards = []
    refresh_time = 0
    if status == 1:
        for _ in range(r.u16()):
            wire_type = r.u8()
            value = r.u32()
            if wire_type >= 6:
                rewards.append((wire_type, value >> 16, value & 0xFFFF))
            else:
                rewards.append((wire_type, 0, value))
        refresh_time = r.u32()
    assert r.pos == len(r.data), f"box shop refresh left {len(r.data) - r.pos} bytes"
    return status, rewards, refresh_time


def box_shop_get(client: "Client", box_id: int, mode: int) -> int:
    """cs_box_shop_get (0x2EFA) -> 0x2EFB: exactly one status byte."""
    payload = client.call(CMD_BOX_SHOP_GET,
                          struct.pack(">IB", box_id, mode)).payload
    assert len(payload) == 1, f"box shop get returned {len(payload)} bytes"
    return payload[0]


def box_free_get(client: "Client", free_id: int) -> int:
    """cs_box_free_get (0x2EFC) {u8 freeId} -> 0x2EFD: exactly one status byte."""
    payload = client.call(CMD_BOX_FREE_GET, bytes([free_id])).payload
    assert len(payload) == 1, f"box free get returned {len(payload)} bytes"
    return payload[0]


def _read_rate_groups(r: Reader) -> list[dict]:
    groups = []
    for _ in range(r.u16()):
        group = {"id": r.u32(), "name": r.string(), "items": []}
        for _ in range(r.u16()):
            group["items"].append({
                "id": r.u32(),
                "name": r.string(),
                "probability": r.u16(),
                "count": r.u32(),
                "type": r.u8(),
            })
        groups.append(group)
    return groups


def rate_info(client: "Client") -> list[tuple[int, str]]:
    """cs_rate_info (0x5B69) -> 0x5B6B: [(class id, class name), ...]."""
    r = Reader(client.call(CMD_RATE_INFO).payload)
    classes = [(r.u8(), r.string()) for _ in range(r.u16())]
    assert r.pos == len(r.data), f"rate_info left {len(r.data) - r.pos} bytes"
    return classes


def rate_class(client: "Client", class_id: int) -> tuple[int, list[dict]]:
    """cs_rate_class (0x5B6C) {u8 id} -> 0x5B6F {u8 id, u16 groups, ...}."""
    r = Reader(client.call(CMD_RATE_CLASS, bytes([class_id])).payload)
    echoed = r.u8()
    groups = _read_rate_groups(r)
    assert r.pos == len(r.data), f"rate_class left {len(r.data) - r.pos} bytes"
    return echoed, groups


def rate_search(client: "Client", keyword: str,
                ids: list[int] | tuple[int, ...] = ()) -> tuple[list[int], str, list[dict]]:
    """cs_rate_search (0x5B70) -> 0x5B71 echoes ids+keyword then groups."""
    raw = keyword.encode("utf-8")
    payload = (struct.pack(">H", len(ids))
               + b"".join(struct.pack(">I", item_id) for item_id in ids)
               + struct.pack(">H", len(raw)) + raw)
    r = Reader(client.call(CMD_RATE_SEARCH, payload).payload)
    echoed_ids = [r.u32() for _ in range(r.u16())]
    echoed_keyword = r.string()
    groups = _read_rate_groups(r)
    assert r.pos == len(r.data), f"rate_search left {len(r.data) - r.pos} bytes"
    return echoed_ids, echoed_keyword, groups


def local_day_end(now: float | None = None) -> int:
    """Local next-midnight epoch, matching World's LocalDayEnd()."""
    lt = time.localtime(time.time() if now is None else now)
    return int(time.mktime((lt.tm_year, lt.tm_mon, lt.tm_mday + 1,
                            0, 0, 0, 0, 0, -1)))


def mail_unread(client: "Client") -> list[int]:
    """cs_mail_unread_num (0x2C9C, empty body) -> 0x2C9D: u16 n + n u8 counts."""
    r = Reader(client.call(CMD_MAIL_UNREAD_NUM).payload)
    return [r.u8() for _ in range(r.u16())]


def mail_info(client: "Client", box: int) -> dict:
    """cs_mail_info (0x2C89) -> 0x2C8A, decoded per TK_MailsOperator::insert.

    The request is {u8 table, u64 cursor}: TK_MailData::cs_mail_info @0x1d7fc28
    sends the id of the first mail it already cached (0 for an empty box), and the
    server answers with the whole box regardless.
    """
    r = Reader(client.call(CMD_MAIL_INFO, struct.pack(">BQ", box, 0)).payload)
    status = r.u8()
    result = {"status": status, "mailbox": None, "flag": None, "mails": [], "unread": []}
    if status != 1:
        return result
    result["mailbox"] = r.u8()
    result["flag"] = r.u8()
    for _ in range(r.u16()):
        mail = {}
        mail["id"] = r.u64()
        mail["kind"] = r.u8()
        r.u32()
        mail["title"] = r.string()
        mail["content"] = r.string()
        mail["time"] = r.u32()
        mail["tid"] = r.u16()
        for _ in range(r.u16()):  # ParamListParser entries
            mail.setdefault("params", 0)
            mail["params"] += 1
            raise AssertionError("the server never sends mail params")
        mail["items"] = []
        mail["gers"] = []
        if r.u16():
            mail["items"] = [(r.u16(), r.u32()) for _ in range(r.u16())]
            mail["gers"] = [(r.u16(), r.u32()) for _ in range(r.u16())]
        r.u32()
        r.u8()
        result["mails"].append(mail)
    result["unread"] = [r.u8() for _ in range(r.u16())]
    assert r.pos == len(r.data), f"mail_info left {len(r.data) - r.pos} bytes"
    return result


def mail_grant(client: "Client", box: int, tid: int, content: str, item_id: int,
               item_count: int, ger_id: int = 0, ger_count: int = 0) -> int:
    """Server-local kCmdMailGrant (0xF004) -> {u8 status, u64 mailId}.

    The optional (ger_id, ger_count) tail is a test-only attachment the server
    reads when six extra bytes are present; current callers omit it.
    """
    text = content.encode("utf-8")
    body = struct.pack(">BH", box, tid) + struct.pack(">H", len(text)) + text
    body += struct.pack(">HI", item_id, item_count)
    if ger_id or ger_count:
        body += struct.pack(">HI", ger_id, ger_count)
    r = Reader(client.call(CMD_MAIL_GRANT, body).payload)
    assert r.u8() == 1, "mail grant refused"
    return r.u64()


def mail_draw(client: "Client", mail_id: int) -> int:
    """cs_mail_draw_reward (0x2C8E, u64 mailId) -> 0x2C8F: one status byte."""
    return Reader(
        client.call(CMD_MAIL_DRAW_REWARD, struct.pack(">Q", mail_id)).payload).u8()


def mail_delete(client: "Client", mail_id: int, box: int = 1) -> int:
    """cs_mail_delete (0x2C90, {u64 mailId, u8 table}) -> 0x2C91: one status byte.

    The client drops the mail locally whatever the status is, so 1 = deleted and
    2 = not found are the only answers that keep the list honest.
    """
    return Reader(
        client.call(CMD_MAIL_DELETE, struct.pack(">QB", mail_id, box)).payload).u8()


def mail_draw_all(client: "Client") -> tuple[list[dict], int | None]:
    """cs_mail_draw_all (0x2CB6, empty) -> 0x2CB7.

    TK_MailMainView::onServerMsgRecv reads u16 n and then n p_reward blocks
    (TK_RewardData::init: coin/role_exp/ger_exp/gold/reputation, item rows of
    typeID/level/rank/num, ger rows of three u16). The trailing status byte is
    only read when n == 0, where 2 means "nothing to claim".
    """
    r = Reader(client.call(CMD_MAIL_DRAW_ALL).payload)
    blocks = []
    for _ in range(r.u16()):
        block = {"coin": r.u32(), "role_exp": r.u32(), "ger_exp": r.u32(), "gold": r.u32(),
                 "reputation": r.u32(), "items": [], "gers": []}
        for _ in range(r.u16()):
            item_id = r.u16()
            r.u16()
            r.u8()
            block["items"].append((item_id, r.u16()))
        for _ in range(r.u16()):
            r.u16()
            r.u16()
            r.u16()
        blocks.append(block)
    return blocks, (r.u8() if r.pos < len(r.data) else None)


def currency_pushes(client: "Client") -> tuple[int | None, int | None, int | None]:
    """Read the two top-bar pushes queued by the last call.

    TK_RoleData::onServerMsgRecv @0x1e3bbd8 sends 0x277D to sc_role_update_coin
    ({u64 金币, u64 徽章}) and 0x277F to sc_role_update_gold ({u32 钻石}). Neither
    is in protocol.yaml: they are pure pushes, so the client only sees them when
    they arrive after a reply. A cheap request flushes the socket.
    """
    client.call(CMD_VERSION)  # flush: pushes ride behind the next reply
    coin_frame = next((p for p in client.pushes if p.cmd == 0x277D), None)
    gold_frame = next((p for p in client.pushes if p.cmd == 0x277F), None)
    coin = badge = diamond = None
    if coin_frame is not None:
        r = Reader(coin_frame.payload)
        coin, badge = r.u64(), r.u64()
    if gold_frame is not None:
        diamond = Reader(gold_frame.payload).u32()
    return coin, badge, diamond


def item_pushes(client: "Client") -> list[tuple[int, int, int, int]]:
    """Read the item frames queued by the last call: (cmd, uid, itemId, count).

    Two frames carry the same job and the server picks by whether the stack is
    new for the client:
      * 0x2975 sc_item_new (ItemManager::sc_item_new @0x1caa6f8): u16 count, then
        per item a u64 uid plus ReadFromItemSteam(b=1), i.e. the 38-byte record
        WriteItemRecord emits. It *appends* the ItemData to the bag array even
        for a known uid, and getItemEntityCount sums that array, so it is only
        sent for stacks the client does not have yet.
      * 0x2976 sc_item_update (ItemManager::sc_item_update @0x1ca3b14): u16
        count, then per item a u64 uid plus u32 number. It only raises the count
        of an existing ItemData, no array change.
    """
    client.call(CMD_VERSION)  # flush: pushes ride behind the next reply
    out = []
    for frame in client.pushes:
        if frame.cmd not in (0x2975, 0x2976):
            continue
        r = Reader(frame.payload)
        for _ in range(r.u16()):
            uid = r.u64()
            if frame.cmd == 0x2976:
                out.append((frame.cmd, uid, uid, r.u32()))
                continue
            record = r.pos
            item_id = r.u16()
            r.u16()   # level
            r.u8()    # rank
            count = r.u32()
            r.pos = record + 38  # ItemData::ReadFromItemSteam(b=1) is 38 bytes
            out.append((frame.cmd, uid, item_id, count))
    return out


def item_counts(client: "Client") -> dict[int, tuple[int, int]]:
    """{item id: (cmd, count)} from the frames queued by the last call."""
    return {item_id: (cmd, count) for cmd, _, item_id, count in item_pushes(client)}


def item_deletes(client: "Client") -> list[int]:
    """uids announced by 0x297b sc_item_delete_notify (u16 count + u64 rows)."""
    client.call(CMD_VERSION)  # flush: pushes ride behind the next reply
    out = []
    for frame in client.pushes:
        if frame.cmd != 0x297B:
            continue
        r = Reader(frame.payload)
        for _ in range(r.u16()):
            out.append(r.u64())
    return out


def ger_adds(client: "Client") -> list[dict]:
    """Spirits announced by 0x28ea sc_ger_new_list (u16 count + snapshots)."""
    client.call(CMD_VERSION)  # flush: pushes ride behind the next reply
    out = []
    for frame in client.pushes:
        if frame.cmd != 0x28EA:
            continue
        r = Reader(frame.payload)
        for _ in range(r.u16()):
            out.append(read_ger_record(r))
        assert r.pos == len(r.data), f"ger_adds left {len(r.data) - r.pos} bytes"
    return out


def all_ger_records(client: "Client") -> list[dict]:
    """All cs_ger_info rows using the top-level copyData reader."""
    r = Reader(client.call(CMD_GER_INFO).payload)
    r.u16(); r.u16()
    rows = [read_ger_record(r) for _ in range(r.u16())]
    assert r.pos == len(r.data), f"ger_info left {len(r.data) - r.pos} bytes"
    return rows


def read_alpha_ger_data(r: "Reader") -> dict:
    """One GerData::copyAlphaData body after its u64 gerUID."""
    return {
        "type_id": r.u16(),
        "quality": r.u16(),
        "level": r.u16(),
        "fight_power": r.u128(),
        "exp": r.u64(),
        "skin_id": r.u32(),
        "online_attrs": [(r.u16(), r.u64()) for _ in range(r.u16())],
        "break_level": r.u16(),
        "extra_attrs": [(r.u16(), r.u64()) for _ in range(r.u16())],
        "enormous_exp": r.u64(),
        "enormous_level": r.u32(),
        "enormous_skin": r.u8(),
    }


def alpha_ger_bag_list(client: "Client") -> tuple[list[dict], bool]:
    """cs_alphaGer_bagList 0x48A9 -> 0x48AB (GerData::copyAlphaData rows)."""
    reply = client.call(CMD_ALPHA_GER_BAG_LIST)
    assert reply.cmd == SC_ALPHA_GER_BAG_LIST, hex(reply.cmd)
    r = Reader(reply.payload)
    rows = []
    for _ in range(r.u16()):
        row = {"ger_id": r.u64()}
        row.update(read_alpha_ger_data(r))
        rows.append(row)
    return rows, r.pos == len(r.data)


def alpha_ger_attr(client: "Client", ger_uid: int, mode: int = 1
                   ) -> tuple[int, int, list[tuple[int, int]], bool]:
    """cs_alphaGer_attr 0x48AD -> 0x48AE: uid, mode, server attr rows."""
    reply = client.call(CMD_ALPHA_GER_ATTR, struct.pack(">QB", ger_uid, mode))
    assert reply.cmd == SC_ALPHA_GER_ATTR, hex(reply.cmd)
    r = Reader(reply.payload)
    uid, out_mode = r.u64(), r.u8()
    attrs = [(r.u16(), r.u64()) for _ in range(r.u16())]
    return uid, out_mode, attrs, r.pos == len(r.data)


def alpha_equip_bag_list(client: "Client") -> tuple[list[dict], bool]:
    """cs_alphaEquip_bagList 0x490D -> 0x4910 (ReadFromAlphaEquipSteam rows)."""
    reply = client.call(CMD_ALPHA_EQUIP_BAG_LIST)
    assert reply.cmd == SC_ALPHA_EQUIP_BAG_LIST, hex(reply.cmd)
    r = Reader(reply.payload)
    rows = []
    for _ in range(r.u16()):
        row = {
            "item_uid": r.u64(),
            "item_id": r.u16(),
            "level": r.u16(),
            "exp": r.u64(),
            "rank": r.u8(),
            "ger_id": r.u64(),
            "pos": r.u8(),
            "world_ger_id": r.u64(),
            "world_pos": r.u8(),
            "attrs": [(r.u16(), r.u64()) for _ in range(r.u16())],
            "diamonds": [(r.u8(), r.u64()) for _ in range(r.u16())],
            "alpha_rank": r.u16(),
            "alpha_rank_attrs": [(r.u16(), r.u64())
                                 for _ in range(r.u16())],
            "alpha_soul_id": r.u16(),
            "soul_attrs": [(r.u16(), r.u64()) for _ in range(r.u16())],
            "mini_nature": r.u16(),
            "mini_level": r.u16(),
            "mini_exp": r.u64(),
        }
        rows.append(row)
    return rows, r.pos == len(r.data)


def alpha_equip_inlay_diamond(client: "Client", equip_uid: int, slot: int,
                              diamond_uid: int
                              ) -> tuple[int, int, int, int, int, int, bool]:
    """cs_alphaEquip_inlay_diamond 0x4913 -> 0x4914 fixed six-field reply."""
    reply = client.call(CMD_ALPHA_EQUIP_INLAY_DIAMOND,
                        struct.pack(">QBQ", equip_uid, slot, diamond_uid))
    assert reply.cmd == SC_ALPHA_EQUIP_INLAY_DIAMOND, hex(reply.cmd)
    r = Reader(reply.payload)
    status, out_equip, out_slot = r.u8(), r.u64(), r.u8()
    out_diamond, old_diamond, old_equip = r.u64(), r.u64(), r.u64()
    return (status, out_equip, out_slot, out_diamond, old_diamond, old_equip,
            r.pos == len(r.data))


def alpha_equip_diamond_reinforce_cost(
        client: "Client"
) -> tuple[int, list[tuple[int, list[tuple[int, int]]]], bool]:
    """cs_alphaEquip_diamond_reinforce_cost 0x4917 -> 0x491a."""
    reply = client.call(CMD_ALPHA_EQUIP_DIAMOND_REINFORCE_COST)
    assert reply.cmd == SC_ALPHA_EQUIP_DIAMOND_REINFORCE_COST, hex(reply.cmd)
    r = Reader(reply.payload)
    material = r.u32()
    groups = []
    for _ in range(r.u16()):
        star = r.u8()
        levels = [(r.u8(), r.u32()) for _ in range(r.u16())]
        groups.append((star, levels))
    return material, groups, r.pos == len(r.data)


def alpha_equip_reinforce_diamond(
        client: "Client", diamond_uid: int
) -> tuple[int, int, int | None, list[tuple[int, int]],
           list[tuple[int, int]], bool]:
    """cs_alphaEquip_reinforce_diamond 0x491b -> 0x491c.

    PM_AlphaGerManager::sc_alphaEquip_reinforce_diamond @0x12af9dc reads only
    {u8 status, u64 diamondUID} on failure; level and the two attribute lists
    follow only when status is 0.
    """
    reply = client.call(CMD_ALPHA_EQUIP_REINFORCE_DIAMOND,
                        struct.pack(">Q", diamond_uid))
    assert reply.cmd == SC_ALPHA_EQUIP_REINFORCE_DIAMOND, hex(reply.cmd)
    r = Reader(reply.payload)
    status, out_uid = r.u8(), r.u64()
    level = None
    old_attrs: list[tuple[int, int]] = []
    new_attrs: list[tuple[int, int]] = []
    if status == ALPHA_EQUIP_REINFORCE_OK:
        level = r.u16()
        old_attrs = [(r.u16(), r.u64()) for _ in range(r.u16())]
        new_attrs = [(r.u16(), r.u64()) for _ in range(r.u16())]
    return (status, out_uid, level, old_attrs, new_attrs,
            r.pos == len(r.data))


def alpha_equip_rank_roll(role_uid: int, item_id: int, rank: int,
                          material_before: int) -> int:
    """Mirror of World::OnAlphaEquipAlphaRankUp's deterministic per-10000 roll."""
    mask = (1 << 64) - 1
    serial = ((rank << 32) ^ (item_id << 16) ^ material_before) & mask
    x = (((role_uid << 32) & mask) ^
         ((serial * 0x9E3779B97F4A7C15) & mask)) & mask
    x ^= x >> 30
    x = (x * 0xBF58476D1CE4E5B9) & mask
    x ^= x >> 27
    x = (x * 0x94D049BB133111EB) & mask
    x ^= x >> 31
    return x % 10000


def alpha_equip_spirit_roll(role_uid: int, item_id: int, old_soul: int,
                            material_before: int) -> int:
    """Mirror of World::OnAlphaEquipSpirit's deterministic per-10000 roll."""
    return alpha_equip_rank_roll(role_uid, item_id, old_soul,
                                 material_before)


def alpha_soul_candidates(material_id: int) -> list[int]:
    """The 42001..42012 material -> quality/family -> soul id candidates."""
    if not (ALPHA_SOUL_MATERIAL_MIN <= material_id <=
            ALPHA_SOUL_MATERIAL_MAX):
        return []
    offset = material_id - ALPHA_SOUL_MATERIAL_MIN
    quality = offset // 4 + 1
    group = offset % 4
    base = (quality - 1) * 10
    if group == 0:
        return [base + 1, base + 2, base + 3]
    if group == 1:
        return [base + 4, base + 5, base + 6]
    if group == 2:
        return [base + 7, base + 8]
    return [base + 9, base + 10]


def alpha_soul_expected_attrs(soul_id: int) -> list[tuple[int, int]]:
    """Derived attr row from alphaequip_soul_information type/quality."""
    quality = (soul_id - 1) // 10 + 1
    soul_type = (soul_id - 1) % 10 + 1
    if soul_type <= 3:
        return [(113, quality * 300 + 300)]
    if soul_type <= 6:
        return [(107, quality * 300 + 300)]
    if soul_type <= 8:
        return [(108, quality * 300 + 300)]
    if soul_type == 9:
        return [(115, quality * 3 + 3)]
    return [(116, quality * 3 + 3)]


def alpha_equip_spirit(
        client: "Client", item_uid: int, material_id: int
) -> tuple[int, int | None, int | None, list[tuple[int, int]], bool]:
    """cs_alphaEquip_spirit 0x4925 -> 0x4926.

    PM_AlphaGerManager::sc_alphaEquip_spirit @0x12b02bc reads only status
    unless it is 1, then echoes {itemUID, alphaSoulID, attr rows}.
    """
    reply = client.call(CMD_ALPHA_EQUIP_SPIRIT,
                        struct.pack(">QH", item_uid, material_id))
    assert reply.cmd == SC_ALPHA_EQUIP_SPIRIT, hex(reply.cmd)
    r = Reader(reply.payload)
    status = r.u8()
    if status != ALPHA_EQUIP_SPIRIT_OK:
        return status, None, None, [], r.pos == len(r.data)
    out_uid, soul_id = r.u64(), r.u16()
    attrs = [(r.u16(), r.u64()) for _ in range(r.u16())]
    return status, out_uid, soul_id, attrs, r.pos == len(r.data)


def alpha_equip_alpha_rank(
        client: "Client", item_uid: int
) -> tuple[int, list[tuple[int, int]], int, int, bool]:
    """cs_alphaEquip_alphaRank 0x491e -> 0x491f."""
    reply = client.call(CMD_ALPHA_EQUIP_ALPHA_RANK,
                        struct.pack(">Q", item_uid))
    assert reply.cmd == SC_ALPHA_EQUIP_ALPHA_RANK, hex(reply.cmd)
    r = Reader(reply.payload)
    out_uid = r.u64()
    attrs = [(r.u16(), r.u64()) for _ in range(r.u16())]
    material_id = r.u32()
    material_count = r.u16()
    return out_uid, attrs, material_id, material_count, r.pos == len(r.data)


def alpha_equip_alpha_rank_up(
        client: "Client", item_uid: int,
        selections: list[tuple[int, int]] = []
) -> tuple[int, int, int | None, list[tuple[int, int]], bool]:
    """cs_alphaEquip_alphaRankUp 0x4920 -> 0x4921."""
    payload = struct.pack(">QH", item_uid, len(selections))
    for item_id, count in selections:
        payload += struct.pack(">IH", item_id, count)
    reply = client.call(CMD_ALPHA_EQUIP_ALPHA_RANK_UP, payload)
    assert reply.cmd == SC_ALPHA_EQUIP_ALPHA_RANK_UP, hex(reply.cmd)
    r = Reader(reply.payload)
    status, out_uid = r.u8(), r.u64()
    rank = None
    attrs: list[tuple[int, int]] = []
    if status == ALPHA_EQUIP_ALPHA_RANK_UP_OK:
        rank = r.u16()
        attrs = [(r.u16(), r.u64()) for _ in range(r.u16())]
    return status, out_uid, rank, attrs, r.pos == len(r.data)


def alpha_equip_up_equip(client: "Client", ger_uid: int, pos: int,
                         item_uid: int, mode: int = 1
                         ) -> tuple[int, int, int, int, int, bool]:
    """cs_alphaEquip_up_equip 0x4915 -> 0x4916 fixed five-field reply."""
    reply = client.call(CMD_ALPHA_EQUIP_UP_EQUIP,
                        struct.pack(">QBQB", ger_uid, pos, item_uid, mode))
    assert reply.cmd == SC_ALPHA_EQUIP_UP_EQUIP, hex(reply.cmd)
    r = Reader(reply.payload)
    status, out_ger, out_pos = r.u8(), r.u64(), r.u8()
    out_item, out_mode = r.u64(), r.u8()
    return (status, out_ger, out_pos, out_item, out_mode,
            r.pos == len(r.data))


def alpha_equip_down_equip(client: "Client", ger_uid: int, pos: int,
                           mode: int = 1
                           ) -> tuple[int, int | None, int | None,
                                      int | None, int | None, bool]:
    """cs_alphaEquip_down_equip_pos 0x4922 -> 0x4923.

    sc_alphaEquip_down_equip reads only status unless it is 0, then the echoed
    {gerUID, itemUID, pos, mode}. Failed replies therefore carry one byte.
    """
    reply = client.call(CMD_ALPHA_EQUIP_DOWN_EQUIP,
                        struct.pack(">QBB", ger_uid, pos, mode))
    assert reply.cmd == SC_ALPHA_EQUIP_DOWN_EQUIP, hex(reply.cmd)
    r = Reader(reply.payload)
    status = r.u8()
    if status != ALPHA_EQUIP_DOWN_OK:
        return status, None, None, None, None, r.pos == len(r.data)
    out_ger, out_item = r.u64(), r.u64()
    out_pos, out_mode = r.u8(), r.u8()
    return (status, out_ger, out_item, out_pos, out_mode,
            r.pos == len(r.data))


def alpha_ger_up_fight(client: "Client", ger_uid: int, pos: int,
                       mode: int = 1
                       ) -> tuple[int, int, int, int, bool]:
    """cs_alphaGer_up_fight 0x48B1 -> 0x48B2: status, uid, pos, mode."""
    reply = client.call(CMD_ALPHA_GER_UP_FIGHT,
                        struct.pack(">QBB", ger_uid, pos, mode))
    assert reply.cmd == SC_ALPHA_GER_UP_FIGHT, hex(reply.cmd)
    r = Reader(reply.payload)
    status, uid, out_pos, out_mode = r.u8(), r.u64(), r.u8(), r.u8()
    return status, uid, out_pos, out_mode, r.pos == len(r.data)


def alpha_ger_down_fight(client: "Client", ger_uid: int, mode: int = 1
                         ) -> tuple[int, int, int, bool]:
    """cs_alphaGer_down_fight 0x48B3 -> 0x48B4: status, uid, mode."""
    reply = client.call(CMD_ALPHA_GER_DOWN_FIGHT,
                        struct.pack(">QB", ger_uid, mode))
    assert reply.cmd == SC_ALPHA_GER_DOWN_FIGHT, hex(reply.cmd)
    r = Reader(reply.payload)
    status, uid, out_mode = r.u8(), r.u64(), r.u8()
    return status, uid, out_mode, r.pos == len(r.data)


def alpha_ger_up_enormous_exp(client: "Client", ger_uid: int,
                               material_id: int, count: int
                               ) -> tuple[int, int, dict | None, bool]:
    """cs_alphaGer_up_enormous_exp 0x48C7 -> 0x48C8.

    Returns (echoed gerUID, status, 0x48B0 update row or None, reply_exact).
    Leaves the pre-push frames in client.pushes for callers to inspect.
    """
    client.pushes.clear()
    reply = client.call(CMD_ALPHA_GER_UP_ENORMOUS_EXP,
                        struct.pack(">QHH", ger_uid, material_id, count))
    assert reply.cmd == SC_ALPHA_GER_UP_ENORMOUS_EXP, hex(reply.cmd)
    r = Reader(reply.payload)
    out_uid, status = r.u64(), r.u8()
    done = r.pos == len(r.data)
    update_row = None
    for frame in client.pushes:
        if frame.cmd != SC_ALPHA_GER_UPDATE:
            continue
        ur = Reader(frame.payload)
        assert ur.u8() == 1, "sc_alphaGer_update status must be 1"
        uid = ur.u64()
        row = {"ger_id": uid}
        row.update(read_alpha_ger_data(ur))
        assert ur.pos == len(ur.data), (
            f"sc_alphaGer_update left {len(ur.data) - ur.pos} bytes")
        update_row = row
    return out_uid, status, update_row, done


def pvppoint_push(client: "Client") -> int | None:
    """Read the 竞技场奖章 push queued by the last call.

    TK_RoleData::onServerMsgRecv @0x1e3bbd8 dispatches 0x27C3 to
    sc_role_update_pvppoint @0x1f3265c, which reads one u32 into +0xa0 -- the
    slot getCurrency(11) and the arena shop's 拥有 label read. Pure push, no
    protocol.yaml entry, so it only shows up behind the next reply.
    """
    client.call(CMD_VERSION)  # flush: pushes ride behind the next reply
    frame = next((p for p in client.pushes if p.cmd == 0x27C3), None)
    return None if frame is None else Reader(frame.payload).u32()


def challenge(client: "Client", page: int, dungeon_id: int) -> dict:
    """cs_battle_challenge (0x27DE): u8 status, and on 1 the settlement payload.

    TK_NetStructFight::sc_battle_challenge @0x1d9bfa4 reads three payloads in
    order: sc_fight_request (structDatas: u16 fighter count, the fighters, u32
    action count, u8 win), sc_fight_reward (p_reward) and sc_fight_sore (the star
    rating). Status 0 has no branch there, so only 1 starts a fight on the
    client. The fighter count must be non-zero - TK_SceneGame::loadArmy
    dereferences the first unit and an empty list is a SIGSEGV (M11_DOJANG.md).
    """
    r = Reader(client.call(CMD_BATTLE_CHALLENGE,
                           struct.pack(">BH", page, dungeon_id)).payload)
    out = {"status": r.u8(), "actions": None, "win": -1, "fighters": [],
           "exp": 0, "gold": 0, "score": 0, "dungeon": 0, "seed": 0, "log": []}
    if out["status"] != 1:
        return out
    r.u16()  # dungeon echo
    for _ in range(r.u16()):
        uid, type_id, slot = r.u64(), r.u16(), r.u8()
        hp, max_hp, attack, speed = r.u64(), r.u64(), r.u64(), r.u64()
        pos, pos2, camp = r.u16(), r.u16(), r.u8()
        r.u8(); r.u8()
        harm, extra = r.u32(), r.u64()
        out["fighters"].append({"uid": uid, "type": type_id, "slot": slot, "hp": hp,
                                "max_hp": max_hp, "attack": attack, "speed": speed,
                                "pos": pos, "pos2": pos2, "camp": camp,
                                "harm": harm, "extra": extra})
    out["actions"] = read_fight_actions(r)
    out["win"] = r.u8()
    # p_reward: u16 hasReward, u32 exp, u32 coin, u16 spirit rows,
    # u32 reputation, u16 item rows, u16 ger rows, u32 trailer.
    r.u16()
    out["exp"], out["gold"] = r.u32(), r.u32()
    for _ in range(r.u16()):
        r.u8(); r.u32(); r.u8()
    r.u32()
    for _ in range(r.u16()):
        r.u16(); r.u16(); r.u8(); r.u16()
    for _ in range(r.u16()):
        r.u16(); r.u16(); r.u16()
    r.u32()
    out["score"] = r.u8()
    # Telemetry the client never reads.
    out["dungeon"], out["seed"] = r.u32(), r.u64()
    r.u32(); r.u32()
    out["log"] = [(r.u8(), r.u8(), r.u32(), r.u32()) for _ in range(r.u16())]
    return out


def elite_list(client: "Client") -> list[tuple[int, int, int, tuple, list]]:
    """cs_battle_elite (0x27FE): [(chapterID, dungeonID, rank, counters, items)]."""
    r = Reader(client.call(CMD_BATTLE_ELITE).payload)
    rows = []
    for _ in range(r.u16()):
        chapter_id, dungeon_id, rank = r.u16(), r.u16(), r.u8()
        counters = tuple(r.u32() for _ in range(5))
        items = [(r.u16(), r.u16(), r.u8(), r.u16()) for _ in range(r.u16())]
        r.u16()  # ger list, always empty today
        rows.append((chapter_id, dungeon_id, rank, counters, items))
    return rows


def dojang_info(client: "Client") -> tuple[int, int, list[tuple[int, int]], int, int]:
    """cs_battle_dojang_info (0x27F5): the panel's four fields and no trailer.

    PM_DojangManager::sc_battle_dojang_info @0x1262bc8 reads
    u32 剩余扫荡次数, u32 今日已买次数, u16 n + n x {u8 chapterId, u8 state} and
    u32 今日可买次数. The leftover byte count is what proves there is no fifth
    field (the handoff docs used to claim an `openLayer` u32 came last).
    """
    r = Reader(client.call(CMD_DOJANG_INFO).payload)
    sweep_left = r.u32()
    bought = r.u32()
    chapters = [(r.u8(), r.u8()) for _ in range(r.u16())]
    can_buy = r.u32()
    return sweep_left, bought, chapters, can_buy, len(r.data) - r.pos


def dojang_fight(client: "Client", chapter_id: int) -> dict:
    """cs_battle_dojang_fight (0x27F7, one u8 chapter id) -> the settlement reply.

    PM_DojangManager::sc_battle_dojang_fight @0x126289c reads
      u8 status, u8 chapterId, u8 state,
      u16 1 + PM_RewardInfo (5 x u32, item rows, spirit rows),
      u16 1 + structDatas (u16 fighter count, fighters, u32 actionCount, u8 win),
      u16 0 (the third flag gates PM_LayerDoubleBattle).
    The fighter list must not be empty: TK_SceneGame::loadArmy dereferences the
    first fighter, and an empty list is a SIGSEGV on the device (M11_DOJANG.md).
    """
    r = Reader(client.call(CMD_DOJANG_FIGHT, bytes([chapter_id])).payload)
    out = {"status": r.u8()}
    if out["status"] != 1:
        return out
    out["chapter"], out["state"] = r.u8(), r.u8()
    out["has_reward"] = r.u16()
    out["reward"] = [r.u32() for _ in range(5)]
    out["items"] = [(r.u16(), r.u16(), r.u8(), r.u16()) for _ in range(r.u16())]
    out["gers"] = [(r.u16(), r.u16(), r.u16()) for _ in range(r.u16())]
    out["has_fight"] = r.u16()
    fighters = []
    for _ in range(r.u16()):
        uid, type_id, slot = r.u64(), r.u16(), r.u8()
        hp, max_hp, attack, speed = r.u64(), r.u64(), r.u64(), r.u64()
        pos, pos2, camp = r.u16(), r.u16(), r.u8()
        r.u8()   # padding
        r.u8()   # padding
        harm, extra = r.u32(), r.u64()
        fighters.append({"uid": uid, "type": type_id, "slot": slot, "hp": hp,
                         "max_hp": max_hp, "attack": attack, "speed": speed,
                         "pos": pos, "pos2": pos2, "camp": camp,
                         "harm": harm, "extra": extra})
    out["fighters"] = fighters
    out["actions"] = read_fight_actions(r)
    out["win"] = r.u8()
    out["has_double"] = r.u16()
    out["trailing"] = len(r.data) - r.pos
    return out


def dojang_harvest(client: "Client", chapter_id: int) -> dict:
    """cs_battle_dojang_harvest (0x27F9, one u8 chapter id) -> the sweep reply.

    PM_DojangManager::sc_battle_dojang_harvest @0x12616c8 reads
      u8 status                     (only 1 continues and decrements +0x1c)
      u16                           (read into a stack slot, never loaded again)
      TK_RewardData                 (5 x u32, item rows, spirit rows; @0x1e2c97c)
    and turns the block into TK_LayerRewardMore. Nothing follows it.
    """
    r = Reader(client.call(CMD_DOJANG_HARVEST, bytes([chapter_id])).payload)
    out = {"status": r.u8()}
    if out["status"] != 1:
        return out
    out["flag"] = r.u16()
    out["reward"] = [r.u32() for _ in range(5)]
    out["items"] = [(r.u16(), r.u16(), r.u8(), r.u16()) for _ in range(r.u16())]
    out["gers"] = [(r.u16(), r.u16(), r.u16()) for _ in range(r.u16())]
    out["trailing"] = len(r.data) - r.pos
    return out


def dojang_buy(client: "Client", count: int) -> dict:
    """cs_battle_dojang_buy (0x27FB, one u32 count) -> the purchase reply.

    PM_DojangManager::sc_battle_dojang_buy @0x12618b4 reads
      u8 status
      1 -> u32 剩余扫荡次数, u32 今日已买次数, u32 今日可买次数 + success text
      2 -> the 钻石不足 text (10000127); anything else returns silently
    The client never sends a price: PM_LayerDojangMain::onConfirmBuy @0x14658b8
    forwards the count the buy-chance dialog collected, and the dialog's ladder
    comes from xml/allbuy row 1 (200/400/600 diamonds).
    """
    r = Reader(client.call(CMD_DOJANG_BUY, struct.pack(">I", count)).payload)
    out = {"status": r.u8()}
    if out["status"] != 1:
        return out
    out["sweep_left"], out["bought"], out["can_buy"] = r.u32(), r.u32(), r.u32()
    out["trailing"] = len(r.data) - r.pos
    return out


def guide_state(client: "Client") -> int:
    """cs_role_get_guide_state (0x27A9) -> u16; sc_role_get_guide_state reads one
    ReadUINT16 into TK_TutorialManager+0x28, with no status byte."""
    return Reader(client.call(CMD_GUIDE_GET).payload).u16()


def log_guide_state(client: "Client", state: int) -> None:
    """cs_role_log_guide_state (0x2798, u16) asks for no reply."""
    client.send(CMD_GUIDE_LOG, struct.pack(">H", state))


def set_guide_state(client: "Client", state: int) -> int:
    """cs_role_set_guide_state (0x27AB, u16) -> u8 status (1 is silent)."""
    return Reader(client.call(CMD_GUIDE_SET, struct.pack(">H", state)).payload).u8()


def pvp_get_list(client: "Client") -> tuple[int, list[dict], int, bool]:
    """cs_pvp_get_list (0x2A31, empty) -> the 0x2A32 opponent list.

    TK_DataPVPManager::sc_pvp_get_list @0x1c764dc reads the player's rank, the
    opponent count, one 9-field TK_DataPVPRank record each, and the best rank
    (read even when the count is 0). No status byte anywhere.
    """
    r = Reader(client.call(CMD_PVP_GET_LIST).payload)
    rank = r.u16()
    rows = []
    for _ in range(r.u16()):
        rows.append({
            "role_id": r.u32(),
            "is_male": r.u8(),
            "level": r.u16(),
            "title": r.u8(),
            "name": r.string(),
            "fight_power": r.u128(),
            "rank": r.u16(),
            "head": r.u32(),
            "vip": r.u8(),
        })
    best = r.u16()
    return rank, rows, best, r.pos == len(r.data)


def read_fight_frame(r: "Reader") -> dict:
    """Read TK_NetStructFight::structDatas: fighters, actions and the win byte.

    Shared by cs_pvp_fight, cs_pvp_free_fight and cs_pvp_eight_replay, all of
    which hand the same body to structDatas @0x1e9b334.
    """
    out = {"fighters": [], "actions": None, "win": -1}
    for _ in range(r.u16()):
        uid, type_id, slot = r.u64(), r.u16(), r.u8()
        hp, max_hp, attack, speed = r.u64(), r.u64(), r.u64(), r.u64()
        pos, pos2, camp = r.u16(), r.u16(), r.u8()
        r.u8(); r.u8()
        harm, extra = r.u32(), r.u64()
        out["fighters"].append({"uid": uid, "type": type_id, "slot": slot,
                                "hp": hp, "max_hp": max_hp, "attack": attack,
                                "speed": speed, "pos": pos, "pos2": pos2,
                                "camp": camp, "harm": harm, "extra": extra})
    out["actions"] = read_fight_actions(r)
    out["win"] = r.u8()
    return out


def pvp_fight(client: "Client", target_id: int, target_rank: int) -> dict:
    """cs_pvp_fight (0x2A34) -> the 0x2A35 settlement payload.

    TK_DataPVPManager::sc_pvp_fight @0x1c76278 reads u8 status and, only for 1,
    a u16 flag (0 = no scene), the structDatas fight packet, the new rank, then
    exp / gold / reward gold. Status 2 means the displayed rank went stale, 4 is
    the generic failure, 3 is silent and 5/6 are "can't fight yourself"/"busy".
    """
    r = Reader(client.call(CMD_PVP_FIGHT,
                           struct.pack(">IH", target_id, target_rank)).payload)
    out = {"status": r.u8(), "fighters": [], "actions": None, "win": -1,
           "new_rank": 0, "medal": 0, "badge": 0, "reward_gold": 0}
    if out["status"] != 1:
        out["trailing"] = len(r.data) - r.pos
        return out
    out["has_fight"] = r.u16()
    out.update(read_fight_frame(r))
    out["new_rank"] = r.u16()
    out["medal"], out["badge"], out["reward_gold"] = r.u32(), r.u32(), r.u32()
    out["trailing"] = len(r.data) - r.pos
    return out


def pvp_free_fight(client: "Client", target_id: int, zone: int = 0) -> dict:
    """cs_pvp_free_fight (0x2A3B) -> sc_pvp_free_fight (0x2A3C).

    TK_DataPVPManager::sc_pvp_free_fight@0x1d76e08 reads u8 status and, only
    for status 1, feeds the rest directly to TK_NetStructFight::sc_fight_request
    (no flag, rank or reward fields). A free fight is a friendly replay with no
    arena attempt/rank/currency side effects.
    """
    r = Reader(client.call(CMD_PVP_FREE_FIGHT,
                           struct.pack(">II", target_id, zone)).payload)
    out = {"status": r.u8(), "fighters": [], "actions": None, "win": -1}
    if out["status"] != 1:
        out["trailing"] = len(r.data) - r.pos
        return out
    out.update(read_fight_frame(r))
    out["trailing"] = len(r.data) - r.pos
    return out


def pvp_replays(client: "Client") -> tuple[list[dict], bool]:
    """cs_pvp_get_first_eight_replays (0x2A36) -> 0x2A37 report list.

    TK_LyaerReportTop8::setData @0x1e2d364 reads a bare u16 count (no status
    byte) and installSingleData @0x1e2d960 reads winner string, loser string,
    u16 winnerRank, u16 unused, u64 uid, u32 timestamp per row.
    """
    r = Reader(client.call(CMD_PVP_GET_FIRST_EIGHT_REPLAYS).payload)
    rows = []
    for _ in range(r.u16()):
        rows.append({"winner": r.string(), "loser": r.string(),
                     "winner_rank": r.u16(), "unused": r.u16(),
                     "uid": r.u64(), "time": r.u32()})
    return rows, r.pos == len(r.data)


def pvp_eight_replay(client: "Client", uid: int) -> dict:
    """cs_pvp_eight_replay (0x2A39) -> 0x2A3A {u8 status, status==1 ? structDatas}.

    TK_PvpTable and PM_ChampionshipFunctionDialog sc_pvp_eight_replay read u8
    status; status 2 shows a message, otherwise the rest goes straight to
    TK_NetStructFight::sc_fight_request (no flag/rank/reward fields).
    """
    r = Reader(client.call(CMD_PVP_EIGHT_REPLAY, struct.pack(">Q", uid)).payload)
    out = {"status": r.u8(), "fighters": [], "actions": None, "win": -1}
    if out["status"] == 1:
        out.update(read_fight_frame(r))
    out["trailing"] = len(r.data) - r.pos
    return out


def dsign_rewards(r: "Reader", count: int) -> list[tuple[int, int, int]]:
    """Read PM_RewardView::readRewardTemplateValue rows.

    Returns (wire type, value, count): 1..5 carry a u32 amount, while 6 (道具)
    and 7 (精灵) pack the id into the high 16 bits and the count into the low 16
    (see WriteDailySignReward). The 6/7 split is the difference between an item
    icon and a spirit icon in 0x420D/0x420F, so the checks compare it.
    """
    rows = []
    for _ in range(count):
        kind = r.u8()
        packed = r.u32()
        if kind >= 6:
            rows.append((kind, packed >> 16, packed & 0xFFFF))
        else:
            rows.append((kind, packed, packed))
    return rows


def dsign_info(client: "Client") -> dict:
    """cs_dSign_info (0x4206) -> 0x4207 (no status byte)."""
    r = Reader(client.call(CMD_DSIGN_INFO).payload)
    out = {
        "birth_day": r.u32(),
        "seven_days": r.u32(),
        "history_total": r.u32(),
        "months": [],
    }
    for _ in range(r.u16()):
        out["months"].append({"start": r.u32(), "bitmap": r.u32(),
                              "signed_days": r.u16(), "claimed": r.u8()})
    out["today_signed"] = r.u8()
    out["last_month_date"] = r.u32()
    out["month_rewards"] = dsign_rewards(r, r.u16())
    out["left_draw"] = r.u16()
    out["pool_lv"] = r.u16()
    out["pool_lv_up_left"] = r.u16()
    out["chips"] = r.u32()
    out["consumed"] = r.pos == len(r.data)
    return out


def dsign_sign(client: "Client") -> dict:
    """cs_dSign_sign (0x4208) -> 0x4209 {u8 status, u16 n, n x value, u32 chips}."""
    r = Reader(client.call(CMD_DSIGN_SIGN).payload)
    out = {"status": r.u8(), "rewards": [], "chips": 0}
    if out["status"] != 1:
        out["trailing"] = len(r.data) - r.pos
        return out
    out["rewards"] = dsign_rewards(r, r.u16())
    out["chips"] = r.u32()
    out["trailing"] = len(r.data) - r.pos
    return out


def dsign_resign(client: "Client", month_start: int, day: int) -> dict:
    """cs_dSign_reSign (0x420A) -> 0x420B (same reward list shape as sign)."""
    r = Reader(client.call(CMD_DSIGN_RESIGN,
                           struct.pack(">IH", month_start, day)).payload)
    out = {"status": r.u8(), "rewards": [], "chips": 0}
    if out["status"] != 1:
        out["trailing"] = len(r.data) - r.pos
        return out
    out["rewards"] = dsign_rewards(r, r.u16())
    out["chips"] = r.u32()
    out["trailing"] = len(r.data) - r.pos
    return out


def dsign_seven(client: "Client") -> dict:
    """cs_dSign_get_sevenReward (0x420C) -> 0x420D.

    {u8 status, u16 n, n x p_rewardValue}; there is no chips slot after the
    list, and every non-1 status is a bare byte.
    """
    r = Reader(client.call(CMD_DSIGN_SEVEN).payload)
    out = {"status": r.u8(), "rewards": []}
    if out["status"] != 1:
        out["trailing"] = len(r.data) - r.pos
        return out
    out["rewards"] = dsign_rewards(r, r.u16())
    out["trailing"] = len(r.data) - r.pos
    return out


def dsign_mon(client: "Client") -> dict:
    """cs_dSign_get_monReward (0x420E) -> 0x420F (same shape as the 7-day box)."""
    r = Reader(client.call(CMD_DSIGN_MON).payload)
    out = {"status": r.u8(), "rewards": []}
    if out["status"] != 1:
        out["trailing"] = len(r.data) - r.pos
        return out
    out["rewards"] = dsign_rewards(r, r.u16())
    out["trailing"] = len(r.data) - r.pos
    return out


def dsign_feed(client: "Client") -> dict:
    """cs_dSign_mark_mon (0x4210) -> 0x4211 {u8 status}."""
    r = Reader(client.call(CMD_DSIGN_FEED).payload)
    return {"status": r.u8(), "trailing": len(r.data) - r.pos}


def dsign_draw(client: "Client") -> dict:
    """cs_dSign_draw (0x4212) -> 0x4213 pool draw."""
    r = Reader(client.call(CMD_DSIGN_DRAW).payload)
    out = {"status": r.u8(), "rewards": []}
    if out["status"] != 1:
        out["trailing"] = len(r.data) - r.pos
        return out
    out["reward_index"] = r.u8()
    out["pool_lv"] = r.u16()
    out["rewards"] = dsign_rewards(r, r.u16())
    out["left_draw"] = r.u16()
    out["pool_lv_up_left"] = r.u16()
    out["trailing"] = len(r.data) - r.pos
    return out


def dsign_laohuji(client: "Client", bet: int) -> dict:
    """cs_dSign_laohuji (0x4214) -> 0x4215 slot-machine result."""
    r = Reader(client.call(CMD_DSIGN_LAOHUJI, struct.pack(">I", bet)).payload)
    out = {"status": r.u8(), "reels": [], "ratio": 0, "payout": 0}
    if out["status"] != 1:
        out["trailing"] = len(r.data) - r.pos
        return out
    reel_count = r.u16()
    out["reels"] = [r.u8() for _ in range(reel_count)]
    out["ratio"] = r.u32()
    out["payout"] = r.u32()
    out["trailing"] = len(r.data) - r.pos
    return out


def dsign_convert(client: "Client", kind: int, amount: int) -> dict:
    """cs_dSign_convert_chip (0x4216) -> 0x4217 exchange result.

    The manager listener reads {u8 status, u32 chipDelta}; the exchange layer
    additionally reads u8 reserved + u32 diamondDelta before closing.
    """
    r = Reader(client.call(CMD_DSIGN_CONVERT,
                           struct.pack(">BI", kind, amount)).payload)
    out = {"status": r.u8(), "chip_delta": 0, "reserved": 0, "diamond_delta": 0}
    if out["status"] != 1:
        out["trailing"] = len(r.data) - r.pos
        return out
    raw_delta = r.u32()
    out["chip_delta"] = struct.unpack(">i", struct.pack(">I", raw_delta))[0]
    out["reserved"] = r.u8()
    out["diamond_delta"] = r.u32()
    out["trailing"] = len(r.data) - r.pos
    return out


def legacy_sign_row(r: "Reader") -> dict:
    return {"sign": r.u8(), "rewards": dsign_rewards(r, r.u16()), "is_get": r.u8()}


def legacy_sign_info(client: "Client") -> dict:
    """cs_sign_reward_info (0x50DD) -> 0x50DE.

    sc_sign_reward_info @0x133db64 reads u8 status and, only for 1, two lists
    of PM_SingleSignReward ({u8 signCount, u16 n, n x p_rewardValue, u8 isGet}),
    then u8 sumSignCount and u8 isGetSignReward.
    """
    r = Reader(client.call(CMD_SIGN_REWARD_INFO).payload)
    out = {"status": r.u8(), "month": [], "sums": [], "signed": 0, "today": 0}
    if out["status"] != 1:
        out["trailing"] = len(r.data) - r.pos
        return out
    for _ in range(r.u16()):
        out["month"].append(legacy_sign_row(r))
    for _ in range(r.u16()):
        out["sums"].append(legacy_sign_row(r))
    out["signed"] = r.u8()
    out["today"] = r.u8()
    out["consumed"] = r.pos == len(r.data)
    return out


def legacy_sign(client: "Client", kind: int, sign_count: int) -> dict:
    """cs_sign_reward (0x50E0) -> 0x50E1 {u8 status, u8 type, u8 signCount,
    u16 n, n x p_rewardValue}; a refusal is the first three bytes only."""
    r = Reader(client.call(CMD_SIGN_REWARD,
                           struct.pack(">BB", kind, sign_count)).payload)
    out = {"status": r.u8(), "type": r.u8(), "sign": r.u8(), "rewards": []}
    if out["status"] == 1:
        out["rewards"] = dsign_rewards(r, r.u16())
    out["consumed"] = r.pos == len(r.data)
    return out


# The six lists sc_task_get_info answers, in wire order: main / daily /
# achievement / union / wor / positive. The order comes from the CCArrays
# sc_task_get_info @0x1bfb170 fills (+0xa0/+0xd8/+0x68/+0x110/+0x180/+0x1b8) and
# the getters that name them; the values are xml/task's `type` column.
TASK_WIRE_ORDER = [1, 2, 3, 4, 6, 7]


def task_info(client: "Client") -> tuple[list[list[tuple[int, int, int]]], bool]:
    """cs_task_get_info (0x4E87) -> six lists of (taskId, status, value).

    0x4E88 is six `u16 count + count x PM_TaskServerData::read` sections with no
    status byte and no list labels; only the position says which list is which.
    """
    r = Reader(client.call(CMD_TASK_GET_INFO).payload)
    sections = []
    for _ in range(len(TASK_WIRE_ORDER)):
        sections.append([(r.u32(), r.u8(), r.u32()) for _ in range(r.u16())])
    return sections, r.pos == len(r.data)


def task_operate(client: "Client", op: int, task_id: int) -> dict:
    """cs_task_operate (0x4E89) -> 0x4E8A.

    {u8 type, u32 taskId, u8 status, u16 count, count x p_rewardValue}: the
    status byte the server sends is written back into the client's task, so a
    paid claim answers 2 (已领取) together with the reward rows.
    """
    r = Reader(client.call(CMD_TASK_OPERATE,
                           struct.pack(">BI", op, task_id)).payload)
    out = {"type": r.u8(), "task_id": r.u32(), "status": r.u8(), "rewards": []}
    out["rewards"] = dsign_rewards(r, r.u16())
    out["trailing"] = len(r.data) - r.pos
    return out


def family_kick(client: "Client", role_id: int) -> tuple[int, dict | None, bool]:
    """cs_family_kick (0x3407) {u32 roleID} -> 0x3408.

    Status 0 continues with one unused u8 and the full PM_FamilyInfo row.
    """
    reply = client.call(CMD_FAMILY_KICK, struct.pack(">I", role_id))
    assert reply.cmd == SC_FAMILY_KICK, hex(reply.cmd)
    r = Reader(reply.payload)
    status = r.u8()
    row = None
    if status == 0:
        r.u8()
        row = read_family_row(r)
    return status, row, r.pos == len(r.data)


def family_change_member_power(client: "Client", role_id: int,
                               power: int) -> tuple[int, bool]:
    """cs_family_change_member_power (0x341D) {u32 roleID, u16 power} -> u8."""
    reply = client.call(CMD_FAMILY_CHANGE_MEMBER_POWER,
                        struct.pack(">IH", role_id, power))
    assert reply.cmd == SC_FAMILY_CHANGE_MEMBER_POWER, hex(reply.cmd)
    r = Reader(reply.payload)
    status = r.u8()
    return status, r.pos == len(r.data)


def family_owner_impeach(client: "Client") -> tuple[int, bool]:
    """cs_family_owner_impeach (0x3434, empty) -> 0x3435 {u8 status}."""
    reply = client.call(CMD_FAMILY_OWNER_IMPEACH)
    assert reply.cmd == SC_FAMILY_OWNER_IMPEACH, hex(reply.cmd)
    r = Reader(reply.payload)
    status = r.u8()
    return status, r.pos == len(r.data)


def _family_change_text(client: "Client", cmd: int, sc: int,
                        text: str) -> tuple[int, str, bool]:
    raw = text.encode()
    reply = client.call(cmd, struct.pack(">H", len(raw)) + raw)
    assert reply.cmd == sc, hex(reply.cmd)
    r = Reader(reply.payload)
    status = r.u8()
    value = ""
    if status == 0:
        r.u8()
        value = r.string()
    return status, value, r.pos == len(r.data)


def family_change_notice(client: "Client", text: str) -> tuple[int, str, bool]:
    """cs_family_change_notice (0x340D) {string} -> 0x340E."""
    return _family_change_text(client, CMD_FAMILY_CHANGE_NOTICE,
                               SC_FAMILY_CHANGE_NOTICE, text)


def family_change_slogan(client: "Client", text: str) -> tuple[int, str, bool]:
    """cs_family_change_slogan (0x3438) {string} -> 0x3439."""
    return _family_change_text(client, CMD_FAMILY_CHANGE_SLOGAN,
                               SC_FAMILY_CHANGE_SLOGAN, text)


def family_get_log_list(client: "Client") -> bool:
    """cs_family_get_log_list (0x3412, empty) -> 0x3413 empty body."""
    reply = client.call(CMD_FAMILY_GET_LOG_LIST)
    assert reply.cmd == SC_FAMILY_GET_LOG_LIST, hex(reply.cmd)
    return len(reply.payload) == 0


def family_search_by_name(client: "Client", name: str) -> tuple[int, list[dict], bool]:
    """cs_family_search_by_family_name (0x341B) raw C string -> 0x341C."""
    reply = client.call(CMD_FAMILY_SEARCH_BY_NAME, name.encode())
    assert reply.cmd == SC_FAMILY_SEARCH_BY_NAME, hex(reply.cmd)
    r = Reader(reply.payload)
    status = r.u8()
    rows: list[dict] = []
    if status == 1:
        rows = [read_family_summary_row(r) for _ in range(r.u16())]
    return status, rows, r.pos == len(r.data)


def family_agree_join(client: "Client", role_id: int) -> tuple[int, dict | None, bool]:
    """cs_family_agree_join (0x3401) {u32 roleID} -> 0x3402."""
    reply = client.call(CMD_FAMILY_AGREE_JOIN, struct.pack(">I", role_id))
    assert reply.cmd == SC_FAMILY_AGREE_JOIN, hex(reply.cmd)
    r = Reader(reply.payload)
    status = r.u8()
    row = None
    if status == 0:
        r.u8()
        row = read_family_row(r)
    return status, row, r.pos == len(r.data)


def family_refuse_join(client: "Client", role_id: int) -> tuple[int, int | None, bool]:
    """cs_family_refuse_join (0x3403) {u32 roleID} -> 0x3404."""
    reply = client.call(CMD_FAMILY_REFUSE_JOIN, struct.pack(">I", role_id))
    assert reply.cmd == SC_FAMILY_REFUSE_JOIN, hex(reply.cmd)
    r = Reader(reply.payload)
    status = r.u8()
    extra = r.u8() if status == 0 else None
    return status, extra, r.pos == len(r.data)


def family_cancel_join(client: "Client", family_id: int) -> tuple[int, int, int, bool]:
    """cs_family_cancel_join (0x33FF) {u32 familyID} -> 0x3400."""
    reply = client.call(CMD_FAMILY_CANCEL_JOIN, struct.pack(">I", family_id))
    assert reply.cmd == SC_FAMILY_CANCEL_JOIN, hex(reply.cmd)
    r = Reader(reply.payload)
    return r.u8(), r.u8(), r.u32(), r.pos == len(r.data)


def family_invite_request(client: "Client", role_id: int) -> tuple[int, bool]:
    """cs_family_invite_request (0x3451) {u32 roleID} -> 0x3452 {u8 status}."""
    reply = client.call(CMD_FAMILY_INVITE_REQUEST, struct.pack(">I", role_id))
    assert reply.cmd == SC_FAMILY_INVITE_REQUEST, hex(reply.cmd)
    r = Reader(reply.payload)
    return r.u8(), r.pos == len(r.data)


def item_equips(client: "Client") -> list[dict]:
    """cs_item_equip (0x296C, empty) -> 0x296D {u16 n, n x equip record}."""
    reply = client.call(0x296C)
    assert reply.cmd == 0x296D, hex(reply.cmd)
    r = Reader(reply.payload)
    rows = []
    for _ in range(r.u16()):
        row = {"uid": r.u64(), "item_id": r.u16()}
        r.u16()  # level
        r.u8()   # rank
        row["ger_id"] = r.u64()
        row["pos"] = r.u8()
        r.u32(); r.u32(); r.u8(); r.u8()
        row["legend_level"] = r.u8()
        r.u16()
        skip_equip_attrs(r)
        rows.append(row)
    assert r.pos == len(r.data), "sc_item_equip trailing bytes"
    return rows


def item_up_equip(client: "Client", ger_uid: int, pos: int, item_uid: int,
                  old_ger: int = 0) -> tuple[int, int | None, int | None,
                                            int | None, bool]:
    """cs_item_up_equip (0x2973) -> 0x2974 {u8 status[, u64 ger, u8 pos, u64 uid]}."""
    reply = client.call(CMD_ITEM_UP_EQUIP,
                        struct.pack(">QBQQ", ger_uid, pos, item_uid, old_ger))
    assert reply.cmd == SC_ITEM_UP_EQUIP, hex(reply.cmd)
    r = Reader(reply.payload)
    status = r.u8()
    ger = pos_out = item = None
    if status == 1:
        ger, pos_out, item = r.u64(), r.u8(), r.u64()
    return status, ger, pos_out, item, r.pos == len(r.data)


def item_auto_up_equip(client: "Client", ger_uid: int,
                       mode: int) -> tuple[int, bool]:
    """cs_item_auto_up_equip (0x2990) -> 0x2991 {u8 status}."""
    reply = client.call(CMD_ITEM_AUTO_UP_EQUIP,
                        struct.pack(">QB", ger_uid, mode))
    assert reply.cmd == SC_ITEM_AUTO_UP_EQUIP, hex(reply.cmd)
    r = Reader(reply.payload)
    return r.u8(), r.pos == len(r.data)


def item_x_get(client: "Client", target_id: int,
               costs: list[int]) -> tuple[int, bool]:
    """cs_item_x_get (0x29A2) -> 0x29A3 {u8 status}."""
    body = struct.pack(">HH", target_id, len(costs))
    body += b"".join(struct.pack(">Q", cost) for cost in costs)
    reply = client.call(CMD_ITEM_X_GET, body)
    assert reply.cmd == SC_ITEM_X_GET, hex(reply.cmd)
    r = Reader(reply.payload)
    return r.u8(), r.pos == len(r.data)


def diamond_combine(client: "Client", material_id: int,
                    count: int = 1) -> tuple[int, bool]:
    """cs_diamond_combine (0x5462) -> 0x5463 {u8 status}."""
    reply = client.call(CMD_DIAMOND_COMBINE,
                        struct.pack(">HH", material_id, count))
    assert reply.cmd == SC_DIAMOND_COMBINE, hex(reply.cmd)
    r = Reader(reply.payload)
    return r.u8(), r.pos == len(r.data)


def diamond_batch_combine(client: "Client",
                          uids: list[int]) -> tuple[int, bool]:
    """cs_diamond_batch_combine (0x5471) -> 0x5472 {u8 status}."""
    body = struct.pack(">H", len(uids))
    body += b"".join(struct.pack(">Q", uid) for uid in uids)
    reply = client.call(CMD_DIAMOND_BATCH_COMBINE, body)
    assert reply.cmd == SC_DIAMOND_BATCH_COMBINE, hex(reply.cmd)
    r = Reader(reply.payload)
    return r.u8(), r.pos == len(r.data)


def item_down_equip(client: "Client", ger_uid: int,
                    pos: int) -> tuple[int, int | None, int | None, bool]:
    """cs_item_down_equip (0x2971) -> 0x2972 {u8 status[, u64 ger, u8 pos]}."""
    reply = client.call(CMD_ITEM_DOWN_EQUIP, struct.pack(">QB", ger_uid, pos))
    assert reply.cmd == SC_ITEM_DOWN_EQUIP, hex(reply.cmd)
    r = Reader(reply.payload)
    status = r.u8()
    ger_out = pos_out = None
    if status == 1:
        ger_out, pos_out = r.u64(), r.u8()
    return status, ger_out, pos_out, r.pos == len(r.data)


def item_reinforce(client: "Client", item_uid: int,
                   ger_uid: int) -> tuple[int, int | None, int | None, bool]:
    """cs_item_reinforce (0x297C) -> 0x297D {u8 status[, u64 itemUID, u16 level]}."""
    reply = client.call(CMD_ITEM_REINFORCE, struct.pack(">QQ", item_uid, ger_uid))
    assert reply.cmd == SC_ITEM_REINFORCE, hex(reply.cmd)
    r = Reader(reply.payload)
    status = r.u8()
    item_out = level_out = None
    if status == 1:
        item_out, level_out = r.u64(), r.u16()
    return status, item_out, level_out, r.pos == len(r.data)


def item_max_reinforce(client: "Client", item_uid: int,
                       ger_uid: int) -> tuple[int, int | None, list[int], bool]:
    """cs_item_max_reinforce (0x297E) -> 0x297F cumulative new-level list."""
    reply = client.call(CMD_ITEM_MAX_REINFORCE,
                        struct.pack(">QQ", item_uid, ger_uid))
    assert reply.cmd == SC_ITEM_MAX_REINFORCE, hex(reply.cmd)
    r = Reader(reply.payload)
    status = r.u8()
    item_out = None
    levels: list[int] = []
    if status == 1:
        item_out = r.u64()
        levels = [r.u16() for _ in range(r.u16())]
    return status, item_out, levels, r.pos == len(r.data)


def item_enchant(client: "Client", enchant_type: int, ger_uid: int,
                 item_uid: int) -> dict:
    """cs_item_enchant (0x299F) -> 0x29A0 status+ItemData fields."""
    reply = client.call(CMD_ITEM_ENCHANT,
                        struct.pack(">BQQ", enchant_type, ger_uid, item_uid))
    assert reply.cmd == SC_ITEM_ENCHANT, hex(reply.cmd)
    r = Reader(reply.payload)
    out = {"status": r.u8()}
    if out["status"] == 1:
        out["uid"] = r.u64()
        out["item_id"] = r.u16()
        out["level"] = r.u16()
        out["rank"] = r.u8()
        out["ger_id"] = r.u64()
        out["pos"] = r.u8()
        out["rank_over_tim"] = r.u32()
        out["exp"] = r.u32()
        out["enchant_type"] = r.u8()
        out["enchant_level"] = r.u8()
    out["ok"] = r.pos == len(r.data)
    return out


def item_up_star(client: "Client", item_uid: int) -> tuple[
        int, int | None, int | None, bool]:
    """cs_item_up_star (0x5B0F) -> 0x5B10 {u8 status[, u64 uid, u16 upStar]}."""
    reply = client.call(CMD_ITEM_UP_STAR, struct.pack(">Q", item_uid))
    assert reply.cmd == SC_ITEM_UP_STAR, hex(reply.cmd)
    r = Reader(reply.payload)
    status = r.u8()
    uid_out = up_star = None
    if status == 0:
        uid_out, up_star = r.u64(), r.u16()
    return status, uid_out, up_star, r.pos == len(r.data)


def item_up_rank(client: "Client", item_uid: int, cost_uid: int,
                 item_ger: int = 0, cost_ger: int = 0) -> dict:
    """cs_item_up_rank (0x2981) -> 0x2982 status + updated ItemData fields."""
    reply = client.call(CMD_ITEM_UP_RANK,
                        struct.pack(">QQQQ", item_uid, cost_uid,
                                    item_ger, cost_ger))
    assert reply.cmd == SC_ITEM_UP_RANK, hex(reply.cmd)
    r = Reader(reply.payload)
    out = {"status": r.u8()}
    if out["status"] == 1:
        out["uid"] = r.u64()
        out["cost_uid"] = r.u64()
        out["level"] = r.u16()
        out["rank"] = r.u8()
    out["ok"] = r.pos == len(r.data)
    return out


def item_make_legend(client: "Client", item_uid: int,
                     item_ger: int = 0) -> dict:
    """cs_item_make_legend (0x29AE) -> 0x29AF status + new item id."""
    reply = client.call(CMD_ITEM_MAKE_LEGEND,
                        struct.pack(">QQ", item_uid, item_ger))
    assert reply.cmd == SC_ITEM_MAKE_LEGEND, hex(reply.cmd)
    r = Reader(reply.payload)
    out = {"status": r.u8()}
    if out["status"] == 1:
        out["uid"] = r.u64()
        out["item_id"] = r.u16()
    out["ok"] = r.pos == len(r.data)
    return out


def item_pft_up_rank(client: "Client", item_uid: int,
                     material_uids: list[int],
                     item_ger: int = 0) -> dict:
    """cs_item_pft_uprank (0x29A6) -> 0x29A7 status/rank/materials."""
    payload = struct.pack(">QQH", item_uid, item_ger, len(material_uids))
    for uid in material_uids:
        payload += struct.pack(">Q", uid)
    reply = client.call(CMD_ITEM_PFT_UPRANK, payload)
    assert reply.cmd == SC_ITEM_PFT_UPRANK, hex(reply.cmd)
    r = Reader(reply.payload)
    out = {"status": r.u8()}
    if out["status"] == 1:
        out["rank"] = r.u8()
        out["uid"] = r.u64()
        count = r.u16()
        out["materials"] = [r.u16() for _ in range(count)]
    out["ok"] = r.pos == len(r.data)
    return out


def bag_item_exps(client: "Client") -> dict[int, int]:
    """item id -> ItemData+0x5c exp from the full bag record."""
    r = Reader(client.call(CMD_ITEM_BAG).payload)
    r.u16(); r.u16()
    exps: dict[int, int] = {}
    for _ in range(r.u16()):
        r.u64()
        item_id = r.u16()
        r.u16(); r.u8(); r.u32(); r.u32()
        exps[item_id] = r.u32()
        r.u8(); r.u8(); r.u8(); r.u16()
        skip_item_tail(r)
    return exps


def bag_rank_over_tims(client: "Client") -> dict[int, int]:
    """item id -> ItemData+0x4c rankOverTim from the full bag record."""
    r = Reader(client.call(CMD_ITEM_BAG).payload)
    r.u16(); r.u16()
    exps: dict[int, int] = {}
    for _ in range(r.u16()):
        r.u64()
        item_id = r.u16()
        r.u16(); r.u8(); r.u32()
        exps[item_id] = r.u32()
        r.u32(); r.u8(); r.u8(); r.u8(); r.u16()
        skip_item_tail(r)
    return exps


def item_equip_rank_over_tims(client: "Client") -> dict[int, int]:
    """item id -> ItemData+0x4c rankOverTim from sc_item_equip."""
    reply = client.call(0x296C)
    assert reply.cmd == 0x296D, hex(reply.cmd)
    r = Reader(reply.payload)
    out: dict[int, int] = {}
    for _ in range(r.u16()):
        r.u64()
        item_id = r.u16()
        r.u16(); r.u8(); r.u64(); r.u8()
        out[item_id] = r.u32()
        r.u32(); r.u8(); r.u8(); r.u8(); r.u16()
        skip_equip_attrs(r)
    assert r.pos == len(r.data), "sc_item_equip trailing bytes"
    return out


def bag_legends(client: "Client") -> dict[int, int]:
    """item id -> ItemData+0x62 legend level from the full bag record."""
    r = Reader(client.call(CMD_ITEM_BAG).payload)
    r.u16(); r.u16()
    legends: dict[int, int] = {}
    for _ in range(r.u16()):
        r.u64()
        item_id = r.u16()
        r.u16(); r.u8(); r.u32(); r.u32(); r.u32()
        r.u8(); r.u8()
        legends[item_id] = r.u8()
        r.u16()
        skip_item_tail(r)
    return legends


def item_up_rank_pink(client: "Client", item_uid: int, material_id: int,
                      count: int, item_ger: int = 0) -> dict:
    """cs_item_up_rank_pink (0x29B6) -> 0x29B7 status/rank/rankOverTim."""
    reply = client.call(CMD_ITEM_UP_RANK_PINK,
                        struct.pack(">QQHI", item_uid, item_ger, material_id,
                                    count))
    assert reply.cmd == SC_ITEM_UP_RANK_PINK, hex(reply.cmd)
    r = Reader(reply.payload)
    out = {"status": r.u8()}
    if out["status"] == 1:
        out["uid"] = r.u64()
        out["rank"] = r.u8()
        out["rank_over_tim"] = r.u32()
    out["ok"] = r.pos == len(r.data)
    return out


def item_stone_eat(client: "Client", item_uid: int,
                   material_uids: list[int], item_ger: int = 0) -> dict:
    """cs_stone_eat (0x2992) -> 0x2993 status + updated ItemData."""
    payload = struct.pack(">QQH", item_uid, item_ger, len(material_uids))
    for uid in material_uids:
        payload += struct.pack(">Q", uid)
    reply = client.call(CMD_STONE_EAT, payload)
    assert reply.cmd == SC_STONE_EAT, hex(reply.cmd)
    r = Reader(reply.payload)
    out = {"status": r.u8()}
    if out["status"] == 1:
        out["uid"] = r.u64()
        out["item_id"] = r.u16()
        out["level"] = r.u16()
        out["rank"] = r.u8()
        out["count"] = r.u32()
        r.u32()  # rankOverTim
        out["exp"] = r.u32()
        r.u8(); r.u8(); r.u8()
        r.u16()
        for _ in range(r.u16()):
            r.u8(); r.u8(); r.u32()
        for _ in range(r.u16()):
            r.u16(); r.u64()
        r.u16(); r.u16(); r.u64()
        out["new_exp"] = r.u64()
        out["new_level"] = r.u8()
    out["ok"] = r.pos == len(r.data)
    return out


def item_eat(client: "Client", item_uid: int,
             material_uids: list[int], item_ger: int = 0) -> dict:
    """cs_item_eat (0x2989) -> 0x298a status/newRank/newExp."""
    payload = struct.pack(">QQH", item_uid, item_ger, len(material_uids))
    for uid in material_uids:
        payload += struct.pack(">Q", uid)
    reply = client.call(CMD_ITEM_EAT, payload)
    assert reply.cmd == SC_ITEM_EAT, hex(reply.cmd)
    r = Reader(reply.payload)
    out = {"status": r.u8()}
    if out["status"] == 1:
        out["uid"] = r.u64()
        out["rank"] = r.u8()
        out["exp"] = r.u16()
    out["ok"] = r.pos == len(r.data)
    return out


def item_down_rank(client: "Client", item_uid: int,
                   item_ger: int = 0) -> dict:
    """cs_item_down_rank (0x29a4) -> 0x29a5 status/rewards/newRank."""
    reply = client.call(CMD_ITEM_DOWN_RANK,
                        struct.pack(">QQ", item_uid, item_ger))
    assert reply.cmd == SC_ITEM_DOWN_RANK, hex(reply.cmd)
    r = Reader(reply.payload)
    out = {"status": r.u8()}
    if out["status"] == 1:
        count = r.u16()
        rewards = []
        for _ in range(count):
            kind = r.u8()
            value = r.u32()
            if kind == 6:
                rewards.append((value >> 16, value & 0xFFFF))
            else:
                rewards.append((kind, value))
        out["rewards"] = rewards
        out["uid"] = r.u64()
        out["rank"] = r.u8()
    out["ok"] = r.pos == len(r.data)
    return out


def item_legend_uprank(client: "Client", item_uid: int,
                       item_ger: int = 0) -> dict:
    """cs_legend_uprank (0x29B0) -> 0x29B1 status/flat fields."""
    reply = client.call(CMD_LEGEND_UPRANK,
                        struct.pack(">QQ", item_uid, item_ger))
    assert reply.cmd == SC_LEGEND_UPRANK, hex(reply.cmd)
    r = Reader(reply.payload)
    out = {"status": r.u8()}
    if out["status"] == 1:
        out["uid"] = r.u64()
        out["level"] = r.u8()
    out["ok"] = r.pos == len(r.data)
    return out


def item_god_forge(client: "Client", item_uid: int,
                   item_ger: int = 0) -> dict:
    """cs_item_god_forge (0x29B8) -> 0x29B9 status/new item id."""
    reply = client.call(CMD_ITEM_GOD_FORGE,
                        struct.pack(">QQ", item_uid, item_ger))
    assert reply.cmd == SC_ITEM_GOD_FORGE, hex(reply.cmd)
    r = Reader(reply.payload)
    out = {"status": r.u8()}
    if out["status"] == 1:
        out["uid"] = r.u64()
        out["item_id"] = r.u16()
    out["ok"] = r.pos == len(r.data)
    return out


def item_stone_uprank(client: "Client", main_uid: int, cost_uid: int,
                      main_ger: int = 0) -> dict:
    """cs_item_stone_uprank (0x29A8) -> 0x29A9 status + updated ItemData."""
    reply = client.call(CMD_ITEM_STONE_UPRANK,
                        struct.pack(">QQQ", main_uid, main_ger, cost_uid))
    assert reply.cmd == SC_ITEM_STONE_UPRANK, hex(reply.cmd)
    r = Reader(reply.payload)
    out = {"status": r.u8()}
    if out["status"] == 1:
        out["item_id"] = r.u16()
        out["level"] = r.u16()
        out["rank"] = r.u8()
        out["count"] = r.u32()
        r.u32()
        out["exp"] = r.u32()
        out["enchant"] = (r.u8(), r.u8())
        out["legend"] = r.u8()
        out["up_star"] = r.u16()
        for _ in range(r.u16()):
            r.u8(); r.u8(); r.u32()
        for _ in range(r.u16()):
            r.u16(); r.u64()
        r.u16(); r.u16(); r.u64()
        out["uid"] = r.u64()
        out["cost_uid"] = r.u64()
    out["ok"] = r.pos == len(r.data)
    return out


def item_stone_legend(client: "Client", item_uid: int,
                      item_ger: int = 0) -> dict:
    """cs_item_stone_legend (0x29B2) -> 0x29B3 status/new+old UIDs."""
    reply = client.call(CMD_ITEM_STONE_LEGEND,
                        struct.pack(">QQ", item_uid, item_ger))
    assert reply.cmd == SC_ITEM_STONE_LEGEND, hex(reply.cmd)
    r = Reader(reply.payload)
    out = {"status": r.u8()}
    if out["status"] == 1:
        out["new_uid"] = r.u64()
        out["old_uid"] = r.u64()
        out["pos"] = r.u8()
        out["ger_id"] = r.u64()
    out["ok"] = r.pos == len(r.data)
    return out


def item_auto_max_reinforce_for_ger(
        client: "Client", ger_uid: int, mode: int
) -> tuple[int | None, int, list[dict], bool]:
    """cs_item_auto_max_reinforce_for_ger (0x29AB) -> 0x29AD row list."""
    reply = client.call(CMD_ITEM_AUTO_MAX_REINFORCE_FOR_GER,
                        struct.pack(">QB", ger_uid, mode))
    assert reply.cmd == SC_ITEM_AUTO_MAX_REINFORCE_FOR_GER, hex(reply.cmd)
    r = Reader(reply.payload)
    ger_out, status = r.u64(), r.u8()
    rows = []
    for _ in range(r.u16()):
        row = {"uid": r.u64(), "type_id": r.u16(), "result": r.u8()}
        row["increments"] = [r.u16() for _ in range(r.u16())]
        rows.append(row)
    return ger_out, status, rows, r.pos == len(r.data)


def stone_info(client: "Client") -> tuple[dict, bool]:
    """cs_stone_info (0x2A95, empty) -> 0x2A96 StoneWar info frame."""
    reply = client.call(CMD_STONE_INFO)
    assert reply.cmd == SC_STONE_INFO, hex(reply.cmd)
    r = Reader(reply.payload)
    info = {
        "isopen": r.u8(),
        "protect_end": r.u32(),
        "rest_attack": r.u16(),
        "max_attack": r.u16(),
        "next_rest": r.u32(),
        "rest_protect": r.u16(),
    }
    chips = []
    for _ in range(r.u16()):
        chips.append((r.u32(), r.u16(), r.u16(), r.u16(), r.u16()))
    info["chips"] = chips
    info["ten_unlock"] = r.u16()
    return info, r.pos == len(r.data)


def family_request_list(client: "Client") -> tuple[int, int, bool]:
    """cs_family_request_list (0x340F, empty) -> 0x3410 {u8 status[, u16 n]}."""
    reply = client.call(CMD_FAMILY_REQUEST_LIST)
    assert reply.cmd == SC_FAMILY_REQUEST_LIST, hex(reply.cmd)
    r = Reader(reply.payload)
    status = r.u8()
    count = r.u16() if status == 0 else 0
    return status, count, r.pos == len(r.data)


def family_member_power(client: "Client") -> tuple[list[int], bool]:
    """cs_family_get_member_power (0x3426, empty) -> 0x3427 {u16 n, n x u8}."""
    reply = client.call(CMD_FAMILY_GET_MEMBER_POWER)
    assert reply.cmd == SC_FAMILY_GET_MEMBER_POWER, hex(reply.cmd)
    r = Reader(reply.payload)
    codes = [r.u8() for _ in range(r.u16())]
    return codes, r.pos == len(r.data)


def family_impeach_list(client: "Client") -> tuple[int, list[int], bool]:
    """cs_family_impeach_list (0x344C, empty) -> 0x344D.

    Reads u8 allowed; only allowed == 1 continues with u16 count + u32 roleIDs.
    """
    reply = client.call(CMD_FAMILY_IMPEACH_LIST)
    assert reply.cmd == SC_FAMILY_IMPEACH_LIST, hex(reply.cmd)
    r = Reader(reply.payload)
    allowed = r.u8()
    role_ids = [r.u32() for _ in range(r.u16())] if allowed == 1 else []
    return allowed, role_ids, r.pos == len(r.data)


def family_worship(client: "Client", kind: int) -> dict:
    """cs_family_worship (0x343A) {u8 kind} -> 0x343B
    {u8 kind, u8 result [, u32 taskId when result == 1]}."""
    reply = client.call(CMD_FAMILY_WORSHIP, bytes([kind]))
    assert reply.cmd == SC_FAMILY_WORSHIP, hex(reply.cmd)
    r = Reader(reply.payload)
    out = {"type": r.u8(), "result": r.u8(), "task_id": 0}
    if out["result"] == 1:
        out["task_id"] = r.u32()
    out["consumed"] = r.pos == len(r.data)
    return out


def family_worship_fight(client: "Client") -> dict:
    """cs_family_worship_fight (0x343C, empty) -> 0x343D.
    status 1/2 continues with {u16, sc_fight_request structDatas, u32 reward};
    3/4 are a single refusal byte."""
    reply = client.call(CMD_FAMILY_WORSHIP_FIGHT)
    assert reply.cmd == SC_FAMILY_WORSHIP_FIGHT, hex(reply.cmd)
    r = Reader(reply.payload)
    out = {"status": r.u8()}
    if out["status"] in (1, 2):
        out["echo"] = r.u16()
        out["fight"] = read_fight_block(r)
        out["reward"] = r.u32()
    out["consumed"] = r.pos == len(r.data)
    return out


def family_worship_info(client: "Client") -> tuple[int, int, int, bool]:
    """cs_family_worship_info (0x343E, empty) -> 0x343F."""
    reply = client.call(CMD_FAMILY_WORSHIP_INFO)
    assert reply.cmd == SC_FAMILY_WORSHIP_INFO, hex(reply.cmd)
    r = Reader(reply.payload)
    out = (r.u8(), r.u8(), r.u32())
    return out[0], out[1], out[2], r.pos == len(r.data)


def family_worship_limit(client: "Client") -> tuple[int, int, int, bool]:
    """cs_family_worship_limit (0x3443, empty) -> 0x3444."""
    reply = client.call(CMD_FAMILY_WORSHIP_LIMIT)
    assert reply.cmd == SC_FAMILY_WORSHIP_LIMIT, hex(reply.cmd)
    r = Reader(reply.payload)
    out = (r.u8(), r.u8(), r.u16())
    return out[0], out[1], out[2], r.pos == len(r.data)


def role_suggest_open(client: "Client") -> tuple[int, bool]:
    """cs_role_suggest_open (0x2794, empty) -> 0x2795 {u8 open}."""
    reply = client.call(CMD_ROLE_SUGGEST_OPEN)
    assert reply.cmd == SC_ROLE_SUGGEST_OPEN, hex(reply.cmd)
    r = Reader(reply.payload)
    return r.u8(), r.pos == len(r.data)


def role_suggest(client: "Client", title: bytes,
                 content: bytes) -> tuple[int, bool]:
    """cs_role_suggest (0x2796) -> 0x2797 {u8 status}; 0 = accepted."""
    body = (struct.pack(">H", len(title)) + title
            + struct.pack(">H", len(content)) + content)
    reply = client.call(CMD_ROLE_SUGGEST, body)
    assert reply.cmd == SC_ROLE_SUGGEST, hex(reply.cmd)
    r = Reader(reply.payload)
    return r.u8(), r.pos == len(r.data)


def battle_progress(client: "Client") -> tuple[list[tuple[int, int, int, int]], list[int],
                                               list[tuple[int, int, int, int]], int]:
    """Parse sc_battle_progress: three lists and the trailing page hint.

    The first list has one frontier row per page, each as
    (type, dungeonId, chapterId, dungeonCount): chapterId is the chapter of the
    first unlocked, uncleared dungeon and dungeonId is that dungeon. The second
    holds the full-star dungeon ids, the third one (chapterId, totalScore,
    rewardState, bossBoxState) per chapter that has a rating; bossBoxState is
    copied into setBossBoxState (4 claimable, 5 claimed, 6 locked). The trailing
    u8 is read by PM_AbsolvedInterface::sc_battle_progress and only overrides
    the visible tab when 1 (normal) or 2 (archipelago); 0 keeps the client tab.
    """
    r = Reader(client.call(CMD_BATTLE_PROGRESS).payload)
    rows = [(r.u8(), r.u16(), r.u16(), r.u16()) for _ in range(r.u16())]
    perfect = [r.u16() for _ in range(r.u16())]
    rewards = [(r.u16(), r.u16(), r.u16(), r.u8()) for _ in range(r.u16())]
    page_hint = r.u8()
    if r.pos != len(r.data):
        raise ValueError(f"sc_battle_progress has {len(r.data) - r.pos} trailing bytes")
    return rows, perfect, rewards, page_hint


def step(name: str, condition: bool, detail: str = "") -> bool:
    mark = "PASS" if condition else "FAIL"
    print(f"  [{mark}] {name}{(' — ' + detail) if detail else ''}")
    return condition


# 活动中心/日常 (B2): 0x2E7D/0x2E86/0x2EA9/0x4971/0x5A45/0x2649 + tvcard/招财/领体力.
CMD_ACTIVITY_GET_LIST = 0x2E7D
CMD_ACTIVITY_INFO = 0x2E86
CMD_ACTIVITY_SIGN_EMPEROR_INFO = 0x2EA9
CMD_IDOLKING_INFO = 0x4971
CMD_GER_PARK_TIME = 0x5A45
CMD_QUESTIONNAIRE_INFO = 0x2649
CMD_TVCARD_INFO = 0x3AFD
CMD_TVCARD_SELECT = 0x3B00
CMD_ROLE_BUY_COIN_VALUE = 0x2790
CMD_ROLE_MULTI_BUY_ENERGY = 0x279A
CMD_ROLE_GET_ENERGY = 0x278E
CMD_ACTIVITY_ENERGY = 0x2EA7


def read_reward_info(r: "Reader") -> dict:
    """PM_RewardInfo::Read: five u32 then item rows (7B) and ger rows (3 x u16)."""
    out = {"coin": r.u32(), "role_exp": r.u32(), "ger_exp": r.u32(),
           "gold": r.u32(), "reputation": r.u32(), "items": [], "gers": []}
    for _ in range(r.u16()):
        item_id = r.u16(); level = r.u16(); rank = r.u8(); count = r.u16()
        out["items"].append((item_id, level, rank, count))
    for _ in range(r.u16()):
        out["gers"].append((r.u16(), r.u16(), r.u16()))
    return out


def activity_list(client: "Client") -> list[tuple[int, str, str, int, int, int]]:
    r = Reader(client.call(CMD_ACTIVITY_GET_LIST).payload)
    rows = []
    for _ in range(r.u16()):
        rows.append((r.u32(), r.string(), r.string(), r.u16(), r.u8(), r.u8()))
    assert r.pos == len(r.data), f"sc_activity_get_list trailing {len(r.data) - r.pos}B"
    return rows


def activity_energy(client: "Client") -> list[tuple[int, int, int, int]]:
    r = Reader(client.call(CMD_ACTIVITY_ENERGY).payload)
    rows = [(r.u32(), r.u32(), r.u8(), r.u8()) for _ in range(r.u16())]
    assert r.pos == len(r.data), f"sc_activity_energy trailing {len(r.data) - r.pos}B"
    return rows


def role_buy_coin_value(client: "Client") -> tuple[int, int]:
    r = Reader(client.call(CMD_ROLE_BUY_COIN_VALUE).payload)
    value, times = r.u32(), r.u16()
    assert r.pos == len(r.data)
    return value, times


def role_multi_buy_energy(client: "Client", kind: int, count: int) -> dict:
    r = Reader(client.call(CMD_ROLE_MULTI_BUY_ENERGY,
                           struct.pack(">BH", kind, count)).payload)
    out = {"status": r.u8(), "type": r.u8(), "field1": 0, "coin_buy_times": 0,
           "rows": []}
    if out["status"] == 1:
        out["field1"] = r.u16()
        out["coin_buy_times"] = r.u16()
        for _ in range(r.u16()):
            out["rows"].append((r.u32(), r.u16()))
    assert r.pos == len(r.data), f"sc_role_multi_buy_energy trailing {len(r.data) - r.pos}B"
    return out


def role_get_energy(client: "Client", index: int) -> int:
    r = Reader(client.call(CMD_ROLE_GET_ENERGY, struct.pack(">B", index)).payload)
    status = r.u8()
    assert r.pos == len(r.data)
    return status


def tvcard_cards(r: "Reader", count: int) -> list[dict]:
    out = []
    for _ in range(count):
        turned = r.u8()
        out.append({"turned": turned, "reward": read_reward_info(r)})
    return out


def tvcard_info(client: "Client") -> dict:
    r = Reader(client.call(CMD_TVCARD_INFO).payload)
    out = {"id": r.u32(), "end": r.u32()}
    out["cards"] = tvcard_cards(r, r.u16())
    out["costs"] = [read_reward_info(r) for _ in range(r.u16())]
    assert r.pos == len(r.data), f"sc_tvcard_info trailing {len(r.data) - r.pos}B"
    return out


def tvcard_select(client: "Client", index: int) -> dict:
    r = Reader(client.call(CMD_TVCARD_SELECT, struct.pack(">B", index)).payload)
    out = {"status": r.u8(), "count": r.u16(), "cards": [], "selected": None}
    if out["status"] == 1:
        out["cards"] = tvcard_cards(r, out["count"])
        out["selected"] = {"turned": r.u8(), "reward": read_reward_info(r)}
    assert r.pos == len(r.data), f"sc_tvcard_select trailing {len(r.data) - r.pos}B"
    return out


def task_notify_rows(client: "Client") -> dict[int, tuple[int, int]]:
    """Collect daily (id, status, value) rows from queued 0x4E8C pushes."""
    client.call(CMD_VERSION)  # flush pushes queued behind the previous reply
    rows = {}
    for frame in client.pushes:
        if frame.cmd != CMD_TASK_NOTIFY_CHANGE:
            continue
        r = Reader(frame.payload)
        r.u8()
        for _ in range(r.u16()):
            task_id, status, value = r.u32(), r.u8(), r.u32()
            rows[task_id] = (status, value)
        for _ in range(r.u16()):
            r.u32()
    return rows


# B3 targets: the six remaining high-hit stubs.
CMD_GATHER_GET_LIST = 0x2D51
CMD_PKQ_BOOK_BIT_FLAG = 0x608E
CMD_PKQ_BOOK_SET_BIT_FLAG = 0x6090
CMD_MAINTASK_BIT_FLAG = 0x4015
CMD_MAINTASK_SET_BIT_FLAG = 0x4017
CMD_RACE2_KNOCKOUT = 0x348B
CMD_RACE2_OPENCLOSE = 0x3485
CMD_RACE2_INFO = 0x3481
CMD_RACE2_GET_FIGHT_REC = 0x3496
CMD_TRUMPET_RECENT = 0x38A8
CMD_TRAINER_REAR_BRIEF = 0x41A1
CMD_TRAINER_REAR_INFO = 0x41A3
CMD_TRAINER_REAR_INSERT = 0x41A6
CMD_TRAINER_REAR_MATURE = 0x41A8
CMD_TRAINER_REAR_ACCELERATE = 0x41AA
CMD_BALANCE_TRAINER_INFO = 0x54D8
SC_BALANCE_TRAINER_INFO = 0x54D9
CMD_BALANCE_TRAINER_LEVELUP = 0x54DA
SC_BALANCE_TRAINER_LEVELUP = 0x54DB
CMD_PET_RAISE_INFO = 0x571D
SC_PET_RAISE_INFO = 0x5722
CMD_PET_RAISE_GET_PET = 0x5723
SC_PET_RAISE_GET_PET = 0x5724
CMD_PET_RAISE_FREE = 0x5725
SC_PET_RAISE_FREE = 0x5726
CMD_PET_RAISE_FEED = 0x5727
SC_PET_RAISE_FEED = 0x5728
CMD_PET_RAISE_UPGRADE_INFO = 0x5729
SC_PET_RAISE_UPGRADE_INFO = 0x572A
CMD_PET_RAISE_UPGRADE = 0x572B
SC_PET_RAISE_UPGRADE = 0x572C
CMD_PET_RAISE_ALL_PET = 0x572D
SC_PET_RAISE_ALL_PET = 0x572E
CMD_PET_RAISE_PET_MASTER = 0x572F
SC_PET_RAISE_PET_MASTER = 0x5732
CMD_PET_RAISE_MY_PET = 0x5733
SC_PET_RAISE_MY_PET = 0x5736
CMD_PET_RAISE_RANK = 0x5737
SC_PET_RAISE_RANK = 0x5739
CMD_PET_RAISE_ADVENTURE = 0x573A
SC_PET_RAISE_ADVENTURE = 0x573B
CMD_PET_RAISE_ADVENTURE_AWARD = 0x573C
SC_PET_RAISE_ADVENTURE_AWARD = 0x573D
CMD_PET_RAISE_END_REWARD = 0x5743
SC_PET_RAISE_END_REWARD = 0x5744
CMD_PET_RAISE_UNLOCK_SCENE = 0x5745
SC_PET_RAISE_UNLOCK_SCENE = 0x5746
CMD_PET_RAISE_REPLACE = 0x5747
SC_PET_RAISE_REPLACE = 0x5748


def gather_get_list(client: "Client", kind: int) -> dict:
    """cs_gather_get_list 0x2d51 -> sc_gather_get_list 0x2d52 {u8,u16,u32[]}."""
    r = Reader(client.call(CMD_GATHER_GET_LIST, bytes([kind])).payload)
    out = {"kind": r.u8(), "count": r.u16(), "rows": []}
    out["rows"] = [r.u32() for _ in range(out["count"])]
    out["consumed"] = r.pos == len(r.data)
    return out


def pkq_book_bit_flag(client: "Client", key: int) -> tuple[int, int]:
    """cs_pkqBook_bit_flag 0x608e -> 0x608f sc_pkqBook_set_bit_flag {u64,u8}."""
    r = Reader(client.call(CMD_PKQ_BOOK_BIT_FLAG, struct.pack(">Q", key)).payload)
    key_out, value = r.u64(), r.u8()
    assert r.pos == len(r.data)
    return key_out, value


def pkq_book_set_bit_flag(client: "Client", key: int, value: int) -> tuple[int, int]:
    r = Reader(client.call(CMD_PKQ_BOOK_SET_BIT_FLAG,
                           struct.pack(">QB", key, value)).payload)
    key_out, value_out = r.u64(), r.u8()
    assert r.pos == len(r.data)
    return key_out, value_out


def maintask_bit_flag(client: "Client", key: int) -> tuple[int, int]:
    """cs_maintask_bit_flag 0x4015 -> 0x4016 sc_maintask_bit_flag {u64,u8}."""
    r = Reader(client.call(CMD_MAINTASK_BIT_FLAG, struct.pack(">Q", key)).payload)
    key_out, value = r.u64(), r.u8()
    assert r.pos == len(r.data)
    return key_out, value


def maintask_set_bit_flag(client: "Client", key: int, value: int) -> tuple[int, int]:
    r = Reader(client.call(CMD_MAINTASK_SET_BIT_FLAG,
                           struct.pack(">QB", key, value)).payload)
    key_out, value_out = r.u64(), r.u8()
    assert r.pos == len(r.data)
    return key_out, value_out


def race2_knockout(client: "Client", param: int = 3) -> dict:
    """cs_race2_knockout_fighter 0x348b -> 0x348c {u16, race2_fight_info[]}."""
    r = Reader(client.call(CMD_RACE2_KNOCKOUT, struct.pack(">I", param)).payload)
    rows = []
    for _ in range(r.u16()):
        fighters = []
        for _ in range(r.u16()):
            f = {"role_id": r.u32(), "name": r.string(), "is_male": r.u8(),
                 "flag": r.u8(), "head": r.u32(), "lo": r.u64(), "hi": r.u64(),
                 "b40": r.u8(), "level": r.u32(), "u48": r.u32(),
                 "u4c": r.u16(), "u5c": r.u32()}
            fighters.append(f)
        rows.append({"fighters": fighters, "timestamp": r.u32(),
                     "score_a": r.u8(), "score_b": r.u8(), "rec_id": r.u32(),
                     "u2c": r.u32(), "fight_type": r.u32(),
                     "dice_a": r.u8(), "dice_b": r.u8()})
    return {"count": len(rows), "rows": rows, "consumed": r.pos == len(r.data)}


def race2_openclose(client: "Client", flag: int) -> tuple[int, bytes]:
    response = client.call(CMD_RACE2_OPENCLOSE, bytes([flag]))
    return response.cmd, response.payload


def race2_info(client: "Client") -> dict:
    response = client.call(CMD_RACE2_INFO, b"")
    r = Reader(response.payload)
    out = {"cmd": response.cmd, "stage": r.u8(), "groups": r.u16(),
           "signup": r.u8(), "stage_flag": r.u8(), "fighters": r.u16(),
           "last_replay": r.u32()}
    out["consumed"] = r.pos == len(r.data)
    out["size"] = len(response.payload)
    return out


def race2_get_fight_rec(client: "Client", rec_id: int) -> tuple[int, bytes]:
    response = client.call(CMD_RACE2_GET_FIGHT_REC, struct.pack(">I", rec_id))
    return response.cmd, response.payload


def trumpet_recent(client: "Client", kind: int) -> dict:
    """cs_trumpet_recent_list 0x38a8 -> 0x38ad {u8 kind, u16 count, rows}."""
    resp = client.call(CMD_TRUMPET_RECENT, bytes([kind]))
    r = Reader(resp.payload)
    out = {"kind": r.u8(), "count": r.u16(), "rows": [], "cmd": resp.cmd}
    for _ in range(out["count"]):
        out["rows"].append({"type": r.u8(), "server": r.u16(), "name": r.string(),
                            "level": r.u16(), "text": r.string(), "title": r.u8(),
                            "time": r.u64(), "role_id": r.u32(), "head": r.u32(),
                            "male": r.u8(), "paper": r.u32()})
    out["consumed"] = r.pos == len(r.data)
    return out


def trainer_rear_brief(client: "Client") -> dict:
    """cs_trainerRear_brief 0x41a1 -> 0x41a2 {u8 produceState, u8 broodState}."""
    resp = client.call(CMD_TRAINER_REAR_BRIEF, b"")
    assert resp.cmd == 0x41A2, hex(resp.cmd)
    r = Reader(resp.payload)
    out = {"produce": r.u8(), "brood": r.u8()}
    out["consumed"] = r.pos == len(r.data)
    return out


def _read_brood_machine_body(r: Reader) -> dict:
    entries = [(r.u32(), r.u8()) for _ in range(r.u16())]
    return {"entries": entries, "end": r.u32(), "other": r.u32()}


def trainer_rear_info(client: "Client", which: int) -> dict:
    """cs_trainerRear_info 0x41a3 -> 0x41a4 sc_trainerRear_info."""
    resp = client.call(CMD_TRAINER_REAR_INFO, bytes([which]))
    assert resp.cmd == 0x41A4, hex(resp.cmd)
    r = Reader(resp.payload)
    out = {"flag": r.u8(), "which": r.u8(), "rows": []}
    for _ in range(r.u16()):
        row = {"index": r.u8(), "type": r.u8()}
        row.update(_read_brood_machine_body(r))
        out["rows"].append(row)
    out["consumed"] = r.pos == len(r.data)
    return out


def trainer_rear_insert(client: "Client", slot: int, kind: int,
                        values: list[int]) -> dict:
    """cs_trainerRear_insert 0x41a6 -> 0x41a7 {u8 status, u8 slot, u8 kind, row}."""
    payload = (struct.pack(">BBH", slot, kind, len(values))
               + b"".join(struct.pack(">Q", value) for value in values))
    resp = client.call(CMD_TRAINER_REAR_INSERT, payload)
    assert resp.cmd == 0x41A7, hex(resp.cmd)
    r = Reader(resp.payload)
    out = {"status": r.u8(), "slot": r.u8(), "kind": r.u8()}
    if out["status"] == 1:
        out.update(_read_brood_machine_body(r))
    out["consumed"] = r.pos == len(r.data)
    return out


def trainer_rear_mature(client: "Client", kind: int, slot: int) -> dict:
    """cs_trainerRear_mature 0x41a8 -> 0x41a9 {u8 status, u8 kind, u8 slot, ...}."""
    resp = client.call(CMD_TRAINER_REAR_MATURE, struct.pack(">BB", kind, slot))
    assert resp.cmd == 0x41A9, hex(resp.cmd)
    r = Reader(resp.payload)
    out = {"status": r.u8(), "kind": r.u8(), "slot": r.u8(), "rewards": []}
    if out["status"] == 1:
        out["rewards"] = [(r.u8(), r.u32()) for _ in range(r.u16())]
    out["consumed"] = r.pos == len(r.data)
    return out


def trainer_rear_accelerate(client: "Client", kind: int, slot: int,
                            minutes: int) -> dict:
    """cs_trainerRear_accelerate 0x41aa -> 0x41ab {u8 status, u8 kind, u8 slot, u32?}."""
    resp = client.call(CMD_TRAINER_REAR_ACCELERATE,
                       struct.pack(">BBH", kind, slot, minutes))
    assert resp.cmd == 0x41AB, hex(resp.cmd)
    r = Reader(resp.payload)
    out = {"status": r.u8(), "kind": r.u8(), "slot": r.u8(), "end": None}
    if out["status"] == 1:
        out["end"] = r.u32()
    out["consumed"] = r.pos == len(r.data)
    return out


def _read_balance_reward_info(r: "Reader") -> dict:
    out = {"coin": r.u32(), "role_exp": r.u32(), "ger_exp": r.u32(),
           "gold": r.u32(), "reputation": r.u32(), "items": [], "gers": []}
    for _ in range(r.u16()):
        out["items"].append((r.u16(), r.u16(), r.u8(), r.u16()))
    for _ in range(r.u16()):
        out["gers"].append((r.u16(), r.u16(), r.u16()))
    return out


def _read_balance_body_part(r: "Reader") -> dict:
    out = {"position": r.u32(), "level": r.u32(), "level_max": r.u32(),
           "exp": r.u32(), "need": r.u32()}
    out["reward"] = _read_balance_reward_info(r)
    out["attr_type"] = r.u8()
    out["attr_value"] = r.u64()
    return out


def _read_balance_record(r: "Reader") -> dict:
    out = {"ger_type": r.u32(), "table_id": r.u32(), "parts": []}
    for _ in range(r.u16()):
        out["parts"].append(_read_balance_body_part(r))
    return out


def balance_trainer_info(client: "Client") -> dict:
    """cs_balancetrainer_info 0x54d8 -> 0x54d9 sc_balancetrainer_info."""
    resp = client.call(CMD_BALANCE_TRAINER_INFO, b"")
    assert resp.cmd == SC_BALANCE_TRAINER_INFO, hex(resp.cmd)
    r = Reader(resp.payload)
    out = {"count": r.u16(), "records": []}
    for _ in range(out["count"]):
        out["records"].append(_read_balance_record(r))
    out["consumed"] = r.pos == len(r.data)
    return out


def balance_trainer_levelup(client: "Client", ger_type: int, position: int,
                            materials: list[int]) -> dict:
    """cs_balancetrainer_levelup 0x54da -> 0x54db sc_balancetrainer_levelup."""
    payload = (struct.pack(">IIH", ger_type, position, len(materials))
               + b"".join(struct.pack(">Q", uid) for uid in materials))
    resp = client.call(CMD_BALANCE_TRAINER_LEVELUP, payload)
    assert resp.cmd == SC_BALANCE_TRAINER_LEVELUP, hex(resp.cmd)
    r = Reader(resp.payload)
    out = {"status": r.u32(), "ger_type": None, "position": None,
           "record": None}
    if out["status"] == 1:
        out["ger_type"] = r.u32()
        out["position"] = r.u32()
        out["record"] = _read_balance_record(r)
    out["consumed"] = r.pos == len(r.data)
    return out


def _pet_raise_attrs(r: "Reader") -> dict[int, int]:
    out = {}
    for _ in range(r.u16()):
        key = r.u8()
        out[key] = r.u64()
    return out


def _pet_raise_pet(r: "Reader") -> dict:
    return {
        "uid": r.u16(),
        "ger_id": r.u16(),
        "level": r.u16(),
        "attrs": _pet_raise_attrs(r),
        "satiety": r.u16(),
        "growth": r.u32(),
        "status": r.u8(),
        "satiety_end": r.u32(),
        "feed_count": r.u32(),
        "quality": r.u8(),
    }


def _pet_raise_reward_info(r: "Reader") -> dict:
    out = {"coin": r.u32(), "role_exp": r.u32(), "ger_exp": r.u32(),
           "gold": r.u32(), "reputation": r.u32(), "items": [], "gers": []}
    for _ in range(r.u16()):
        out["items"].append((r.u16(), r.u16(), r.u8(), r.u16()))
    for _ in range(r.u16()):
        out["gers"].append((r.u16(), r.u16(), r.u16()))
    return out


def pet_raise_info(client: "Client") -> dict:
    resp = client.call(CMD_PET_RAISE_INFO, b"")
    assert resp.cmd == SC_PET_RAISE_INFO, hex(resp.cmd)
    r = Reader(resp.payload)
    out = {"state": r.u8(), "scene_count": r.u16(), "scenes": []}
    if out["state"] > 1:
        for _ in range(out["scene_count"]):
            scene = {"scene_id": r.u8(), "status": r.u8(), "pets": []}
            for _ in range(r.u16()):
                scene["pets"].append(_pet_raise_pet(r))
            scene["score"] = r.u32()
            scene["adv_status"] = r.u8()
            scene["adv_map"] = r.u16()
            scene["adv_pet"] = r.u16()
            scene["adv_end"] = r.u32()
            scene["adv_cost"] = r.u16()
            scene["adv_free"] = r.u8()
            out["scenes"].append(scene)
    out["end_time"] = r.u32()
    out["evolved"] = r.u16()
    out["current_scene"] = r.u8()
    out["current_pet"] = r.u16()
    out["current_ger"] = r.u16()
    out["current_quality"] = r.u8()
    out["consumed"] = r.pos == len(r.data)
    return out


def pet_raise_get_pet(client: "Client", scene_id: int,
                      item_uid: int) -> dict:
    resp = client.call(CMD_PET_RAISE_GET_PET,
                       struct.pack(">BQ", scene_id, item_uid))
    assert resp.cmd == SC_PET_RAISE_GET_PET, hex(resp.cmd)
    r = Reader(resp.payload)
    out = {"status": r.u8(), "uid": None, "ger_id": None, "quality": None}
    if out["status"] == 0:
        out["uid"] = r.u16()
        out["ger_id"] = r.u16()
        out["quality"] = r.u8()
    out["consumed"] = r.pos == len(r.data)
    return out


def pet_raise_free(client: "Client", scene_id: int, pet_uid: int) -> int:
    resp = client.call(CMD_PET_RAISE_FREE,
                       struct.pack(">BH", scene_id, pet_uid))
    assert resp.cmd == SC_PET_RAISE_FREE, hex(resp.cmd)
    r = Reader(resp.payload)
    status = r.u8()
    assert r.pos == len(r.data)
    return status


def pet_raise_feed(client: "Client", item_uid: int, count: int,
                   scene_id: int, pet_uid: int) -> dict:
    resp = client.call(CMD_PET_RAISE_FEED,
                       struct.pack(">QIBH", item_uid, count, scene_id,
                                   pet_uid))
    assert resp.cmd == SC_PET_RAISE_FEED, hex(resp.cmd)
    r = Reader(resp.payload)
    out = {"pet_uid": r.u16()}
    out["gains"] = _pet_raise_attrs(r)
    out["satiety"] = r.u16()
    out["satiety_end"] = r.u32()
    out["feed_count"] = r.u32()
    out["consumed"] = r.pos == len(r.data)
    return out


def pet_raise_upgrade_info(client: "Client", scene_id: int,
                           pet_uid: int) -> dict:
    resp = client.call(CMD_PET_RAISE_UPGRADE_INFO,
                       struct.pack(">BH", scene_id, pet_uid))
    assert resp.cmd == SC_PET_RAISE_UPGRADE_INFO, hex(resp.cmd)
    r = Reader(resp.payload)
    out = {"pet_uid": r.u16(), "lists": []}
    if r.pos < len(r.data):
        for _ in range(3):
            out["lists"].append([r.u8() for _ in range(r.u16())])
    out["consumed"] = r.pos == len(r.data)
    return out


def pet_raise_upgrade(client: "Client", scene_id: int,
                      pet_uid: int) -> dict:
    resp = client.call(CMD_PET_RAISE_UPGRADE,
                       struct.pack(">BH", scene_id, pet_uid))
    assert resp.cmd == SC_PET_RAISE_UPGRADE, hex(resp.cmd)
    r = Reader(resp.payload)
    out = {"status": r.u8(), "pet_uid": None, "ger_id": None,
           "bonus": {}, "attrs": {}, "feed_count": None}
    if out["status"] == 0:
        out["pet_uid"] = r.u16()
        out["ger_id"] = r.u16()
        out["bonus"] = _pet_raise_attrs(r)
        out["attrs"] = _pet_raise_attrs(r)
        out["feed_count"] = r.u32()
    out["consumed"] = r.pos == len(r.data)
    return out


def pet_raise_all_pet(client: "Client") -> dict:
    resp = client.call(CMD_PET_RAISE_ALL_PET, b"")
    assert resp.cmd == SC_PET_RAISE_ALL_PET, hex(resp.cmd)
    r = Reader(resp.payload)
    out = {"count": r.u16()}
    out["gers"] = [r.u16() for _ in range(out["count"])]
    out["consumed"] = r.pos == len(r.data)
    return out


def pet_raise_my_pet(client: "Client") -> dict:
    resp = client.call(CMD_PET_RAISE_MY_PET, b"")
    assert resp.cmd == SC_PET_RAISE_MY_PET, hex(resp.cmd)
    r = Reader(resp.payload)
    out = {"count": r.u16(), "rows": []}
    for _ in range(out["count"]):
        out["rows"].append({
            "ger_id": r.u16(), "obtained_at": r.u32(), "level": r.u16(),
            "growth": r.u32(), "flag": r.u8(), "value": r.u32(),
            "item_count": r.u16()})
    out["consumed"] = r.pos == len(r.data)
    return out


def pet_raise_pet_master(client: "Client", param: int = 0) -> dict:
    resp = client.call(CMD_PET_RAISE_PET_MASTER, struct.pack(">H", param))
    assert resp.cmd == SC_PET_RAISE_PET_MASTER, hex(resp.cmd)
    r = Reader(resp.payload)
    out = {"count": r.u16(), "rows": []}
    for _ in range(out["count"]):
        out["rows"].append({"rank": r.u16(), "score": r.u32(),
                            "name": r.string()})
    out["consumed"] = r.pos == len(r.data)
    return out


def pet_raise_rank(client: "Client", rank_type: int) -> dict:
    resp = client.call(CMD_PET_RAISE_RANK, struct.pack(">B", rank_type))
    assert resp.cmd == SC_PET_RAISE_RANK, hex(resp.cmd)
    r = Reader(resp.payload)
    out = {"type": r.u8(), "count": r.u16(), "rows": []}
    for _ in range(out["count"] + 1):
        out["rows"].append({
            "rank": r.u16(), "server_id": r.u32(), "name": r.string(),
            "score16": r.u16(), "score32": r.u32()})
    out["consumed"] = r.pos == len(r.data)
    return out


def pet_raise_adventure(client: "Client", map_id: int, scene_id: int,
                        pet_uid: int) -> dict:
    resp = client.call(CMD_PET_RAISE_ADVENTURE,
                       struct.pack(">HBH", map_id, scene_id, pet_uid))
    assert resp.cmd == SC_PET_RAISE_ADVENTURE, hex(resp.cmd)
    r = Reader(resp.payload)
    out = {"status": r.u8(), "scene_id": None, "end": None, "cost": None,
           "free": None}
    if out["status"] == 0:
        out["scene_id"] = r.u8()
        out["end"] = r.u32()
        out["cost"] = r.u16()
        out["free"] = r.u8()
    out["consumed"] = r.pos == len(r.data)
    return out


def pet_raise_adventure_award(client: "Client", scene_id: int) -> dict:
    resp = client.call(CMD_PET_RAISE_ADVENTURE_AWARD,
                       struct.pack(">B", scene_id))
    assert resp.cmd == SC_PET_RAISE_ADVENTURE_AWARD, hex(resp.cmd)
    r = Reader(resp.payload)
    out = {"status": r.u8(), "scene_id": None, "reward": None}
    if out["status"] == 0:
        out["scene_id"] = r.u8()
        out["reward"] = _pet_raise_reward_info(r)
    out["consumed"] = r.pos == len(r.data)
    return out


def pet_raise_end_reward(client: "Client", scene_id: int) -> dict:
    resp = client.call(CMD_PET_RAISE_END_REWARD, struct.pack(">B", scene_id))
    assert resp.cmd == SC_PET_RAISE_END_REWARD, hex(resp.cmd)
    r = Reader(resp.payload)
    out = {"status": r.u8(), "scene_id": None, "reward": None}
    if out["status"] == 0:
        out["scene_id"] = r.u8()
        out["reward"] = _pet_raise_reward_info(r)
    out["consumed"] = r.pos == len(r.data)
    return out


def pet_raise_unlock_scene(client: "Client", scene_id: int) -> int:
    resp = client.call(CMD_PET_RAISE_UNLOCK_SCENE, struct.pack(">B", scene_id))
    assert resp.cmd == SC_PET_RAISE_UNLOCK_SCENE, hex(resp.cmd)
    r = Reader(resp.payload)
    status = r.u8()
    assert r.pos == len(r.data)
    return status


def pet_raise_replace(client: "Client", pet_uid: int) -> int:
    resp = client.call(CMD_PET_RAISE_REPLACE, struct.pack(">H", pet_uid))
    assert resp.cmd == SC_PET_RAISE_REPLACE, hex(resp.cmd)
    r = Reader(resp.payload)
    status = r.u8()
    assert r.pos == len(r.data)
    return status


def run(port: int, account: str) -> bool:
    failures = 0
    # Wall clock at the start of the run: step 22i has to decide whether a world-boss
    # challenge could have fallen inside a 12:30/20:00 window (the server judges that
    # at fight time), and the run is far shorter than the 60-minute window.
    run_started = time.time()
    client = Client(port)

    # 1. version
    r = Reader(client.call(CMD_VERSION).payload)
    # The client's 12302 handler reads one UINT8 result and only proceeds when it
    # is non-zero; the level cap follows as u16.
    result = r.u8()
    max_level = r.u16()
    failures += not step(
        "cs_version reports the 300 rank-0 role level cap",
        result != 0 and max_level == 300, f"result={result} maxLevel={max_level}")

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
    # 62-field snapshot, in the order TK_RoleData::sc_role_info reads it.
    snap = role_snapshot(client)
    name_real = snap["name"]
    level, exp = snap["level"], snap["exp"]
    coin, gold, energy = snap["coin"], snap["gold"], snap["energy"]
    # No status byte in this reply (see OnRoleInfo): the uid and name echo are
    # the proof that fields 1 and 2 start at byte 0 of the payload -- a leading
    # u8 would turn the uid into (0 << 24) and the name length into 0x0100.
    # `consumed` proves the 62-field table is exactly the frame length; the money
    # slots are the ones the client stores into getCurrency's +0x78/+0x88, so a
    # mismatch here is the top bar showing the wrong number.
    failures += not step("cs_role_info (62 fields, no status byte)",
                         snap["uid"] == role_id and name_real == role_name and level == 1
                         and coin == 0 and gold == 0 and energy == 120 and exp == 0
                         and snap["next_energy_time"] == 0 and snap["consumed"],
                         f"uid={snap['uid']} name={name_real} lv={level} coin={coin} "
                         f"gold={gold} badge={snap['badge']} vip={snap['vip']} "
                         f"energy={energy} exp={exp} next={snap['next_energy_time']} "
                         f"consumed={snap['consumed']} pos={snap['pos']}/{len(client.call(CMD_ROLE_INFO).payload)}")
    # 3b. The snapshot has no energy-cap slot, so the login also pushes 0x2782
    # ({u16 体力, u32 下一点时间}) to rebuild the header's 体力 label. The cap
    # itself only travels in 0x27CB, which the client does not dispatch (see the
    # kScRoleBaseConfig note), so it is not sent and the denominator stays at the
    # value the role struct was born with.
    client.pushes.clear()
    client.call(CMD_VERSION)  # flush the pushes queued behind the snapshot
    bar_frame = next((p for p in client.pushes if p.cmd == 0x2782), None)
    bar_energy = bar_next = None
    if bar_frame is not None:
        r = Reader(bar_frame.payload)
        bar_energy, bar_next = r.u16(), r.u32()
    failures += not step(
        "0x2782 carries the 体力 the snapshot just reported",
        bar_energy == snap["energy"] and bar_next == snap["next_energy_time"],
        f"push={bar_energy}/{bar_next} snapshot={snap['energy']}/{snap['next_energy_time']}")

    # 3c. Tutorial state round-trip. The server used to answer the get with a
    # hard-coded 0, so every cold start replayed 新的冒险开启了 from step 1. The
    # value itself is the client's (189 after 跳过引导), so the server only has to
    # store what 0x2798 reports and hand it back on the next login.
    guide_before = guide_state(client)
    log_guide_state(client, 189)          # no reply: fire-and-forget
    guide_after_log = guide_state(client)  # also flushes the socket
    set_status = set_guide_state(client, 7)
    guide_after_set = guide_state(client)
    log_guide_state(client, 189)
    failures += not step(
        "guide state round-trips (0x2798 log -> 0x27A9 get, 0x27AB set)",
        guide_before == 0 and guide_after_log == 189 and set_status == 1
        and guide_after_set == 7,
        f"before={guide_before} afterLog={guide_after_log} "
        f"setStatus={set_status} afterSet={guide_after_set}")

    # 3d. Arena opponent list. cs_pvp_get_list (0x2A31) used to hit the generated
    # 26-byte zero stub, which left the 竞技场 panel's list empty. The server answers
    # with five rows: every other persisted role is a real one (its own id, name and
    # ladder place), and the fabricated ladder fills the rest with ranks rank-1..
    # rank-5, which sit inside the client's canFight window
    # (TK_DataPVPManager::canFight @0x1d76488). A fresh database has no other role,
    # so this step sees the fabricated ladder alone; the second run against the same
    # file has one real row on top of it, which step 20z covers.
    snap = role_snapshot(client)
    arena_rank, arena_rows, arena_best, arena_consumed = pvp_get_list(client)
    synthetic_ranks = [row["rank"] for row in arena_rows if row["role_id"] >= 900001]
    real_rows = [row for row in arena_rows if row["role_id"] < 900001]
    failures += not step(
        "cs_pvp_get_list (5 opponents, rank 2000, best 2000)",
        arena_rank == 2000 and arena_best == 2000 and arena_consumed
        and len(arena_rows) == 5
        and synthetic_ranks == [1999, 1998, 1997, 1996, 1995][:len(synthetic_ranks)]
        and all(row["rank"] > 10 for row in real_rows)
        # Real roles may tie with each other (three fresh accounts all start at
        # 2000), but a fabricated row must never duplicate a real one: the panel
        # would show two identical ladder places.
        and not (set(synthetic_ranks) & {row["rank"] for row in real_rows})
        and len(synthetic_ranks) == len(set(synthetic_ranks))
        and all(row["role_id"] and row["level"] and row["name"]
                and row["fight_power"] for row in arena_rows),
        f"rank={arena_rank} best={arena_best} consumed={arena_consumed} "
        f"rows={[(row['role_id'], row['rank'], row['level'], row['name']) for row in arena_rows]}")
    failures += not step(
        "role_info carries 剩余次数 15/15 and 转生 rank 0",
        snap["pvp_times"] == 15 and snap["role_rank"] == 0,
        f"pvp_times={snap['pvp_times']} role_rank={snap['role_rank']}")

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
    failures += not step("cs_ger_info (16-field record)", count >= 1,
                         f"count={count} uid={first['ger_id'] if first else '?'} "
                         f"type={first['type_id'] if first else '?'} "
                         f"star={first['star'] if first else '?'} lv={first['level'] if first else '?'}")

    # 4b. fielded-ger list: TK_TeamData::sc_ger_pos_list_readList @0x1e806d8
    # reads a u16 team count, then per slot: u64 ger uid, u8 slot+1, u16 equip
    # count, one u64 item uid per equip, u16 extra count. Then saved_tag u8, u8
    # and the icon block (u16 count + 2 bytes per icon). The old 2-byte reply
    # made the client read past the buffer and crash on missing ger instances.
    r = Reader(client.call(CMD_GER_POS_LIST).payload)
    team_count = r.u16()
    pos_uid = pos_slot = None
    gem_uid = 0
    for slot_index in range(team_count):
        uid = r.u64()
        slot = r.u8()
        equip_count = r.u16()
        for _ in range(equip_count):
            item_uid = r.u64()
            if item_uid == FORMATION_GEM:
                gem_uid = item_uid
        r.u16()   # per-slot extra count
        if slot_index == 0:
            pos_uid = uid
            pos_slot = slot
    saved_tag = r.u8()
    r.u8()
    icon_count = r.u16()
    failures += not step("cs_ger_pos_list (team list + fielded ger + formation gem + icons)",
                         team_count >= 1 and pos_uid == first["ger_id"] and pos_slot == 1
                         and gem_uid == FORMATION_GEM
                         and saved_tag == 0 and icon_count == 0,
                         f"team={team_count} uid={pos_uid} pos={pos_slot} gem={gem_uid} "
                         f"tag={saved_tag} icons={icon_count}")

    # 4b2. M46b-3 real formation slots: cs_ger_move_pos (0x28A9 -> 0x28AA),
    # cs_ger_unload (0x28ED -> 0x28EE) and cs_ger_standup (0x28A7 -> 0x28A8)
    # answer the exact status/pos/uid tuple the client decoders read, and
    # sc_ger_pos_list echoes the 1-based slot instead of roster order. At role
    # level 1 formation.xml unlocks slots 1 and 2; slot 3 stays locked.
    starter_uid = first["ger_id"]
    move_resp = client.call(CMD_GER_MOVE_POS, bytes([1, 2]))
    mr = Reader(move_resp.payload)
    move_tuple = (move_resp.cmd, mr.u8(), mr.u8(), mr.u8(), mr.pos == len(mr.data))
    moved_rows, moved_done = ger_pos_entries(client)
    unload_resp = client.call(CMD_GER_UNLOAD, bytes([2]))
    ur = Reader(unload_resp.payload)
    unload_tuple = (unload_resp.cmd, ur.u8(), ur.u8(), ur.pos == len(ur.data))
    empty_rows, empty_done = ger_pos_entries(client)
    stand_resp = client.call(CMD_GER_STANDUP, struct.pack(">BQ", 1, starter_uid))
    sr = Reader(stand_resp.payload)
    stand_tuple = (stand_resp.cmd, sr.u8(), sr.u8(), sr.u64(),
                   sr.pos == len(sr.data))
    restored_rows, restored_done = ger_pos_entries(client)
    locked_resp = client.call(CMD_GER_STANDUP, struct.pack(">BQ", 3, starter_uid))
    locked_status = Reader(locked_resp.payload).u8()
    locked_rows, locked_done = ger_pos_entries(client)
    locked_move = Reader(client.call(CMD_GER_MOVE_POS, bytes([1, 3])).payload).u8()
    move_slot2 = Reader(client.call(CMD_GER_MOVE_POS, bytes([1, 2])).payload)
    move_slot2_tuple = (move_slot2.u8(), move_slot2.u8(), move_slot2.u8())
    slot2_rows, slot2_done = ger_pos_entries(client)
    client.call(CMD_GER_UNLOAD, bytes([2]))
    stand_slot1 = Reader(client.call(CMD_GER_STANDUP,
                                     struct.pack(">BQ", 2, starter_uid)).payload)
    stand_slot1_tuple = (stand_slot1.u8(), stand_slot1.u8(), stand_slot1.u64())
    back = Reader(client.call(CMD_GER_MOVE_POS, bytes([2, 1])).payload)
    back_tuple = (back.u8(), back.u8(), back.u8())
    final_rows, final_done = ger_pos_entries(client)
    failures += not step(
        "formation standup/move/unload update real slots and reject locked ones",
        move_tuple == (SC_GER_MOVE_POS, 1, 1, 2, True)
        and moved_done and len(moved_rows) == 1
        and moved_rows[0]["uid"] == starter_uid and moved_rows[0]["pos"] == 2
        and unload_tuple == (SC_GER_UNLOAD, 1, 2, True)
        and empty_done and empty_rows == []
        and stand_tuple == (SC_GER_STANDUP, 1, 1, starter_uid, True)
        and restored_done and len(restored_rows) == 1
        and restored_rows[0]["pos"] == 1
        and locked_status == 2 and locked_done
        and len(locked_rows) == 1 and locked_rows[0]["pos"] == 1
        and locked_move == 2
        and move_slot2_tuple == (1, 1, 2) and slot2_done
        and len(slot2_rows) == 1 and slot2_rows[0]["pos"] == 2
        and stand_slot1_tuple == (1, 2, starter_uid)
        and back_tuple == (1, 2, 1) and final_done
        and len(final_rows) == 1 and final_rows[0]["pos"] == 1
        and final_rows[0]["uid"] == starter_uid
        and FORMATION_GEM in final_rows[0]["equips"],
        f"move={move_tuple}/{moved_rows} unload={unload_tuple}/{empty_rows} "
        f"stand={stand_tuple}/{restored_rows} locked={locked_status}/{locked_rows} "
        f"locked_move={locked_move} slot2={move_slot2_tuple}/{slot2_rows} "
        f"stand2={stand_slot1_tuple} back={back_tuple}/{final_rows}")

    # 4c. shadow-team ger list: PM_TeamShadowManager::sc_miriage_gerlist
    # @0x1bfd810 reads u16 count, then per member {u64 uid, u8 slot, u16 extra}
    # and allocates even the zeroed placeholder entries. A fresh role has no
    # shadow team, so the full record list is empty and still consumes the frame.
    r = Reader(client.call(CMD_MIRAGE_GERLIST).payload)
    mirage_count = r.u16()
    mirage_rows = []
    for _ in range(mirage_count):
        muid = r.u64()
        mslot = r.u8()
        extra = r.u16()
        for _ in range(extra):
            pass  # extra placeholders carry no wire fields
        mirage_rows.append((muid, mslot, extra))
    failures += not step(
        "cs_mirage_gerlist full member records parse (empty shadow team)",
        mirage_count == 0 and mirage_rows == [] and r.pos == len(r.data),
        f"count={mirage_count} rows={mirage_rows} pos={r.pos}/{len(r.data)}")

    # 5. ger detail (slot index)
    # TK_GerManager::sc_ger_detail @0x1faf8c0 reads u64 uid, then 16 attribute
    # values through readValue @0x1fa3c8c (u16 for types 0x0b/0x0c/7/8/9/10/
    # 0x0d/0x0e/0x0f/0x10; u32 for 3/4/5/6/0x1b/100), a u16 super-attribute row
    # count (each row is TK_ZItemAttribute::Read: u8, u8, u32) and finally four
    # u32 attributes 0x22/0x23/0x31/0x32. The starter's xml/general block has
    # 12:100 (能量上限), 15:15 (击晕) and 27:38 (速度).
    r = Reader(client.call(CMD_GER_DETAIL, struct.pack(">Q", 0)).payload)
    detail_uid = r.u64()
    detail_attrs = {type_id: r.u16() for type_id in (0x0b, 0x0c, 7, 8, 9, 10, 0x0d, 0x0e, 0x0f, 0x10)}
    detail_u32 = {type_id: r.u32() for type_id in (3, 4, 5, 6, 0x1b, 100)}
    super_rows = r.u16()
    for _ in range(super_rows):
        r.u8(); r.u8(); r.u32()
    detail_tail = {type_id: r.u32() for type_id in (0x22, 0x23, 0x31, 0x32)}
    failures += not step(
        "cs_ger_detail (readValue attribute frame, 属性 subpage)",
        detail_uid == first["ger_id"] and detail_attrs[0x0c] == 100
        and detail_attrs[0x0f] == 15 and detail_u32[0x1b] == 38
        and super_rows == 0 and r.pos == len(r.data),
        f"uid={detail_uid} u16={detail_attrs} u32={detail_u32} "
        f"super={super_rows} tail={detail_tail} consumed={r.pos}/{len(r.data)}")

    # 6. battle progress. Three lists plus the trailing page hint (0 keeps the
    # client tab); each row is (type, dungeonId, chapterId, dungeonCount) and
    # there is exactly one frontier row per page. A fresh role starts on the
    # first dungeon of each page's first chapter.
    rows, perfect, rewards, progress_hint = battle_progress(client)
    failures += not step(
        "cs_battle_progress (each page frontier starts at its first dungeon)",
        rows == [(1, DUNGEON_1, CHAPTER_ID, 0),
                 (2, HARD_DUNGEON_1, 2001, 0),
                 (4, ISLAND_DUNGEON_1, 3001, 0)]
        and perfect == [] and rewards == [] and progress_hint == 0,
        f"rows={rows} perfect={perfect} rewards={rewards} hint={progress_hint}")
    energy_before = role_snapshot(client)["energy"]

    # 6b. the chain: a dungeon whose activeneedpass is not cleared is refused
    # with status 4, which the client renders as 训练师，您还不能挑战这个关卡！
    # (TK_NetStructFight::sc_battle_challenge @0x1d9bfa4, status 4 branch).
    for locked in (DUNGEON_2, DUNGEON_3):
        code = Reader(client.call(CMD_BATTLE_CHALLENGE,
                                  struct.pack(">BH", 1, locked)).payload).u8()
        failures += not step(f"the chain refuses dungeon {locked}",
                             code == 4, f"status={code}")
    failures += not step("a refused challenge costs nothing",
                         role_snapshot(client)["energy"] == energy_before,
                         f"energy {energy_before} -> {role_snapshot(client)['energy']}")

    # 6c. 道馆 (function type 813) card states. PM_LayerDojangMain builds one card
    # per xml/dojangchapter row before the reply lands and PM_LayerDojangMain::
    # onServerMsgRecv @0x1465cc0 re-runs onResetWnd when 0x27F6 arrives. A card is
    # only clickable in state 2 (m_pNodeUnPassed + 挑战/扫荡) or 3 (m_pNodePassed);
    # state 1 shows m_pNodeLocked and the row's lockdesc, and a missing key (0)
    # hides every control, which is why the old zero stub made clicks dead.
    # A fresh role has not cleared chapter 1006 (xml/dojangchapter
    # `unlockchapterid`), so all 16 chapters are locked.
    sweep_left, dj_bought, dj_chapters, dj_can_buy, dj_trailing = dojang_info(client)
    failures += not step(
        "cs_battle_dojang_info (16 chapters, all locked before chapter 1006)",
        sweep_left == 3 and dj_bought == 0 and dj_can_buy == 3 and dj_trailing == 0
        and [chapter for chapter, _ in dj_chapters] == list(range(1, 17))
        and all(state == 1 for _, state in dj_chapters),
        f"sweep={sweep_left} bought={dj_bought} canBuy={dj_can_buy} "
        f"chapters={dj_chapters} trailing={dj_trailing}")

    # 6c-bis. 转生 (M19). sc_role_can_transmigration @0x1f3b130 reads seven u32:
    # canRank, battleNormal, battleHard, needLevel, needGer, needNormal, needHard.
    # PM_LayerMainTrainerRank::onResetWnd prints three of them as (have/need)
    # pairs; canRank is what enables its confirm button. A fresh role is level 1
    # with nothing cleared, so it cannot transmigrate yet.
    r = Reader(client.call(CMD_ROLE_CAN_TRANSMIGRATION).payload)
    can_rank, battle_normal, battle_hard, need_level, need_ger, need_normal, need_hard = (
        r.u32(), r.u32(), r.u32(), r.u32(), r.u32(), r.u32(), r.u32())
    failures += not step(
        "cs_role_can_transmigration answers the seven condition slots",
        can_rank == 0 and battle_normal == 0 and battle_hard == 0
        and need_level == 300 and need_ger == 0 and need_normal == 1 and need_hard == 0
        and r.pos == len(r.data),
        f"can={can_rank} normal={battle_normal} hard={battle_hard} "
        f"need=({need_level},{need_ger},{need_normal},{need_hard})")
    r = Reader(client.call(CMD_ROLE_DO_TRANSMIGRATION).payload)
    do_status = r.u32()
    failures += not step(
        "cs_role_do_transmigration refuses a role below the level cap",
        do_status == 2 and r.pos == len(r.data), f"status={do_status}")
    refused_snap = role_snapshot(client)
    failures += not step(
        "a refused 转生 leaves level 1/rank 0 and the dojang chain gated",
        refused_snap["role_rank"] == 0 and refused_snap["level"] == 1
        and refused_snap["exp"] == 0
        and dojang_info(client)[2][10] == (11, 1),
        f"level={refused_snap['level']} exp={refused_snap['exp']} "
        f"rank={refused_snap['role_rank']} chapter11={dojang_info(client)[2][10]}")
    r = Reader(client.call(CMD_VERSION).payload)
    logged_result, logged_cap = r.u8(), r.u16()
    failures += not step(
        "cs_version after login still reports the 300 rank-0 cap",
        logged_result != 0 and logged_cap == 300,
        f"result={logged_result} maxLevel={logged_cap}")

    # 6d. The fight is only legal for the chapter the chain has opened: a locked
    # one answers a non-1 status and PM_DojangManager::sc_battle_dojang_fight
    # returns without touching the UI. The body is one byte, so a u32 read (what
    # protocol.yaml suggests) would answer for chapter 0 instead.
    locked_fight = dojang_fight(client, 1)
    failures += not step("cs_battle_dojang_fight refuses a locked chapter",
                         locked_fight["status"] == 2, f"status={locked_fight['status']}")

    # 6e. The sweep is the passed-card control, so it refuses a chapter that was
    # never beaten. Status 1 is the only branch
    # PM_DojangManager::sc_battle_dojang_harvest @0x12616c8 continues with; every
    # other byte returns before the counter is decremented and before the reward
    # popup is built, so a refusal costs nothing.
    locked_sweep = dojang_harvest(client, 1)
    sweep_after, _, _, _, _ = dojang_info(client)
    failures += not step(
        "cs_battle_dojang_harvest refuses an unpassed chapter and keeps 剩余扫荡次数",
        locked_sweep["status"] == 2 and sweep_after == sweep_left,
        f"status={locked_sweep['status']} sweep={sweep_left} -> {sweep_after}")

    # 6f. Buying attempts needs the dojang to be open (the + lives on the panel),
    # so a fresh role is refused with the silent status 0 and pays nothing. The
    # reply is u8 status + three u32 (剩余/已买/可买) only on status 1.
    diamond_before_buy = role_snapshot(client)["gold"]
    closed_buy = dojang_buy(client, 1)
    sweep_after_buy, bought_after_buy, _, _, _ = dojang_info(client)
    diamond_after_buy = role_snapshot(client)["gold"]
    failures += not step(
        "cs_battle_dojang_buy refuses a role without the dojang open",
        closed_buy["status"] == 0 and sweep_after_buy == sweep_left
        and bought_after_buy == 0 and diamond_after_buy == diamond_before_buy,
        f"status={closed_buy['status']} sweep={sweep_after_buy} "
        f"bought={bought_after_buy} diamond {diamond_before_buy} -> {diamond_after_buy}")

    # 7. battle info (0x27DB) is {u8 type, u16 chapterId}; the reply is
    # PM_BattleInfo::read: u8 type, u16 chapterId, u8 perfect, u16 n x
    # PM_DungeonInfo{u16 dungeonID, u16 restTimes, u8 bestScore, u16 resetTimes},
    # u16 totalDungeon, u16 starRewarded.
    r = Reader(client.call(CMD_BATTLE_INFO, struct.pack(">BH", 1, CHAPTER_ID)).payload)
    info_type, info_chapter, info_perfect = r.u8(), r.u16(), r.u8()
    info_dungeons = [(r.u16(), r.u16(), r.u8(), r.u16()) for _ in range(r.u16())]
    total_dungeon, star_rewarded = r.u16(), r.u16()
    failures += not step(
        "cs_battle_info (chapter 1001's two dungeons, no stars yet)",
        info_type == 1 and info_chapter == CHAPTER_ID and info_perfect == 0
        and info_dungeons == [(DUNGEON_1, 30, 0, 0), (DUNGEON_2, 30, 0, 0)]
        and total_dungeon == 2 and star_rewarded == 0,
        f"type={info_type} chapter={info_chapter} perfect={info_perfect} "
        f"dungeons={info_dungeons} total={total_dungeon} rewarded={star_rewarded}")

    # 8. battle challenge: {u8 type, u16 dungeonId} -> status 1 (the settlement
    # reply) + the sc_fight payload (structDatas mode 0 = no action stream).
    fight = challenge(client, 1, DUNGEON_1)
    code = fight["status"]
    if code != 1:
        failures += not step("cs_battle_challenge", False, f"status {code}")
        return failures == 0
    dungeon_id, seed, win = fight["dungeon"], fight["seed"], fight["win"]
    exp_gain, gold_gain, log = fight["exp"], fight["gold"], fight["log"]
    log_count = len(log)
    player_unit = fight["fighters"][0] if fight["fighters"] else {}
    enemy_unit = fight["fighters"][1] if len(fight["fighters"]) > 1 else {}
    warned_damage = -sum(a["hp_delta"] for a in fight["actions"] if a["target"] < 0)
    taken_damage = -sum(a["hp_delta"] for a in fight["actions"] if a["target"] > 0)
    failures += not step(
        "the settlement replays real attack/hurt actions and fills the damage columns",
        len(fight["fighters"]) == 2
        and [(unit["slot"], unit["camp"]) for unit in fight["fighters"]]
        == [(1, 0), (0xFF, 1)]
        and all(unit["harm"] == 0 for unit in fight["fighters"])
        and player_unit["extra"] == warned_damage > 0
        and enemy_unit["extra"] == taken_damage >= 0
        and enemy_unit["max_hp"] + sum(a["hp_delta"] for a in fight["actions"]
                                       if a["target"] < 0) == 0
        and player_unit["max_hp"] + sum(a["hp_delta"] for a in fight["actions"]
                                        if a["target"] > 0) > 0
        and len(fight["actions"]) >= 4
        and fight["actions"][0]["id"] == 10
        and {a["id"] for a in fight["actions"]} >= {10, 21, 51}
        and all(a["flags"] & 0x20 for a in fight["actions"]
                if a["id"] == 51 and a["hp_delta"] < 0),
        f"units={[(u['slot'], u['camp'], u['hp'], u['max_hp'], u['extra']) for u in fight['fighters']]} "
        f"actions={fight['actions']}")
    failures += not step("the settlement reply carries the star rating",
                         fight["score"] == 3 and win == 1,
                         f"score={fight['score']} win={win}")
    failures += not step("cs_battle_challenge",
                         log_count > 0 and dungeon_id == DUNGEON_1,
                         f"dungeon={dungeon_id} seed={seed} win={win} exp={exp_gain} "
                         f"gold={gold_gain} rounds={log_count}")
    failures += not step("the fight costs the dungeon's costenergy",
                         role_snapshot(client)["energy"] == energy_before - DUNGEON_COST,
                         f"energy {energy_before} -> {role_snapshot(client)['energy']} "
                         f"want -{DUNGEON_COST}")

    # 9. replay determinism (test-only command, still a u32 dungeon id)
    request = struct.pack(">I", DUNGEON_1) + struct.pack(">Q", seed)
    r1 = Reader(client.call(CMD_REPLAY, request).payload)
    code1 = r1.u8(); r1.u64(); win1 = r1.u8(); n1 = r1.u16()
    log1 = [(r1.u8(), r1.u8(), r1.u32(), r1.u32()) for _ in range(n1)]
    r2 = Reader(client.call(CMD_REPLAY, request).payload)
    code2 = r2.u8(); r2.u64(); win2 = r2.u8(); n2 = r2.u16()
    log2 = [(r2.u8(), r2.u8(), r2.u32(), r2.u32()) for _ in range(n2)]
    failures += not step(
        "same seed replays identically and reproduces the live settlement",
        code1 == 0 and code2 == 0 and win1 == win2 and log1 == log2
        and win1 == win and log1 == log,
        f"rounds={n1} win={win1} live={win}/{len(log)}")

    # 10. progress after the first clear: chapter 1001 reports the cleared
    # dungeon and its count; 1002 stays hidden because 30002 is still open.
    rows_after, perfect_after, rewards_after, progress_hint = battle_progress(client)
    failures += not step(
        "progress advanced (30001 cleared, frontier moves to 30002)",
        rows_after == [(1, DUNGEON_2, CHAPTER_ID, 1),
                       (2, HARD_DUNGEON_1, 2001, 0),
                       (4, ISLAND_DUNGEON_1, 3001, 0)]
        and perfect_after == [DUNGEON_1] and progress_hint == 0,
        f"rows={rows_after} perfect={perfect_after} rewards={rewards_after} "
        f"hint={progress_hint}")

    # 10b. star rating. BattleStars scores the HP the team kept (>=80% three
    # stars, >=40% two, otherwise one), the rating is persisted in dungeon_clear
    # and comes back as the perfect list plus PM_ChapterRewardState.totalScore.
    # Dungeon 30001 spawns the table's own 阿柏蛇 (attack 13), so the starter
    # keeps nearly all of its HP and the first clear is a clean three stars.
    def stars_of(battle_log, max_hp):
        hits = [entry for entry in battle_log if entry[1] == 1]
        hp_left = hits[-1][3] if hits else max_hp
        if hp_left * 100 >= max_hp * 80:
            return 3, hp_left
        if hp_left * 100 >= max_hp * 40:
            return 2, hp_left
        return 1, hp_left

    stars, player_hp_left = stars_of(log, rec["hp"]) if win else (0, 0)
    failures += not step(
        "dungeon_clear stars (30001 is a clean 3-star clear)",
        win and stars == 3 and rewards_after == [(CHAPTER_ID, 3, 0, 6)],
        f"win={win} hp={player_hp_left}/{rec['hp']} stars={stars} "
        f"rewards={rewards_after}")

    # 10c. clearing 30001 unlocks 30002 (its activeneedpass); clearing 30002 then
    # exposes chapter 1002's first dungeon as the next row, which is the chapter
    # chain working off the dungeon chain.
    fight_b = challenge(client, 1, DUNGEON_2)
    code, win_b, log_b = fight_b["status"], fight_b["win"], fight_b["log"]
    log_count_b = len(log_b)
    failures += not step("clearing 30001 unlocked 30002",
                         code == 1 and win_b == 1 and log_count_b > 0,
                         f"status={code} win={win_b} rounds={log_count_b}")
    stars2, hp2 = stars_of(log_b, rec["hp"]) if win_b else (0, 0)
    rows_after2, perfect_after2, rewards_after2, progress_hint2 = battle_progress(client)
    failures += not step(
        "chapter 1001 is complete and 1002 is unlocked",
        stars2 == 3
        and rows_after2 == [(1, DUNGEON_3, CHAPTER_2_ID, 0),
                            (2, HARD_DUNGEON_1, 2001, 0),
                            (4, ISLAND_DUNGEON_1, 3001, 0)]
        and perfect_after2 == [DUNGEON_1, DUNGEON_2]
        and rewards_after2 == [(CHAPTER_ID, stars + stars2, 0, 4)]
        and progress_hint2 == 0,
        f"hp={hp2} stars={stars2} rows={rows_after2} perfect={perfect_after2} "
        f"rewards={rewards_after2} hint={progress_hint2}")
    r = Reader(client.call(CMD_BATTLE_INFO,
                           struct.pack(">BH", 1, CHAPTER_2_ID)).payload)
    c2_type, c2_chapter, c2_perfect = r.u8(), r.u16(), r.u8()
    c2_dungeons = [(r.u16(), r.u16(), r.u8(), r.u16()) for _ in range(r.u16())]
    c2_total, c2_rewarded = r.u16(), r.u16()
    failures += not step(
        "chapter 1002 opens with its own two dungeon nodes",
        c2_type == 1 and c2_chapter == CHAPTER_2_ID and c2_perfect == 0
        and c2_dungeons == [(DUNGEON_3, 30, 0, 0), (30012, 30, 0, 0)]
        and c2_total == 2 and c2_rewarded == 0,
        f"type={c2_type} chapter={c2_chapter} perfect={c2_perfect} "
        f"dungeons={c2_dungeons} total={c2_total} rewarded={c2_rewarded}")
    r = Reader(client.call(CMD_BATTLE_INFO, struct.pack(">BH", 1, CHAPTER_ID)).payload)
    r.u8(); r.u16(); info_perfect2 = r.u8()
    info_dungeons2 = [(r.u16(), r.u16(), r.u8(), r.u16()) for _ in range(r.u16())]
    r.u16(); r.u16()
    failures += not step(
        "cs_battle_info now reports bestScore and the spent attempts",
        info_perfect2 == 1
        and info_dungeons2 == [(DUNGEON_1, 29, 3, 0), (DUNGEON_2, 29, 3, 0)],
        f"perfect={info_perfect2} dungeons={info_dungeons2}")

    # 10d. star box. Chapter 1001 has one box (chapterpage1 lists reward 10101)
    # and PM_NodeChapterReward::on1Click gates box 1 at one star per dungeon
    # (max/3 = 2 stars here), so the completed chapter can claim it. 10101 pays
    # 10000 金币, 100 徽章, 100 钻石 and 3 装备神石.
    # role_snapshot maps setCoin to role.gold (金币) and setGold to role.diamond
    # (钻石), matching p_reward_info2's coin/gold fields; 徽章 (20006) is the
    # fifth field (reputation) because GrantRewards credits it to the currency
    # slot instead of stacking a bag item nothing spends.
    coin_before_claim = role_snapshot(client)["coin"]
    diamond_before_claim = role_snapshot(client)["gold"]
    badge_before_claim = role_snapshot(client)["badge"]
    bag_before_claim = dict(bag_items(client))
    r = Reader(client.call(CMD_BATTLE_STAR_REWARD,
                           struct.pack(">HH", CHAPTER_ID, 1)).payload)
    status = r.u8()
    # A refused claim replies with the status byte alone. Success carries the
    # new rewardState bitmask (PM_BattleInfo::setStarRewarded), a u16 count and
    # that many p_reward_info2 rows.
    reward_state = r.u16() if status == 1 else 0
    reward_rows = r.u16() if status == 1 else 0
    reward_blocks = []
    for _ in range(reward_rows if status == 1 else 0):
        fields = (r.u32(), r.u32(), r.u32(), r.u32(), r.u32())
        items = [(r.u16(), r.u16(), r.u8(), r.u16()) for _ in range(r.u16())]
        gers = r.u16()
        reward_blocks.append((fields, items, gers))
    (coin, role_exp, ger_exp, gold, reputation), box_items, box_ger_count = (
        reward_blocks[0] if reward_blocks else ((0, 0, 0, 0, 0), [], 0))
    failures += not step(
        "cs_battle_star_reward (chapter 1001 box 1 pays 10101)",
        status == 1 and reward_state == 1 and reward_rows == 1
        and coin == 10000 and gold == 100
        and role_exp == 0 and ger_exp == 0 and reputation == 100
        and box_items == [(20002, 0, 0, 3)]
        and box_ger_count == 0 and r.pos == len(r.data),
        f"status={status} state={reward_state} rows={reward_rows} coin={coin} "
        f"gold={gold} reputation={reputation} items={box_items} "
        f"gers={box_ger_count} pos={r.pos}/{len(r.data)}")
    bag_after_claim = dict(bag_items(client))
    failures += not step(
        "the box paid two currencies and the one bag item",
        role_snapshot(client)["coin"] == coin_before_claim + 10000
        and role_snapshot(client)["gold"] == diamond_before_claim + 100
        and role_snapshot(client)["badge"] == badge_before_claim + 100
        and bag_after_claim.get(20006) is None
        and bag_after_claim.get(20002) == bag_before_claim.get(20002, 0) + 3,
        f"coin {coin_before_claim} -> {role_snapshot(client)['coin']} "
        f"diamond {diamond_before_claim} -> {role_snapshot(client)['gold']} "
        f"badge {badge_before_claim} -> {role_snapshot(client)['badge']} "
        f"bag {bag_before_claim} -> {bag_after_claim}")
    rows_claimed, perfect_claimed, rewards_claimed, _ = battle_progress(client)
    failures += not step(
        "progress reports rewardState = 1 and boss state 4 for chapter 1001",
        rewards_claimed == [(CHAPTER_ID, 6, 1, 4)],
        f"rewards={rewards_claimed}")
    r = Reader(client.call(CMD_BATTLE_INFO, struct.pack(">BH", 1, CHAPTER_ID)).payload)
    r.u8(); r.u16(); r.u8()
    for _ in range(r.u16()):
        r.u16(); r.u16(); r.u8(); r.u16()
    total_after_claim, star_rewarded_after_claim = r.u16(), r.u16()
    failures += not step(
        "cs_battle_info carries the post-claim starRewarded bitmask",
        total_after_claim == 2 and star_rewarded_after_claim == 1
        and r.pos == len(r.data),
        f"total={total_after_claim} rewarded={star_rewarded_after_claim} "
        f"pos={r.pos}/{len(r.data)}")
    coin_after_claim = role_snapshot(client)["coin"]
    again = Reader(client.call(CMD_BATTLE_STAR_REWARD,
                               struct.pack(">HH", CHAPTER_ID, 1)).payload).u8()
    failures += not step(
        "a second claim is refused and pays nothing",
        again == 2 and role_snapshot(client)["coin"] == coin_after_claim,
        f"status={again} coin {coin_after_claim} -> {role_snapshot(client)['coin']}")
    # Chapter 1001 has only one box, and chapter 1002's box 1 needs two stars
    # while it has none, so both are refused.
    for chapter, box in ((CHAPTER_ID, 2), (CHAPTER_2_ID, 1)):
        code = Reader(client.call(CMD_BATTLE_STAR_REWARD,
                                  struct.pack(">HH", chapter, box)).payload).u8()
        failures += not step(f"box {box} of chapter {chapter} is refused",
                             code == 2, f"status={code}")

    # 10e. boss box. xml/chapter/boss_reward makes 30002 (the chapter's last
    # dungeon) the boss of 1001; clearing it sets the boss box state to 4
    # (claimable, not the bool 1 the client used to show as already claimed), and
    # claiming pays 500000 金币 plus eight item stacks in 0x27F2's reward row.
    rows_boss, perfect_boss, rewards_boss, _ = battle_progress(client)
    failures += not step(
        "the cleared boss box reports state 4 (claimable)",
        rewards_boss == [(CHAPTER_ID, 6, 1, 4)],
        f"rewards={rewards_boss}")
    coin_before_boss = role_snapshot(client)["coin"]
    bag_before_boss = dict(bag_items(client))
    r = Reader(client.call(CMD_BATTLE_OBTAIN_BOSS_REWARD,
                           struct.pack(">BHH", 1, CHAPTER_ID, DUNGEON_2)).payload)
    (boss_status, boss_flag, boss_chapter, boss_dungeon, boss_rows) = (
        r.u8(), r.u8(), r.u16(), r.u16(), r.u16())
    (boss_coin, boss_role_exp, boss_ger_exp, boss_gold, boss_reputation) = (
        r.u32(), r.u32(), r.u32(), r.u32(), r.u32())
    boss_item_rows = [(r.u16(), r.u16(), r.u8(), r.u16()) for _ in range(r.u16())]
    boss_ger_rows = r.u16()
    boss_frame_bytes = len(r.data)
    bag_after_boss = dict(bag_items(client))
    expected_boss_items = [
        (10313, 0, 0, 1), (10314, 0, 0, 1), (10315, 0, 0, 1),
        (10316, 0, 0, 1), (10317, 0, 0, 1), (10318, 0, 0, 1),
        (20072, 0, 0, 60), (20073, 0, 0, 60),
    ]
    boss_item_ids = [10313, 10314, 10315, 10316, 10317, 10318, 20072, 20073]
    failures += not step(
        "cs_battle_obtain_boss_reward pays 500000 coin and eight stacks",
        boss_status == 1 and boss_flag == 1 and boss_chapter == CHAPTER_ID
        and boss_dungeon == DUNGEON_2
        and boss_rows == 1 and boss_coin == 500000 and boss_role_exp == 0
        and boss_ger_exp == 0 and boss_gold == 0 and boss_reputation == 0
        and boss_item_rows == expected_boss_items and boss_ger_rows == 0
        and r.pos == boss_frame_bytes
        and role_snapshot(client)["coin"] == coin_before_boss + 500000
        and all(bag_after_boss.get(item_id) is not None for item_id in boss_item_ids)
        and all(bag_after_boss.get(item_id) == bag_before_boss.get(item_id, 0) + count
                for item_id, count in [(10313, 1), (20072, 60), (20073, 60)]),
        f"status={boss_status}/{boss_flag} chapter={boss_chapter} dungeon={boss_dungeon} "
        f"rows={boss_rows} coin={boss_coin} items={boss_item_rows} "
        f"gers={boss_ger_rows} pos={r.pos}/{boss_frame_bytes} "
        f"coin {coin_before_boss} -> {role_snapshot(client)['coin']} "
        f"new items={ {k: v for k, v in bag_after_boss.items() if k not in bag_before_boss} }")
    rows_boss2, perfect_boss2, rewards_boss2, _ = battle_progress(client)
    failures += not step(
        "the claimed boss box reports state 5 (claimed)",
        rewards_boss2 == [(CHAPTER_ID, 6, 1, 5)],
        f"rewards={rewards_boss2}")
    again_boss = Reader(client.call(CMD_BATTLE_OBTAIN_BOSS_REWARD,
                                    struct.pack(">BHH", 1, CHAPTER_ID, DUNGEON_2)).payload).u8()
    failures += not step(
        "a second boss claim is refused",
        again_boss == 2 and role_snapshot(client)["coin"] == coin_before_boss + 500000,
        f"status={again_boss} coin={role_snapshot(client)['coin']}")
    # Chapter 1002's boss (30012) has not been cleared, and 30001 is not a boss
    # at all, so both are refused.
    for chapter, dungeon in ((CHAPTER_2_ID, 30012), (CHAPTER_ID, DUNGEON_1)):
        code = Reader(client.call(CMD_BATTLE_OBTAIN_BOSS_REWARD,
                                  struct.pack(">BHH", 0, chapter, dungeon)).payload).u8()
        failures += not step(f"boss box {chapter}/{dungeon} is refused",
                             code == 2, f"status={code}")

    # 10f. daily attempts. maxtimes is 30 and each challenge spends one, so the
    # two clears left 29 on each dungeon. Resetting buys the day back for 1000
    # 金币 and bumps resetTimes.
    r = Reader(client.call(CMD_BATTLE_INFO, struct.pack(">BH", 1, CHAPTER_ID)).payload)
    r.u8(); r.u16(); r.u8()
    dungeons_before = [(r.u16(), r.u16(), r.u8(), r.u16()) for _ in range(r.u16())]
    failures += not step("the two clears spent one attempt each",
                         dungeons_before == [(DUNGEON_1, 29, 3, 0), (DUNGEON_2, 29, 3, 0)],
                         f"dungeons={dungeons_before}")
    coin_before_reset = role_snapshot(client)["coin"]
    r = Reader(client.call(CMD_BATTLE_RESET_DUNGEON,
                           struct.pack(">BH", 1, DUNGEON_1)).payload)
    reset_status = r.u8()
    # A refused reset replies with the status byte alone (the client's error
    # branch never reads the echo), so only a success has the u16 behind it.
    reset_echo = r.u16() if reset_status == 1 else 0
    failures += not step(
        "cs_battle_reset_dungeon refills 30001 for 1000 coin",
        reset_status == 1 and reset_echo == DUNGEON_1
        and role_snapshot(client)["coin"] == coin_before_reset - 1000,
        f"status={reset_status} echo={reset_echo} coin {coin_before_reset} -> "
        f"{role_snapshot(client)['coin']}")
    r = Reader(client.call(CMD_BATTLE_INFO, struct.pack(">BH", 1, CHAPTER_ID)).payload)
    r.u8(); r.u16(); r.u8()
    dungeons_after = [(r.u16(), r.u16(), r.u8(), r.u16()) for _ in range(r.u16())]
    failures += not step("the reset restored 30 attempts and counted resetTimes",
                         dungeons_after == [(DUNGEON_1, 30, 3, 1), (DUNGEON_2, 29, 3, 0)],
                         f"dungeons={dungeons_after}")
    coin_before_refusals = role_snapshot(client)["coin"]
    for request in (struct.pack(">BH", 1, 65535), struct.pack(">BH", 2, DUNGEON_1)):
        code = Reader(client.call(CMD_BATTLE_RESET_DUNGEON, request).payload).u8()
        failures += not step(f"reset {request.hex()} is refused", code == 2, f"status={code}")
    failures += not step("a refused reset costs nothing",
                         role_snapshot(client)["coin"] == coin_before_refusals,
                         f"coin {coin_before_refusals} -> {role_snapshot(client)['coin']}")

    # 10g. Special dungeons (xml/chapter/chapter_special.xml: elite, treasure,
    # adventure) live on their own protocol instead of the chapter page. The
    # list is cs_battle_elite (0x27FE) -> 0x2800: u16 n x PM_EliteInfo
    # {u16 chapterID, u16 dungeonID, u8 rank, PM_RewardInfo}.
    elite = elite_list(client)
    specials = {dungeon_id: (chapter_id, rank, counters, items)
                for chapter_id, dungeon_id, rank, counters, items in elite}
    failures += not step(
        "cs_battle_elite lists the 39 special dungeons",
        len(elite) == 39 and elite[0][:3] == (4001, 11001, 0),
        f"count={len(elite)} first={elite[0][:3] if elite else None}")
    failures += not step(
        "the elite preview carries coin/exprole/expgeneral and both drops",
        specials.get(11001) is not None
        and specials[11001][2] == (12, 12, 0, 0, 0)
        and specials[11001][3] == [(150, 0, 0, 1), (151, 0, 0, 1)],
        f"entry={specials.get(11001)}")
    failures += not step(
        "the three special kinds share one chapter 4001",
        [specials.get(d, (0,))[0] for d in (11001, 12001, 13001)] == [4001, 4001, 4001],
        f"chapters={[specials.get(d, (0,))[0] for d in (11001, 12001, 13001)]}")
    r = Reader(client.call(CMD_BATTLE_ELITE_GET, struct.pack(">H", 11001)).payload)
    get_status, get_echo = r.u8(), r.u16()
    get_counters = tuple(r.u32() for _ in range(5))
    get_items = [(r.u16(), r.u16(), r.u8(), r.u16()) for _ in range(r.u16())]
    r.u16()
    failures += not step(
        "cs_battle_elite_get echoes the reward preview",
        get_status == 0 and get_echo == 11001 and get_counters == (12, 12, 0, 0, 0)
        and get_items == [(150, 0, 0, 1), (151, 0, 0, 1)],
        f"status={get_status} echo={get_echo} counters={get_counters} items={get_items}")
    failures += not step(
        "cs_battle_elite_get rejects an unknown dungeon",
        Reader(client.call(CMD_BATTLE_ELITE_GET, struct.pack(">H", 65535)).payload).u8() == 1,
        "")
    r = Reader(client.call(CMD_BATTLE_ELITE_REFRESH, struct.pack(">H", 11001)).payload)
    refresh_status, refresh_echo, refresh_rank = r.u8(), r.u16(), r.u8()
    failures += not step(
        "cs_battle_elite_refresh reports the current rank",
        (refresh_status, refresh_echo, refresh_rank) == (0, 11001, 0),
        f"status={refresh_status} echo={refresh_echo} rank={refresh_rank}")
    energy_before_special = role_snapshot(client)["energy"]
    fight_special = challenge(client, 1, 11001)
    special_status, special_win = fight_special["status"], fight_special["win"]
    failures += not step(
        "an elite dungeon runs through cs_battle_challenge",
        special_status == 1 and special_win == 1
        and role_snapshot(client)["energy"] == energy_before_special - 1,
        f"status={special_status} win={special_win} energy {energy_before_special} -> "
        f"{role_snapshot(client)['energy']}")
    elite_after = {row[1]: row[2] for row in elite_list(client)}
    failures += not step("the cleared elite dungeon reports its rank",
                         elite_after.get(11001, 0) >= 1,
                         f"rank={elite_after.get(11001)}")
    r = Reader(client.call(CMD_BATTLE_ELITE_REFRESH, struct.pack(">H", 11001)).payload)
    refresh_status, refresh_echo, refresh_rank = r.u8(), r.u16(), r.u8()
    failures += not step(
        "cs_battle_elite_refresh follows the new rank",
        refresh_status == 0 and refresh_echo == 11001 and refresh_rank == elite_after.get(11001),
        f"rank={refresh_rank} want={elite_after.get(11001)}")
    for wrong_type in (0, 2):
        code = Reader(client.call(CMD_BATTLE_CHALLENGE,
                                  struct.pack(">BH", wrong_type, 11001)).payload).u8()
        failures += not step(f"an elite dungeon rejects type {wrong_type}",
                             code == 4, f"status={code}")

    # 10h. Difficulty pages: chapterlist2 is page 2 (hard, 2001-2040) and
    # chapterlist3 is page 4 (archipelago, 3001-3090). PM_AbsolvedConfigure keeps
    # five page lists indexed by `type - 1` (queryChapterPage @0x1185040), so the
    # page id is the type byte everywhere; the chapter rows' own type is 0.
    r = Reader(client.call(CMD_BATTLE_INFO, struct.pack(">BH", 2, 2001)).payload)
    page2_type, page2_chapter, page2_perfect = r.u8(), r.u16(), r.u8()
    page2_dungeons = [(r.u16(), r.u16(), r.u8(), r.u16()) for _ in range(r.u16())]
    page2_total, page2_rewarded = r.u16(), r.u16()
    failures += not step(
        "cs_battle_info on the hard page reports chapter 2001",
        page2_type == 2 and page2_chapter == 2001 and page2_perfect == 0
        and len(page2_dungeons) == 10 and page2_total == 10 and page2_rewarded == 0,
        f"type={page2_type} chapter={page2_chapter} dungeons={len(page2_dungeons)} "
        f"total={page2_total}")
    stage_before_pages = login_summary(client, account)["highest_stage"]
    energy_before_pages = role_snapshot(client)["energy"]
    fight_hard = challenge(client, 2, 10001)
    hard_status, hard_win = fight_hard["status"], fight_hard["win"]
    failures += not step("a hard-page dungeon runs through cs_battle_challenge",
                         hard_status == 1 and hard_win == 1,
                         f"status={hard_status} win={hard_win}")
    island_status = challenge(client, 4, 33001)["status"]
    failures += not step("an archipelago dungeon runs through cs_battle_challenge",
                         island_status == 1, f"status={island_status}")
    rows_pages, _, _, progress_hint_pages = battle_progress(client)
    failures += not step(
        "each page keeps its own frontier row",
        (2, 10002, 2001, 1) in rows_pages
        and (4, 33002, 3001, 1) in rows_pages
        and progress_hint_pages == 0,
        f"rows={rows_pages} hint={progress_hint_pages}")
    stage_after_pages = login_summary(client, account)["highest_stage"]
    failures += not step("the hard and archipelago clears leave highest_stage alone",
                         stage_after_pages == stage_before_pages,
                         f"stage {stage_before_pages} -> {stage_after_pages}")
    failures += not step("the two page battles cost two energy",
                         role_snapshot(client)["energy"] == energy_before_pages - 2,
                         f"energy {energy_before_pages} -> {role_snapshot(client)['energy']}")
    code = Reader(client.call(CMD_BATTLE_CHALLENGE,
                              struct.pack(">BH", 1, 10001)).payload).u8()
    failures += not step("a hard-page dungeon rejects the normal page type",
                         code == 4, f"status={code}")

    # 10i. Sweeping: cs_battle_dungeon_raids (0x27E6) is {u16 dungeonId} and the
    # reply is u8 status, then on 1 a u8 attempt decrement, u16 n and n p_reward
    # blocks {u32 exp, u32 coin, u16 spirit rows, u32 reputation, u16 item rows,
    # u16 ger rows, u32 trailer}.
    coin_before_raid = role_snapshot(client)["coin"]
    energy_before_raid = role_snapshot(client)["energy"]
    r = Reader(client.call(CMD_BATTLE_DUNGEON_RAIDS,
                           struct.pack(">H", DUNGEON_1)).payload)
    raid_status, raid_attempts, raid_blocks = r.u8(), r.u8(), r.u16()
    raid_exp, raid_coin = r.u32(), r.u32()
    raid_spirits = r.u16()
    r.u32()
    raid_items = r.u16()
    raid_gers = r.u16()
    r.u32()  # p_reward trailer
    failures += not step(
        "cs_battle_dungeon_raids sweeps a three-star dungeon",
        raid_status == 1 and raid_attempts == 1 and raid_blocks == 1
        and raid_spirits == 0 and raid_items == 0 and raid_coin > 0,
        f"status={raid_status} attempts={raid_attempts} blocks={raid_blocks} "
        f"exp={raid_exp} coin={raid_coin}")
    failures += not step(
        "the sweep p_reward carries three lists and consumes the whole frame",
        raid_gers == 0 and r.pos == len(r.data),
        f"spirits={raid_spirits} items={raid_items} gers={raid_gers} "
        f"consumed={r.pos}/{len(r.data)}")
    failures += not step(
        "the sweep paid its coin and energy",
        role_snapshot(client)["coin"] == coin_before_raid + raid_coin
        and role_snapshot(client)["energy"] == energy_before_raid - DUNGEON_COST,
        f"coin {coin_before_raid} -> {role_snapshot(client)['coin']} (want +{raid_coin}) "
        f"energy {energy_before_raid} -> {role_snapshot(client)['energy']}")
    r = Reader(client.call(CMD_BATTLE_INFO, struct.pack(">BH", 1, CHAPTER_ID)).payload)
    r.u8(); r.u16(); r.u8()
    rest_after_raid = [(r.u16(), r.u16(), r.u8(), r.u16()) for _ in range(r.u16())]
    failures += not step(
        "the sweep spent one daily attempt",
        rest_after_raid[0] == (DUNGEON_1, 29, 3, 1),
        f"dungeons={rest_after_raid}")
    code = Reader(client.call(CMD_BATTLE_DUNGEON_RAIDS,
                              struct.pack(">H", DUNGEON_3)).payload).u8()
    failures += not step("a dungeon that is not three-star cannot be swept",
                         code == 4, f"status={code}")
    code = Reader(client.call(CMD_BATTLE_DUNGEON_RAIDS,
                              struct.pack(">H", 65535)).payload).u8()
    failures += not step("an unknown dungeon cannot be swept", code == 5, f"status={code}")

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
        skip_item_tail(r)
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
    # sc_ger_detail no longer carries the full record: read the updated level/exp
    # back from sc_ger_info, which is the client's own source for GerData.copyData.
    r = Reader(client.call(CMD_GER_INFO).payload)
    r.u16(); r.u16()
    rec2 = None
    for _ in range(r.u16()):
        candidate = read_ger_record(r)
        if candidate["ger_id"] == first["ger_id"]:
            rec2 = candidate
    new_level = rec2["level"] if rec2 else 0
    new_exp = rec2["exp"] if rec2 else 0
    failures += not step("cs_item_use", code == 0 and gained > 0 and rec2 is not None
                         and (new_level > first["level"] or new_exp > first["exp"]),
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

    # 13b. Buying energy: cs_role_buy_energy (0x2779) is {u8 count}; the reply
    # 0x277A (TK_RoleData::sc_role_buy_energy @0x1e2fefc) is u8 status, then on
    # non-zero a u8 flag, and when both are 1 a u16 energy and a u16 buyTimes.
    # Prices come from role_buyenergy's times column (0..2 = 50 diamonds,
    # 3..4 = 100), so the first two refills cost 50 each. The star box in step 10
    # left 100 diamonds, which pays for exactly two.
    diamond_before_buy = role_snapshot(client)["gold"]
    energy_before_buy = role_snapshot(client)["energy"]
    r = Reader(client.call(CMD_ROLE_BUY_ENERGY, struct.pack(">B", 1)).payload)
    buy_status, buy_flag, buy_energy, buy_times = r.u8(), r.u8(), r.u16(), r.u16()
    failures += not step(
        "cs_role_buy_energy refills the bar for 50 diamonds",
        (buy_status, buy_flag, buy_times) == (1, 1, 1)
        and buy_energy == energy_before_buy + 120
        and role_snapshot(client)["gold"] == diamond_before_buy - 50,
        f"status={buy_status} flag={buy_flag} energy={buy_energy} times={buy_times} "
        f"diamond {diamond_before_buy} -> {role_snapshot(client)['gold']}")
    r = Reader(client.call(CMD_ROLE_BUY_ENERGY, struct.pack(">B", 1)).payload)
    buy_status2, buy_flag2, buy_energy2, buy_times2 = r.u8(), r.u8(), r.u16(), r.u16()
    failures += not step(
        "the second refill still costs 50",
        (buy_status2, buy_flag2, buy_times2) == (1, 1, 2)
        and buy_energy2 == buy_energy + 120
        and role_snapshot(client)["gold"] == diamond_before_buy - 100,
        f"status={buy_status2} times={buy_times2} energy={buy_energy2} "
        f"diamond -> {role_snapshot(client)['gold']}")
    diamond_before_refuse = role_snapshot(client)["gold"]
    energy_before_refuse = role_snapshot(client)["energy"]
    code = Reader(client.call(CMD_ROLE_BUY_ENERGY, struct.pack(">B", 1)).payload).u8()
    failures += not step(
        "the third refill needs 100 diamonds and is refused",
        code == 2 and role_snapshot(client)["gold"] == diamond_before_refuse
        and role_snapshot(client)["energy"] == energy_before_refuse,
        f"status={code} diamond={role_snapshot(client)['gold']}")
    code = Reader(client.call(CMD_ROLE_BUY_ENERGY, struct.pack(">B", 0)).payload).u8()
    failures += not step("a zero refill is refused", code == 0, f"status={code}")

    # 13c. Shop purchase: cs_shop_buy_num (0x29CD) and cs_shop_buy (0x29D0).
    # MoneyType is xml/description/currency's `Type` (== kmCurrency_Type of
    # TK_RoleData::getCurrency @0x1e2f7c8): 1 = 钻石 (role.diamond), 2 = 金币
    # (role.gold). The role only models those two, so every other currency has to
    # be refused instead of being charged against the wrong field.
    coin_before_shop = role_snapshot(client)["coin"]
    diamond_before_shop = role_snapshot(client)["gold"]
    bag_before_shop = dict(bag_items(client))
    rows_before = shop_buy_num(client)
    failures += not step("cs_shop_buy_num starts empty for a fresh role",
                         rows_before == [], f"rows={rows_before}")
    buy_weapon = shop_buy(client, SHOP_WEAPON_ID, SHOP_GOODS_WEAPON)
    after_shop = role_snapshot(client)
    bag_after_shop = dict(bag_items(client))
    failures += not step(
        "cs_shop_buy charges 金币 and pays the goods' item",
        buy_weapon == 1
        and after_shop["coin"] == coin_before_shop - SHOP_GOODS_WEAPON_PRICE
        and after_shop["gold"] == diamond_before_shop
        and bag_after_shop.get(SHOP_GOODS_WEAPON_REWARD, 0)
        == bag_before_shop.get(SHOP_GOODS_WEAPON_REWARD, 0) + 1,
        f"status={buy_weapon} coin {coin_before_shop} -> {after_shop['coin']} "
        f"diamond {diamond_before_shop} -> {after_shop['gold']} "
        f"bag={sorted(bag_after_shop.items())}")
    rows_after = shop_buy_num(client)
    failures += not step(
        "cs_shop_buy_num reports the counter and the BuyNum cap",
        rows_after == [(SHOP_WEAPON_ID, SHOP_GOODS_WEAPON, 1, 1, 0)], f"rows={rows_after}")
    coin_before_refuse = role_snapshot(client)["coin"]
    refused_one = shop_buy(client, SHOP_WEAPON_ID, SHOP_GOODS_WEAPON)
    refused_two = shop_buy(client, SHOP_WEAPON_ID, SHOP_GOODS_WEAPON, 2)
    failures += not step(
        "BuyNum 1 refuses more units and leaves the coins alone",
        refused_one == 8 and refused_two == 8
        and role_snapshot(client)["coin"] == coin_before_refuse,
        f"status={refused_one}/{refused_two} coin={role_snapshot(client)['coin']}")
    union_status = shop_buy(client, SHOP_UNION_ID, SHOP_GOODS_UNION)
    failures += not step("an unmodelled currency is refused instead of charging 金币",
                         union_status == 6, f"status={union_status}")
    diamonds = role_snapshot(client)["gold"]
    egg_status = shop_buy(client, SHOP_EGG_ID, SHOP_GOODS_EGG_DIAMOND)
    failures += not step(
        "a diamond-priced goods is refused once the diamonds ran out",
        diamonds < SHOP_GOODS_EGG_DIAMOND_PRICE and egg_status == 2,
        f"diamond={diamonds} status={egg_status}")
    vip_status = shop_buy(client, SHOP_VIP_ID, SHOP_GOODS_VIP)
    failures += not step("a VIP-gated goods is refused while the role is vip 0",
                         vip_status == 7, f"status={vip_status}")
    unknown_status = shop_buy(client, SHOP_WEAPON_ID, 9999)
    failures += not step("an unknown goods answers the generic status 0",
                         unknown_status == 0, f"status={unknown_status}")

    # 13d. Mail: cs_mail_unread_num (0x2C9C), cs_mail_info (0x2C89) and
    # cs_mail_draw_reward (0x2C8E). The record layout is the one
    # TK_MailsOperator::insert @0x1d8b48c parses (see world.hpp), so a wrong
    # field width would desync every following mail in the same frame.
    failures += not step("cs_mail_unread_num starts with five empty boxes",
                         mail_unread(client) == [0] * 5, f"unread={mail_unread(client)}")
    bag_before_mail = dict(bag_items(client))
    mail_id = mail_grant(client, MAIL_BOX, MAIL_TID, MAIL_TEXT, MAIL_ITEM, MAIL_ITEM_COUNT)
    failures += not step("the mailbox counter follows a granted mail",
                         mail_id > 0 and mail_unread(client) == [1, 0, 0, 0, 0],
                         f"id={mail_id} unread={mail_unread(client)}")
    inbox = mail_info(client, MAIL_BOX)
    mail = inbox["mails"][0] if inbox["mails"] else {}
    failures += not step(
        "cs_mail_info returns the mail as an sMailCell record",
        inbox["status"] == 1 and inbox["mailbox"] == MAIL_BOX and inbox["flag"] == 1
        and len(inbox["mails"]) == 1 and mail.get("id") == mail_id
        and mail.get("tid") == MAIL_TID and mail.get("content") == MAIL_TEXT
        and mail.get("items") == [(MAIL_ITEM, MAIL_ITEM_COUNT)] and mail.get("gers") == []
        and mail.get("time", 0) > 0 and inbox["unread"] == [1, 0, 0, 0, 0],
        f"status={inbox['status']} mail={mail} unread={inbox['unread']}")
    failures += not step("an empty mailbox answers an empty list, not an error",
                         mail_info(client, MAIL_BOX + 1)["mails"] == [],
                         f"box2={mail_info(client, MAIL_BOX + 1)}")
    client.pushes.clear()   # the item-frame assertion below only trusts this claim
    claim = mail_draw(client, mail_id)
    bag_after_mail = dict(bag_items(client))
    mail_items = item_counts(client)
    failures += not step(
        "cs_mail_draw_reward pays the reward map into the bag",
        claim == 1 and bag_after_mail.get(MAIL_ITEM, 0)
        == bag_before_mail.get(MAIL_ITEM, 0) + MAIL_ITEM_COUNT,
        f"status={claim} item {bag_before_mail.get(MAIL_ITEM, 0)} -> "
        f"{bag_after_mail.get(MAIL_ITEM, 0)}")
    # The bag only refreshes on cs_item_bag and the client never resends that
    # while a panel is open, so the claim has to push the stack's new count --
    # 0x2976 when the client already has the item (经验果 is in the starter bag),
    # 0x2975 only for a stack it has never seen.
    want_mail_cmd = 0x2975 if bag_before_mail.get(MAIL_ITEM, 0) == 0 else 0x2976
    failures += not step(
        "the claim announces the stack count (0x2976 sc_item_update)",
        mail_items.get(MAIL_ITEM) == (want_mail_cmd, bag_after_mail.get(MAIL_ITEM)),
        f"push={mail_items} want_cmd={hex(want_mail_cmd)} "
        f"bag={bag_after_mail.get(MAIL_ITEM)}")
    failures += not step("a claimed mail leaves the box and the counter",
                         mail_unread(client) == [0] * 5
                         and mail_info(client, MAIL_BOX)["mails"] == [],
                         f"unread={mail_unread(client)}")
    again = mail_draw(client, mail_id)
    failures += not step("claiming twice answers the client's 领取失败 text",
                         again == 2, f"status={again}")

    # 13e. cs_mail_delete (0x2C90) and cs_mail_draw_all (0x2CB6). The delete
    # byte the detail view sends is {u64 mailId, u8 table}; the batch claim has
    # no body and answers with p_reward blocks, one for the whole batch.
    doomed = mail_grant(client, MAIL_BOX, MAIL_TID, "delete me", 0, 0)
    delete_status = mail_delete(client, doomed)
    failures += not step(
        "cs_mail_delete drops the mail",
        delete_status == 1 and mail_info(client, MAIL_BOX)["mails"] == []
        and mail_unread(client) == [0] * 5,
        f"status={delete_status} unread={mail_unread(client)}")
    second_delete = mail_delete(client, doomed)
    failures += not step("deleting it again answers 2 (不存在)",
                         second_delete == 2, f"status={second_delete}")
    mail_grant(client, MAIL_BOX, MAIL_TID, "batch a", MAIL_ITEM, 2)
    mail_grant(client, MAIL_BOX, MAIL_TID, "batch b", MAIL_ITEM_2, 1)
    failures += not step("two mails are queued for the batch claim",
                         len(mail_info(client, MAIL_BOX)["mails"]) == 2
                         and mail_unread(client) == [2, 0, 0, 0, 0],
                         f"unread={mail_unread(client)}")
    bag_before_batch = dict(bag_items(client))
    blocks, batch_status = mail_draw_all(client)
    bag_after_batch = dict(bag_items(client))
    block = blocks[0] if blocks else {}
    failures += not step(
        "cs_mail_draw_all merges both mails into one p_reward block",
        len(blocks) == 1 and batch_status == 1
        and block.get("items") == [(MAIL_ITEM, 2), (MAIL_ITEM_2, 1)]
        and bag_after_batch.get(MAIL_ITEM, 0) == bag_before_batch.get(MAIL_ITEM, 0) + 2
        and bag_after_batch.get(MAIL_ITEM_2, 0) == bag_before_batch.get(MAIL_ITEM_2, 0) + 1,
        f"blocks={blocks} status={batch_status} bag {bag_before_batch} -> {bag_after_batch}")
    failures += not step("the batch claim emptied the box",
                         mail_info(client, MAIL_BOX)["mails"] == []
                         and mail_unread(client) == [0] * 5,
                         f"unread={mail_unread(client)}")
    empty_blocks, empty_status = mail_draw_all(client)
    failures += not step("a second batch claim answers the nothing tip",
                         empty_blocks == [] and empty_status == 2,
                         f"blocks={empty_blocks} status={empty_status}")

    # 13f. Top-bar currency pushes. 0x277D (金币 + 徽章, two u64) and 0x277F
    # (钻石, one u32) have no request of their own; the client's handler names
    # mirror ours (its "gold" is 钻石, its "coin" is 金币). A mail carrying the
    # two currency item ids moves both counters at once, which is the cheapest way
    # to check that each frame carries the right number.
    snapshot_before_push = role_snapshot(client)
    client.pushes.clear()
    mail_grant(client, MAIL_BOX, MAIL_TID, "gold mail", 20007, 1000)
    mail_grant(client, MAIL_BOX, MAIL_TID, "diamond mail", 20008, 500)
    blocks_currency, status_currency = mail_draw_all(client)
    coin, badge, diamond = currency_pushes(client)
    snapshot_after_push = role_snapshot(client)
    failures += not step(
        "0x277D carries the 金币 the claim just paid (徽章 unchanged)",
        status_currency == 1 and len(blocks_currency) == 1
        and coin == snapshot_before_push["coin"] + 1000
        and badge == snapshot_before_push["badge"]
        and snapshot_after_push["coin"] == coin,
        f"status={status_currency} push={coin}/{badge} "
        f"snapshot {snapshot_before_push['coin']} -> {snapshot_after_push['coin']}")
    failures += not step(
        "0x277F carries the 钻石 the claim just paid",
        diamond == snapshot_before_push["gold"] + 500
        and snapshot_after_push["gold"] == diamond,
        f"push={diamond} snapshot {snapshot_before_push['gold']} -> "
        f"{snapshot_after_push['gold']}")
    # A spend has to refresh the bar as well, not just a payout: the egg costs
    # diamonds, so the same frame must report the reduced number.
    snapshot_before_egg = role_snapshot(client)
    client.pushes.clear()
    egg_bought = shop_buy(client, SHOP_EGG_ID, SHOP_GOODS_EGG_DIAMOND)
    egg_coin, egg_badge, egg_diamond = currency_pushes(client)
    snapshot_after_egg = role_snapshot(client)
    failures += not step(
        "0x277D/0x277F follow a spend too (cs_shop_buy with diamonds)",
        egg_bought == 1 and egg_diamond == snapshot_after_egg["gold"]
        == snapshot_before_egg["gold"] - SHOP_GOODS_EGG_DIAMOND_PRICE
        and egg_coin == snapshot_before_egg["coin"]
        and egg_badge == snapshot_before_egg["badge"],
        f"status={egg_bought} push coin/badge/diamond={egg_coin}/{egg_badge}/"
        f"{egg_diamond} snapshot {snapshot_before_egg['gold']} -> "
        f"{snapshot_after_egg['gold']}")

    # 13h. The mailbox as a reward channel for the two currencies that are item
    # rows in xml/item but role fields on the client: 20006 徽章 (currency 3,
    # TK_RoleData+0x80) and 20041 竞技场奖章 (currency 11, +0xa0). GrantRewards
    # credits them to the role, so a claim moves the top bar / the arena shop's
    # 拥有 instead of stacking an item nothing spends. This is what lets the
    # 竞技场每日结算 and 赛季结算 mails pay those two currencies at all.
    badge_before_mail = role_snapshot(client)
    bag_before_badge = dict(bag_items(client))
    client.pushes.clear()
    badge_mail = mail_grant(client, MAIL_BOX, MAIL_TID, "badge mail", 20006, 25)
    badge_claim = mail_draw(client, badge_mail)
    _, badge_push, _ = currency_pushes(client)
    badge_after_mail = role_snapshot(client)
    failures += not step(
        "a mail of 20006 pays the 徽章 currency, not a bag stack",
        badge_claim == 1
        and badge_after_mail["badge"] == badge_before_mail["badge"] + 25
        and badge_push == badge_after_mail["badge"]
        and bag_items(client) == list(bag_before_badge.items()),
        f"status={badge_claim} badge {badge_before_mail['badge']} -> "
        f"{badge_after_mail['badge']} (push={badge_push}) bag={bag_items(client)}")
    medal_before_mail = role_snapshot(client)
    bag_before_medal = dict(bag_items(client))
    client.pushes.clear()
    medal_mail = mail_grant(client, MAIL_BOX, MAIL_TID, "medal mail", 20041, 7)
    medal_claim = mail_draw(client, medal_mail)
    medal_push = pvppoint_push(client)
    medal_after_mail = role_snapshot(client)
    failures += not step(
        "a mail of 20041 pays the 竞技场奖章 currency and pushes 0x27C3",
        medal_claim == 1
        and medal_after_mail["pvp_point"] == medal_before_mail["pvp_point"] + 7
        and medal_push == medal_after_mail["pvp_point"]
        and bag_items(client) == list(bag_before_medal.items()),
        f"status={medal_claim} pvp_point {medal_before_mail['pvp_point']} -> "
        f"{medal_after_mail['pvp_point']} (push={medal_push}) bag={bag_items(client)}")
    # 批量领取 has to report the same two currencies: 徽章 rides in the block's
    # reputation counter and 竞技场奖章 as an item row (p_reward has no field for it).
    batch_before = role_snapshot(client)
    mail_grant(client, MAIL_BOX, MAIL_TID, "batch badge", 20006, 4)
    mail_grant(client, MAIL_BOX, MAIL_TID, "batch medal", 20041, 6)
    batch_blocks, batch_claim = mail_draw_all(client)
    batch_after = role_snapshot(client)
    batch_block = batch_blocks[0] if batch_blocks else {}
    failures += not step(
        "cs_mail_draw_all reports 徽章 and 竞技场奖章 in one p_reward block",
        batch_claim == 1 and len(batch_blocks) == 1
        and batch_block.get("reputation") == 4
        and (20041, 6) in batch_block.get("items", [])
        and batch_after["badge"] == batch_before["badge"] + 4
        and batch_after["pvp_point"] == batch_before["pvp_point"] + 6,
        f"status={batch_claim} block={batch_block} badge "
        f"{batch_before['badge']} -> {batch_after['badge']} pvp_point "
        f"{batch_before['pvp_point']} -> {batch_after['pvp_point']}")

    # 13g. 0x2782 is the energy push: TK_RoleData::onServerMsgRecv @0x1e3bbd8
    # routes it to sc_role_update_energy @0x1e32140, which reads {u16 体力 -> +0xc4,
    # u32 下一点体力到达的时间 -> +0xdc}. The top bar renders
    # max(0, nextEnergyTime - serverTime) as mm:ss, so the value has to be an
    # absolute timestamp and it has to move when a fight spends the bar.
    energy_before_push = role_snapshot(client)["energy"]
    # cs_role_info itself pushes 0x27CB + 0x2782, so drain those first: the frame
    # this step is after is the one the settlement queues.
    client.call(CMD_VERSION)
    client.pushes.clear()
    energy_fight = challenge(client, 1, DUNGEON_1)
    # The push rides behind the settlement reply, so it is only read while waiting
    # for the *next* reply; CMD_VERSION is that reply and queues nothing itself.
    client.call(CMD_VERSION)
    energy_frame = next((p for p in client.pushes if p.cmd == 0x2782), None)
    snapshot_after_energy = role_snapshot(client)
    pushed_energy = pushed_next = None
    if energy_frame is not None:
        r = Reader(energy_frame.payload)
        pushed_energy, pushed_next = r.u16(), r.u32()
    now = int(time.time())
    # The countdown only exists while the bar is below the cap; a role that
    # bought refills above kEnergyCap keeps nextEnergyTime at 0.
    countdown_ok = (pushed_next == 0 if pushed_energy >= 120
                    else now < pushed_next <= now + 360)
    failures += not step(
        "0x2782 carries the 体力 the fight just spent and the next-point time",
        energy_fight["status"] == 1
        and pushed_energy >= 0
        and pushed_energy <= energy_before_push - DUNGEON_COST
        and snapshot_after_energy["energy"] == pushed_energy
        and pushed_next == snapshot_after_energy["next_energy_time"]
        and countdown_ok,
        f"status={energy_fight['status']} push={pushed_energy}/{pushed_next} "
        f"snapshot {energy_before_push} -> {snapshot_after_energy['energy']} "
        f"next={snapshot_after_energy['next_energy_time']} now={now}")

    # 14. world boss: a fight adds damage and the next panel open reports it.
    # cs_nanm_fight -> 0x3090 reads u8 result, u16 prefix, u16 fighter count.
    coin_before_fight = role_snapshot(client)["coin"]
    fight = client.call(CMD_NANM_FIGHT)
    r = Reader(fight.payload)
    fight_result = r.u8()
    r.u16()
    fighters = r.u16()
    nanm_units = []
    for _ in range(fighters):
        unit = {"uid": r.u64(), "type": r.u16(), "slot": r.u8(),
                "hp": r.u64(), "max_hp": r.u64(), "attack": r.u64(),
                "speed": r.u64(), "pos": r.u16(), "pos2": r.u16(),
                "camp": r.u8()}
        r.u8(); r.u8()
        unit["harm"] = r.u32()
        unit["extra"] = r.u64()
        nanm_units.append(unit)
    nanm_actions = read_fight_actions(r)
    nanm_win = r.u8()
    reward = r
    boss_killed_flag, shown_gold, shown_badge = reward.u32(), reward.u32(), reward.u32()
    failures += not step(
        "cs_nanm_fight (win packet, real actions, damage columns)",
        fight_result == 1 and fighters == 2 and nanm_win == 1
        and [u["slot"] for u in nanm_units] == [1, 0xFF]
        and len(nanm_actions) >= 4
        and nanm_units[0]["extra"] > 0,
        f"result={fight_result} fighters={fighters} win={nanm_win} "
        f"units={[(u['slot'], u['hp'], u['max_hp'], u['extra']) for u in nanm_units]} "
        f"actions={len(nanm_actions)}")
    coin_after_fight = role_snapshot(client)["coin"]
    paid_gold = coin_after_fight - coin_before_fight
    failures += not step(
        "cs_nanm_fight pays exactly what the result screen shows",
        boss_killed_flag == 0 and shown_gold == paid_gold and shown_badge == 0
        and shown_gold > 0,
        f"flag={boss_killed_flag} shown={shown_gold}/{shown_badge} "
        f"paid={paid_gold} (coin {coin_before_fight} -> {coin_after_fight})")

    # cs_nanm_open -> 0x3072; the panel's HP bar and 累计伤害 line arrive as two
    # extra pushes. TK_EventManager::sc_nanm_init_state (0x3073) carries
    # u64 taken / u64 own / u32 0 / u32 0 and lands in state+0x50 and state+0x58,
    # sc_nanm_hp_sync (0x3084) carries the u64 taken again. onResetWnd renders
    # 累计伤害 from +0x58 once, so the frame has to be pushed with the reply -
    # measured on the device, the node is built ~40ms later.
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
    init_push = next((p for p in client.pushes if p.cmd == 0x3073), None)
    total = own_damage(init_push)
    sync = next((p for p in client.pushes if p.cmd == 0x3084), None)
    taken = Reader(sync.payload).u64() if sync is not None else 0
    # The fight damage now comes from the battle engine (player team vs the boss
    # at kNanmBossLevel), so the check pins the value instead of the old magic
    # 123456: the panel, the report and the rank row all carry this same number.
    # 累计伤害 is per role (+0x58), the HP bar is per season (+0x50): the bar
    # sums every role on the board, so it can only be at least the caller's own
    # damage (equal on a board this run owns alone).
    failures += not step("sc_nanm_init_state push (累计伤害 + hp bar)",
                         init_push is not None and total > 0 and taken >= total,
                         f"0x3073={'yes' if init_push else 'no'} own={total} "
                         f"0x3084={'yes' if sync else 'no'} taken={taken}")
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
        # The pool is table derived since schema v12: 妙蛙种子 gerHpMax 986 scales
        # to 1,695 at level 10 (8% per level) and kNanmBossHpScale is 12, so the
        # panel must report 12 * 1,695 = 20,340 - the same number the fight frame
        # and the accumulated-damage cap use.
        failures += not step(
            "sc_nanm_last_info_win (boss card + ranking row)",
            boss_lv == 10 and boss_id == 5020 and boss_hp == 20340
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
        head.u16(); head.u8(); head.u8(); head.u8(); head.string()
        extra.role_uid = head.u64()     # the arena row a real rival shows up as
        extra.role_name = head.string()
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
        f"rows={rows} lucky={lucky} self=({name_real},{total}) "
        f"b=({account}_b,{damage_b}) c=({account}_c,{damage_c})")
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

    # 19b. 勇气鼓舞 (cs_nanm_buff 0x3075). The world-boss panel's 鼓舞 dialog has
    # three cards (read off the device with tools/frida_ui_text.py):
    #   全体攻击+1%  消耗金币 3000  奖励徽章:100
    #   全体攻击+5%  消耗钻石 98    奖励徽章:1000
    #   全体攻击+30% 消耗钻石 980   奖励徽章:10000
    # The server charges exactly that, pays the 徽章 (currency 3) and pushes
    # 0x3088 so 全体加攻+X% moves without a reopen. sc_nanm_open's +0x4c is the
    # same number, which is what a reopen reads. The damage side is asserted in
    # persistence_check phase 20, where a restart resets the fight seed and makes
    # the multiplier exactly comparable.
    buff_open_before = nanm_buff_percent(client)
    buff_flag_before = nanm_buff_flag(client)
    snap_before_buff = role_snapshot(client)
    client.pushes.clear()
    buff_status = nanm_buff(client, 1)
    buff_push = nanm_buff_sync(client)
    snap_after_buff = role_snapshot(client)
    buff_open_after = nanm_buff_percent(client)
    buff_flag_after = nanm_buff_flag(client)
    failures += not step(
        "cs_nanm_buff tier 1 charges 3000 金币, pays 100 徽章 and pushes 0x3088",
        buff_open_before == 0 and buff_status == 1 and buff_push == 1
        and snap_after_buff["coin"] == snap_before_buff["coin"] - 3000
        and snap_after_buff["gold"] == snap_before_buff["gold"]
        and snap_after_buff["badge"] == snap_before_buff["badge"] + 100
        and buff_open_after == 1 and buff_flag_before == 0 and buff_flag_after == 1,
        f"status={buff_status} push={buff_push} open {buff_open_before} -> "
        f"{buff_open_after} flag {buff_flag_before} -> {buff_flag_after} coin "
        f"{snap_before_buff['coin']} -> {snap_after_buff['coin']} badge "
        f"{snap_before_buff['badge']} -> {snap_after_buff['badge']}")
    # Buying the same (or a weaker) tier again must not charge anything: the
    # panel shows one number, so a purchase only ever raises it.
    snap_before_repeat = role_snapshot(client)
    repeat_status = nanm_buff(client, 1)
    snap_after_repeat = role_snapshot(client)
    failures += not step(
        "a tier that is not better than the active buff is refused for free",
        repeat_status == 2 and snap_after_repeat["coin"] == snap_before_repeat["coin"]
        and snap_after_repeat["gold"] == snap_before_repeat["gold"]
        and snap_after_repeat["badge"] == snap_before_repeat["badge"],
        f"status={repeat_status} coin {snap_before_repeat['coin']} -> "
        f"{snap_after_repeat['coin']}")
    # The 5% card costs 98 钻石 and pays 1000 徽章.
    client.pushes.clear()
    buff_mid_status = nanm_buff(client, 2)
    buff_mid_push = nanm_buff_sync(client)
    snap_after_mid = role_snapshot(client)
    failures += not step(
        "cs_nanm_buff tier 2 charges 98 钻石, pays 1000 徽章 and sets 5%",
        buff_mid_status == 1 and buff_mid_push == 5
        and snap_after_mid["gold"] == snap_after_repeat["gold"] - 98
        and snap_after_mid["badge"] == snap_after_repeat["badge"] + 1000
        and nanm_buff_percent(client) == 5,
        f"status={buff_mid_status} push={buff_mid_push} diamond "
        f"{snap_after_repeat['gold']} -> {snap_after_mid['gold']} badge "
        f"{snap_after_repeat['badge']} -> {snap_after_mid['badge']}")
    # The 30% card costs 980 钻石, which a role that just paid 98 does not have:
    # status 3 and nothing is charged.
    snap_before_broke = role_snapshot(client)
    broke_status = nanm_buff(client, 3)
    snap_after_broke = role_snapshot(client)
    failures += not step(
        "a card the role cannot afford answers status 3 and charges nothing",
        broke_status == 3
        and snap_after_broke["gold"] == snap_before_broke["gold"]
        and snap_after_broke["badge"] == snap_before_broke["badge"]
        and nanm_buff_percent(client) == 5,
        f"status={broke_status} diamond {snap_before_broke['gold']} -> "
        f"{snap_after_broke['gold']}")

    # 20. Arena fight (M13 13.2). The reply has to start a fight scene, so it
    # carries a non-empty fighter list (TK_SceneGame::loadArmy SIGSEGVs on an
    # empty one), the new rank and the two reward numbers. It runs last because
    # it pays exp and can level the role up.
    arena_rank_before, arena_rows, arena_best, _ = pvp_get_list(client)
    snap_before_arena = role_snapshot(client)
    # Real roles take rows from the top of the list now (step 20z), so this step
    # picks a fabricated ladder row on purpose: it is the one that tests the mirror
    # duel and the relative rank. The rank-2 row (小遥) is the same-level mirror, so
    # the duel stays the coin flip it always was.
    synthetic = [row for row in arena_rows if row["role_id"] >= 900001]
    target = next((row for row in synthetic
                   if row["rank"] == arena_rank_before - 2),
                  synthetic[0] if synthetic else arena_rows[-1])
    reports_before, reports_before_done = pvp_replays(client)
    arena = pvp_fight(client, target["role_id"], target["rank"])
    snap_after_arena = role_snapshot(client)
    want_rank = target["rank"] if arena.get("win") == 1 else arena_rank_before
    failures += not step(
        "cs_pvp_fight (settlement with a fighter list, new rank, rewards)",
        arena["status"] == 1 and arena["has_fight"] == 1
        and len(arena["fighters"]) == 2 and len(arena["actions"]) >= 4
        and all(u["harm"] == 0 for u in arena["fighters"])
        and arena["fighters"][0]["extra"]
        == -sum(a["hp_delta"] for a in arena["actions"] if a["target"] < 0)
        and arena["fighters"][1]["extra"]
        == -sum(a["hp_delta"] for a in arena["actions"] if a["target"] > 0)
        and arena["win"] in (0, 1) and arena["new_rank"] == want_rank
        and arena["trailing"] == 0
        and (arena["win"] == 0 or (arena["medal"] > 0 and arena["badge"] > 0)),
        f"status={arena['status']} flag={arena.get('has_fight')} "
        f"fighters={len(arena['fighters'])} win={arena.get('win')} "
        f"rank={arena_rank_before}->{arena['new_rank']} want={want_rank} "
        f"medal={arena['medal']} badge={arena['badge']} trailing={arena['trailing']}")
    failures += not step(
        "the fight spends one arena attempt (role_info 15 -> 14)",
        snap_after_arena["pvp_times"] == 14,
        f"times={snap_after_arena['pvp_times']}")
    # 20r. PVP 前八战报 (M13 13.7). Every arena fight appends its structDatas
    # replay to arena_replay; 0x2A37 lists the newest rows and 0x2A39 serves the
    # exact same fight body. The first fight on a fresh DB must produce one row.
    reports_after, reports_after_done = pvp_replays(client)
    report = reports_after[0] if reports_after else None
    replayed = pvp_eight_replay(client, report["uid"]) if report else {
        "status": 0, "fighters": [], "actions": None, "win": -1, "trailing": -1}
    want_winner = role_name if arena.get("win") == 1 else target["name"]
    want_loser = target["name"] if arena.get("win") == 1 else role_name
    want_winner_rank = (arena["new_rank"] if arena.get("win") == 1
                        else target["rank"])
    failures += not step(
        "0x2A36 lists the arena report and 0x2A39 replays the same fight",
        reports_before == [] and reports_before_done
        and reports_after_done and len(reports_after) == 1
        and report["winner"] == want_winner
        and report["loser"] == want_loser
        and report["winner_rank"] == want_winner_rank
        and report["unused"] == 0 and report["uid"] > 0 and report["time"] > 0
        and replayed["status"] == 1 and replayed["trailing"] == 0
        and replayed["fighters"] == arena["fighters"]
        and replayed["actions"] == arena["actions"]
        and replayed["win"] == arena["win"],
        f"before={reports_before}/{reports_before_done} "
        f"after={reports_after}/{reports_after_done} "
        f"want={(want_winner, want_loser, want_winner_rank)} "
        f"replayed=({replayed['status']},{replayed['win']},"
        f"{len(replayed['fighters'])},{len(replayed['actions'] or [])},"
        f"trailing={replayed['trailing']})")
    unknown_replay = pvp_eight_replay(client, 0xFFFFFFFFFFFFFFFF)
    failures += not step(
        "0x2A39 rejects an unknown report uid with status 2",
        unknown_replay["status"] == 2 and unknown_replay["trailing"] == 0
        and unknown_replay["fighters"] == [],
        f"reply={unknown_replay}")
    # The two numbers on the result page are 竞技场奖章 / 徽章, and the server has
    # to pay exactly those two currencies (role_info field 47 / field 9).
    failures += not step(
        "the win pays the 竞技场奖章 and 徽章 the result page shows",
        snap_after_arena["pvp_point"] == snap_before_arena["pvp_point"] + arena["medal"]
        and snap_after_arena["badge"] == snap_before_arena["badge"] + arena["badge"],
        f"medal {snap_before_arena['pvp_point']} -> {snap_after_arena['pvp_point']} "
        f"(+{arena['medal']}) badge {snap_before_arena['badge']} -> "
        f"{snap_after_arena['badge']} (+{arena['badge']})")
    rank_after_arena, rows_after_arena, best_after_arena, _ = pvp_get_list(client)
    failures += not step(
        "0x2A32 reflects the new rank / 历史最高 and the moved ladder",
        rank_after_arena == want_rank
        and best_after_arena == min(arena_best, want_rank),
        f"rank={rank_after_arena} best={best_after_arena} "
        f"before={arena_rank_before}/{arena_best} rows={[r['rank'] for r in rows_after_arena]}")
    # A stale rank (the row the client rendered before the ladder moved) is
    # refused with status 2 and costs nothing.
    stale = pvp_fight(client, target["role_id"], (target["rank"] + 7) & 0xFFFF)
    bogus = pvp_fight(client, 123456, 2000)
    failures += not step(
        "stale rank and unknown target are refused without spending an attempt",
        stale["status"] == 2 and bogus["status"] == 4
        and role_snapshot(client)["pvp_times"] == 14,
        f"stale={stale['status']} bogus={bogus['status']} "
        f"times={role_snapshot(client)['pvp_times']}")

    # 20z. Real arena PvP (PLAN_B batch 5, slice 1). The ladder is not only five
    # fabricated rows any more: every persisted role of this database is a real row,
    # and fighting one fields *its own* front spirit instead of a mirror built from
    # my level. `<account>_b` is the second real account step 19 logged in for the
    # world-boss board, so it is already a role the roster can see.
    # Step 19 closed its two extra sessions, but their roles stay in the database,
    # so the roster still has them; log the same account back in to get a live
    # socket for the other side of the duel.
    rival = login_extra(rank_b.role_name)
    own_rank_real, own_rows_real, _, _ = pvp_get_list(client)
    rival_row = next((row for row in own_rows_real
                      if row["role_id"] == rival.role_uid), None)
    rival_own_rank, rival_rows, _, _ = pvp_get_list(rival)
    main_row = next((row for row in rival_rows if row["role_id"] == role_id), None)
    failures += not step(
        "a second account's role is a real row in the arena list",
        rival_row is not None and main_row is not None
        and rival_row["name"] == rival.role_name and rival_row["rank"] == 2000
        and rival_row["fight_power"] > 0
        and main_row["name"] == role_name and main_row["rank"] == own_rank_real
        # The client refuses a row whose rank is not > 10 once our own is > 15, so a
        # real row has to carry a real ladder place to be clickable at all.
        and rival_row["rank"] > 10 and main_row["rank"] > 10,
        f"own={own_rank_real} rival_row={rival_row} main_row={main_row} "
        f"rows={[(r['role_id'], r['name'], r['rank']) for r in own_rows_real]}")
    # The discriminator against the mirror duel: the enemy must be the defender's
    # own front spirit (type/attack/max_hp), which are exactly the numbers the
    # defender's own fight reported for its player slot. An NPC row would have
    # spawned that spirit at my level plus its offset instead.
    npc_row = next((row for row in rival_rows if row["role_id"] >= 900001), None)
    mirror = pvp_fight(rival, npc_row["role_id"], npc_row["rank"]) if npc_row else None
    real_fight = pvp_fight(rival, role_id, main_row["rank"])
    main_front = arena["fighters"][0]
    enemy_front = real_fight["fighters"][1] if real_fight["fighters"] else None
    swapped = (real_fight["win"] == 1 and main_row["rank"] < rival_own_rank)
    want_rival_rank = main_row["rank"] if swapped else rival_own_rank
    failures += not step(
        "cs_pvp_fight against a real role fields that role's own spirit",
        real_fight["status"] == 1 and len(real_fight["fighters"]) == 2
        and len(real_fight["actions"]) >= 4
        and enemy_front is not None
        and enemy_front["type"] == main_front["type"]
        and enemy_front["attack"] == main_front["attack"]
        and enemy_front["max_hp"] == main_front["max_hp"]
        and real_fight["new_rank"] == want_rival_rank
        and (real_fight["win"] == 0 or real_fight["medal"] > 0),
        f"status={real_fight['status']} enemy={enemy_front} main_front={main_front} "
        f"mirror_enemy={mirror['fighters'][1] if mirror else None} "
        f"rank={rival_own_rank}->{real_fight['new_rank']} want={want_rival_rank} "
        f"win={real_fight['win']} medal={real_fight['medal']}")
    # 20y. Free fight (M13 13.6). 0x2A3D reports the chat PK threshold from
    # xml/functions `<restrict type="503" name="聊天" level="45"/>` and 0x2A3B
    # replays a friendly battle against another role's team without spending
    # attempts, moving rank or paying currencies.
    free_level = Reader(client.call(CMD_PVP_GET_FREE_FIGHT_LEVEL).payload)
    free_level_value = free_level.u32()
    free_level_trailing = len(free_level.data) - free_level.pos
    snap_before_free = role_snapshot(client)
    free_fight = pvp_free_fight(client, rival.role_uid, 0)
    snap_after_free = role_snapshot(client)
    self_free = pvp_free_fight(client, role_id, 0)
    unknown_free = pvp_free_fight(client, 123456, 0)
    rival_front = (mirror["fighters"][0]
                   if mirror and mirror.get("fighters") else None)
    failures += not step(
        "cs_pvp_get_free_fight_level returns the chat PK threshold 45",
        free_level_value == 45 and free_level_trailing == 0,
        f"needLv={free_level_value} trailing={free_level_trailing}")
    failures += not step(
        "cs_pvp_free_fight replays a friendly battle with no arena side effects",
        free_fight["status"] == 1 and free_fight["trailing"] == 0
        and len(free_fight["fighters"]) >= 2
        and len(free_fight["actions"]) >= 4
        and free_fight["win"] in (0, 1)
        and rival_front is not None
        and any(f["camp"] == 1 and f["type"] == rival_front["type"]
                for f in free_fight["fighters"])
        and snap_after_free["pvp_times"] == snap_before_free["pvp_times"]
        and snap_after_free["pvp_point"] == snap_before_free["pvp_point"]
        and snap_after_free["badge"] == snap_before_free["badge"]
        and snap_after_free["coin"] == snap_before_free["coin"]
        and snap_after_free["gold"] == snap_before_free["gold"],
        f"status={free_fight['status']} fighters={len(free_fight['fighters'])} "
        f"actions={len(free_fight['actions'] or [])} win={free_fight['win']} "
        f"rival_front={rival_front} trailing={free_fight['trailing']} "
        f"times {snap_before_free['pvp_times']}->{snap_after_free['pvp_times']} "
        f"medal {snap_before_free['pvp_point']}->{snap_after_free['pvp_point']}")
    failures += not step(
        "cs_pvp_free_fight refuses self/unknown targets without a scene",
        self_free["status"] == 0 and self_free["trailing"] == 0
        and unknown_free["status"] == 0 and unknown_free["trailing"] == 0,
        f"self={self_free['status']}/{self_free['trailing']} "
        f"unknown={unknown_free['status']}/{unknown_free['trailing']}")
    # Both sides always agree on the outcome: on an upward win the beaten role drops
    # to the winner's old place and the winner's connection reads its new place out
    # of 0x2A32; two fresh roles tie at 2000, and a tie deliberately moves nobody
    # (a swap needs two different numbers). The certain swap - seeded ranks, a
    # lopsided spirit - is persistence_check's phase 33.
    own_rank_after, _, _, _ = pvp_get_list(client)
    want_main_rank = rival_own_rank if swapped else own_rank_real
    failures += not step(
        "a real PvP result is reported on both rows (a tie moves nobody)",
        own_rank_after == want_main_rank,
        f"swapped={swapped} main {own_rank_real}->{own_rank_after} "
        f"want={want_main_rank} rival {rival_own_rank}->{real_fight['new_rank']}")
    rival.close()

    # 20b. Arena shop (M13 slice 3). xml/shop/shop's ShopId 20000 prices all 30
    # rows in MoneyType 11 (竞技场奖章), the field TK_RoleData::getCurrency maps
    # onto +0xa0, and the panel reaches it through
    # PM_ChampionshipFunctionDialog::OnClickPvpShop -> PM_LayerCommonShop::create(20000)
    # whose 购买 button sends the same cs_shop_buy (0x29D0) the 金币 shops use.
    # The wallet comes from the fights above; if step 20 lost, duel the top row
    # again (a win pays 20 x the opponent's level, a loss pays nothing).
    # The step below buys two of the cheapest goods, so the loop has to reach twice
    # its price, not once. A win pays 20 x the opponent spirit's level, and the
    # deepest fabricated row carries the highest level, so fight that one - a real
    # rival that has just registered fields a level-1 spirit and pays the least.
    cheapest = min(row[1] for row in SHOP_ARENA_GOODS)
    extra_fights = 0
    while role_snapshot(client)["pvp_point"] < cheapest * 2 and extra_fights < 8:
        _, rows_to_fight, _, _ = pvp_get_list(client)
        best = max(rows_to_fight,
                   key=lambda row: (row["role_id"] >= 900001, row["level"]))
        pvp_fight(client, best["role_id"], best["rank"])
        extra_fights += 1
    snap_before_arena_shop = role_snapshot(client)
    affordable = next((row for row in SHOP_ARENA_GOODS
                       if row[1] * 2 <= snap_before_arena_shop["pvp_point"]), None)
    failures += not step(
        "the arena fights leave enough 竞技场奖章 for the cheapest arena goods",
        affordable is not None,
        f"pvp_point={snap_before_arena_shop['pvp_point']} "
        f"extra_fights={extra_fights} prices={[row[1] for row in SHOP_ARENA_GOODS]}")
    goods_id, price, reward_item = affordable if affordable else SHOP_ARENA_GOODS[0]
    bag_before_arena_shop = dict(bag_items(client))
    client.pushes.clear()
    arena_buy = shop_buy(client, SHOP_ARENA_ID, goods_id, 2)
    push_pvp_point = pvppoint_push(client)
    shop_item_pushes = item_counts(client)
    snap_after_arena_shop = role_snapshot(client)
    bag_after_arena_shop = dict(bag_items(client))
    rows_after_arena_shop = shop_buy_num(client)
    failures += not step(
        "cs_shop_buy spends 竞技场奖章 and pays the goods' item",
        arena_buy == 1
        and push_pvp_point == snap_after_arena_shop["pvp_point"]
        == snap_before_arena_shop["pvp_point"] - price * 2
        and bag_after_arena_shop.get(reward_item, 0)
        == bag_before_arena_shop.get(reward_item, 0) + 2
        and snap_after_arena_shop["coin"] == snap_before_arena_shop["coin"]
        and snap_after_arena_shop["gold"] == snap_before_arena_shop["gold"],
        f"status={arena_buy} goods={goods_id} price={price} "
        f"pvp_point {snap_before_arena_shop['pvp_point']} -> "
        f"{snap_after_arena_shop['pvp_point']} push={push_pvp_point} "
        f"bag {bag_before_arena_shop.get(reward_item, 0)} -> "
        f"{bag_after_arena_shop.get(reward_item, 0)} "
        f"coin={snap_after_arena_shop['coin']} gold={snap_after_arena_shop['gold']}")
    failures += not step(
        "cs_shop_buy_num reports the arena purchase under ShopId 20000",
        any(row[0] == SHOP_ARENA_ID and row[1] == goods_id and row[2] == 2
            for row in rows_after_arena_shop),
        f"rows={rows_after_arena_shop}")
    failures += not step(
        "the purchase announces the stack (0x2975 new / 0x2976 grown)",
        shop_item_pushes.get(reward_item)
        == (0x2975 if bag_before_arena_shop.get(reward_item, 0) == 0 else 0x2976,
            bag_after_arena_shop.get(reward_item)),
        f"push={shop_item_pushes} bag={bag_after_arena_shop.get(reward_item)}")
    # A short wallet is refused with the generic 其它货币不足, the only status
    # xml/description/shopresult offers for a currency it does not name, and the
    # refusal must not charge anything.
    wallet_before_refusal = role_snapshot(client)["pvp_point"]
    arena_refused = shop_buy(client, SHOP_ARENA_ID, SHOP_ARENA_UNPAYABLE)
    failures += not step(
        "a goods past the 竞技场奖章 balance is refused with status 6",
        arena_refused == 6
        and role_snapshot(client)["pvp_point"] == wallet_before_refusal,
        f"status={arena_refused} pvp_point={wallet_before_refusal} -> "
        f"{role_snapshot(client)['pvp_point']}")
    # The goods id alone does not buy: the shopId must be the one that lists it
    # (the same guard the 金币 shops already rely on).
    misfiled = shop_buy(client, SHOP_WEAPON_ID, goods_id)
    failures += not step(
        "arena goods cannot be bought through another shop id",
        misfiled == 0,
        f"status={misfiled} shop={SHOP_WEAPON_ID} goods={goods_id}")

    # 21. 新签到 (cs_dSign_info 0x4206 / cs_dSign_sign 0x4208). The panel is
    # PM_NewDailyRewardMainLayer (gui_reward_daily_new.ccbi) and the day cards come
    # from the client's own xml/sign; the server owns the month bitmap and pays
    # today's row once. Run last because the payout moves 金币/钻石/徽章/背包.
    local_now = time.localtime()
    today_mday = local_now.tm_mday
    sign_info_before = dsign_info(client)
    sign_before = role_snapshot(client)
    bag_before_sign = dict(bag_items(client))
    client.pushes.clear()
    sign_result = dsign_sign(client)
    sign_after = role_snapshot(client)
    # role_snapshot's read loop is what drains the frames queued behind 0x4209
    # (0x277D/0x277F/0x27C3/0x2975), so capture them after that call.
    sign_pushes = list(client.pushes)
    bag_after_sign = dict(bag_items(client))
    sign_repeat = dsign_sign(client)
    sign_info_after = dsign_info(client)
    expected_sign = sign_day_rewards(today_mday)
    expected_bitmap = 1 << (today_mday - 1)
    month_before = sign_info_before["months"][0] if sign_info_before["months"] else None
    month_after = sign_info_after["months"][0] if sign_info_after["months"] else None
    want_coin = sum(value for kind, value, _ in sign_result["rewards"] if kind == 1)
    want_diamond = sum(value for kind, value, _ in sign_result["rewards"] if kind == 2)
    want_badge = sum(value for kind, value, _ in sign_result["rewards"] if kind == 3)
    want_month_rows = [(6, item_id) for item_id in sign_month_items(local_now.tm_mon)]
    failures += not step(
        "cs_dSign_info (one current month, empty bitmap)",
        sign_info_before["consumed"] and len(sign_info_before["months"]) == 1
        and sign_info_before["history_total"] == 0
        and sign_info_before["today_signed"] == 0
        and sign_info_before["seven_days"] == 0
        and [(kind, value) for kind, value, _ in sign_info_before["month_rewards"]]
        == want_month_rows
        and sign_info_before["chips"] == 0
        and month_before is not None and month_before["bitmap"] == 0
        and month_before["signed_days"] == 0
        and month_before["claimed"] == 0
        and time.localtime(month_before["start"])[:2] == local_now[:2],
        f"months={sign_info_before['months']} total={sign_info_before['history_total']} "
        f"today={sign_info_before['today_signed']} "
        f"month_rewards={sign_info_before['month_rewards']} want={want_month_rows}")
    failures += not step(
        "cs_dSign_sign pays the xml/sign row of the day",
        sign_result["status"] == 1 and sign_result["trailing"] == 0
        and sign_result["chips"] == 0
        and [(kind, value) for kind, value, _ in sign_result["rewards"]] == expected_sign
        and sign_after["coin"] == sign_before["coin"] + want_coin
        and sign_after["gold"] == sign_before["gold"] + want_diamond
        and sign_after["badge"] == sign_before["badge"] + want_badge,
        f"status={sign_result['status']} rewards={sign_result['rewards']} "
        f"want={expected_sign} coin {sign_before['coin']}->{sign_after['coin']} "
        f"diamond {sign_before['gold']}->{sign_after['gold']} "
        f"badge {sign_before['badge']}->{sign_after['badge']}")
    # The item half of the day reward rides on 0x2975, not on the bag frame.
    # On a day whose only reward is a currency the client gets no item push at
    # all, so the frame is required only when today's row names items.
    want_items = {value: count for kind, value, count in sign_result["rewards"] if kind == 6}
    item_push_ok = any(payload.cmd in (0x2975, 0x2976) for payload in sign_pushes)
    failures += not step(
        "cs_dSign_sign puts its item rewards in the bag (item frame push)",
        all(bag_after_sign.get(item, 0) == bag_before_sign.get(item, 0) + count
            for item, count in want_items.items())
        and (item_push_ok if want_items else not item_push_ok),
        f"items={want_items} bag={bag_before_sign} -> {bag_after_sign} "
        f"pushes={[hex(p.cmd) for p in sign_pushes]}")
    failures += not step(
        "a second cs_dSign_sign the same day answers 2 (已经签到过)",
        sign_repeat["status"] == 2,
        f"status={sign_repeat['status']}")
    failures += not step(
        "cs_dSign_info now carries today's bit and the total",
        sign_info_after["consumed"] and sign_info_after["today_signed"] == 1
        and sign_info_after["history_total"] == 1
        and sign_info_after["seven_days"] >= 1
        and month_after is not None and month_after["bitmap"] == expected_bitmap
        and month_after["signed_days"] == 1,
        f"total={sign_info_after['history_total']} today={sign_info_after['today_signed']} "
        f"bitmap={hex(month_after['bitmap']) if month_after else None} "
        f"want={hex(expected_bitmap)}")

    # 21b. 补签 (cs_dSign_reSign 0x420A). The dialog charges the card's xml/sign
    # `price` and pays that day's rewards; the request carries the month card's
    # start time plus the day. A second claim answers 3 (已经补签过). The day is
    # *chosen*, not hard-coded: xml/sign's prices are 100..10000 and this wallet is
    # whatever the steps above left it, so the check picks the cheapest day of the
    # current month that is still unsigned and that the wallet can pay for. When no
    # card is affordable the reply has to be the 钻石不足 refusal (2) and nothing may
    # move.
    month_start = month_after["start"] if month_after else 0
    unsigned_cost = sorted(
        (sign_day_price(day), day) for day in range(1, 32)
        if sign_day_price(day) > 0
        and not expected_bitmap & (1 << (day - 1))
        and sign_day_price(day) <= sign_before["gold"])
    resign_day = unsigned_cost[0][1] if unsigned_cost else 0
    resign_before = role_snapshot(client)
    bag_before_resign = dict(bag_items(client))
    client.pushes.clear()
    resign_result = dsign_resign(client, month_start, resign_day if resign_day else 1)
    resign_after = role_snapshot(client)
    resign_pushes = list(client.pushes)
    bag_after_resign = dict(bag_items(client))
    resign_repeat = dsign_resign(client, month_start, resign_day if resign_day else 1)
    resign_info = dsign_info(client)
    expected_resign = sign_day_rewards(resign_day) if resign_day else []
    resign_price = sign_day_price(resign_day) if resign_day else 0
    resign_coin = sum(value for kind, value, _ in resign_result["rewards"] if kind == 1)
    resign_diamond = sum(value for kind, value, _ in resign_result["rewards"] if kind == 2)
    resign_badge = sum(value for kind, value, _ in resign_result["rewards"] if kind == 3)
    resign_items = {value: count for kind, value, count in resign_result["rewards"]
                    if kind == 6}
    failures += not step(
        "cs_dSign_reSign charges the day's price and pays its xml/sign row",
        (resign_result["status"] == 1 and resign_result["trailing"] == 0
         and resign_result["chips"] == 0
         and [(kind, value) for kind, value, _ in resign_result["rewards"]] == expected_resign
         and resign_after["gold"] == resign_before["gold"] - resign_price + resign_diamond
         and resign_after["coin"] == resign_before["coin"] + resign_coin
         and resign_after["badge"] == resign_before["badge"] + resign_badge)
        if resign_day else resign_result["status"] == 2,
        f"day={resign_day} status={resign_result['status']} "
        f"rewards={resign_result['rewards']} want={expected_resign} price={resign_price} "
        f"diamond {resign_before['gold']}->{resign_after['gold']} coin "
        f"{resign_before['coin']}->{resign_after['coin']}")
    failures += not step(
        "the 补签 item rewards reach the bag (item frame push)",
        all(bag_after_resign.get(item, 0) == bag_before_resign.get(item, 0) + count
            for item, count in resign_items.items())
        and (any(payload.cmd in (0x2975, 0x2976) for payload in resign_pushes)
             if resign_items
             else not any(payload.cmd in (0x2975, 0x2976) for payload in resign_pushes)),
        f"items={resign_items} bag={bag_before_resign} -> {bag_after_resign} "
        f"pushes={[hex(p.cmd) for p in resign_pushes]}")
    failures += not step(
        "a second cs_dSign_reSign for the same day answers 3 (已经补签过)",
        resign_repeat["status"] == 3 if resign_day else resign_repeat["status"] == 2,
        f"day={resign_day} status={resign_repeat['status']}")
    month_resign = resign_info["months"][0] if resign_info["months"] else None
    want_resign_bitmap = expected_bitmap
    if resign_day:
        want_resign_bitmap |= 1 << (resign_day - 1)
    failures += not step(
        "the 补签 day joins the history total (and the bitmap when in this month)",
        resign_info["consumed"] and resign_info["history_total"] == (2 if resign_day else 1)
        and month_resign is not None and month_resign["bitmap"] == want_resign_bitmap,
        f"total={resign_info['history_total']} bitmap="
        f"{hex(month_resign['bitmap']) if month_resign else None} "
        f"want={hex(want_resign_bitmap)} day={resign_day}")

    # 21c. Slice 3: the 7-day box (0x420C), the monthly box (0x420E) and the 喂养
    # report (0x4210). This account has two consecutive signed days, so the 7-day
    # box has to refuse with a bare status byte (its parser stops on anything but
    # 1); the persistence check seeds a full week and covers the payout.
    seven_info = dsign_info(client)
    seven_before = role_snapshot(client)
    bag_before_seven = dict(bag_items(client))
    client.pushes.clear()
    seven_result = dsign_seven(client)
    seven_after = role_snapshot(client)
    seven_pushes = list(client.pushes)
    bag_after_seven = dict(bag_items(client))
    want_seven = sign_seven_rewards()
    reward_pushes = [p for p in seven_pushes
                     if p.cmd in (0x2975, 0x2976, 0x277D, 0x277F, 0x27C3)]
    failures += not step(
        "cs_dSign_get_sevenReward refuses a short streak with a bare status",
        seven_info["seven_days"] < 7 and len(want_seven) == 3
        and seven_result["status"] == 2 and seven_result["trailing"] == 0
        and seven_result["rewards"] == [] and not reward_pushes
        and seven_after["coin"] == seven_before["coin"]
        and seven_after["gold"] == seven_before["gold"]
        and bag_after_seven == bag_before_seven,
        f"streak={seven_info['seven_days']} status={seven_result['status']} "
        f"reward_pushes={[hex(p.cmd) for p in reward_pushes]}")

    # The monthly box needs kDSignMonthMinDays (2) signed days in the current
    # month; this account has today plus yesterday, which is 2 unless "yesterday"
    # was in the previous month. Both answers are asserted so the check does not
    # depend on the day of the month it runs on.
    month_claim_info = dsign_info(client)
    signed_days = (month_claim_info["months"][0]["signed_days"]
                   if month_claim_info["months"] else 0)
    want_month_items = sign_month_items(time.localtime().tm_mon)
    month_before_claim = role_snapshot(client)
    bag_before_month = dict(bag_items(client))
    client.pushes.clear()
    month_result = dsign_mon(client)
    month_after_claim = role_snapshot(client)
    month_pushes = list(client.pushes)
    bag_after_month = dict(bag_items(client))
    month_repeat = dsign_mon(client)
    month_info_after = dsign_info(client)
    month_claimed_after = (month_info_after["months"][0]["claimed"]
                           if month_info_after["months"] else None)
    month_pays = signed_days >= 2
    want_month_rewards = [(6, item_id) for item_id in want_month_items]
    # The table can name the same fragment twice (month 11 is 4931/4931), and the
    # server pays one per column, so the expected bag delta counts occurrences.
    want_month_delta = {}
    for item_id in want_month_items:
        want_month_delta[item_id] = want_month_delta.get(item_id, 0) + 1
    failures += not step(
        "cs_dSign_get_monReward pays the month's fragment box once",
        (month_result["status"] == 1 and month_result["trailing"] == 0
         and [(kind, value) for kind, value, _ in month_result["rewards"]]
         == want_month_rewards
         and month_claimed_after == 1
         and month_repeat["status"] == 2
         and any(p.cmd in (0x2975, 0x2976) for p in month_pushes)
         and all(bag_after_month.get(item, 0) == bag_before_month.get(item, 0) + count
                 for item, count in want_month_delta.items())
         and month_after_claim["coin"] == month_before_claim["coin"])
        if month_pays else
        (month_result["status"] == 4 and month_result["trailing"] == 0
         and month_result["rewards"] == [] and month_claimed_after == 0
         and month_repeat["status"] == 4
         and bag_after_month == bag_before_month),
        f"signed_days={signed_days} status={month_result['status']} rewards="
        f"{month_result['rewards']} want={want_month_rewards} claimed={month_claimed_after} "
        f"repeat={month_repeat['status']} bag={bag_before_month} -> {bag_after_month}")

    # The 喂养 button only reports that today's 喂养 happened; 0x4211 is one status
    # byte and 2 draws the client's 「已经签到过」 text.
    feed_first = dsign_feed(client)
    feed_repeat = dsign_feed(client)
    failures += not step(
        "cs_dSign_mark_mon records one 喂养 a day and answers 2 afterwards",
        feed_first["status"] == 1 and feed_first["trailing"] == 0
        and feed_repeat["status"] == 2 and feed_repeat["trailing"] == 0,
        f"first={feed_first['status']} repeat={feed_repeat['status']}")

    # 21d. Slice 4: 新签到 lottery pool draw (0x4212), slot machine (0x4214) and
    # chip exchange (0x4216). The pool panel is dead UI in this client (no create
    # caller), so the frame shape is asserted at protocol level; the slot machine
    # and exchange are driven from the 抽奖 panel.
    lottery = sign_lottery()
    lottery_info_before = dsign_info(client)
    lottery_before = role_snapshot(client)
    bag_before_draw = dict(bag_items(client))
    client.call(CMD_VERSION)
    client.pushes.clear()
    pool_draw = dsign_draw(client)
    client.call(CMD_VERSION)
    draw_pushes = list(client.pushes)
    lottery_after_draw = role_snapshot(client)
    bag_after_draw = dict(bag_items(client))
    pool_draw_again = dsign_draw(client)
    pool_info_after = dsign_info(client)
    level1 = lottery["levels"].get(1, [])
    picked = (level1[pool_draw["reward_index"] - 1]
              if pool_draw["status"] == 1 and 1 <= pool_draw.get("reward_index", 0) <= len(level1)
              else None)
    want_picked_row = (sign_lottery_wire_row(*picked) if picked else None)
    picked_delta = picked
    draw_bag_ok = False
    if picked_delta is not None:
        item_id, count = picked_delta
        if item_id == 20007:
            draw_bag_ok = (lottery_after_draw["coin"]
                           == lottery_before["coin"] + count)
        elif item_id == 20006:
            draw_bag_ok = (lottery_after_draw["badge"]
                           == lottery_before["badge"] + count)
        else:
            draw_bag_ok = (bag_after_draw.get(item_id, 0)
                           == bag_before_draw.get(item_id, 0) + count)
    failures += not step(
        "cs_dSign_info exposes the daily pool draw, level and chip wallet",
        lottery_info_before["consumed"] and lottery_info_before["left_draw"] == 1
        and lottery_info_before["pool_lv"] == 1
        and lottery_info_before["pool_lv_up_left"] == 3
        and lottery_info_before["chips"] == 0
        and len(level1) >= 9 and lottery["max"] == 1000
        and abs(lottery["ctod"] - 9.0) < 1e-6 and abs(lottery["dtoc"] - 0.1) < 1e-6,
        f"info={ {k: lottery_info_before[k] for k in ('left_draw','pool_lv','pool_lv_up_left','chips')} } "
        f"levels={len(level1)} max={lottery['max']} ctod={lottery['ctod']} dtoc={lottery['dtoc']}")
    failures += not step(
        "cs_dSign_draw pays one xml/sign_lottery level-1 row and advances the pool",
        pool_draw["status"] == 1 and pool_draw["trailing"] == 0
        and pool_draw["pool_lv"] == 1 and len(pool_draw["rewards"]) == 1
        and pool_draw["rewards"] == [want_picked_row]
        and pool_draw["left_draw"] == 0 and pool_draw["pool_lv_up_left"] == 2
        and draw_bag_ok
        and (any(p.cmd in (0x277D, 0x277F, 0x27C3, 0x2975, 0x2976, 0x2984)
                 for p in draw_pushes)),
        f"draw={pool_draw} picked={picked} pushes={[hex(p.cmd) for p in draw_pushes]} "
        f"wallet={lottery_before['coin']}/{lottery_before['badge']} -> "
        f"{lottery_after_draw['coin']}/{lottery_after_draw['badge']} "
        f"bag={bag_before_draw.get(picked[0] if picked else 0, 0)} -> "
        f"{bag_after_draw.get(picked[0] if picked else 0, 0)}")
    failures += not step(
        "a second cs_dSign_draw the same day answers 2 and leaves the pool alone",
        pool_draw_again["status"] == 2 and pool_draw_again["trailing"] == 0
        and pool_info_after["left_draw"] == 0
        and pool_info_after["pool_lv"] == 1
        and pool_info_after["pool_lv_up_left"] == 2
        and pool_info_after["chips"] == 0,
        f"again={pool_draw_again} info={pool_info_after}")

    # Exchange diamonds -> chips then chips -> diamonds, plus the slot machine.
    # Fresh-account diamond balances differ, so pick a 10-diamond batch (1 chip)
    # and only assert the table-driven rates.
    convert_before = role_snapshot(client)
    client.call(CMD_VERSION)
    client.pushes.clear()
    convert_buy = dsign_convert(client, 1, 100)
    client.call(CMD_VERSION)
    convert_pushes = list(client.pushes)
    convert_after = role_snapshot(client)
    chips_after_buy = dsign_info(client)["chips"]
    failures += not step(
        "cs_dSign_convert_chip type 1 turns diamonds into chips at dtoc",
        convert_buy["status"] == 1 and convert_buy["trailing"] == 0
        and convert_buy["chip_delta"] == math.floor(100 * lottery["dtoc"])
        and convert_buy["reserved"] == 1 and convert_buy["diamond_delta"] == 0
        and convert_after["gold"] == convert_before["gold"] - 100
        and chips_after_buy == convert_buy["chip_delta"]
        and any(p.cmd == 0x277F for p in convert_pushes),
        f"buy={convert_buy} diamond={convert_before['gold']}->{convert_after['gold']} "
        f"chips={chips_after_buy} pushes={[hex(p.cmd) for p in convert_pushes]}")

    slot_zero = dsign_laohuji(client, 0)
    chips_before_slot = dsign_info(client)["chips"]
    slot_too_much = dsign_laohuji(client, chips_before_slot + 1)
    slot_bet = 1
    slot_result = dsign_laohuji(client, slot_bet)
    chips_after_slot = dsign_info(client)["chips"]
    slot_reels = slot_result["reels"]
    want_payout = (slot_bet * slot_reels[0]
                   if len(slot_reels) == 3 and len(set(slot_reels)) == 1 else 0)
    want_ratio = (want_payout * 100 // slot_bet) if want_payout else 0
    failures += not step(
        "cs_dSign_laohuji validates the bet and pays triple-equal x symbol",
        slot_zero["status"] == 2 and slot_zero["trailing"] == 0
        and slot_too_much["status"] == 2 and slot_too_much["trailing"] == 0
        and slot_result["status"] == 1 and slot_result["trailing"] == 0
        and len(slot_reels) == 3 and all(1 <= value <= 7 for value in slot_reels)
        and slot_result["payout"] == want_payout
        and slot_result["ratio"] == want_ratio
        and chips_after_slot == chips_before_slot - slot_bet + want_payout,
        f"zero={slot_zero} too_much={slot_too_much} result={slot_result} "
        f"chips={chips_before_slot}->{chips_after_slot}")

    sell_before = role_snapshot(client)
    chips_before_sell = dsign_info(client)["chips"]
    sell_amount = 1
    client.call(CMD_VERSION)
    client.pushes.clear()
    convert_sell = dsign_convert(client, 2, sell_amount)
    client.call(CMD_VERSION)
    sell_pushes = list(client.pushes)
    sell_after = role_snapshot(client)
    chips_after_sell = dsign_info(client)["chips"]
    want_diamond_gain = math.floor(sell_amount * lottery["ctod"])
    failures += not step(
        "cs_dSign_convert_chip type 2 turns chips into diamonds at ctod",
        sell_amount > 0 and convert_sell["status"] == 1
        and convert_sell["trailing"] == 0
        and convert_sell["chip_delta"] == -sell_amount
        and convert_sell["reserved"] == 2
        and convert_sell["diamond_delta"] == want_diamond_gain
        and sell_after["gold"] == sell_before["gold"] + want_diamond_gain
        and chips_after_sell == chips_before_sell - sell_amount
        and any(p.cmd == 0x277F for p in sell_pushes),
        f"sell={convert_sell} diamond={sell_before['gold']}->{sell_after['gold']} "
        f"chips={chips_before_sell}->{chips_after_sell} "
        f"pushes={[hex(p.cmd) for p in sell_pushes]}")
    convert_refuse = dsign_convert(client, 2, chips_after_sell + 1)
    failures += not step(
        "cs_dSign_convert_chip refuses an empty or unaffordable exchange",
        convert_refuse["status"] == 2 and convert_refuse["trailing"] == 0
        and dsign_convert(client, 3, 1)["status"] == 2
        and dsign_convert(client, 1, 0)["status"] == 2,
        f"refuse={convert_refuse}")

    # 22. 任务 (M16). cs_task_get_info (0x4E87) answered the generated zero stub
    # until this slice, so the 任务 panel was empty. The reply is six lists in a
    # fixed order (main / daily / achievement / union / wor / positive) and each
    # row is 9 bytes. The sizes come from xml/task, so they follow the table.
    tasks = task_table()
    want_counts = [sum(1 for row in tasks.values() if row["type"] == kind)
                   for kind in TASK_WIRE_ORDER]
    # 404 膜拜钻石兽 (type 6) only sends the one active task, so a fresh role has
    # an empty wor section rather than all 17 xml rows; the other five lists are
    # still the full table counts.
    want_counts[4] = 0
    sections, task_info_consumed = task_info(client)
    got_counts = [len(section) for section in sections]
    failures += not step(
        "cs_task_get_info answers the six xml/task lists in wire order",
        task_info_consumed and got_counts == want_counts
        and len(tasks) == 308 and want_counts[0] == 0 and want_counts[5] == 0
        and all(task_id in tasks for section in sections for task_id, _, _ in section),
        f"got={got_counts} want={want_counts} consumed={task_info_consumed}")

    # 22b. Condition evaluation. This account is level 1 and has cleared chapter
    # 1001 (the battle steps above take both of its dungeons to 3 stars), so the
    # two table-driven condition types are both observable on the same reply:
    #   20001 冲级狂人 I  = 等级达到10  -> 进行中 (2), value = 等级
    #   20085 战无不胜1   = 通关第1章   -> 可领取 (3), value = 1
    # 活跃度 (2222) and 竞技场挑战 (2011) are exercised in 22e; every other
    # condition type (2xxx/8xx/1xxx) stays at 0 progress.
    by_id = {task_id: (status, value)
             for section in sections for task_id, status, value in section}
    level_task, chapter_task = tasks.get(20001), tasks.get(20085)
    task_level = role_snapshot(client)["level"]
    failures += not step(
        "only the level and chapter-cleared conditions are evaluated",
        level_task is not None and chapter_task is not None
        and by_id.get(20001) == (2, min(task_level, level_task["condition"][1]))
        and by_id.get(20085) == (3, 1)
        and by_id.get(20002) == (2, min(task_level, tasks[20002]["condition"][1]))
        and by_id.get(20086) == (2, 0),
        f"level={task_level} 20001={by_id.get(20001)} 20002={by_id.get(20002)} "
        f"20085={by_id.get(20085)} 20086={by_id.get(20086)}")

    # 22c. Claim one task: 0x4E8A carries {u8 type, u32 taskId, u8 status,
    # u16 count, count x p_rewardValue} and status becomes 4 (已领取, the green
    # label on device; 2 would render as a progress line). The reward list is the
    # table's, so the wallet delta is the table's too.
    task_before = role_snapshot(client)
    bag_before_task = dict(bag_items(client))
    client.pushes.clear()
    claim = task_operate(client, 2, 20085)
    # The claim's currency pushes are flushed *after* the 0x4E8A reply, so one
    # more round trip is needed before they land in client.pushes.
    task_after = role_snapshot(client)
    task_pushes = list(client.pushes)
    bag_after_task = dict(bag_items(client))
    want_task_rewards = task_wire_rewards(chapter_task["rewards"])
    want_diamond = sum(count for item_id, count in chapter_task["rewards"]
                       if item_id == 20008)
    want_item_delta = {}
    for item_id, count in chapter_task["rewards"]:
        if item_id in (20006, 20007, 20008, 20041):
            continue
        want_item_delta[item_id] = want_item_delta.get(item_id, 0) + count
    failures += not step(
        "cs_task_operate pays one claimable task and answers 4 (已领取) + its rewards",
        claim["type"] == chapter_task["type"] and claim["task_id"] == 20085
        and claim["status"] == 4 and claim["trailing"] == 0
        and [(kind, value) for kind, value, _ in claim["rewards"]] == want_task_rewards
        and task_after["gold"] == task_before["gold"] + want_diamond
        and all(bag_after_task.get(item, 0) == bag_before_task.get(item, 0) + count
                for item, count in want_item_delta.items())
        and any(p.cmd == 0x277F for p in task_pushes),
        f"type={claim['type']} status={claim['status']} rewards={claim['rewards']} "
        f"want={want_task_rewards} diamond={task_before['gold']}->{task_after['gold']} "
        f"pushes={[hex(p.cmd) for p in task_pushes]}")

    # 22d. A second claim has to be refused: same (type, taskId) frame, status
    # stays 4 (已领取) and the count is 0, so nothing is granted twice.
    repeat_claim = task_operate(client, 2, 20085)
    task_after_repeat = role_snapshot(client)
    bag_after_repeat = dict(bag_items(client))
    info_after_claim, info_after_consumed = task_info(client)
    claimed_row = next(((status, value) for section in info_after_claim
                        for task_id, status, value in section if task_id == 20085),
                       None)
    failures += not step(
        "a second cs_task_operate for the same task grants nothing",
        repeat_claim["type"] == chapter_task["type"]
        and repeat_claim["task_id"] == 20085
        and repeat_claim["status"] == 4 and repeat_claim["rewards"] == []
        and repeat_claim["trailing"] == 0
        and task_after_repeat["gold"] == task_after["gold"]
        and bag_after_repeat == bag_after_task
        and info_after_consumed and claimed_row == (4, 1),
        f"status={repeat_claim['status']} rewards={repeat_claim['rewards']} "
        f"diamond={task_after['gold']}->{task_after_repeat['gold']} "
        f"info={claimed_row}")

    # 22e. 活跃度 boxes (M16 slice 2). 活跃度 is the bag stack of `xml/item` 20038, so
    # the boxes need a real source of it: condition 2011 (在竞技场中挑战 N 位对手) is
    # the only daily family whose counter this server already tracks, and the arena
    # fight in step 20 spent one attempt today. The four rows carrying it pay their
    # 活跃度 (70 in this table), which opens the first box of the level-12 band
    # (70001 = 40) and leaves 70002/70003 shut.)
    activity_rows = sorted(task_id for task_id, row in tasks.items()
                           if row["condition"][0] == 2011)
    bag_before_activity = dict(bag_items(client))
    activity_claims = [(task_id, task_operate(client, 2, task_id))
                       for task_id in activity_rows]
    bag_after_activity = dict(bag_items(client))
    want_activity = sum(count for task_id in activity_rows
                        for item_id, count in tasks[task_id]["rewards"]
                        if item_id == 20038)
    boxes_sections, boxes_consumed = task_info(client)
    boxes_by_id = {task_id: (status, value) for section in boxes_sections
                   for task_id, status, value in section}
    box1, box2, box3 = tasks[70001], tasks[70002], tasks[70003]

    def want_box_state(row: dict) -> tuple[int, int]:
        """(status, value) the panel paints for one box at the current 活跃度.

        PM_LayerTaskMain::updateTaskBoxStatus @0x18200c0 maps the row's status to
        the sprite (3 = open, 1/2 = close, anything else = empty) and
        updateOneTaskBoxStatus reads `value` for the popup, so the same
        min(count, want) rule as every other condition applies.
        """
        want = row["condition"][1]
        return (3 if want_activity >= want else 2, min(want_activity, want))

    wallet_before_box = role_snapshot(client)
    bag_before_box = dict(bag_items(client))
    refused_box = task_operate(client, 2, 70003)
    failures += not step(
        "the 活跃度 daily family pays its stack and the boxes follow it",
        len(activity_rows) == 4
        and all(result["status"] == 4 for _, result in activity_claims)
        and bag_after_activity.get(20038) == bag_before_activity.get(20038, 0) + want_activity
        and want_activity >= box1["condition"][1]
        and boxes_consumed
        and boxes_by_id.get(70001) == want_box_state(box1)
        and boxes_by_id.get(70002) == want_box_state(box2)
        and boxes_by_id.get(70003) == want_box_state(box3)
        and refused_box["status"] == want_box_state(box3)[0]
        and refused_box["rewards"] == [],
        f"rows={activity_rows} claims={[r['status'] for _, r in activity_claims]} "
        f"activity={bag_after_activity.get(20038)} want={want_activity} "
        f"70001={boxes_by_id.get(70001)}/{want_box_state(box1)} "
        f"70002={boxes_by_id.get(70002)}/{want_box_state(box2)} "
        f"70003={boxes_by_id.get(70003)}/{want_box_state(box3)} "
        f"refused={refused_box['status']}")

    # 22f. Claiming a box is the same cs_task_operate frame the reward popup sends
    # (TK_LayerRewardMore::onCommitClicked @0x1d34158 -> cs_task_operate(2, taskId)),
    # and its payout is the box row of xml/task. Status 4 from here on is what turns
    # the sprite into the empty box on the next panel build.
    box_claim = task_operate(client, 2, 70001)
    wallet_after_box = role_snapshot(client)
    bag_after_box = dict(bag_items(client))
    want_box_rewards = task_wire_rewards(box1["rewards"])
    want_box_gold = sum(count for item_id, count in box1["rewards"] if item_id == 20007)
    want_box_diamond = sum(count for item_id, count in box1["rewards"] if item_id == 20008)
    want_box_items = {item_id: count for item_id, count in box1["rewards"]
                      if item_id not in (20006, 20007, 20008, 20041)}
    boxes_after_claim, _ = task_info(client)
    box1_after = next(((status, value) for section in boxes_after_claim
                       for task_id, status, value in section if task_id == 70001), None)
    failures += not step(
        "a box claims through cs_task_operate and pays its xml/task row",
        box_claim["type"] == box1["type"] and box_claim["task_id"] == 70001
        and box_claim["status"] == 4 and box_claim["trailing"] == 0
        and [(kind, value) for kind, value, _ in box_claim["rewards"]] == want_box_rewards
        and wallet_after_box["gold"] == wallet_before_box["gold"] + want_box_diamond
        and wallet_after_box["coin"] == wallet_before_box["coin"] + want_box_gold
        and wallet_after_box["badge"] == wallet_before_box["badge"]
        and all(bag_after_box.get(item, 0) == bag_before_box.get(item, 0) + count
                for item, count in want_box_items.items())
        and box1_after == (4, box1["condition"][1]),
        f"status={box_claim['status']} rewards={box_claim['rewards']} "
        f"want={want_box_rewards} diamond={wallet_before_box['gold']}->"
        f"{wallet_after_box['gold']} coin={wallet_before_box['coin']}->"
        f"{wallet_after_box['coin']} box1={box1_after}")

    # 22g. The two daily families this server can actually count: 131 (购买 N 次体力)
    # and 145 (消耗 N 钻), both read from the role_daily counters of schema v24. The
    # counters are fed by the diamond sinks (买体力/道馆买次数/商店/补签/鼓舞), so the
    # steps above have already moved them; what this step pins is the *relation*: one
    # more refill must raise the 145 progress by exactly the diamonds it charged, and
    # the four rows of a family must always agree with each other.
    buy_energy_rows = sorted(task_id for task_id, row in tasks.items()
                             if row["condition"][0] == 131)
    spend_rows = sorted(task_id for task_id, row in tasks.items()
                        if row["condition"][0] == 145)
    spend_target = tasks[spend_rows[0]]["condition"][1]
    info_pre_spend, _ = task_info(client)
    rows_pre_spend = {task_id: (status, value) for section in info_pre_spend
                      for task_id, status, value in section}

    def want_daily_state(progress: int, target: int) -> tuple[int, int]:
        """(status, value) of a counter-backed daily row: 3 once the target is met."""
        return (3 if progress >= target else 2, min(progress, target))

    diamond_pre_buy = role_snapshot(client)["gold"]
    bought = Reader(client.call(CMD_ROLE_BUY_ENERGY, struct.pack(">B", 1)).payload)
    bought_status = bought.u8()
    diamond_post_buy = role_snapshot(client)["gold"]
    charged = diamond_pre_buy - diamond_post_buy
    info_post_buy, _ = task_info(client)
    rows_post_buy = {task_id: (status, value) for section in info_post_buy
                     for task_id, status, value in section}
    pre_spend = rows_pre_spend[spend_rows[0]][1]
    failures += not step(
        "the 131/145 daily rows follow the role_daily counters",
        len(buy_energy_rows) == 4 and len(spend_rows) == 4
        and len({rows_pre_spend[task_id] for task_id in buy_energy_rows}) == 1
        and len({rows_pre_spend[task_id] for task_id in spend_rows}) == 1
        and all(rows_pre_spend[task_id]
                == want_daily_state(pre_spend, spend_target) for task_id in spend_rows)
        and bought_status == 1 and charged > 0
        and all(rows_post_buy[task_id]
                == want_daily_state(pre_spend + charged, spend_target)
                for task_id in spend_rows)
        and all(rows_post_buy[task_id] == (3, 1) for task_id in buy_energy_rows),
        f"131={[rows_post_buy.get(t) for t in buy_energy_rows]} "
        f"145 pre={pre_spend} post={[rows_post_buy.get(t) for t in spend_rows]} "
        f"charged={charged} target={spend_target} buy_status={bought_status}")

    # 22h. Spend up to 145's target and claim every counter-backed daily row: 131
    # pays 120 活跃度 and 145 pays 220, so with the 70 from 22e the stack passes every
    # box threshold (40/80/120/160/200) and boxes 2..5 turn open. Diamonds come from
    # a granted mail, which is the same in-band path the mail steps use.
    wallet_before_topup = role_snapshot(client)["gold"]
    topup = mail_grant(client, MAIL_BOX, MAIL_TID, "diamond topup", 20008, 6000)
    mail_draw(client, topup)
    for _ in range(40):
        spent_so_far = role_snapshot(client)
        if spent_so_far["gold"] <= spend_target:
            break
        before = spent_so_far["gold"]
        if Reader(client.call(CMD_ROLE_BUY_ENERGY, struct.pack(">B", 1)).payload).u8() != 1:
            break
        if role_snapshot(client)["gold"] == before:
            break
    info_capped, _ = task_info(client)
    rows_capped = {task_id: (status, value) for section in info_capped
                   for task_id, status, value in section}
    bag_before_daily = dict(bag_items(client))
    client.pushes.clear()
    daily_claims = [(task_id, task_operate(client, 2, task_id))
                    for task_id in buy_energy_rows + spend_rows]
    daily_item_pushes = item_counts(client)
    bag_after_daily = dict(bag_items(client))
    info_after_daily, _ = task_info(client)
    rows_after_daily = {task_id: (status, value) for section in info_after_daily
                        for task_id, status, value in section}
    want_daily_activity = sum(count for task_id in buy_energy_rows + spend_rows
                              for item_id, count in tasks[task_id]["rewards"]
                              if item_id == 20038)
    activity_total = bag_after_daily.get(20038, 0)
    box_expectations = {box: (3, tasks[box]["condition"][1]) for box in (70002, 70003, 70004, 70005)}
    failures += not step(
        "claiming the counter-backed daily rows opens the rest of the boxes",
        rows_capped.get(spend_rows[0]) == (3, spend_target)
        and all(result["status"] == 4 for _, result in daily_claims)
        and bag_after_daily.get(20038) == bag_before_daily.get(20038, 0) + want_daily_activity
        and want_daily_activity == 340
        and activity_total >= tasks[70005]["condition"][1]
        and all(rows_after_daily.get(box) == state
                for box, state in box_expectations.items())
        # 活跃度 already sat in the client's bag, so its growth must ride on
        # 0x2976: 0x2975 appends the ItemData to the bag array again and
        # getItemEntityCount sums that array, which is what made the 活跃值 label
        # read 290 and 600 on device while the bag held 145 and 200.
        and daily_item_pushes.get(20038) == (0x2976, activity_total),
        f"145={rows_capped.get(spend_rows[0])} claims="
        f"{[r['status'] for _, r in daily_claims]} activity={activity_total} "
        f"want_activity={want_daily_activity} boxes="
        f"{ {box: rows_after_daily.get(box) for box in box_expectations} } "
        f"item_pushes={daily_item_pushes} diamond={wallet_before_topup}")

    # 22i. 世界首领时段日常 (3004 = 12:30-13:30 / 3003 = 20:00-21:00). OnNanmFight
    # writes role_daily key 3 or 4 when the local clock is inside the matching
    # window; the rows only read that counter back, so their state follows the
    # clock and not the number of fights. Both windows are half-open [start, end).
    # This server runs without PKQ_DAILY_CLOCK (the deterministic 12:45 / 20:30 /
    # boundary cases are phase 30 of persistence_check), so the expectation comes
    # from the host clock sampled at the start of the run and now: a run is much
    # shorter than the 11.5-hour gap between the windows, which means "outside at
    # both ends" rules out a challenge inside one.
    noon_rows = sorted(task_id for task_id, row in tasks.items()
                       if row["condition"][0] == 3004)
    night_rows = sorted(task_id for task_id, row in tasks.items()
                        if row["condition"][0] == 3003)
    info_window, _ = task_info(client)
    rows_window = {task_id: (status, value) for section in info_window
                   for task_id, status, value in section}

    def minute_of_day(stamp: float) -> int:
        local = time.localtime(stamp)
        return local.tm_hour * 60 + local.tm_min

    def window_state(start: int, end: int, rows: list[int]) -> tuple[int, int]:
        """(status, value) of one 世界首领 family if its window was ever open."""
        hit = any(start <= minute < end
                  for minute in (minute_of_day(run_started), minute_of_day(time.time())))
        want = (3, 1) if hit else (2, 0)
        return want if all(rows_window.get(task_id) == want for task_id in rows) else None

    noon_state = window_state(12 * 60 + 30, 13 * 60 + 30, noon_rows)
    night_state = window_state(20 * 60, 21 * 60, night_rows)
    failures += not step(
        "the 世界首领 window rows follow the local clock and role_daily 3/4",
        len(noon_rows) == 4 and len(night_rows) == 4
        and noon_state is not None and night_state is not None
        and all(rows_window.get(task_id) == noon_state for task_id in noon_rows)
        and all(rows_window.get(task_id) == night_state for task_id in night_rows),
        f"3004 rows={noon_rows} state={noon_state} "
        f"{ {t: rows_window.get(t) for t in noon_rows} } "
        f"3003 rows={night_rows} state={night_state} "
        f"{ {t: rows_window.get(t) for t in night_rows} } "
        f"start={minute_of_day(run_started)} now={minute_of_day(time.time())}")

    # 22j. sc_task_notify_change (0x4E8C). The client caches the six lists in
    # PM_TaskSystemInterface, which is why a claim only repaints the claimed card
    # and why a counter change used to need a client restart. The server now
    # pushes the rows a counter move invalidated: `u8 type (ignored), u16 n,
    # n x {u32 id, u8 status, u32 value}, u16 removed, removed x u32 id`
    # (PM_TaskSystemInterface::sc_task_notify_change @0x1bfc968 -> updateTask,
    # PM_LayerTaskMain::sc_task_notify_change @0x1821800 -> cells + box sprites).
    # A refill moves 131 and 145, so exactly those eight rows must arrive, with
    # the same state a fresh cs_task_get_info computes.
    client.pushes.clear()
    diamond_pre_notify = role_snapshot(client)["gold"]
    notify_buy = Reader(client.call(CMD_ROLE_BUY_ENERGY, struct.pack(">B", 1)).payload).u8()
    diamond_post_notify = role_snapshot(client)["gold"]
    info_notify, _ = task_info(client)  # the call that flushes the queued push
    rows_notify = {task_id: (status, value) for section in info_notify
                   for task_id, status, value in section}
    notify_frames = []
    for push in client.pushes:
        if push.cmd != 0x4E8C:
            continue
        r = Reader(push.payload)
        kind = r.u8()
        rows = [(r.u32(), r.u8(), r.u32()) for _ in range(r.u16())]
        removed = [r.u32() for _ in range(r.u16())]
        notify_frames.append((kind, dict((task_id, (status, value))
                                         for task_id, status, value in rows),
                              removed, r.pos == len(r.data)))
    want_notify = {task_id: rows_notify.get(task_id)
                   for task_id in buy_energy_rows + spend_rows}
    failures += not step(
        "a refill pushes the 131/145 rows through sc_task_notify_change",
        notify_buy == 1 and diamond_post_notify < diamond_pre_notify
        and len(notify_frames) == 1
        and notify_frames[0][0] == 2  # task type 2 = 每日任务
        and notify_frames[0][1] == want_notify
        and notify_frames[0][2] == []  # no removed ids
        and notify_frames[0][3],  # frame fully consumed
        f"buy={notify_buy} diamond={diamond_pre_notify}->{diamond_post_notify} "
        f"frames={notify_frames} want={want_notify}")

    # 22k. 图鉴收藏 (M17, PM_PokedexManager). cs_gather_manual_info (0x2D59,
    # empty body) -> 0x2D5A: `u16 n, n x p_collect_unit, u16 m, m x u8` where
    # p_collect_unit::create @0x1b8de7c reads u32 taskID, u32 finish, u8 state,
    # u8 type, u8 tag. `taskID` is a xml/pokedex_reward id (the panel hands it to
    # getChapterRewardByID @0x1c8eb2c for the preview), and the only reader of
    # this list is the shared 图鉴宝箱: PM_LayerPokedex::onResetWnd @0x1866a54
    # paints it from the **first** type-1 row, or the first type-2 row in 闪光
    # mode. So the list is exactly the two shared boxes and the four trailing
    # bytes are the claim flags.
    _pokedex_rows, pokedex_areas = pokedex_table()
    pokedex_boxes = pokedex_reward_table()
    r = Reader(client.call(CMD_GATHER_MANUAL_INFO).payload)
    shared = [(r.u32(), r.u32(), r.u8(), r.u8(), r.u8()) for _ in range(r.u16())]
    flag_count = r.u16()
    flags = [r.u8() for _ in range(flag_count)]
    # The vertical slice's only spirit is the starter (area 2), and a box asks for
    # every spirit of its scope (104 across the five tabs), so nothing is
    # claimable and both rows sit at state 0 (未达成).
    failures += not step(
        "cs_gather_manual_info lists the two shared 图鉴宝箱 and their progress",
        shared == [(POKEDEX_BOX_ALL_NORMAL, 1, 0, 1, 0), (POKEDEX_BOX_ALL_LIGHT, 0, 0, 2, 0)]
        and all(box_id in pokedex_boxes for box_id, *_rest in shared)
        and flag_count == 4 and flags == [0, 0, 0, 0] and r.pos == len(r.data),
        f"rows={shared} flags={flags}")

    # 22l. cs_gather_manual_info_for_tag (0x2D54, one u8 tag 1..5) -> 0x2D55:
    # `u8 tag (echo), u16 n, n x p_ger_manual_unit, u16 m, m x p_collect_unit`.
    # The leading tag is not optional: sc_gather_manual_info_for_tag @0x1b8e09c
    # reads it first and uses it to pick the manager slot. p_ger_manual_unit
    # ::create @0x1b8ddec reads u32 gerTypeID, u8 gerManual, u8 tag; gerManual is
    # the collected-form bitmask (bit 0 = shapecount 1) and tag is the tab. The
    # tab's collect list carries that tab's two boxes (checkOne @0x1865ed0 only
    # accepts a unit whose tag equals the tab it is painting).
    tag_frames = {}
    for tag in range(1, 6):
        r = Reader(client.call(CMD_GATHER_MANUAL_INFO_FOR_TAG, struct.pack(">B", tag)).payload)
        echo = r.u8()
        manual = [(r.u32(), r.u8(), r.u8()) for _ in range(r.u16())]
        tag_collect = [(r.u32(), r.u32(), r.u8(), r.u8(), r.u8()) for _ in range(r.u16())]
        tag_frames[tag] = (manual, tag_collect, echo == tag and r.pos == len(r.data))
    starter = 5020
    owned = [(ger, forms, tag) for tag, (manual, _c, _done) in tag_frames.items()
             for ger, forms, unit_tag in manual if forms != 0 and unit_tag == tag]
    frames_ok = all(
        len(manual) == len(pokedex_areas.get(tag, ())) and done
        and tag_collect == [(POKEDEX_BOX_AREA_BASE + tag, 1 if tag == 2 else 0, 0, 1, tag),
                            (POKEDEX_BOX_LIGHT_BASE + tag, 0, 0, 2, tag)]
        and all(box_id in pokedex_boxes for box_id, *_rest in tag_collect)
        for tag, (manual, tag_collect, done) in tag_frames.items())
    tab_sizes = {tag: len(manual) for tag, (manual, _c, _d) in tag_frames.items()}
    failures += not step(
        "cs_gather_manual_info_for_tag answers the five tabs with their forms and boxes",
        frames_ok and owned == [(starter, 1, 2)]
        and all(ger in pokedex_areas[tag] for tag, (manual, _c, _d) in tag_frames.items()
                for ger, _f, _t in manual)
        and len(pokedex_boxes) == 12,
        f"tabs={tab_sizes} owned={owned} boxes={len(pokedex_boxes)}")

    # 22m. cs_gather_manual_collect_draw (0x2D5B, one u32 box id) -> 0x2D5C:
    # `u8 status` only when it is not 1; sc_gather_manual_collect_draw @0x1c8e99c
    # reads the status and jumps to a message for 2/3/4 without reading more.
    # A fresh role owns one spirit, so both families are incomplete and an id
    # outside 1001-1006/2001-2006 has no xml/pokedex_reward row at all.
    claims = {}
    for box_id in (POKEDEX_BOX_AREA_BASE + 2, POKEDEX_BOX_ALL_NORMAL,
                   POKEDEX_BOX_ALL_LIGHT, 9999):
        r = Reader(client.call(CMD_GATHER_MANUAL_COLLECT_DRAW,
                               struct.pack(">I", box_id)).payload)
        claims[box_id] = (r.u8(), r.pos == len(r.data))
    # setGold (+0x88) is 钻石; setCoin (+0x78) is 金币 (see role_snapshot).
    diamond_before, item_before = role_snapshot(client)["gold"], bag_items(client)
    failures += not step(
        "cs_gather_manual_collect_draw refuses an incomplete or unknown box",
        claims == {POKEDEX_BOX_AREA_BASE + 2: (POKEDEX_CLAIM_NOT_COMPLETE, True),
                   POKEDEX_BOX_ALL_NORMAL: (POKEDEX_CLAIM_NOT_COMPLETE, True),
                   POKEDEX_BOX_ALL_LIGHT: (POKEDEX_CLAIM_NOT_COMPLETE, True),
                   9999: (POKEDEX_CLAIM_UNKNOWN, True)}
        and diamond_before == role_snapshot(client)["gold"] and item_before == bag_items(client),
        f"claims={claims}")

    # 24. 精灵资质预览 0x2902 -> 0x2903. The request is one u64 spirit uid; the
    # reply must start with the same uid because the client calls
    # getGerDataByUID(uid) and dereferences the result+0x120 without a null check
    # (the zero-filled stub crashed 详情 at fault 0x120). The rows are the bonus
    # the 资质 level grants (攻击 + 生命), so a level-1 spirit -- attr_addition 0
    # in xml/ger_intelligence/ger_intelligence_level -- answers no rows at all.
    ger_uid = first["ger_id"] if first else 0
    r = Reader(client.call(CMD_GER_INTELLIGENCE_PREVIEW, struct.pack(">Q", ger_uid)).payload)
    echo_uid = r.u64()
    preview_rows = r.u16()
    failures += not step(
        "cs_ger_intelligence_up_preview echoes the spirit uid",
        ger_uid != 0 and echo_uid == ger_uid and r.pos == len(r.data),
        f"uid={ger_uid} echo={echo_uid} rows={preview_rows}")
    failures += not step(
        "a fresh spirit starts at 资质 level 1 / 0 exp and previews no rows",
        first is not None and first["intelligence_lv"] == 1
        and first["intelligence_exp"] == 0 and preview_rows == 0,
        f"level={first and first['intelligence_lv']} "
        f"exp={first and first['intelligence_exp']} rows={preview_rows}")
    failures += not step(
        "a level-1 aptitude spirit keeps its base cs_ger_info attack/HP and "
        "consistent fightPower",
        first is not None and first["attack"] > 0 and first["hp"] > 0
        and first["fight_power"] == first["attack"] * 2 + first["hp"],
        f"attack={first and first['attack']} hp={first and first['hp']} "
        f"fight={first and first['fight_power']}")

    # 24b. 0x2903 for a spirit the role does not own still has to echo the uid
    # (that is the crash guard), with no rows.
    r = Reader(client.call(CMD_GER_INTELLIGENCE_PREVIEW,
                           struct.pack(">Q", 999999)).payload)
    unknown_echo, unknown_rows = r.u64(), r.u16()
    failures += not step(
        "the preview echoes an unknown uid instead of dereferencing a null",
        unknown_echo == 999999 and unknown_rows == 0 and r.pos == len(r.data),
        f"echo={unknown_echo} rows={unknown_rows}")

    # 24c. 资质确认 0x2900. A fresh role has one spirit and no 资质道具, so only
    # the rejection paths are reachable here; the success path (sacrifice + level
    # up + restart) is covered by tools/persistence_check.py phase 33.
    r = Reader(client.call(CMD_GER_UP_INTELLIGENCE,
                           struct.pack(">QQI", ger_uid, 0,
                                       GER_INTELLIGENCE_EXP_ITEM)).payload)
    intel_status = r.u8()
    failures += not step(
        "cs_ger_up_intelligence rejects a missing sacrificed spirit",
        intel_status == 2 and r.pos == len(r.data), f"status={intel_status}")
    r = Reader(client.call(CMD_GER_UP_INTELLIGENCE,
                           struct.pack(">QQI", ger_uid, ger_uid,
                                       GER_INTELLIGENCE_EXP_ITEM)).payload)
    intel_status = r.u8()
    failures += not step(
        "cs_ger_up_intelligence refuses to sacrifice the spirit itself",
        intel_status == 2 and r.pos == len(r.data), f"status={intel_status}")

    # 25. 升级 0x28B6 -> 0x28B7. cs_ger_eat writes {u64 gerUID, u32 berryItemId,
    # u32 count}; sc_ger_eat replies {u8 status, u64 gerUID} and only status 1 is
    # success. The role is created with five 经验果, so spending one has to move
    # the spirit's exp (or level), which cs_ger_info reports again afterwards.
    def ger_record(uid: int):
        rr = Reader(client.call(CMD_GER_INFO).payload)
        rr.u16(); rr.u16()
        for _ in range(rr.u16()):
            rec = read_ger_record(rr)
            if rec["ger_id"] == uid:
                return rec
        return None

    before = ger_record(ger_uid)
    r = Reader(client.call(CMD_GER_EAT,
                           struct.pack(">QII", ger_uid, EXP_POTION_ITEM, 1)).payload)
    eat_status = r.u8(); eat_uid = r.u64()
    after = ger_record(ger_uid)
    failures += not step(
        "cs_ger_eat spends one berry and moves the spirit's exp",
        before is not None and after is not None and eat_status == 1
        and eat_uid == ger_uid
        and (after["exp"] != before["exp"] or after["level"] > before["level"]),
        f"status={eat_status} uid={eat_uid} "
        f"exp={before and before['exp']}->{after and after['exp']} "
        f"level={before and before['level']}->{after and after['level']}")

    r = Reader(client.call(CMD_GER_EAT,
                           struct.pack(">QII", ger_uid, 999999, 1)).payload)
    bad_status = r.u8(); r.u64()
    failures += not step("cs_ger_eat rejects a stack the role does not own",
                         bad_status == 2, f"status={bad_status}")

    # 26. 升星 0x28B8 -> 0x28B9 {u8 status, u64 gerUID, u64 materialGerUID}.
    # A fresh role owns exactly one spirit, so only the rejection is reachable
    # here; the success path needs a duplicate and is covered in persistence.
    r = Reader(client.call(CMD_GER_UP_RANK,
                           struct.pack(">QQ", ger_uid, 0)).payload)
    up_status = r.u8(); up_uid = r.u64(); up_material = r.u64()
    failures += not step(
        "cs_ger_up_rank rejects a missing material and echoes both uids",
        up_status == 2 and up_uid == ger_uid and up_material == 0
        and r.pos == len(r.data),
        f"status={up_status} uid={up_uid} material={up_material}")

    # 26b. 二转升星 0x28F8 -> 0x28F9 {u8 status, [u64 gerUID] on success}. The
    # starter is only quality 5, so the fresh-save slice can only exercise the
    # rejected branches; the persisted success/rollback paths are in
    # persistence_check.py phase 123.
    second_bad = []
    for payload in (
        struct.pack(">QH", ger_uid, 0),
        struct.pack(">QH", 9999, 1) + struct.pack(">Q", ger_uid),
        struct.pack(">QH", ger_uid, 1) + struct.pack(">Q", ger_uid),
        struct.pack(">Q", ger_uid),
    ):
        reply = client.call(CMD_GER_SECOND_UP_RANK, payload)
        rr = Reader(reply.payload)
        second_bad.append((reply.cmd, rr.u8(), rr.pos == len(rr.data)))
    failures += not step(
        "cs_ger_second_up_rank 0x28f8/0x28f9 rejects quality<20, unknown "
        "uids, self-food and truncated payloads with status 2 and no tail",
        second_bad == [(0x28F9, 2, True)] * 4,
        f"responses={second_bad}")

    # 26c. 二转换体 (M18): cs_ger_second_transmigration 0x28fc -> 0x28fd
    # {u8 status} only. quality 24 / 29 consume the template's
    # rankgod1/ranksaint1 xml/ger_rank_god row; the starter is quality 5, so the
    # fresh-save slice exercises the reject branch while persistence_check.py
    # phase 124 covers the two successful breakthroughs and item deletion.
    transm_bad = []
    for payload in (
        struct.pack(">Q", ger_uid),
        struct.pack(">Q", 9999),
        b"",
        struct.pack(">I", 0),
    ):
        reply = client.call(CMD_GER_SECOND_TRANSMIGRATION, payload)
        rr = Reader(reply.payload)
        transm_bad.append((reply.cmd, rr.u8(), rr.pos == len(rr.data)))
    failures += not step(
        "cs_ger_second_transmigration 0x28fc/0x28fd rejects low-quality and "
        "unknown uids plus empty/truncated payloads with status 2 and no tail",
        transm_bad == [(0x28FD, 2, True)] * 4,
        f"responses={transm_bad}")

    # 26d. 批量升星 (M18): cs_ger_batch_uprank 0x28fa -> 0x28fb
    # {u8 status, [u64 gerUID] on success}. The starter is quality 5 and owns no
    # food bodies, so the fresh-save slice exercises the reject branches;
    # persistence_check.py phase 125 covers the paid success path.
    batch_bad = []
    for payload in (
        struct.pack(">QH", ger_uid, 0),
        struct.pack(">QH", 9999, 1) + struct.pack(">Q", ger_uid),
        struct.pack(">QH", ger_uid, 1) + struct.pack(">Q", ger_uid),
        struct.pack(">Q", ger_uid),
    ):
        reply = client.call(CMD_GER_BATCH_UPRANK, payload)
        rr = Reader(reply.payload)
        batch_bad.append((reply.cmd, rr.u8(), rr.pos == len(rr.data)))
    failures += not step(
        "cs_ger_batch_uprank 0x28fa/0x28fb rejects empty, unknown-target, "
        "self-food and truncated payloads with status 2 and no tail",
        batch_bad == [(0x28FB, 2, True)] * 4,
        f"responses={batch_bad}")

    # 26e. 闪光升阶 (M18): cs_pinkger_up_rank 0x35e9 -> 0x35ea
    # {u8 status, [u64 gerUID] on success}. The starter is a normal spirit with
    # no xml/superger_rank row, so the fresh-save slice exercises the reject
    # branches; persistence_check.py phase 126 covers success and food gates.
    pinkger_bad = []
    for payload in (
        struct.pack(">QH", ger_uid, 0),
        struct.pack(">QH", 9999, 0),
        struct.pack(">QH", ger_uid, 1) + struct.pack(">Q", ger_uid),
        struct.pack(">QH", ger_uid, 65),
        struct.pack(">Q", ger_uid),
        b"",
    ):
        reply = client.call(CMD_GER_PINKGER_UP_RANK, payload)
        rr = Reader(reply.payload)
        pinkger_bad.append((reply.cmd, rr.u8(), rr.pos == len(rr.data)))
    failures += not step(
        "cs_pinkger_up_rank 0x35e9/0x35ea rejects non-super/unknown targets, "
        "self-food and truncated or oversized payloads with status 2",
        pinkger_bad == [(0x35EA, 2, True)] * 6,
        f"responses={pinkger_bad}")

    # 26f. 小百变怪换体 (M18): cs_ger2_exchange 0x47e7 -> 0x47e8 {u8 status}.
    # The fresh starter is a normal 5020 spirit, so this slice exercises the
    # reject branches and malformed payloads; persistence_check.py phase 127
    # covers the 37350->super-spirit conversion, branch threshold and SIGKILL.
    ger2_bad = []
    for payload in (
        struct.pack(">QI", ger_uid, 37010),
        struct.pack(">QI", 9999, 37010),
        struct.pack(">QI", ger_uid, 0),
        struct.pack(">QI", ger_uid, 38010),
        struct.pack(">QI", ger_uid, 47010),
        struct.pack(">QI", ger_uid, 37350),
        struct.pack(">Q", ger_uid),
        b"",
    ):
        reply = client.call(CMD_GER2_EXCHANGE, payload)
        rr = Reader(reply.payload)
        ger2_bad.append((reply.cmd, rr.u8(), rr.pos == len(rr.data)))
    failures += not step(
        "cs_ger2_exchange 0x47e7/0x47e8 rejects non-37350/unknown sources, "
        "invalid target types and truncated payloads with status 2",
        ger2_bad == [(0x47E8, 2, True)] * 8,
        f"responses={ger2_bad}")

    # 26g. 水晶 (M18): cs_crystal_info 0x533a -> 0x533b, uplevel 0x5335 ->
    # 0x5336 and uprank 0x5337 -> 0x5338. The fresh starter is below role level
    # 200 and has a gestar<7 template, so all three reject; persistence_check.py
    # phase 128 covers the unlocked slot prefix, level/rank exp and SIGKILL.
    crystal_bad = []
    for cmd in (CMD_GER_CRYSTAL_INFO,
                CMD_GER_CRYSTAL_UPLEVEL,
                CMD_GER_CRYSTAL_UPRANK):
        payloads = (
            struct.pack(">Q", ger_uid),
            struct.pack(">Q", 9999),
            struct.pack(">BQQ", 1, 12000, ger_uid),
            struct.pack(">BQQ", 1, 0, ger_uid),
            struct.pack(">BQ", 1, 12000),
            b"",
        )
        for payload in payloads:
            reply = client.call(cmd, payload)
            rr = Reader(reply.payload)
            crystal_bad.append((reply.cmd, rr.u8(), rr.pos == len(rr.data)))
    failures += not step(
        "cs_crystal_info/uplevel/uprank 0x533a/0x5335/0x5337 reject the "
        "gate-locked starter, unknown uids, zero/truncated payloads with status 2",
        crystal_bad == [(SC_GER_CRYSTAL_INFO, 2, True)] * 6
        + [(SC_GER_CRYSTAL_UPLEVEL, 2, True)] * 6
        + [(SC_GER_CRYSTAL_UPRANK, 2, True)] * 6,
        f"responses={crystal_bad}")

    # 26h. 灵源装备额外属性 (M18): cs_soulEquip_extra_z_attr 0x60ed ->
    # sc_soulEquip_extra_z_attr 0x60ee {u8 src, u64 targetID, u16 count,
    # count x {u8 slot, u8 serverAttr, u32 value}}. The fresh role owns no
    # soul equipment, so every valid source answers an empty row list; rejected
    # or unknown targets are still echoed and malformed requests degrade to a
    # zero header. persistence_check.py phase 129 seeds Type 115..118 items and
    # their item_soul_attr rows to verify aggregation and SIGKILL persistence.
    def soul_extra(payload: bytes):
        reply = client.call(CMD_SOUL_EQUIP_EXTRA_Z_ATTR, payload)
        rr = Reader(reply.payload)
        src_echo = rr.u8()
        target_echo = rr.u64()
        rows = [(rr.u8(), rr.u8(), rr.u32()) for _ in range(rr.u16())]
        return (reply.cmd, src_echo, target_echo, rows,
                rr.pos == len(rr.data))

    soul_extra_bad = [
        soul_extra(struct.pack(">QB", ger_uid, 1)),
        soul_extra(struct.pack(">QB", 1000, 1)),
        soul_extra(struct.pack(">QB", 9999, 1)),
        soul_extra(struct.pack(">QB", ger_uid, 2)),
        soul_extra(struct.pack(">QB", ger_uid, 3)),
        soul_extra(b""),
        soul_extra(struct.pack(">Q", ger_uid)),
    ]
    failures += not step(
        "cs_soulEquip_extra_z_attr 0x60ed/0x60ee echoes src/target with zero "
        "rows for every fresh source, rejects unknown or invalid src and "
        "degrades truncated payloads to {0,0,0}",
        soul_extra_bad == [
            (SC_SOUL_EQUIP_EXTRA_Z_ATTR, 1, ger_uid, [], True),
            (SC_SOUL_EQUIP_EXTRA_Z_ATTR, 1, 1000, [], True),
            (SC_SOUL_EQUIP_EXTRA_Z_ATTR, 1, 9999, [], True),
            (SC_SOUL_EQUIP_EXTRA_Z_ATTR, 2, ger_uid, [], True),
            (SC_SOUL_EQUIP_EXTRA_Z_ATTR, 3, ger_uid, [], True),
            (SC_SOUL_EQUIP_EXTRA_Z_ATTR, 0, 0, [], True),
            (SC_SOUL_EQUIP_EXTRA_Z_ATTR, 0, 0, [], True),
        ],
        f"responses={soul_extra_bad}")

    # 26i. 闪光分支升阶 (M18): cs_pinkger_branch_up_rank 0x35fd -> 0x35fe
    # {u8 status, [u64 oldUID, u64 newUID] on success}. The fresh starter is
    # a normal 5020 spirit, so the slice exercises reject/malformed branches;
    # persistence_check.py phase 130 covers evolution_more targets, the new
    # uid/type/star replacement, consumed cost/food and formation/equip sync.
    branch_up_bad = []
    for payload in (
        struct.pack(">QHH", ger_uid, 37250, 0),
        struct.pack(">QHH", 9999, 37250, 0),
        struct.pack(">QHH", ger_uid, 0, 0),
        struct.pack(">QHH", 37010, 37250, 0),
        struct.pack(">QHH", ger_uid, 37250, 65),
        struct.pack(">QHH", ger_uid, 37250, 1),
        struct.pack(">QH", ger_uid, 37250),
        struct.pack(">Q", ger_uid),
        b"",
    ):
        reply = client.call(CMD_GER_PINKGER_BRANCH_UP_RANK, payload)
        rr = Reader(reply.payload)
        branch_up_bad.append(
            (reply.cmd, rr.u8(), rr.pos == len(rr.data)))
    failures += not step(
        "cs_pinkger_branch_up_rank 0x35fd/0x35fe rejects non-super targets, "
        "invalid branches and truncated/oversized payloads with status 2",
        branch_up_bad == [(SC_GER_PINKGER_BRANCH_UP_RANK, 2, True)] * 9,
        f"responses={branch_up_bad}")

    # 27. 宝典 (M20, PM_GerHandBookManager). The window is client-side: its eight
    # tabs are built from xml/ger_handbook by initConfig @0x13cdf94, so 0x5AA3 only
    # says which rows the role owns. cs_gerBook_info (0x5AA1) is {u8 type, u8 1}
    # and the reply is
    #   u8 type, u16 n, n x {u32 gerID, u16 rank, u32 obtainTime, u16 source, u8 red},
    #   u8 firstEntry, u16 m, m x u8,
    # as sc_gerBook_info @0x13d191c reads it (the `m` bytes are the tabs whose
    # button carries a red dot). This account owns the 5-star starter 5020, whose
    # rank-0 row 277 has label_id 5, so exactly one tab is non-empty.
    book_rows = ger_book_table()
    starter = 5020
    starter_label = next(label for _rid, rank, label, _n in book_rows[starter] if rank == 0)
    book_tabs = {}
    for tab_type in GER_BOOK_TAB_TYPES:
        r = Reader(client.call(CMD_GER_BOOK_INFO,
                               struct.pack(">BB", tab_type, 1)).payload)
        echo = r.u8()
        rows = [(r.u32(), r.u16(), r.u32(), r.u16(), r.u8()) for _ in range(r.u16())]
        first_entry = r.u8()
        red_tabs = [r.u8() for _ in range(r.u16())]
        book_tabs[tab_type] = (echo, rows, first_entry, red_tabs,
                               r.pos == len(r.data))
    want_rows = [(starter, 0, 0, GER_BOOK_SOURCE_CREATED, 1)]
    failures += not step(
        "cs_gerBook_info answers one tab's owned rows and marks the unread row red",
        all(echo == tab and done and first_entry == 0
            and red_tabs == [starter_label]
            and (rows == want_rows) == (tab == starter_label)
            for tab, (echo, rows, first_entry, red_tabs, done)
            in book_tabs.items())
        and all(tab_type in GER_BOOK_TAB_TYPES for tab_type in book_tabs),
        f"label={starter_label} tabs="
        f"{ {t: (len(v[1]), v[0], v[2], v[3], v[4]) for t, v in book_tabs.items()} }")

    # 27a. cs_gerBook_ger (0x5AAD, {u32 gerID, u16 rank}) -> 0x5AAE: sc_gerbook_ger
    # @0x13d1b84 skips u8+u32+u16 (the echoed header) and reads u16 n + n red-tab
    # bytes into manager+0x78. Opening a row marks it read, so the row's red byte
    # in 0x5AA3 drops to 0 and the tab leaves the red list.
    if starter_label in GER_BOOK_TAB_TYPES:
        r = Reader(client.call(CMD_GER_BOOK_GER,
                               struct.pack(">IH", starter, 0)).payload)
        read_echo_status = r.u8()
        read_ger, read_rank = r.u32(), r.u16()
        read_red = [r.u8() for _ in range(r.u16())]
        read_done = r.pos == len(r.data)
    else:
        read_echo_status = read_ger = read_rank = read_done = 0
        read_red = [starter_label]
    r2 = Reader(client.call(CMD_GER_BOOK_INFO,
                            struct.pack(">BB", starter_label, 1)).payload)
    echo2 = r2.u8()
    rows2 = [(r2.u32(), r2.u16(), r2.u32(), r2.u16(), r2.u8())
             for _ in range(r2.u16())]
    first_entry2 = r2.u8()
    red_tabs2 = [r2.u8() for _ in range(r2.u16())]
    info2_done = r2.pos == len(r2.data)
    failures += not step(
        "cs_gerBook_ger marks one row read and clears its tab's red dot",
        read_done and read_echo_status == 0 and read_ger == starter
        and read_rank == 0 and read_red == []
        and info2_done and echo2 == starter_label and first_entry2 == 0
        and rows2 == [(starter, 0, 0, GER_BOOK_SOURCE_CREATED, 0)]
        and red_tabs2 == [],
        f"read={read_echo_status}/{read_ger}/{read_rank}/{read_red}/{read_done} "
        f"info={echo2}/{rows2}/{red_tabs2}/{info2_done}")

    # 27b. cs_gerBook_task (0x5AA7, empty body) -> 0x5AA9: `u16 n` then
    # `u16 taskId, u16 finish, u16 target, u8 claimed, p_reward_info2` per row
    # (sc_gerBook_task @0x13d1650 -> PM_GerHandBookGerTask +0x18/+0x1a/+0x1c/
    # +0x1e/+0x20). All 83 xml/ger_handbook_task rows come back; the starter is a
    # 5-star spirit so only the type-5 rows (X = type + 1) see any progress.
    tasks = ger_book_tasks()
    r = Reader(client.call(CMD_GER_BOOK_TASK).payload)
    task_rows = []
    for _ in range(r.u16()):
        task_id, finish, target = r.u16(), r.u16(), r.u16()
        claimed = r.u8()
        # p_reward_info2: five u32 counters, an item list and a ger list.
        counters = [r.u32() for _ in range(5)]
        for _ in range(r.u16()):
            r.u16(); r.u16(); r.u8(); r.u16()  # item: typeID/level/rank/num
        for _ in range(r.u16()):
            r.u16(); r.u16(); r.u16()  # ger: quality/level/typeID
        task_rows.append((task_id, finish, target, claimed, counters))
    task_type = {tid: kind for tid, kind, _target in tasks}
    want_counter = {target: [target * GER_BOOK_GOLD_PER_UNIT, 0, 0,
                             target * GER_BOOK_DIAMOND_PER_UNIT, 0]
                    for _tid, _kind, target in tasks}
    book_tasks_ok = (r.pos == len(r.data)
                     and [(tid, target) for tid, _f, target, _c, _r in task_rows]
                     == [(tid, target) for tid, _kind, target in tasks]
                     and all(claimed == 0 and counters == want_counter[target]
                             for _tid, _f, target, claimed, counters in task_rows))
    # task_type 4 (star 5) sees the starter; nothing else can, because the account
    # owns one spirit and types 0/7/8/10-12 count by other rules entirely.
    star5_finish = {finish for tid, finish, _t, _c, _r in task_rows
                    if task_type[tid] == 4}
    other_finish = {finish for tid, finish, _t, _c, _r in task_rows
                    if task_type[tid] not in (0, 4)}
    failures += not step(
        "cs_gerBook_task answers the 83 collect tasks with progress and rewards",
        book_tasks_ok and len(task_rows) == 83 and len(tasks) == 83
        and star5_finish == {1} and other_finish == {0},
        f"rows={len(task_rows)} counters_ok={book_tasks_ok} "
        f"star5_finish={star5_finish} other_finish={other_finish}")

    # 27c. cs_gerBook_commitTask (0x5AAA, one u16 task id) -> 0x5AAB: `u8 status`
    # and, only for 0, the echoed id plus the p_reward_info2 popup
    # (sc_gerBook_commitTask @0x13d0dc0 reads the status first and jumps to a
    # message for 1/2). Nothing here is claimable yet -- every type-0 row needs 50
    # different spirits and this role owns one -- so the success path is covered by
    # tools/persistence_check.py phase 36.
    claim_refusals = {}
    for task_id in (1901, 1101, 9999):
        r = Reader(client.call(CMD_GER_BOOK_COMMIT_TASK,
                               struct.pack(">H", task_id)).payload)
        claim_refusals[task_id] = (r.u8(), r.pos == len(r.data))
    diamond_before, bag_before = role_snapshot(client)["gold"], bag_items(client)
    failures += not step(
        "cs_gerBook_commitTask refuses an incomplete or unknown task",
        claim_refusals == {1901: (GER_BOOK_CLAIM_NOT_COMPLETE, True),
                           1101: (GER_BOOK_CLAIM_NOT_COMPLETE, True),
                           9999: (GER_BOOK_CLAIM_UNKNOWN, True)}
        and role_snapshot(client)["gold"] == diamond_before
        and bag_items(client) == bag_before,
        f"refusals={claim_refusals}")

    # 27d. cs_gerBook_rank (0x5AA4, one u8 page) -> 0x5AA6: `u8 page`, one self
    # row, `u16 n`, n list rows, where a row is
    #   u16 rank, string name, u32 zone, u16 score,
    #   u32 gerID, u16 form, u32 obtainTime, u16, u8
    # (sc_gerBook_rank @0x13ce554 reads the self row into the manager's own-rank
    # object and each list entry into PM_GerHandBookGerRank; setInfo1 @0x1b3b268
    # renders the zone as "[%d区]" and the score as a plain number). The score is
    # the number of (ger_id, rank 0) xml/ger_handbook rows the role owns, so the
    # 5-star starter 5020 is worth exactly one. getIsNextRankPageSuccess is the
    # client's only "more pages" signal: it survives an empty page 1 and is
    # cleared by an empty page >= 2, which is what the panel turns into
    # 没有更多排名.
    def read_book_rank(rr):
        page = rr.u8()

        def row():
            return {"rank": rr.u16(), "name": rr.string(), "zone": rr.u32(),
                    "score": rr.u16(), "ger": rr.u32(), "form": rr.u16(),
                    "time": rr.u32(), "pad16": rr.u16(), "pad8": rr.u8()}

        self_row = row()
        rows = [row() for _ in range(rr.u16())]
        return page, self_row, rows, rr.pos == len(rr.data)

    page, self_row, rank_rows, done = read_book_rank(
        Reader(client.call(CMD_GER_BOOK_RANK, struct.pack(">B", 1)).payload))
    self_in_list = next((row for row in rank_rows
                         if row["name"] == self_row["name"]), None)
    # The self row is echoed on every page, so it only appears in the list when its
    # own rank falls inside the page being read.
    self_in_page = 1 <= self_row["rank"] <= len(rank_rows)
    failures += not step(
        "cs_gerBook_rank answers page 1 with ranked rows and the role's own row",
        done and page == 1
        and [row["rank"] for row in rank_rows] == list(range(1, len(rank_rows) + 1))
        and len(rank_rows) <= GER_BOOK_RANK_PAGE_SIZE
        and self_row["score"] == 1 and self_row["ger"] == starter
        and self_row["zone"] == GER_BOOK_RANK_ZONE and self_row["form"] == 0
        and self_row["rank"] >= 1
        and ((self_in_page and self_in_list is not None
              and rank_rows[self_row["rank"] - 1] == self_in_list
              and self_in_list["score"] == self_row["score"])
             or (not self_in_page and self_in_list is None)),
        f"page={page} self={self_row} rows={rank_rows}")

    # Page 2 continues the ranking where page 1 stopped, and an account that is
    # past the last row gets no rows at all -- that empty page (>= 2) is the only
    # thing that clears getIsNextRankPageSuccess and makes the panel say 最后一页了.
    page2, self_row2, rows2, done2 = read_book_rank(
        Reader(client.call(CMD_GER_BOOK_RANK, struct.pack(">B", 2)).payload))
    if len(rank_rows) < GER_BOOK_RANK_PAGE_SIZE:
        want_page2: list[int] = []
    else:
        want_page2 = list(range(GER_BOOK_RANK_PAGE_SIZE + 1,
                                GER_BOOK_RANK_PAGE_SIZE + 1 + len(rows2)))
    failures += not step(
        "cs_gerBook_rank pages the ranking and stops with an empty page",
        done2 and page2 == 2 and [row["rank"] for row in rows2] == want_page2
        and self_row2["rank"] == self_row["rank"],
        f"page={page2} rows={rows2} self={self_row2}")

    # 27e. cs_gerBook_timeLimitInfo (0x5AB6, empty body) -> 0x5AB7: `u32 start`,
    # `u32 end`, `string des` (sc_gerBook_timeLimitInfo @0x13cf630).
    # PM_GerHandBookManager::isOpenLimitRank @0x13d0e70 is `start < serverTime <
    # end`, and only then does the rank window offer its two extra 限时 sub-tabs
    # (setItemState/updateMenustate switch between 2 and 4 buttons), so the window
    # has to contain now -- this server runs one always-open weekly season.
    now = int(time.time())
    r = Reader(client.call(CMD_GER_BOOK_TIME_LIMIT_INFO).payload)
    limit_start, limit_end, limit_des = r.u32(), r.u32(), r.string()
    failures += not step(
        "cs_gerBook_timeLimitInfo hands out a window that contains now",
        r.pos == len(r.data) and limit_start < now < limit_end
        and limit_end - limit_start == GER_BOOK_LIMIT_SEASON_SECONDS - 1
        and limit_des != "",
        f"start={limit_start} end={limit_end} now={now} des={limit_des!r}")

    # 27f. cs_gerBook_timeLimitRank (0x5AB8, one u8 page) -> 0x5ABB: the same
    # board as 27d plus a "owned/total" pair and each row's own spirits
    # (sc_gerBook_timeLimitRank @0x13cf7a8 -> PM_GerHandBookLimitRank, and
    # setinfo2 @0x1b3b460 draws every entry as a PM_NodeHandBookIcon). The pool is
    # the whole 图册, so `total` is the row count of xml/ger_handbook and the
    # starter contributes one icon; the icon's own "%d/%d" is 1/1.
    view_total = sum(len(rows) for rows in book_rows.values())

    def read_limit_rank(rr):
        page = rr.u8()

        def row():
            head = {"rank": rr.u16(), "name": rr.string(), "zone": rr.u32(),
                    "owned": rr.u16(), "total": rr.u16()}
            head["icons"] = [(rr.u8(), rr.u32(), rr.u16(), rr.u32(), rr.u16(),
                              rr.u16(), rr.u16())
                             for _ in range(rr.u16())]
            return head

        self_row = row()
        rows = [row() for _ in range(rr.u16())]
        return page, self_row, rows, rr.pos == len(rr.data)

    page, self_limit, limit_rows, done = read_limit_rank(
        Reader(client.call(CMD_GER_BOOK_TIME_LIMIT_RANK,
                           struct.pack(">B", 1)).payload))
    want_icon = (0, starter, 0, 0, 0, 1, 1)
    self_in_list = next((row for row in limit_rows
                         if row["name"] == self_limit["name"]), None)
    self_in_page = 1 <= self_limit["rank"] <= len(limit_rows)
    failures += not step(
        "cs_gerBook_timeLimitRank answers the 限时 board with progress and icons",
        done and page == 1
        and [row["rank"] for row in limit_rows] == list(range(1, len(limit_rows) + 1))
        and len(limit_rows) <= GER_BOOK_RANK_PAGE_SIZE
        and self_limit["owned"] == 1 and self_limit["total"] == view_total
        and self_limit["zone"] == GER_BOOK_RANK_ZONE
        and self_limit["icons"] == [want_icon]
        and all(row["owned"] == len(row["icons"]) for row in limit_rows)
        and all(row["total"] == view_total for row in limit_rows)
        and ((self_in_page and self_in_list is not None
              and limit_rows[self_limit["rank"] - 1] == self_in_list)
             or (not self_in_page and self_in_list is None)),
        f"page={page} self={self_limit} rows={limit_rows} want_total={view_total}")

    page2, self_limit2, limit_rows2, done2 = read_limit_rank(
        Reader(client.call(CMD_GER_BOOK_TIME_LIMIT_RANK,
                           struct.pack(">B", 2)).payload))
    if len(limit_rows) < GER_BOOK_RANK_PAGE_SIZE:
        want_limit_page2: list[int] = []
    else:
        want_limit_page2 = list(range(GER_BOOK_RANK_PAGE_SIZE + 1,
                                     GER_BOOK_RANK_PAGE_SIZE + 1 + len(limit_rows2)))
    failures += not step(
        "cs_gerBook_timeLimitRank pages its board and stops with an empty page",
        done2 and page2 == 2
        and [row["rank"] for row in limit_rows2] == want_limit_page2
        and self_limit2["rank"] == self_limit["rank"],
        f"page={page2} rows={limit_rows2} self={self_limit2}")

    # 27g. The two reward boards: cs_gerBook_rankReward (0x5AAF) -> 0x5AB1 for the
    # 总榜周奖励 tab and cs_gerBook_limitRankReward (0x5ABC) -> 0x5ABD for
    # 限时奖励预览. Both frames are `u16 n` then n x {u16 from, u16 to,
    # p_reward_info2} (sc_gerBook_rankReward @0x13cefd0 /
    # sc_gerBook_limitRankReward @0x13cf9b0), and
    # PM_NodeGerHandBookRewardRank::onResetWnd @0x1b3c5ec renders the band as
    # "No.%d~No.%d". Neither cell has a claim button, so these are previews.
    def read_reward_bands(rr):
        bands = []
        for _ in range(rr.u16()):
            from_rank, to_rank = rr.u16(), rr.u16()
            counters = [rr.u32() for _ in range(5)]
            for _ in range(rr.u16()):
                rr.u16(); rr.u16(); rr.u8(); rr.u16()
            for _ in range(rr.u16()):
                rr.u16(); rr.u16(); rr.u16()
            bands.append((from_rank, to_rank, counters))
        return bands, rr.pos == len(rr.data)

    boards = {}
    for name, cmd in (("weekly", CMD_GER_BOOK_RANK_REWARD),
                      ("limit", CMD_GER_BOOK_LIMIT_RANK_REWARD)):
        bands, done = read_reward_bands(Reader(client.call(cmd).payload))
        boards[name] = (bands, done)
    def bands_ok(bands: list) -> bool:
        if len(bands) < 3 or bands[0][0] != 1:
            return False
        previous = 0
        for from_rank, to_rank, counters in bands:
            if from_rank <= previous or to_rank < from_rank:
                return False
            if counters[0] == 0 and counters[3] == 0:
                return False
            previous = to_rank
        return True

    failures += not step(
        "cs_gerBook_rankReward / limitRankReward answer rank bands with rewards",
        all(done and bands_ok(bands) for bands, done in boards.values())
        and boards["weekly"][0] != boards["limit"][0],
        f"weekly={boards['weekly']} limit={boards['limit']}")

    # 27h. cs_gerBook_ability (0x5AB2, empty payload) -> 0x5AB4, the 闪光能力 page.
    # sc_gerBook_ability @0x13cf3d4 reads `u16 n` then n rows of 11 bytes:
    #   u8 department (matched against the selected icon 1..8), u8 unused,
    #   u8 current type + u16 current value, u8 level,
    #   u8 next type + u16 next value, u8 progress
    # PM_LayerGerHandBookFlash::setInfo @0x169fe50 renders type 1 with
    # createWithFormat("%s%.1f%%", value * 0.01, des), so a level L department
    # prints L%. A level of 0 is the client's 未激活 branch and nextValue 0 is its
    # 满级 branch. The progress is how many spirits of that 系别 (general
    # .enchantType) the role has collected, i.e. the same rows the tabs count.
    def read_flash(rr):
        rows = []
        for _ in range(rr.u16()):
            rows.append({"dept": rr.u8(), "unused": rr.u8(), "type": rr.u8(),
                         "value": rr.u16(), "level": rr.u8(), "nextType": rr.u8(),
                         "nextValue": rr.u16(), "progress": rr.u8()})
        return rows, rr.pos == len(rr.data)

    flash, done_flash = read_flash(Reader(client.call(CMD_GER_BOOK_ABILITY).payload))
    # The starter is 妙蛙种子, whose general.enchantType is 3 (草系); its level 1
    # threshold in xml/ger_handbook_flash is 2, so one spirit is progress 1/2 at
    # level 0.
    starter_dept = next((row for row in flash if row["progress"] == 1), None)
    failures += not step(
        "cs_gerBook_ability answers one row per 系别 with the role's progress",
        done_flash
        and [row["dept"] for row in flash] == list(range(1, 9))
        and all(row["type"] == 1 and row["nextType"] == 1 for row in flash)
        and all(row["value"] == row["level"] * 100 for row in flash)
        and all(row["nextValue"] in (0, (row["level"] + 1) * 100) for row in flash)
        and sum(row["progress"] for row in flash) == self_row["score"]
        and starter_dept is not None and starter_dept["dept"] == 3
        and starter_dept["level"] == 0,
        f"rows={flash}")

    # 27i. Unlock pushes: a mail-delivered spirit lands in role->gers and pushes
    # 0x5AAC sc_gerBook_unlock (u16 n + n x row {u32 gerID, u16 rank, u32 time,
    # u16 source, u8 red}), a fresh 0x5AA3 for the open tab so the row appears
    # with its red dot, and 0x5AB5 sc_gerBook_ability_lv_up (one 10-byte
    # ability row) when the new spirit lifts a 系别 to the next flash level.
    # 2010 is a 2星 grass spirit (enchantType 3); the starter 5020 is also
    # grass, so adding it moves 草系 progress 1 -> 2 and level 0 -> 1.
    client.pushes.clear()
    initial_tab2 = Reader(client.call(CMD_GER_BOOK_INFO,
                                      struct.pack(">BB", 2, 1)).payload)
    initial_tab2.u8()
    initial_rows2 = [(initial_tab2.u32(), initial_tab2.u16(), initial_tab2.u32(),
                      initial_tab2.u16(), initial_tab2.u8())
                     for _ in range(initial_tab2.u16())]
    initial_tab2.u8()
    initial_red2 = [initial_tab2.u8() for _ in range(initial_tab2.u16())]
    unlock_mail = mail_grant(client, MAIL_BOX, MAIL_TID, "book unlock", 0, 0,
                             2010, 1)
    unlock_draw_status = mail_draw(client, unlock_mail)
    Reader(client.call(CMD_GER_BOOK_TASK).payload)  # flush queued pushes
    unlock_frames = [p for p in client.pushes
                     if p.cmd in (0x5AAC, 0x5AA3, 0x5AB5)]
    unlock_payload = next((p.payload for p in unlock_frames if p.cmd == 0x5AAC), b"")
    info_push_payload = next((p.payload for p in unlock_frames if p.cmd == 0x5AA3), b"")
    lvup_payload = next((p.payload for p in unlock_frames if p.cmd == 0x5AB5), b"")
    r = Reader(unlock_payload)
    unlock_rows = [(r.u32(), r.u16(), r.u32(), r.u16(), r.u8())
                   for _ in range(r.u16())]
    unlock_done = r.pos == len(r.data) and len(unlock_payload) > 0
    r = Reader(info_push_payload)
    info_push_echo = r.u8()
    info_push_rows = [(r.u32(), r.u16(), r.u32(), r.u16(), r.u8())
                      for _ in range(r.u16())]
    info_push_first = r.u8()
    info_push_red = [r.u8() for _ in range(r.u16())]
    info_push_done = r.pos == len(r.data) and len(info_push_payload) > 0
    r = Reader(lvup_payload)
    lvup_dept, lvup_unused, lvup_type, lvup_value, lvup_level, lvup_next_type,         lvup_next_value, lvup_progress = (r.u8(), r.u8(), r.u8(), r.u16(), r.u8(),
                                          r.u8(), r.u16(), r.u8())
    lvup_done = r.pos == len(r.data) and len(lvup_payload) > 0
    after_tab2 = Reader(client.call(CMD_GER_BOOK_INFO,
                                    struct.pack(">BB", 2, 1)).payload)
    after_tab2.u8()
    after_rows2 = [(after_tab2.u32(), after_tab2.u16(), after_tab2.u32(),
                    after_tab2.u16(), after_tab2.u8())
                   for _ in range(after_tab2.u16())]
    after_tab2.u8()
    after_red2 = [after_tab2.u8() for _ in range(after_tab2.u16())]
    failures += not step(
        "a new spirit pushes 0x5AAC unlock, refreshes 0x5AA3, and pushes 0x5AB5 lv-up",
        unlock_draw_status == 1
        and initial_rows2 == [] and initial_red2 == []
        and [p.cmd for p in unlock_frames] == [0x5AAC, 0x5AA3, 0x5AB5]
        and unlock_done
        and unlock_rows == [(2010, 0, 0, GER_BOOK_SOURCE_CREATED, 1)]
        and info_push_done and info_push_echo == 2 and info_push_first == 0
        and info_push_rows == [(2010, 0, 0, GER_BOOK_SOURCE_CREATED, 1)]
        and info_push_red == [2]
        and lvup_done and lvup_dept == 3 and lvup_unused == 0
        and lvup_type == 1 and lvup_value == 100 and lvup_level == 1
        and lvup_next_type == 1 and lvup_next_value == 200
        and lvup_progress == 2
        and after_rows2 == [(2010, 0, 0, GER_BOOK_SOURCE_CREATED, 1)]
        and after_red2 == [2],
        f"frames={[hex(p.cmd) for p in unlock_frames]} unlock={unlock_rows} "
        f"info={info_push_echo}/{info_push_rows}/{info_push_red}/{info_push_done} "
        f"lvup={(lvup_dept, lvup_unused, lvup_type, lvup_value, lvup_level, lvup_next_type, lvup_next_value, lvup_progress)}/{lvup_done} "
        f"after={after_rows2}/{after_red2}")

    # 28a. cs_home_info (0x5141, empty) -> 0x5142: `u8 stage`, `u16 n`, then
    # n x {u32 server build type, u32 curLevel, u32 maxLevel}, then
    # `u32 needDountyWinRate` (sc_home_info @0x13f5378). The client maps the type
    # with getLocalBuildTypeByServerBuildType and patches its own array, so the
    # ids have to be its 1..8. maxLevel is the number of `<build_level>` rows
    # xml/buildings_up_level gives that building (20 for all eight here).
    def read_home_info(rr):
        stage = rr.u8()
        builds = [{ "type": rr.u32(), "level": rr.u32(), "max": rr.u32()}
                  for _ in range(rr.u16())]
        win_rate = rr.u32()
        return stage, builds, win_rate, rr.pos == len(rr.data)

    stage, builds, win_rate, done_info = read_home_info(
        Reader(client.call(CMD_HOME_INFO).payload))
    failures += not step(
        "cs_home_info answers a stage and the eight 家园 buildings",
        done_info and stage >= 1
        and [b["type"] for b in builds] == list(range(1, 9))
        and all(b["max"] == 20 for b in builds)
        and all(0 <= b["level"] <= b["max"] for b in builds)
        and win_rate == 0,
        f"stage={stage} builds={builds} win_rate={win_rate}")

    # 28b. cs_home_build (0x5143, one u32 server build type) -> 0x5144:
    # `u8 result`; only result 1 is followed by `u16 n` + the changed rows
    # (sc_home_build @0x13f6xxx). Gold is the price: level N+1 costs
    # kHomeBuildGoldPerLevel * (N + 1), and each level is capped by maxLevel.
    mail_grant(client, MAIL_BOX, MAIL_TID, "home gold", 20007, 100000)
    mail_draw_all(client)
    before_build = role_snapshot(client)

    def home_build(server_type: int):
        rr = Reader(client.call(CMD_HOME_BUILD, struct.pack(">I", server_type)).payload)
        result = rr.u8()
        rows = []
        if result == 1:
            rows = [{"type": rr.u32(), "level": rr.u32(), "max": rr.u32()}
                    for _ in range(rr.u16())]
        return result, rows, rr.pos == len(rr.data)

    first, first_rows, first_done = home_build(HOME_BUILD_TEST_TYPE)
    after_first = role_snapshot(client)
    second, second_rows, second_done = home_build(HOME_BUILD_TEST_TYPE)
    after_second = role_snapshot(client)
    start_level = next(b["level"] for b in builds if b["type"] == HOME_BUILD_TEST_TYPE)
    failures += not step(
        "cs_home_build raises one level and takes its gold",
        first_done and first == 1 and second_done and second == 1
        and first_rows == [{"type": HOME_BUILD_TEST_TYPE,
                            "level": start_level + 1, "max": 20}]
        and second_rows == [{"type": HOME_BUILD_TEST_TYPE,
                             "level": start_level + 2, "max": 20}]
        and after_first["coin"] == before_build["coin"] - HOME_BUILD_GOLD_PER_LEVEL
                                         * (start_level + 1)
        and after_second["coin"] == after_first["coin"] - HOME_BUILD_GOLD_PER_LEVEL
                                          * (start_level + 2),
        f"first={first}/{first_rows} second={second}/{second_rows} "
        f"coin {before_build['coin']} -> {after_first['coin']} -> {after_second['coin']}")

    stage2, builds2, _, done_info2 = read_home_info(
        Reader(client.call(CMD_HOME_INFO).payload))
    kept = next(b for b in builds2 if b["type"] == HOME_BUILD_TEST_TYPE)
    failures += not step(
        "cs_home_info reports the level cs_home_build just paid for",
        done_info2 and kept["level"] == start_level + 2 and kept["max"] == 20,
        f"type={HOME_BUILD_TEST_TYPE} building={kept}")

    # 28c. cs_homestead_get_info (0x4eed, empty) -> 0x4eee
    # (sc_homestead_get_info @0x13f02fc). The body is
    # PM_HomeSteadInformation::read @0x13f8f48 -- string roleName, u8 level, u8, u32,
    # u8, u16, u64 monsterUID, u16, u16, u32, u32 -- followed by
    # PM_HomeSteadData::read's `u16 n` and n machine rows. A machine row is
    # PM_HomeSteadMachine::read's `u8 number` plus update @0x13f8bd8's seven fields
    # (u16 seed, u32 end, u32 harvest, u32 addEnergy, u32 addEnergyStop,
    # u8 productTimes, u32 start), i.e. 24 bytes.
    def read_homestead_info_rows() -> tuple[str, int, list[dict], bool]:
        rr = Reader(client.call(CMD_HOMESTEAD_INFO).payload)
        name = rr.string()
        energy = rr.u8()   # +0x20 energyTimes, see the comment above
        rr.u8(); rr.u32(); rr.u8(); rr.u16(); rr.u64()
        rr.u16(); rr.u16(); rr.u32(); rr.u32()
        machines = []
        for _ in range(rr.u16()):
            row = {"number": rr.u8(), "seed": rr.u16(), "end": rr.u32(),
                   "harvest": rr.u32(), "addEnergy": rr.u32(),
                   "addEnergyStop": rr.u32(), "productTimes": rr.u8(),
                   "start": rr.u32()}
            machines.append(row)
        return name, energy, machines, rr.pos == len(rr.data)

    def read_homestead_info():
        name, energy, machines, done = read_homestead_info_rows()
        return name, energy, machines, done

    hh_name, hh_energy, hh_machines, done_hh = read_homestead_info()
    failures += not step(
        "cs_homestead_get_info answers the role and its unlocked plot",
        done_hh and hh_name == account and hh_energy == HOME_ENERGY_PER_DAY
        and [m["number"] for m in hh_machines] == [1]
        and all(m["seed"] == 0 and m["end"] == 0 and m["start"] == 0
                and m["harvest"] == 0 and m["productTimes"] == 0
                for m in hh_machines),
        f"name={hh_name!r} energy={hh_energy} machines={hh_machines}")

    # 28d. cs_homestead_seeding (0x4ef7, `u8 machine, u16 seed item`) -> 0x4ef8.
    # updateMachineWithSerBuffer @0x16f7314 reads exactly one machine row (no count),
    # so the reply is 24 bytes. The seed has to be a bag item from xml/homeland's
    # Seeds list (30005/30010/30013/30014/30015) and it is consumed on success.
    mail_grant(client, MAIL_BOX, MAIL_TID, "home seeds", HOME_SEED_ITEM, 3)
    mail_draw_all(client)

    def seeds_in_bag() -> int:
        return sum(count for item_id, count in bag_items(client)
                   if item_id == HOME_SEED_ITEM)

    bag_before = seeds_in_bag()

    def read_machine_row(cmd: int, payload: bytes = b"", reward: bool = False) -> dict:
        rr = Reader(client.call(cmd, payload).payload)
        row = {"number": rr.u8(), "seed": rr.u16(), "end": rr.u32(),
               "harvest": rr.u32(), "addEnergy": rr.u32(),
               "addEnergyStop": rr.u32(), "productTimes": rr.u8(),
               "start": rr.u32()}
        if reward:
            row["reward"] = {"type": rr.u8(), "amount": rr.u32()}
        row["done"] = rr.pos == len(rr.data)
        return row

    client.pushes.clear()
    planted = read_machine_row(CMD_HOMESTEAD_SEEDING,
                               struct.pack(">BH", 1, HOME_SEED_ITEM))
    bag_after = seeds_in_bag()
    home_notify = task_notify_rows(client)
    home_info, home_info_done = task_info(client)
    home_rows = {tid: (st, val) for section in home_info
                 for tid, st, val in section}
    home_task_ids = sorted(tid for tid, row in task_table().items()
                           if row["type"] == 2 and row["condition"][0] == 600)
    drain_pushes(client)
    failures += not step(
        "cs_homestead_seeding plants a seed and consumes it",
        planted["done"] and planted["number"] == 1
        and planted["seed"] == HOME_SEED_ITEM and planted["productTimes"] == 1
        and planted["harvest"] > 0
        and planted["end"] - planted["start"] == HOME_SEED_RIPE_SECONDS
        and bag_after == bag_before - 1,
        f"row={planted} seeds {bag_before} -> {bag_after}")
    failures += not step(
        "homestead planting bumps role_daily 27 and opens the 600 daily rows",
        len(home_task_ids) == 3
        and all(home_notify.get(tid) == (3, 1) for tid in home_task_ids)
        and home_info_done
        and all(home_rows.get(tid) == (3, 1) for tid in home_task_ids),
        f"ids={home_task_ids} notify={home_notify} rows="
        f"{ {tid: home_rows.get(tid) for tid in home_task_ids} }")

    _, _, hh_machines2, done_hh2 = read_homestead_info()
    planted_in_info = next((m for m in hh_machines2 if m["number"] == 1), None)
    failures += not step(
        "cs_homestead_get_info reports the plot that was just seeded",
        done_hh2 and planted_in_info
        == {k: v for k, v in planted.items() if k != "done"},
        f"row={planted_in_info} expected={planted}")

    # A second seed on a busy plot is refused: the reply repeats the current row
    # instead of overwriting the growing one.
    refused = read_machine_row(CMD_HOMESTEAD_SEEDING,
                               struct.pack(">BH", 1, HOME_SEED_ITEM))
    failures += not step(
        "cs_homestead_seeding refuses a plot that is already growing",
        refused["done"] and refused["seed"] == HOME_SEED_ITEM
        and refused["end"] == planted["end"] and seeds_in_bag() == bag_after,
        f"row={refused} seeds={seeds_in_bag()}")

    # 28e. cs_homestead_harvest (0x4ef5, `u8 machine`) -> 0x4ef6 is one machine row
    # and then a PM_RewardView::readRewardTemplateValue block, which this server
    # leaves empty (the client's reader bails out on a failed ReadUINT8). An
    # unripe plot is refused, and cs_homestead_uproot_seed (0x4ef3, `u8 machine`)
    # -> 0x4ef4 clears it without paying anything.
    early = read_machine_row(CMD_HOMESTEAD_HARVEST, struct.pack(">B", 1), reward=True)
    failures += not step(
        "cs_homestead_harvest refuses a plot that is not ripe yet",
        early["done"] and early["seed"] == HOME_SEED_ITEM
        and early["end"] == planted["end"] and early["harvest"] == planted["harvest"]
        and early["reward"] == {"type": 1, "amount": 0},
        f"row={early}")

    uprooted = read_machine_row(CMD_HOMESTEAD_UPROOT, struct.pack(">B", 1))
    _, _, hh_machines3, done_hh3 = read_homestead_info()
    emptied = next((m for m in hh_machines3 if m["number"] == 1), None)
    failures += not step(
        "cs_homestead_uproot_seed empties the plot and get_info follows",
        uprooted["done"] and uprooted["seed"] == 0 and uprooted["end"] == 0
        and uprooted["harvest"] == 0 and uprooted["productTimes"] == 0
        and done_hh3 and emptied is not None and emptied["seed"] == 0
        and emptied["end"] == 0,
        f"uproot={uprooted} info={emptied}")

    # 28e'. cs_homestead_addenergy (0x4eff, `u32 ownerRoleID, u8 machineNumber`) ->
    # 0x4f00 (sc_homestead_addenergy @0x13f0818): u32 roleID echo (the parser ignores
    # the whole frame when it does not match the homestead owner), u8 machineNumber,
    # u8 energyTimes, u32 addEnergy, u32 addEnergyStop. 加能量 is a **yield bonus in
    # percent**, not a timer: PM_LayerMachineInformation::updateMonster renders
    # getAddEnergy as "%d%%" and folds it into the harvest. The information block's
    # first u8 is that energyTimes counter (getEnergyTimes/setEnergyTimes @0x13f9xxx),
    # which is why 28c now reads it as energy instead of a role level.
    replanted = read_machine_row(CMD_HOMESTEAD_SEEDING,
                                struct.pack(">BH", 1, HOME_SEED_ITEM))
    _, hh_energy0, _, done_he0 = read_homestead_info_rows()
    failures += not step(
        "cs_homestead_get_info reports energyTimes = 3 before any add-energy",
        done_he0 and hh_energy0 == HOME_ENERGY_PER_DAY
        and replanted["done"] and replanted["seed"] == HOME_SEED_ITEM,
        f"energy={hh_energy0} row={replanted}")

    def read_add_energy(owner: int, number: int) -> dict:
        rr = Reader(client.call(CMD_HOMESTEAD_ADD_ENERGY,
                                struct.pack(">IB", owner, number)).payload)
        row = {"role": rr.u32(), "number": rr.u8(), "energy": rr.u8(),
               "addEnergy": rr.u32(), "addEnergyStop": rr.u32()}
        row["rewards"] = rr.u16()
        for _ in range(row["rewards"]):
            rr.u8(); rr.u32()
        row["done"] = rr.pos == len(rr.data)
        return row

    added = read_add_energy(role_id, 1)
    failures += not step(
        "cs_homestead_addenergy raises the plot's harvest bonus and spends one add",
        added["done"] and added["role"] == role_id and added["number"] == 1
        and added["addEnergy"] == HOME_ENERGY_PERCENT
        and added["addEnergyStop"] > int(time.time())
        and added["energy"] == HOME_ENERGY_PER_DAY - 1,
        f"add={added}")

    # The same machine refuses the next add until the cooldown runs out
    # (canAddEnergy @0x13f8a54 wants `addEnergyStop < now`).
    added_again = read_add_energy(role_id, 1)
    failures += not step(
        "a second add-energy inside the cooldown changes nothing",
        added_again["done"] and added_again["addEnergy"] == added["addEnergy"]
        and added_again["addEnergyStop"] == added["addEnergyStop"]
        and added_again["energy"] == added["energy"],
        f"again={added_again}")

    # An unknown owner id answers the empty machine row without touching the
    # actor's quota (ResolveHomeRole returns null and no plot can accept the add).
    foreign = read_add_energy(role_id + 0x100000, 1)
    failures += not step(
        "add-energy for an unknown homestead answers the empty machine row",
        foreign["done"] and foreign["addEnergy"] == 0
        and foreign["addEnergyStop"] == 0 and foreign["rewards"] == 0
        and foreign["energy"] == added["energy"],
        f"foreign={foreign}")

    _, _, hh_machines4, done_hh4 = read_homestead_info()
    energised = next((m for m in hh_machines4 if m["number"] == 1), None)
    failures += not step(
        "the plot's bonus and cooldown are what get_info reports",
        done_hh4 and energised is not None
        and energised["addEnergy"] == HOME_ENERGY_PERCENT
        and energised["addEnergyStop"] == added["addEnergyStop"],
        f"row={energised} add={added}")

    # 28f'. cs_homestead_get_log (0x4f02, empty) -> 0x4f03: `u16 n` and then n x
    # PM_HomeSteadLog::read @0x13f99c4 -- string roleName, u8 type, u8 mark,
    # string target, u8 machineNumber, u32 triggerTime. This server keeps a ring of
    # kHomeLogMaxRows per role, so the rows are the four things this run did to plot
    # 1 in order: plant / uproot / plant / add-energy.
    def read_home_log() -> tuple[list[dict], bool]:
        rr = Reader(client.call(CMD_HOMESTEAD_GET_LOG).payload)
        rows = []
        for _ in range(rr.u16()):
            rows.append({"role": rr.string(), "type": rr.u8(), "mark": rr.u8(),
                         "target": rr.string(), "machine": rr.u8(),
                         "time": rr.u32()})
        return rows, rr.pos == len(rr.data)

    home_log, done_log = read_home_log()
    failures += not step(
        "cs_homestead_get_log replays the plant/uproot/plant/energy trail",
        done_log and len(home_log) == 4
        and [row["type"] for row in home_log] == [HOME_LOG_OTHER] * 4
        and all(row["role"] == account and row["machine"] == 1 for row in home_log)
        and home_log[0]["target"] == str(HOME_SEED_ITEM)
        and home_log[1]["target"] == "" and home_log[2]["target"] == str(HOME_SEED_ITEM)
        and home_log[3]["target"] == ""
        and all(home_log[i]["time"] <= home_log[i + 1]["time"] for i in range(3)),
        f"rows={home_log}")

    # 28f''. 家园收尾 (A10-A14): the reward template just checked on a refused
    # harvest, then friend home / unlock / guardian+mating / compose. A fresh
    # helper role supplies the level-1 and friend-home side of the checks.
    def read_info_block(rr: "Reader") -> dict:
        return {"name": rr.string(), "energy": rr.u8(), "matingTimes": rr.u8(),
                "matingCool": rr.u32(), "matingAdd": rr.u8(),
                "monsterType": rr.u16(), "monsterUID": rr.u64(),
                "monsterQuality": rr.u16(), "monsterLevel": rr.u16(),
                "refresh": rr.u32(), "skin": rr.u32()}

    def read_machine_from(rr: "Reader") -> dict:
        return {"number": rr.u8(), "seed": rr.u16(), "end": rr.u32(),
                "harvest": rr.u32(), "addEnergy": rr.u32(),
                "addEnergyStop": rr.u32(), "productTimes": rr.u8(),
                "start": rr.u32()}

    def read_home_full(target: "Client") -> tuple[dict, list[dict], bool]:
        rr = Reader(target.call(CMD_HOMESTEAD_INFO).payload)
        info = read_info_block(rr)
        machines = [read_machine_from(rr) for _ in range(rr.u16())]
        return info, machines, rr.pos == len(rr.data)

    def read_friend_info(role_id: int) -> tuple[int, dict, list[dict], bool]:
        rr = Reader(client.call(CMD_HOMESTEAD_FRIEND_INFO,
                                struct.pack(">I", role_id)).payload)
        seen = rr.u32()
        info = read_info_block(rr)
        machines = [read_machine_from(rr) for _ in range(rr.u16())]
        return seen, info, machines, rr.pos == len(rr.data)

    def read_log_row(rr: "Reader") -> dict:
        return {"role": rr.string(), "type": rr.u8(), "mark": rr.u8(),
                "target": rr.string(), "machine": rr.u8(), "time": rr.u32()}

    def read_friend_log(role_id: int) -> tuple[int, list[dict], bool]:
        rr = Reader(client.call(CMD_HOMESTEAD_FRIEND_LOG,
                                struct.pack(">I", role_id)).payload)
        seen = rr.u32()
        rows = [read_log_row(rr) for _ in range(rr.u16())]
        return seen, rows, rr.pos == len(rr.data)

    def read_gers(target: "Client") -> tuple[list[dict], bool]:
        rr = Reader(target.call(CMD_GER_INFO).payload)
        rr.u16(); rr.u16()
        recs = [read_ger_record(rr) for _ in range(rr.u16())]
        return recs, rr.pos == len(rr.data)

    def pop_homestead_errors(target: "Client") -> list[int]:
        target.call(CMD_VERSION)  # flush frames that arrived behind the reply
        errors = []
        keep = []
        for frame in target.pushes:
            if frame.cmd == SC_HOMESTEAD_ERROR:
                errors.append(Reader(frame.payload).u8())
            else:
                keep.append(frame)
        target.pushes = keep
        return errors

    friend_account = account + "_h"
    friend = login_extra(friend_account)
    friend_id = friend.role_uid
    friend_gers, friend_gers_done = read_gers(friend)
    friend_ger = friend_gers[0]

    # A12 pre-step: PM_LayerHomeLandMain's side arrows call cs_home_get_friend
    # 0x5149 and cs_home_cirrus_info 0x5152 before goFriendStead sends 0x4eef.
    # 0x514a carries the target's eight building rows and level; the cirrus model
    # answers the empty mode (u32 0, u16 0).
    rr = Reader(client.call(CMD_HOME_GET_FRIEND,
                            struct.pack(">I", friend_id)).payload)
    friend_build_stage = rr.u8()
    friend_builds = [{"type": rr.u32(), "level": rr.u32(), "max": rr.u32()}
                     for _ in range(rr.u16())]
    friend_level = rr.u32()
    friend_build_done = rr.pos == len(rr.data)
    friend_cirrus_flag, friend_cirrus_rows, friend_cirrus_done = home_cirrus_info(
        client, friend_id)
    failures += not step(
        "cs_home_get_friend answers the friend's buildings/level and cirrus flag "
        "1 carries the eight empty rows",
        friend_build_done and friend_build_stage == 1
        and [b["type"] for b in friend_builds] == list(range(1, 9))
        and all(b["level"] == 0 and b["max"] == 20 for b in friend_builds)
        and friend_level == 1 and friend_cirrus_done
        and friend_cirrus_flag == 1
        and [row["cirrus_index"] for row in friend_cirrus_rows] == list(range(1, 9))
        and all(row["is_win"] == 0 and row["timestamp"] == 0
                and row["ger_id"] == 0 and row["cost_type"] == 0
                for row in friend_cirrus_rows),
        f"stage={friend_build_stage} builds={friend_builds} level={friend_level} "
        f"cirrus={friend_cirrus_flag}/{len(friend_cirrus_rows)}/{friend_cirrus_done}")

    # A11: unlock gate. The helper is level 1 and owns plot 1 only, so plot 2
    # matches needLevel 40 and is refused with the 0x4eec toast; plot 1 already
    # unlocked is refused too. get_info keeps only the unlocked prefix.
    friend.pushes.clear()
    rr = Reader(friend.call(CMD_HOMESTEAD_UNLOCK_MACHINE, bytes([2])).payload)
    unlock_row2 = read_machine_from(rr)
    unlock_done2 = rr.pos == len(rr.data)
    unlock_errs2 = pop_homestead_errors(friend)
    friend.pushes.clear()
    rr = Reader(friend.call(CMD_HOMESTEAD_UNLOCK_MACHINE, bytes([1])).payload)
    unlock_row1 = read_machine_from(rr)
    unlock_done1 = rr.pos == len(rr.data)
    unlock_errs1 = pop_homestead_errors(friend)
    friend_home_info, friend_home_machines, friend_home_done = read_home_full(friend)
    failures += not step(
        "cs_homestead_unlock_machine gates by level/order and get_info lists unlocked rows",
        unlock_done2 and unlock_row2["number"] == 2 and unlock_row2["seed"] == 0
        and unlock_errs2 == [HOME_ERR_LEVEL]
        and unlock_done1 and unlock_row1["number"] == 1 and unlock_row1["seed"] == 0
        and unlock_errs1 == [HOME_ERR_ALREADY_UNLOCKED]
        and friend_home_done and [m["number"] for m in friend_home_machines] == [1]
        and friend_home_info["name"] == friend_account,
        f"row2={unlock_row2} errs2={unlock_errs2} row1={unlock_row1} "
        f"errs1={unlock_errs1} info={friend_home_info} machines={friend_home_machines}")

    # A12: friend info before a guardian/seed is a real role record with plot 1.
    seen_id, f_info0, f_machines0, f_done0 = read_friend_info(friend_id)
    failures += not step(
        "cs_homestead_get_friend_info reads a friend's own role and plot prefix",
        f_done0 and seen_id == friend_id and f_info0["name"] == friend_account
        and f_info0["energy"] == HOME_ENERGY_PER_DAY
        and f_info0["matingTimes"] == 0 and f_info0["matingCool"] == 0
        and f_info0["matingAdd"] == 0 and f_info0["monsterType"] == 0
        and f_info0["monsterUID"] == 0 and f_info0["monsterQuality"] == 0
        and f_info0["monsterLevel"] == 0
        and [m["number"] for m in f_machines0] == [1]
        and f_machines0[0]["seed"] == 0,
        f"id={seen_id}/{friend_id} info={f_info0} machines={f_machines0}")

    # A14: change_ger on the helper (online) then an invalid uid to check the
    # 0x4eec path and the 0x4f07 friend-sync push.
    friend.pushes.clear()
    rr = Reader(friend.call(CMD_HOMESTEAD_CHANGE_GER,
                            struct.pack(">Q", friend_ger["ger_id"])).payload)
    changed_uid = rr.u64()
    changed_done = rr.pos == len(rr.data)
    friend.pushes.clear()
    rr = Reader(friend.call(CMD_HOMESTEAD_CHANGE_GER,
                            struct.pack(">Q", 0xDEADBEEF)).payload)
    bad_change_echo = rr.u64()
    bad_change_done = rr.pos == len(rr.data)
    bad_change_errs = pop_homestead_errors(friend)
    sync_ger_frame = next((p for p in friend.pushes
                           if p.cmd == SC_HOMESTEAD_SYNC_GER), None)
    sync_ger = None
    if sync_ger_frame is not None:
        sr = Reader(sync_ger_frame.payload)
        sync_ger = {"role": sr.u32(), "type": sr.u32(), "star": sr.u16(),
                    "skin": sr.u32()}
    failures += not step(
        "cs_homestead_change_ger places a spirit, toasts a bad uid and pushes 0x4f07",
        changed_done and changed_uid == friend_ger["ger_id"]
        and bad_change_done and bad_change_echo == friend_ger["ger_id"]
        and bad_change_errs == [HOME_ERR_BAD_GER]
        and sync_ger == {"role": friend_id, "type": friend_ger["type_id"],
                         "star": friend_ger["star"], "skin": 0},
        f"changed={changed_uid}/{changed_done} bad={bad_change_echo}/{bad_change_errs} "
        f"sync={sync_ger} ger={friend_ger}")

    # Friend home now carries the guardian, then helper plants plot 1 so main can
    # add energy to an offline friend's plot and read the two-row friend log.
    mail_grant(friend, MAIL_BOX, MAIL_TID, "friend seed", HOME_SEED_ITEM, 1)
    mail_draw_all(friend)
    rr = Reader(friend.call(CMD_HOMESTEAD_SEEDING,
                            struct.pack(">BH", 1, HOME_SEED_ITEM)).payload)
    friend_planted = read_machine_from(rr)
    friend_planted_done = rr.pos == len(rr.data)
    seen_id, f_info1, f_machines1, f_done1 = read_friend_info(friend_id)
    failures += not step(
        "friend info carries the placed guardian and the planted plot",
        f_done1 and seen_id == friend_id
        and f_info1["monsterType"] == friend_ger["type_id"]
        and f_info1["monsterUID"] == friend_ger["ger_id"]
        and f_info1["monsterQuality"] == friend_ger["star"]
        and f_info1["monsterLevel"] == friend_ger["level"]
        and friend_planted_done and friend_planted["seed"] == HOME_SEED_ITEM
        and len(f_machines1) == 1 and f_machines1[0]["seed"] == HOME_SEED_ITEM
        and f_machines1[0]["productTimes"] == 1,
        f"info={f_info1} planted={friend_planted} machines={f_machines1}")

    main_info_before, _, main_info_done = read_home_full(client)
    friend_added = read_add_energy(friend_id, 1)
    failures += not step(
        "add-energy on a friend's plot spends the actor's quota and logs the actor",
        main_info_done and friend_added["done"] and friend_added["role"] == friend_id
        and friend_added["number"] == 1
        and friend_added["energy"] == main_info_before["energy"] - 1
        and friend_added["addEnergy"] == HOME_ENERGY_PERCENT
        and friend_added["addEnergyStop"] > int(time.time())
        and friend_added["rewards"] == 0,
        f"main={main_info_before} added={friend_added}")

    friend_log_seen, friend_log_rows, friend_log_done = read_friend_log(friend_id)
    failures += not step(
        "cs_homestead_get_friend_log lists the owner's plant and the visitor's add",
        friend_log_done and friend_log_seen == friend_id
        and len(friend_log_rows) == 2
        and friend_log_rows[0]["role"] == friend_account
        and friend_log_rows[0]["type"] == HOME_LOG_OTHER
        and friend_log_rows[0]["target"] == str(HOME_SEED_ITEM)
        and friend_log_rows[0]["machine"] == 1
        and friend_log_rows[1]["role"] == account
        and friend_log_rows[1]["type"] == HOME_LOG_OTHER
        and friend_log_rows[1]["target"] == ""
        and friend_log_rows[1]["machine"] == 1
        and friend_log_rows[0]["time"] <= friend_log_rows[1]["time"],
        f"seen={friend_log_seen} rows={friend_log_rows}")

    _, f_info2, f_machines2, f_done2 = read_friend_info(friend_id)
    failures += not step(
        "friend info reflects the energy bonus and the target keeps its own quota",
        f_done2 and f_info2["energy"] == HOME_ENERGY_PER_DAY
        and len(f_machines2) == 1
        and f_machines2[0]["addEnergy"] == HOME_ENERGY_PERCENT
        and f_machines2[0]["addEnergyStop"] == friend_added["addEnergyStop"],
        f"info={f_info2} machines={f_machines2} added={friend_added}")

    # The helper role is now closed so A14 mating has to load it through
    # Repository::LoadRoleById from the database (offline friend path).
    friend.close()

    # A13: compose list and both recipe families. The catalog is the 36 xml rows
    # whose target exists in xml/item/item + xml/general, plus the 28 mega pairs.
    rr = Reader(client.call(CMD_HOMESTEAD_COMPOSE_LIST).payload)
    compose_rows = [{"cost": rr.u16(), "need": rr.u16(), "get": rr.u16(),
                     "target": rr.u16()} for _ in range(rr.u16())]
    compose_list_done = rr.pos == len(rr.data)
    item_meta = box_item_meta()
    by_cost = {row["cost"]: row for row in compose_rows}
    failures += not step(
        "cs_homestead_compose_list answers the 64 item-backed recipes",
        compose_list_done and len(compose_rows) == 64
        and len(by_cost) == 64
        and by_cost.get(4501) == {"cost": 4501, "need": 40, "get": 1, "target": 5010}
        and by_cost.get(7210) == {"cost": 7210, "need": 80, "get": 1, "target": 7010}
        and by_cost.get(7801) == {"cost": 7801, "need": 80, "get": 1, "target": 7501}
        and all(row["cost"] in item_meta and row["target"] in item_meta
                for row in compose_rows),
        f"done={compose_list_done} rows={len(compose_rows)} "
        f"4501={by_cost.get(4501)} 7210={by_cost.get(7210)} 7801={by_cost.get(7801)}")

    mail_grant(client, MAIL_BOX, MAIL_TID, "compose 4501", 4501, 40)
    mail_grant(client, MAIL_BOX, MAIL_TID, "compose mega", 7210, 80)
    mail_draw_all(client)
    bag_compose0 = dict(bag_items(client))
    gers_compose0, _ = read_gers(client)
    gers_compose0_ids = {rec["ger_id"] for rec in gers_compose0}

    def compose(cost: int, num: int) -> tuple[int, bool]:
        rr = Reader(client.call(CMD_HOMESTEAD_COMPOSE,
                                struct.pack(">HH", cost, num)).payload)
        return rr.u8(), rr.pos == len(rr.data)

    short_status, short_done = compose(4501, 2)
    unknown_status, unknown_done = compose(9999, 1)
    bag_compose1 = dict(bag_items(client))
    mega_status, mega_done = compose(7210, 1)
    bag_compose2 = dict(bag_items(client))
    ger_status, ger_done = compose(4501, 1)
    bag_compose3 = dict(bag_items(client))
    gers_compose3, gers_compose3_done = read_gers(client)
    added_gers = [rec for rec in gers_compose3 if rec["ger_id"] not in gers_compose0_ids]
    general_star = box_general_meta().get(5010, (0, 0))[0]
    failures += not step(
        "cs_homestead_compose pays mega fragments into items and ger fragments into spirits",
        short_done and short_status == 1
        and unknown_done and unknown_status == 2
        and bag_compose1 == bag_compose0
        and mega_done and mega_status == 0
        and bag_compose2.get(7210, 0) == bag_compose0.get(7210, 0) - 80
        and bag_compose2.get(7010, 0) == bag_compose0.get(7010, 0) + 1
        and ger_done and ger_status == 0
        and bag_compose3.get(4501, 0) == bag_compose2.get(4501, 0) - 40
        and gers_compose3_done and len(added_gers) == 1
        and added_gers[0]["type_id"] == 5010
        and added_gers[0]["star"] == general_star,
        f"short={short_status}/{short_done} unknown={unknown_status}/{unknown_done} "
        f"mega={mega_status} bag2={bag_compose2.get(7210)}/{bag_compose2.get(7010)} "
        f"ger={ger_status} bag3={bag_compose3.get(4501)} added={added_gers} "
        f"star={general_star}")

    # A14: main places its own guardian, mates with the now-offline friend's
    # guardian, then a second request inside the cooldown is refused with 0x4eec.
    main_gers, main_gers_done = read_gers(client)
    main_ger = main_gers[0]
    client.pushes.clear()
    rr = Reader(client.call(CMD_HOMESTEAD_CHANGE_GER,
                            struct.pack(">Q", main_ger["ger_id"])).payload)
    main_guardian_uid = rr.u64()
    main_guardian_done = rr.pos == len(rr.data)
    main_home_info, _, main_home_done = read_home_full(client)
    failures += not step(
        "cs_homestead_change_ger places main's guardian in get_info",
        main_gers_done and main_guardian_done
        and main_guardian_uid == main_ger["ger_id"]
        and main_home_done
        and main_home_info["monsterType"] == main_ger["type_id"]
        and main_home_info["monsterUID"] == main_ger["ger_id"]
        and main_home_info["monsterQuality"] == main_ger["star"]
        and main_home_info["monsterLevel"] == main_ger["level"],
        f"echo={main_guardian_uid} chosen={main_ger} info={main_home_info}")

    client.pushes.clear()
    rr = Reader(client.call(CMD_HOMESTEAD_MATING,
                            struct.pack(">I", friend_id)).payload)
    mating_times = rr.u8()
    mating_rewards = rr.u16()
    for _ in range(mating_rewards):
        rr.u8(); rr.u32()
    mating_target = rr.u32()
    mating_cool = rr.u32()
    mating_add = rr.u8()
    mating_done = rr.pos == len(rr.data)
    main_mated_info, _, main_mated_done = read_home_full(client)
    _, friend_after_mating, friend_mated_machines, friend_mated_done = read_friend_info(friend_id)
    failures += not step(
        "cs_homestead_mating sets the friend's cooldown/add and increments self times",
        mating_done and mating_times == 1 and mating_rewards == 0
        and mating_target == friend_id and mating_cool > int(time.time())
        and mating_add == HOME_MATING_ADD
        and main_mated_done and main_mated_info["matingTimes"] == 1
        and main_mated_info["matingCool"] == 0 and main_mated_info["matingAdd"] == 0
        and friend_mated_done and friend_after_mating["matingTimes"] == 0
        and friend_after_mating["matingCool"] == mating_cool
        and friend_after_mating["matingAdd"] == HOME_MATING_ADD
        and friend_mated_machines[0]["addEnergy"] == HOME_ENERGY_PERCENT,
        f"reply times={mating_times} target={mating_target} cool={mating_cool} "
        f"add={mating_add} main={main_mated_info} friend={friend_after_mating} "
        f"machines={friend_mated_machines}")

    client.pushes.clear()
    rr = Reader(client.call(CMD_HOMESTEAD_MATING,
                            struct.pack(">I", friend_id)).payload)
    again_times = rr.u8()
    again_rewards = rr.u16()
    for _ in range(again_rewards):
        rr.u8(); rr.u32()
    again_target = rr.u32()
    again_cool = rr.u32()
    again_add = rr.u8()
    again_done = rr.pos == len(rr.data)
    cooldown_errs = pop_homestead_errors(client)
    main_again_info, _, main_again_done = read_home_full(client)
    failures += not step(
        "a second mating inside the cooldown is refused with 0x4eec and no state change",
        again_done and again_times == 1 and again_rewards == 0
        and again_target == friend_id and again_cool == mating_cool
        and again_add == mating_add and cooldown_errs == [HOME_ERR_COOLING]
        and main_again_done and main_again_info["matingTimes"] == 1,
        f"reply times={again_times} target={again_target} cool={again_cool} "
        f"add={again_add} errs={cooldown_errs} main={main_again_info}")

    # 28f. cs_carlos_relic_info (0x3a0f, empty) -> 0x3a10
    # (sc_carlos_relic_info @0x13699d0): u16 canBattleTime, u32 buyNeedGold,
    # u32 buyLeft, u8 status, u16 planeLevel, u8 rank, then THREE parallel lists
    # over the same PM_DragonReward array -- names (strings), gold prices (u32) and
    # isBuyable (u8) -- and finally u8 punishState + u32 punishTime. The rank byte
    # is read once, before the lists, so every box is painted the same colour.
    def read_dragon_info():
        rr = Reader(client.call(CMD_DRAGON_INFO).payload)
        info = {"battles": rr.u16(), "buyGold": rr.u32(), "buyLeft": rr.u32(),
                "status": rr.u8(), "plane": rr.u16(), "rank": rr.u8()}
        info["names"] = [rr.string() for _ in range(rr.u16())]
        info["costs"] = [rr.u32() for _ in range(rr.u16())]
        info["buyable"] = [rr.u8() for _ in range(rr.u16())]
        info["punishState"] = rr.u8()
        info["punishTime"] = rr.u32()
        return info, rr.pos == len(rr.data)

    dragon_info, done_di = read_dragon_info()
    box_table = dragon_boxes()[:DRAGON_BOX_SLOTS]
    failures += not step(
        "cs_carlos_relic_info answers the challenge ladder and the three 龙穴 boxes",
        done_di and dragon_info["battles"] == DRAGON_BATTLES_PER_DAY
        and dragon_info["buyGold"] == DRAGON_BUY_GOLD
        and dragon_info["buyLeft"] == DRAGON_BUY_MAX
        and dragon_info["status"] == 0 and dragon_info["plane"] == 1
        and dragon_info["rank"] == DRAGON_BOX_RANK
        and dragon_info["names"] == [name for _, name, _ in box_table]
        and dragon_info["costs"] == list(DRAGON_BOX_GOLD)
        and dragon_info["buyable"] == [1] * DRAGON_BOX_SLOTS
        and dragon_info["punishState"] == 0 and dragon_info["punishTime"] == 0,
        f"info={dragon_info} table={box_table}")

    # 28g. cs_carlos_relic_war_base_info (0x3a11, empty) -> 0x3a12
    # (sc_carlos_relic_war_base_info @0x136c970): u8 status, u32 endTime, then three
    # lists (islands / aircraft / damage ranking) and u32 bigBossEndTimeLong,
    # u16 attack, u16 damage. An island row is PM_Dragon_island::update @0x13691b8:
    # u32 targID, u32 islandState, u8 natureType, u64 maxHp, u64 nowHp, u16 posX,
    # u16 posY (29 bytes); a ranking row is PM_Dragon_Role::update: u32 roleID,
    # u32 serverID, u128 fightPower, u16 level, u8 isMale, u8 title, u32 head,
    # u64 damageScore (40 bytes). `natureType` has to stay 1..20 because the layer
    # indexes its own slots with nature-1 and its CCB placeholders with
    # nature+61000.
    def read_dragon_craft_row(rr):
        row = {"roleID": rr.u32(), "serverID": rr.u32(),
               "startX": rr.u16(), "startY": rr.u16(),
               "endX": rr.u16(), "endY": rr.u16(),
               "fly": rr.u8(), "type": rr.u8(), "target": rr.u8(),
               "blood": rr.u8(), "rebornSec": rr.u32(), "name": rr.string(),
               "startSec": rr.u32(), "power": rr.u128(), "level": rr.u16(),
               "speed": rr.u16()}
        row["skills"] = [(rr.u32(), rr.u32()) for _ in range(rr.u16())]
        return row

    def read_dragon_war():
        rr = Reader(client.call(CMD_DRAGON_WAR_INFO).payload)
        war = {"status": rr.u8(), "end": rr.u32()}
        war["islands"] = [{"targID": rr.u32(), "state": rr.u32(), "nature": rr.u8(),
                           "maxHp": rr.u64(), "nowHp": rr.u64(),
                           "posX": rr.u16(), "posY": rr.u16()}
                          for _ in range(rr.u16())]
        war["crafts"] = [read_dragon_craft_row(rr) for _ in range(rr.u16())]
        war["roles"] = [{"roleID": rr.u32(), "serverID": rr.u32(),
                         "power": rr.u128(), "level": rr.u16(), "isMale": rr.u8(),
                         "title": rr.u8(), "head": rr.u32(), "damage": rr.u64()}
                        for _ in range(rr.u16())]
        war["bigBossEnd"] = rr.u32()
        war["attack"] = rr.u16()
        war["damage"] = rr.u16()
        return war, rr.pos == len(rr.data)

    def read_dragon_update_frame(payload):
        ur = Reader(payload)
        upd = {"crafts": [read_dragon_craft_row(ur) for _ in range(ur.u16())],
               "islands": []}
        for _ in range(ur.u16()):
            upd["islands"].append({
                "targID": ur.u32(), "state": ur.u32(), "nature": ur.u8(),
                "maxHp": ur.u64(), "nowHp": ur.u64(),
                "posX": ur.u16(), "posY": ur.u16()})
        upd["bigBossEnd"] = ur.u32()
        upd["attack"] = ur.u16()
        upd["damage"] = ur.u16()
        upd["consumed"] = ur.pos == len(ur.data)
        return upd

    dragon_war, done_dw = read_dragon_war()
    now = int(time.time())
    my_row = next((row for row in dragon_war["roles"] if row["roleID"] == role_id), None)
    failures += not step(
        "cs_carlos_relic_war_base_info answers the open window and its six slots",
        done_dw and dragon_war["status"] == 1
        # PM_NodeSmallBossPoint::onGoClick only sends cs_carlos_relic_mov while
        # endTime - serverTime < 2401s, so the server keeps a rolling 2400s
        # active window instead of midnight.
        and now < dragon_war["end"] <= now + 2401
        and len(dragon_war["islands"]) == DRAGON_ACTIVE_ISLAND_ROWS
        and [i["nature"] for i in dragon_war["islands"]]
        == list(range(1, DRAGON_ACTIVE_ISLAND_ROWS + 1))
        # targID is the island-map key PM_LayerDragonMain keys on (1..5 normal,
        # 6 大boss): it has to equal nature so init's key-1 CCB indexing and the
        # 大boss branch both land on a real slot.
        and [i["targID"] for i in dragon_war["islands"]]
        == [i["nature"] for i in dragon_war["islands"]]
        and all(i["state"] == DRAGON_ISLAND_STATE_ACTIVE for i in dragon_war["islands"])
        and all(i["maxHp"] == DRAGON_ISLAND_MAX_HP for i in dragon_war["islands"])
        # Island DRAGON_TEST_ISLAND is the one the write checks below attack, and
        # the pool is shared, so a second run against the same database finds it
        # already dented. Every other island still has to be untouched.
        and all(i["nowHp"] == DRAGON_ISLAND_MAX_HP
                for i in dragon_war["islands"] if i["nature"] != DRAGON_TEST_ISLAND)
        and next(i for i in dragon_war["islands"]
                 if i["targID"] == DRAGON_TEST_ISLAND)["posX"]
        == DRAGON_TEST_ISLAND_X * 10
        and next(i for i in dragon_war["islands"]
                 if i["targID"] == DRAGON_TEST_ISLAND)["posY"]
        == DRAGON_TEST_ISLAND_Y * 10
        and all((i["posX"], i["posY"]) != (0, 0)
                for i in dragon_war["islands"])
        and len(dragon_war["crafts"]) == 1
        and dragon_war["crafts"][0]["roleID"] == role_id
        and dragon_war["crafts"][0]["serverID"] == DRAGON_ZONE
        and dragon_war["crafts"][0]["startX"] == DRAGON_PLANE_SPAWN_X * 10
        and dragon_war["crafts"][0]["startY"] == DRAGON_PLANE_SPAWN_Y * 10
        and dragon_war["crafts"][0]["endX"] == DRAGON_PLANE_SPAWN_X * 10
        and dragon_war["crafts"][0]["endY"] == DRAGON_PLANE_SPAWN_Y * 10
        and dragon_war["crafts"][0]["fly"] == DRAGON_AIRCRAFT_ID
        and dragon_war["crafts"][0]["target"] == 0
        and dragon_war["crafts"][0]["blood"] == DRAGON_PLANE_BLOOD
        and dragon_war["crafts"][0]["speed"] == DRAGON_PLANE_SPEED * 10
        and dragon_war["crafts"][0]["skills"] == []
        and dragon_war["bigBossEnd"] == dragon_war["end"]
        and dragon_war["attack"] == 0 and dragon_war["damage"] == 0,
        f"war={ {k: v for k, v in dragon_war.items() if k != 'islands'} } "
        f"islands={len(dragon_war['islands'])}")

    # 28g''. The 0x3a11 reply is followed by an unsolicited 0x3a2f that carries the
    # 大boss row (targID 6) and the short bigBossEndTime (+0x184), because 0x3a12
    # only has the Long field (+0x188) that ticktime does not read.
    client.call(CMD_VERSION)  # flush: the push rides behind the 0x3a12 reply
    init_push = next((p for p in client.pushes if p.cmd == 0x3A2F), None)
    init_update = None
    if init_push is not None:
        init_update = read_dragon_update_frame(init_push.payload)
    failures += not step(
        "the war snapshot pushes the 大boss row with the short deadline",
        init_update is not None and init_update["consumed"]
        and len(init_update["crafts"]) == 1
        and init_update["crafts"][0]["roleID"] == role_id
        and init_update["crafts"][0]["target"] == 0
        and len(init_update["islands"]) == 1
        and init_update["islands"][0]["targID"] == 6
        and init_update["islands"][0]["nature"] == 6
        and init_update["islands"][0]["maxHp"] == DRAGON_ISLAND_MAX_HP
        and init_update["islands"][0]["nowHp"] == DRAGON_ISLAND_MAX_HP
        and init_update["bigBossEnd"] == dragon_war["end"],
        f"init={init_update} end={dragon_war['end']}")

    failures += not step(
        "the 龙穴 ranking lists the connected role with its damage",
        my_row is not None and my_row["serverID"] == DRAGON_ZONE
        and my_row["level"] >= 1 and my_row["damage"] == 0
        and all(row["serverID"] == DRAGON_ZONE for row in dragon_war["roles"]),
        f"mine={my_row} rows={dragon_war['roles']}")

    # 28h. cs_carlos_relic_sign (0x3a0d, u8 island slot) -> 0x3a0e
    # (sc_carlos_relic_sign @0x1367c08) reads ONE u8: 1 takes the 报名成功 branch
    # (text 50000110 + setIsSign(1)), 2 is 20000390, 3 is 50000119. The body is the
    # island slot PM_LayerUnionPlaneSign::goDragonSign sends as `selected + 1`, i.e.
    # 1..5 (normal slot), not a boolean.
    client.pushes.clear()
    sign_ok = Reader(client.call(CMD_DRAGON_SIGN,
                                struct.pack(">B", DRAGON_TEST_ISLAND)).payload).u8()
    sign_again = Reader(client.call(CMD_DRAGON_SIGN,
                                   struct.pack(">B", DRAGON_TEST_ISLAND)).payload).u8()
    sign_bad = Reader(client.call(CMD_DRAGON_SIGN, struct.pack(">B", 99)).payload).u8()
    failures += not step(
        "cs_carlos_relic_sign accepts one normal island slot once",
        sign_ok == DRAGON_SIGN_OK and sign_again == DRAGON_SIGN_ALREADY
        and sign_bad == DRAGON_SIGN_BAD_SLOT,
        f"ok={sign_ok} again={sign_again} bad={sign_bad}")

    # 28h'. The sign-up's 报名成功 (status 1) is the "成功参与巨龙遗迹 1 次" trigger:
    # it bumps role_daily key 30 and pushes the two condition-902 daily rows
    # (40054/40072) through 0x4E8C. Only the successful sign bumps anything; the
    # already/bad-slot calls above must not add a second frame or a second count.
    dragon_resign_probe = Reader(client.call(
        CMD_DRAGON_SIGN, struct.pack(">B", DRAGON_TEST_ISLAND)).payload).u8()
    dragon_task_notify = task_notify_rows(client)
    dragon_notify_frames = [p for p in client.pushes
                            if p.cmd == CMD_TASK_NOTIFY_CHANGE]
    dragon_task_info, dragon_task_info_ok = task_info(client)
    dragon_task_rows = {task_id: (status, value)
                        for section in dragon_task_info
                        for task_id, status, value in section}
    failures += not step(
        "cs_carlos_relic_sign opens daily condition 902 and pushes the two rows once",
        dragon_resign_probe == DRAGON_SIGN_ALREADY
        and set(dragon_task_notify) == {40054, 40072}
        and dragon_task_notify.get(40054) == (3, 1)
        and dragon_task_notify.get(40072) == (3, 1)
        and len(dragon_notify_frames) == 1
        and dragon_task_info_ok
        and dragon_task_rows.get(40054) == (3, 1)
        and dragon_task_rows.get(40072) == (3, 1)
        and dragon_task_rows.get(40052) == (2, 0)
        and dragon_task_rows.get(40070) == (2, 0),
        f"resign={dragon_resign_probe} notify={dragon_task_notify} "
        f"frames={len(dragon_notify_frames)} "
        f"rows={ {tid: dragon_task_rows.get(tid) for tid in (40052, 40070, 40054, 40072)} }")

    # 28i. cs_carlos_relic_attack (0x3a18, u32 targID) -> 0x3a19
    # (sc_carlos_relic_attack @0x136bea4), in wire order:
    #   u8 status (1 = win, 2 = lose; only `(byte)(status - 1) < 2` parses on)
    #   u16 (read into a local and dropped)
    #   structDatas (u16 count, fighters, u32 action count, u8 win)
    #   u32 targID (getDragonIslandBy -> the island the part below patches)
    #   island part = PM_Dragon_island::updatePart @0x13692xx, 25 bytes, NO targID:
    #     u32 islandState, u8 natureType, u64 maxHp, u64 nowHp, u16 posX, u16 posY
    #   p_reward (TK_RewardData::create @0x1f2b1xx, the same 5 u32 + items + gers)
    #   u8 end flag (+0x1d0)
    # The 29-byte war row and this 25-byte part differ by exactly that id, which is
    # the one mistake that shifts the whole rest of the frame.
    def read_dragon_attack():
        rr = Reader(client.call(CMD_DRAGON_ATTACK,
                                struct.pack(">I", DRAGON_TEST_ISLAND)).payload)
        atk = {"status": rr.u8(), "flag": rr.u16(), "fighters": []}
        for _ in range(rr.u16()):
            atk["fighters"].append({
                "uid": rr.u64(), "type": rr.u16(), "slot": rr.u8(),
                "hp": rr.u64(), "maxHp": rr.u64(), "attack": rr.u64(),
                "speed": rr.u64(), "pos": rr.u16(), "pos2": rr.u16(),
                "camp": rr.u8(), "_1": rr.u8(), "_2": rr.u8(),
                "harm": rr.u32(), "extra": rr.u64()})
        atk["actions"] = read_fight_actions(rr)
        atk["win"] = rr.u8()
        atk["targ"] = rr.u32()
        atk["island"] = {"state": rr.u32(), "nature": rr.u8(), "maxHp": rr.u64(),
                         "nowHp": rr.u64(), "posX": rr.u16(), "posY": rr.u16()}
        atk["coin"] = rr.u32()
        rr.u32(); rr.u32(); atk["diamond"] = rr.u32(); rr.u32()
        atk["items"] = [(rr.u16(), rr.u16(), rr.u8(), rr.u16())
                        for _ in range(rr.u16())]
        atk["gers"] = [(rr.u16(), rr.u16(), rr.u16()) for _ in range(rr.u16())]
        atk["end"] = rr.u8()
        return atk, rr.pos == len(rr.data)

    client.pushes.clear()  # keep 28j' on the attack's 0x3a2f, not the 0x3a11 one
    dragon_attack, done_da = read_dragon_attack()
    # Before/after instead of a fixed number: the island pool is shared and
    # persisted, so a repeat run against the same database starts lower than
    # kDragonIslandMaxHp. The HP the first snapshot (28g) carried is the baseline.
    island_before = next((i for i in dragon_war["islands"]
                          if i["targID"] == DRAGON_TEST_ISLAND), None)
    pool_left = dragon_attack["island"]["nowHp"]
    attack_damage = (island_before["nowHp"] if island_before is not None else 0) - pool_left
    failures += not step(
        "cs_carlos_relic_attack reports the fight, the dented island and its reward",
        done_da and dragon_attack["status"] in (DRAGON_ATTACK_WIN, DRAGON_ATTACK_LOSE)
        and dragon_attack["flag"] == 0
        and len(dragon_attack["fighters"]) == 2
        and [u["slot"] for u in dragon_attack["fighters"]] == [1, 0xFF]
        and [u["camp"] for u in dragon_attack["fighters"]] == [0, 1]
        and all(u["harm"] == 0 for u in dragon_attack["fighters"])
        and len(dragon_attack["actions"]) >= 4
        and dragon_attack["fighters"][0]["extra"]
        == -sum(a["hp_delta"] for a in dragon_attack["actions"] if a["target"] < 0)
        and dragon_attack["win"] == (1 if dragon_attack["status"] == DRAGON_ATTACK_WIN else 0)
        and dragon_attack["targ"] == DRAGON_TEST_ISLAND
        and dragon_attack["island"]["nature"] == DRAGON_TEST_ISLAND
        and dragon_attack["island"]["maxHp"] == DRAGON_ISLAND_MAX_HP
        and dragon_attack["island"]["state"] in (DRAGON_ISLAND_STATE_ACTIVE, 2)
        and island_before is not None and 0 <= attack_damage <= island_before["nowHp"]
        and (attack_damage > 0 or island_before["nowHp"] == 0)
        and dragon_attack["diamond"] == 0 and dragon_attack["items"] == []
        and dragon_attack["gers"] == [] and dragon_attack["end"] == 0,
        f"attack={ {k: v for k, v in dragon_attack.items() if k != 'fighters'} } "
        f"before={island_before} "
        f"fighters={[(u['slot'], u['camp'], u['harm']) for u in dragon_attack['fighters']]}")
    failures += not step(
        "the attack's reward is the damage rate in 金币 and nothing else",
        dragon_attack["coin"] == attack_damage // DRAGON_GOLD_PER_DAMAGE,
        f"coin={dragon_attack['coin']} damage={attack_damage}")

    # 28j. The attack pushes 0x3a13 sc_carlos_relic_war_update behind its own reply
    # (u16 aircraft count, u16 attack, u16 damage); without it the war map keeps
    # printing the counters the 0x3a11 snapshot carried.
    client.call(CMD_VERSION)  # flush: the push rides behind the next reply
    war_push = next((p for p in client.pushes if p.cmd == 0x3A13), None)
    war_update = None
    if war_push is not None:
        wr = Reader(war_push.payload)
        war_update = {"crafts": [read_dragon_craft_row(wr) for _ in range(wr.u16())],
                      "attack": wr.u16(), "damage": wr.u16()}
        war_update["consumed"] = wr.pos == len(wr.data)
    failures += not step(
        "the attack pushes 0x3a13 with the new attack/damage counters",
        war_update is not None and war_update["consumed"]
        and len(war_update["crafts"]) == 1
        and war_update["crafts"][0]["roleID"] == role_id
        and war_update["crafts"][0]["target"] == 0
        and war_update["attack"] == 1 and war_update["damage"] == attack_damage,
        f"push={war_update}")

    # 28j'. The same attack also broadcasts 0x3a2f sc_carlos_relic_update to every
    # logged-in session: u16 aircraft count, u16 island count, each island as
    # u32 targID + updatePart, then u32 bigBossEndTime, u16 attack, u16 damage.
    # The attacker is one of those sessions, so its own queue carries the frame too.
    broadcast_push = next((p for p in client.pushes if p.cmd == 0x3A2F), None)
    broadcast = None
    if broadcast_push is not None:
        broadcast = read_dragon_update_frame(broadcast_push.payload)
    failures += not step(
        "the attack broadcasts 0x3a2f with the shared island row and the counters",
        broadcast is not None and broadcast["consumed"]
        and len(broadcast["crafts"]) == 1
        and broadcast["crafts"][0]["roleID"] == role_id
        and broadcast["crafts"][0]["target"] == 0
        and len(broadcast["islands"]) == 1
        and broadcast["islands"][0]["targID"] == DRAGON_TEST_ISLAND
        and broadcast["islands"][0]["nature"] == DRAGON_TEST_ISLAND
        and broadcast["islands"][0]["maxHp"] == DRAGON_ISLAND_MAX_HP
        and broadcast["islands"][0]["nowHp"] == pool_left
        and broadcast["islands"][0]["posX"] == DRAGON_TEST_ISLAND_X * 10
        and broadcast["islands"][0]["posY"] == DRAGON_TEST_ISLAND_Y * 10
        and broadcast["bigBossEnd"] == dragon_war["end"]
        and broadcast["attack"] == 1 and broadcast["damage"] == attack_damage,
        f"broadcast={broadcast}")

    # 28j''. cs_carlos_relic_active (0x3a1a, u32 targID) -> 0x3a1b: u8 status and,
    # for 1, u32 targID + updatePart. This server has no plane movement, so the
    # reply is the row the war map already carries. An unknown id is status 2.
    ar = Reader(client.call(CMD_DRAGON_ACTIVE, struct.pack(
        ">I", DRAGON_TEST_ISLAND)).payload)
    active = {"status": ar.u8()}
    if active["status"] == 1:
        active.update({"targID": ar.u32(), "state": ar.u32(), "nature": ar.u8(),
                       "maxHp": ar.u64(), "nowHp": ar.u64(),
                       "posX": ar.u16(), "posY": ar.u16()})
    active["consumed"] = ar.pos == len(ar.data)
    active_bad = Reader(client.call(
        CMD_DRAGON_ACTIVE, struct.pack(">I", 0xDEAD)).payload)
    active_bad_status = active_bad.u8()
    failures += not step(
        "cs_carlos_relic_active echoes the island row and refuses an unknown id",
        active["consumed"] and active["status"] == 1
        and active["targID"] == DRAGON_TEST_ISLAND
        and active["nature"] == DRAGON_TEST_ISLAND
        and active["maxHp"] == DRAGON_ISLAND_MAX_HP and active["nowHp"] == pool_left
        and active["posX"] == DRAGON_TEST_ISLAND_X * 10
        and active["posY"] == DRAGON_TEST_ISLAND_Y * 10
        and active_bad_status == 2 and active_bad.pos == len(active_bad.data),
        f"active={active} bad={active_bad_status}")

    # 28j'''. The role detail reply (0x3a26) feeds PM_LayerDragonMain/
    # PM_LayerDragonFight::onServerMsgRecv: u16 fairy rows (PM_Carlos_Fairy),
    # u8 enchant type, u16 double-battle rank type. An empty frame left that
    # header unset and crashed PM_LayerDragonPlayerReport::setGerArrayAddReport
    # after the plane's 查看 button. The island detail reply (0x3a2a) feeds
    # PM_LayerDragonMain::onServerMsgRecv, which parses u32 targID + the 25-byte
    # island part + u16 player count (0 here) and then opens the fight layer; an
    # empty frame left targID unset and crashed PM_Dragon_island::updatePart.
    role_dtl = client.call(CMD_DRAGON_ROLE_DTL,
                           struct.pack(">II", role_id, DRAGON_ZONE))
    role_r = Reader(role_dtl.payload)
    role_detail = {"fairies": role_r.u16(), "enchant": role_r.u8(),
                   "rank": role_r.u16()}
    role_detail["consumed"] = role_r.pos == len(role_r.data)
    island_dtl = Reader(client.call(CMD_DRAGON_ISLAND_DETAIL, struct.pack(
        ">I", DRAGON_TEST_ISLAND)).payload)
    dtl = {"targID": island_dtl.u32(), "state": island_dtl.u32(),
           "nature": island_dtl.u8(), "maxHp": island_dtl.u64(),
           "nowHp": island_dtl.u64(), "posX": island_dtl.u16(),
           "posY": island_dtl.u16(), "players": island_dtl.u16()}
    island_dtl_done = island_dtl.pos == len(island_dtl.data)
    failures += not step(
        "the role and island detail replies open the report and fight layer rows",
        role_dtl.cmd == 0x3A26 and role_detail["consumed"]
        and role_detail["fairies"] == 0 and role_detail["enchant"] == 0
        and role_detail["rank"] == 0
        and island_dtl_done and dtl["targID"] == DRAGON_TEST_ISLAND
        and dtl["state"] == DRAGON_ISLAND_STATE_ACTIVE
        and dtl["nature"] == DRAGON_TEST_ISLAND
        and dtl["maxHp"] == DRAGON_ISLAND_MAX_HP and dtl["nowHp"] == pool_left
        and dtl["posX"] == DRAGON_TEST_ISLAND_X * 10
        and dtl["posY"] == DRAGON_TEST_ISLAND_Y * 10
        and dtl["players"] == 0,
        f"role=0x{role_dtl.cmd:04x}/{role_detail} island={dtl}/{island_dtl_done}")


    # 28k. The shared pool and the counters have to be what the next snapshot says:
    # a war frame that still shows a full island would mean the DB write was lost.
    dragon_war2, done_dw2 = read_dragon_war()
    hit_island = next((i for i in dragon_war2["islands"]
                       if i["targID"] == DRAGON_TEST_ISLAND), None)
    my_row2 = next((row for row in dragon_war2["roles"] if row["roleID"] == role_id), None)
    failures += not step(
        "the war snapshot carries the island's new HP, the counters and the ranking row",
        done_dw2 and hit_island is not None and hit_island["nowHp"] == pool_left
        and hit_island["maxHp"] == DRAGON_ISLAND_MAX_HP
        and dragon_war2["attack"] == 1 and dragon_war2["damage"] == attack_damage
        and my_row2 is not None and my_row2["damage"] == attack_damage,
        f"island={hit_island} attack={dragon_war2['attack']} "
        f"damage={dragon_war2['damage']} mine={my_row2}")

    # 28l. cs_carlos_relic_buy (0x3a1f, empty) -> 0x3a20 (sc_carlos_relic_buy
    # @0x1368060): u8 status (0 = paid), u16 (read and dropped), u16 buyLeft
    # (+0x1ac), u32 buyNeedGold (+0x1a8). One refill costs kDragonBuyGold 金币 and
    # comes back as one more challenge today, so `battles` returns to
    # DRAGON_BATTLES_PER_DAY after the one attack above.
    br = Reader(client.call(CMD_DRAGON_BUY).payload)
    bought = {"status": br.u8(), "battles": br.u16(), "left": br.u16(), "price": br.u32()}
    failures += not step(
        "cs_carlos_relic_buy sells one refill and echoes the new ladder",
        bought["status"] == 0 and bought["battles"] == DRAGON_BATTLES_PER_DAY
        and bought["left"] == DRAGON_BUY_MAX - 1 and bought["price"] == DRAGON_BUY_GOLD,
        f"buy={bought}")
    bought_again = Reader(client.call(CMD_DRAGON_BUY).payload)
    bought_again = {"status": bought_again.u8(), "battles": bought_again.u16(),
                    "left": bought_again.u16(), "price": bought_again.u32()}
    failures += not step(
        "a second purchase keeps spending the same ladder",
        bought_again["status"] == 0 and bought_again["left"] == DRAGON_BUY_MAX - 2
        and bought_again["battles"] == DRAGON_BATTLES_PER_DAY,
        f"buy={bought_again}")

    # 28m. cs_carlos_relic_open_reward_box (0x3a1c, u8 box index) -> 0x3a1d, parsed
    # by PM_LayerDragonReward::onServerMsgRecv @0x1590408: u8 status (1 = the list
    # follows), u16 n, n x p_reward. The box's 徽章 travels as item 20006 because
    # that id is the one the parser turns into the 获得 title-with-detail window.
    quality = box_table[0][2]
    rr = Reader(client.call(CMD_DRAGON_OPEN_BOX, struct.pack(">B", 0)).payload)
    box_open = {"status": rr.u8(), "blocks": []}
    if box_open["status"] == DRAGON_BOX_OK:
        for _ in range(rr.u16()):
            block = {"coin": rr.u32()}
            rr.u32(); rr.u32()
            block["diamond"] = rr.u32(); rr.u32()
            block["items"] = [(rr.u16(), rr.u16(), rr.u8(), rr.u16())
                              for _ in range(rr.u16())]
            block["gers"] = [(rr.u16(), rr.u16(), rr.u16()) for _ in range(rr.u16())]
            box_open["blocks"].append(block)
    failures += not step(
        "cs_carlos_relic_open_reward_box pays the first box in 金币/钻石/徽章",
        box_open["status"] == DRAGON_BOX_OK and len(box_open["blocks"]) == 1
        and rr.pos == len(rr.data)
        and box_open["blocks"][0]["coin"] == quality * DRAGON_BOX_GOLD_PER_QUALITY
        and box_open["blocks"][0]["diamond"] == quality * DRAGON_BOX_DIAMOND_PER_QUALITY
        and box_open["blocks"][0]["items"]
        == [(BADGE_ITEM_ID, 0, 0, quality * DRAGON_BOX_BADGE_PER_QUALITY)]
        and box_open["blocks"][0]["gers"] == [],
        f"box={box_open} quality={quality}")
    box_again = Reader(client.call(CMD_DRAGON_OPEN_BOX, struct.pack(">B", 0)).payload).u8()
    box_bad = Reader(client.call(CMD_DRAGON_OPEN_BOX, struct.pack(">B", 9)).payload).u8()
    failures += not step(
        "an opened box and an unknown index are both refused with status 0",
        box_again == DRAGON_BOX_BAD and box_bad == DRAGON_BOX_BAD,
        f"again={box_again} bad={box_bad}")

    # 28n. Re-reading the sign-up page shows the consequences of everything above:
    # one purchase spent (buyLeft 1), the refills gave the challenges back
    # (battles 3) and the first box is no longer sellable (isOpenable 0).
    dragon_info2, done_di2 = read_dragon_info()
    failures += not step(
        "the sign-up page reflects the purchases, the refills and the opened box",
        done_di2 and dragon_info2["battles"] == DRAGON_BATTLES_PER_DAY
        and dragon_info2["buyLeft"] == DRAGON_BUY_MAX - 2
        and dragon_info2["buyGold"] == DRAGON_BUY_GOLD
        and dragon_info2["buyable"] == [0] + [1] * (DRAGON_BOX_SLOTS - 1),
        f"info={dragon_info2}")

    # 28o. cs_carlos_relic_unrequest (0x3a21, empty) -> 0x3a22: one u8, and the
    # client clears isSign for 0 and 1 alike. Once the sign-up is gone the attack
    # gate has to refuse, which is what proves 0x3a0d actually wrote something.
    unreq = Reader(client.call(CMD_DRAGON_UNREQUEST).payload).u8()
    unreq_again = Reader(client.call(CMD_DRAGON_UNREQUEST).payload).u8()
    attack_unsigned = Reader(client.call(
        CMD_DRAGON_ATTACK, struct.pack(">I", DRAGON_TEST_ISLAND)).payload).u8()
    move_unsigned = Reader(client.call(
        CMD_DRAGON_MOVE, struct.pack(">I", DRAGON_TEST_ISLAND)).payload).u8()
    failures += not step(
        "cs_carlos_relic_unrequest clears the sign-up and re-arms the attack gate",
        unreq == 1 and unreq_again == 0
        and attack_unsigned == DRAGON_ATTACK_NOT_SIGNED
        and move_unsigned == DRAGON_MOVE_REFUSED,
        f"unrequest={unreq}/{unreq_again} attack={attack_unsigned} "
        f"move={move_unsigned}")

    # The sign gate is what a re-sign has to undo, and with it back on the targID
    # gate is reachable: 999 is outside the active slot range 1..6.
    resign = Reader(client.call(CMD_DRAGON_SIGN,
                                struct.pack(">B", DRAGON_TEST_ISLAND)).payload).u8()
    unknown_island = Reader(client.call(CMD_DRAGON_ATTACK,
                                        struct.pack(">I", 999)).payload).u8()
    failures += not step(
        "an unknown targID is refused without a fight block",
        resign == DRAGON_SIGN_OK and unknown_island == DRAGON_ATTACK_NO_ISLAND,
        f"resign={resign} status={unknown_island}")

    # 28o2. 龙穴 plane move/stop (0x3a14/0x3a16) and chat (0x3a2b/0x3a2c).
    # A successful move answers status 0 and pushes 0x3a2f with my aircraft row
    # (start = spawn, end = target island, targetID = island, speed 60) plus the
    # target island row. An unknown targID is status 2 and queues no push.
    client.pushes.clear()
    client.call(CMD_VERSION)
    client.pushes.clear()
    bad_move = Reader(client.call(
        CMD_DRAGON_MOVE, struct.pack(">I", 999)).payload)
    bad_move_status = bad_move.u8()
    bad_move_done = bad_move.pos == len(bad_move.data)
    client.call(CMD_VERSION)
    bad_move_pushes = [p for p in client.pushes if p.cmd == 0x3A2F]
    failures += not step(
        "cs_carlos_relic_mov refuses an unknown island without pushing a frame",
        bad_move_done and bad_move_status == DRAGON_MOVE_REFUSED
        and bad_move_pushes == [],
        f"status={bad_move_status} done={bad_move_done} pushes={len(bad_move_pushes)}")

    client.pushes.clear()
    move_before = int(time.time())
    mv = Reader(client.call(
        CMD_DRAGON_MOVE, struct.pack(">I", DRAGON_TEST_ISLAND)).payload)
    move_status = mv.u8()
    move_done = mv.pos == len(mv.data)
    client.call(CMD_VERSION)  # flush: the 0x3a2f push rides behind the reply
    move_push = next((p for p in client.pushes if p.cmd == 0x3A2F), None)
    move_update = (read_dragon_update_frame(move_push.payload)
                   if move_push is not None else None)
    move_craft = (move_update["crafts"][0]
                  if move_update is not None and len(move_update["crafts"]) == 1
                  else {})
    move_start_sec = move_craft.get("startSec", 0)
    failures += not step(
        "cs_carlos_relic_mov answers 0 and pushes 0x3a2f with my flying plane",
        move_done and move_status == DRAGON_MOVE_OK
        and move_update is not None and move_update["consumed"]
        and len(move_update["crafts"]) == 1
        and move_craft.get("roleID") == role_id
        and move_craft.get("serverID") == DRAGON_ZONE
        and move_craft.get("startX") == DRAGON_PLANE_SPAWN_X * 10
        and move_craft.get("startY") == DRAGON_PLANE_SPAWN_Y * 10
        and move_craft.get("endX") == DRAGON_TEST_ISLAND_X * 10
        and move_craft.get("endY") == DRAGON_TEST_ISLAND_Y * 10
        and move_craft.get("fly") == DRAGON_AIRCRAFT_ID
        and move_craft.get("target") == DRAGON_TEST_ISLAND
        and move_craft.get("blood") == DRAGON_PLANE_BLOOD
        and move_craft.get("speed") == DRAGON_PLANE_SPEED * 10
        and move_craft.get("skills") == []
        and abs(move_craft.get("startSec", 0) - move_before) <= 3
        and len(move_update["islands"]) == 1
        and move_update["islands"][0]["targID"] == DRAGON_TEST_ISLAND
        and move_update["islands"][0]["nowHp"] == pool_left
        and move_update["bigBossEnd"] == dragon_war["end"]
        and move_update["attack"] == 1
        and move_update["damage"] == attack_damage,
        f"status={move_status} move={move_update} before={move_before}")

    # Stop mid-flight: 0x3a17 is empty, the push snaps targetID to 0 and writes
    # start == end at the interpolated position (no island row).
    client.pushes.clear()
    stop_reply = client.call(CMD_DRAGON_MOVE_STOP)
    client.call(CMD_VERSION)
    stop_push = next((p for p in client.pushes if p.cmd == 0x3A2F), None)
    stop_update = (read_dragon_update_frame(stop_push.payload)
                   if stop_push is not None else None)
    stop_craft = (stop_update["crafts"][0]
                  if stop_update is not None and len(stop_update["crafts"]) == 1
                  else {})
    failures += not step(
        "cs_carlos_relic_mov_stop empties the reply and pushes the stopped plane",
        stop_reply.cmd == 0x3A17 and stop_reply.payload == b""
        and stop_update is not None and stop_update["consumed"]
        and len(stop_update["crafts"]) == 1
        and stop_craft.get("roleID") == role_id
        and stop_craft.get("target") == 0
        and stop_craft.get("startX") == stop_craft.get("endX")
        and stop_craft.get("startY") == stop_craft.get("endY")
        and stop_craft.get("startX", 0) <= DRAGON_PLANE_SPAWN_X * 10
        and stop_craft.get("startY", 0) <= DRAGON_PLANE_SPAWN_Y * 10
        and stop_update["islands"] == []
        and stop_update["attack"] == 1
        and stop_update["damage"] == attack_damage,
        f"reply=0x{stop_reply.cmd:04x}/{len(stop_reply.payload)}B stop={stop_update}")

    # Move again and wait for the server-side arrival timer (travel is distance /
    # speed rounded up, at least 2 s). After the deadline the next 0x3a11 must
    # show the plane at the island position with targetID still set.
    client.pushes.clear()
    mv2 = Reader(client.call(
        CMD_DRAGON_MOVE, struct.pack(">I", DRAGON_TEST_ISLAND)).payload)
    move2_status = mv2.u8()
    client.call(CMD_VERSION)
    move2_push = next((p for p in client.pushes if p.cmd == 0x3A2F), None)
    move2_update = (read_dragon_update_frame(move2_push.payload)
                    if move2_push is not None else None)
    move2_craft = (move2_update["crafts"][0]
                   if move2_update is not None and len(move2_update["crafts"]) == 1
                   else {})
    sx = move2_craft.get("startX", 0) / 10.0
    sy = move2_craft.get("startY", 0) / 10.0
    ex = move2_craft.get("endX", 0) / 10.0
    ey = move2_craft.get("endY", 0) / 10.0
    travel = max(2, int(math.ceil(math.hypot(ex - sx, ey - sy)
                                    / DRAGON_PLANE_SPEED)))
    wait_until = move2_craft.get("startSec", 0) + travel + 0.4
    wait = wait_until - time.time()
    if wait > 0:
        time.sleep(wait)
    arrived_war, arrived_done = read_dragon_war()
    arrived_craft = (arrived_war["crafts"][0]
                     if len(arrived_war["crafts"]) == 1 else {})
    client.call(CMD_VERSION)
    client.pushes.clear()
    failures += not step(
        "cs_carlos_relic_mov lands on the island once the travel time is due",
        move2_status == DRAGON_MOVE_OK
        and move2_update is not None and move2_update["consumed"]
        and move2_craft.get("target") == DRAGON_TEST_ISLAND
        and move2_craft.get("endX") == DRAGON_TEST_ISLAND_X * 10
        and move2_craft.get("endY") == DRAGON_TEST_ISLAND_Y * 10
        and arrived_done
        and arrived_craft.get("roleID") == role_id
        and arrived_craft.get("target") == DRAGON_TEST_ISLAND
        and arrived_craft.get("startX") == DRAGON_TEST_ISLAND_X * 10
        and arrived_craft.get("startY") == DRAGON_TEST_ISLAND_Y * 10
        and arrived_craft.get("endX") == DRAGON_TEST_ISLAND_X * 10
        and arrived_craft.get("endY") == DRAGON_TEST_ISLAND_Y * 10
        and arrived_craft.get("startSec", 0) >= move2_craft.get("startSec", 0),
        f"status={move2_status} move={move2_craft} travel={travel} "
        f"arrived={arrived_craft}")

    # Chat: 0x3a2c returns the ring (initially empty), 0x3a2b appends one
    # PM_Carlos_Talk row {u32 roleID, string name, string text, u8 ext} and
    # answers 0x3a2e; the text is the u16-length-prefixed string SerBuffer::Write
    # emits on the wire, capped at 200 bytes server-side.
    empty_talk = Reader(client.call(CMD_DRAGON_GET_TALK).payload)
    talk_rows = empty_talk.u16()
    empty_talk_done = empty_talk.pos == len(empty_talk.data)
    talk_text = "hello dragon 龙穴"
    talk_payload = struct.pack(">H", len(talk_text.encode())) + talk_text.encode()
    tr = Reader(client.call(CMD_DRAGON_TALK, talk_payload).payload)
    talk_reply = {"roleID": tr.u32(), "name": tr.string(), "text": tr.string(),
                  "ext": tr.u8()}
    talk_done = tr.pos == len(tr.data)
    got = Reader(client.call(CMD_DRAGON_GET_TALK).payload)
    got_rows = []
    for _ in range(got.u16()):
        got_rows.append({"roleID": got.u32(), "name": got.string(),
                         "text": got.string(), "ext": got.u8()})
    got_done = got.pos == len(got.data)
    long_text = "x" * 260
    tr2 = Reader(client.call(
        CMD_DRAGON_TALK,
        struct.pack(">H", len(long_text)) + long_text.encode()).payload)
    long_reply = {"roleID": tr2.u32(), "name": tr2.string(), "text": tr2.string(),
                  "ext": tr2.u8()}
    long_done = tr2.pos == len(tr2.data)
    failures += not step(
        "cs_carlos_relic_talk/get_talk keep a PM_Carlos_Talk ring and answer 0x3a2e",
        empty_talk_done and talk_rows == 0
        and talk_done and talk_reply["roleID"] == role_id
        and talk_reply["name"] == dragon_war["crafts"][0]["name"]
        and talk_reply["text"] == talk_text and talk_reply["ext"] == 0
        and got_done and len(got_rows) == 1 and got_rows[0] == talk_reply
        and long_done and len(long_reply["text"]) == 200
        and long_reply["text"] == "x" * 200,
        f"empty={talk_rows}/{empty_talk_done} reply={talk_reply} "
        f"got={got_rows} long={len(long_reply.get('text', ''))}")

    # 28p. 公会: TK_UnionManager::sc_family_get_info @0x1f96f88 reads a u8 flag
    # (1 = no union), then PM_FamilyInfo::update @0x1f9575c reads the whole
    # family row even when the role has none, then a u32 request id. A short
    # zero stub would leave the client's name/level fields stale and shift the
    # member count, so this checks the full empty layout.
    fam = Reader(client.call(CMD_FAMILY_INFO).payload)
    family = {
        "noUnion": fam.u8(),
        "familyID": fam.u32(),
        "name": fam.string(),
        "level": fam.u16(),
        "createRole": fam.u32(),
        "createName": fam.string(),
        "ownerRole": fam.u32(),
        "ownerName": fam.string(),
        "curNum": fam.u16(),
        "active": fam.u32(),
        "notice": fam.string(),
        "members": fam.u16(),
    }
    family["rank"] = fam.u32()
    family["createTime"] = fam.u32()
    family["score"] = fam.u32()
    family["worldRank"] = fam.u32()
    family["slogan"] = fam.string()
    family["power"] = fam.u128()
    family["crossRank"] = fam.u32()
    family["crossName"] = fam.string()
    family["requestID"] = fam.u32()
    failures += not step(
        "cs_family_get_info answers the full no-union family row",
        family["noUnion"] == 1 and family["familyID"] == 0
        and family["name"] == "" and family["level"] == 0
        and family["createRole"] == 0 and family["ownerRole"] == 0
        and family["curNum"] == 0 and family["members"] == 0
        and family["active"] == 0 and family["power"] == 0
        and family["crossRank"] == 0
        and fam.pos == len(fam.data),
        f"family={family} consumed={fam.pos}/{len(fam.data)}")

    # 28q. 飞机: PM_KarosManager::sc_carlos_info @0x140ecf8 reads
    # u16 canBattleTime, u16 curBuyTimes, u16 buyLeft, u16 planeLevel,
    # u16 n + n x u32 buy prices, u32 winNeedRes, u8 punishState, u32 punishTime.
    # The u32 list is the 钻石 ladder getNeedGold(curBuyTimes) charges, not a mine
    # list - the mine map only arrives through 0x39e0.
    kar = Reader(client.call(CMD_KAROS_INFO).payload)
    karos = read_karos_info(kar)
    failures += not step(
        "cs_carlos_info answers the challenge ladder and the buy price",
        karos["battles"] == KAROS_BATTLES_PER_DAY
        and karos["curBuy"] == 0 and karos["buyLeft"] == KAROS_BUY_MAX
        and karos["plane"] == KAROS_PLANE_LEVEL
        and karos["prices"] == KAROS_BUY_PRICES
        and karos["winNeed"] == KAROS_WIN_NEED_RES
        and karos["punishState"] == 0 and karos["punishTime"] == 0
        and kar.pos == len(kar.data),
        f"karos={karos} consumed={kar.pos}/{len(kar.data)}")

    # 28r. 公会 closed loop, part 1: the cost probe and the create.
    # cs_family_create_consume 0x3409 -> 0x340a is two u32 (getNeedCoin/getNeedGold
    # at TK_UnionManager+0xe0/+0xe4); TK_LayerUnionCreate compares 金币+钻石 against
    # the second one before it sends cs_family_create with `payWithDiamond = true`.
    cost = Reader(client.call(CMD_FAMILY_CREATE_CONSUME).payload)
    need_coin, need_gold = cost.u32(), cost.u32()
    failures += not step(
        "cs_family_create_consume quotes the create price",
        need_coin == FAMILY_CREATE_COIN and need_gold == FAMILY_CREATE_DIAMOND
        and cost.pos == len(cost.data),
        f"coin={need_coin} diamond={need_gold}")

    # A fresh role has no 金币, so fund the create through the test-only mail
    # channel instead of depending on what the earlier steps earned.
    mail_draw(client, mail_grant(client, MAIL_BOX, 0, "guild fund", 20007,
                                 FAMILY_CREATE_COIN))
    # An interrupted earlier run could have left the role in a guild; leave it so
    # the create is measurable. A role with no guild answers status 1.
    leftover = Reader(client.call(CMD_FAMILY_LEAVE).payload).u8()
    guild_name = "公会" + account[:6]
    name_bytes = guild_name.encode()
    create_body = struct.pack(">H", len(name_bytes)) + name_bytes + bytes([1])
    diamond_before_create = role_snapshot(client)["gold"]  # 10 setGold = 钻石
    created = Reader(client.call(CMD_FAMILY_CREATE, create_body).payload)
    create_status = created.u8()
    guild = read_family_row(created)
    create_request = created.u32()
    failures += not step(
        "cs_family_create opens the guild and answers the whole family row",
        leftover in (FAMILY_LEAVE_OK, 1) and create_status == FAMILY_CREATE_OK
        and guild["familyID"] > 0 and guild["name"] == guild_name
        and guild["level"] == 1 and guild["createRole"] == role_id
        and guild["ownerRole"] == role_id and guild["ownerName"] == role_name
        and guild["createName"] == role_name and guild["curNum"] == 1
        and len(guild["members"]) == 1
        and guild["members"][0]["roleID"] == role_id
        and guild["members"][0]["name"] == role_name
        and guild["members"][0]["familyTitle"] == FAMILY_TITLE_OWNER
        and guild["members"][0]["online"] == 1
        and guild["members"][0]["power"] > 0
        and guild["power"] == guild["members"][0]["power"]
        and create_request == 0 and created.pos == len(created.data),
        f"status={create_status} guild={ {k: v for k, v in guild.items() if k != 'members'} } "
        f"members={guild['members']} consumed={created.pos}/{len(created.data)}")

    # 28r+. `payWithDiamond = 1` is what the real panel always sends
    # (TK_LayerUnionCreate::onCreateClick passes `true`), so the 300 diamonds the
    # quote named must actually leave the wallet -- that is what the header shows
    # and what a restart must still show.
    diamond_after_create = role_snapshot(client)["gold"]
    failures += not step(
        "cs_family_create charges the 300 diamonds the quote names",
        diamond_after_create == diamond_before_create - FAMILY_CREATE_DIAMOND,
        f"before={diamond_before_create} after={diamond_after_create}")

    # 28r'. The loading probe now takes the in-guild branch: noUnion 0, the same
    # row, and the u32 request id at the end.
    fam = Reader(client.call(CMD_FAMILY_INFO).payload)
    no_union = fam.u8()
    family_now = read_family_row(fam)
    request_id = fam.u32()
    failures += not step(
        "cs_family_get_info answers the guild the role just created",
        no_union == 0 and family_now["familyID"] == guild["familyID"]
        and family_now["name"] == guild_name and family_now["curNum"] == 1
        and [m["roleID"] for m in family_now["members"]] == [role_id]
        and request_id == 0 and fam.pos == len(fam.data),
        f"noUnion={no_union} id={family_now['familyID']} cur={family_now['curNum']} "
        f"consumed={fam.pos}/{len(fam.data)}")

    # 28s. cs_family_get_member_list 0x3445 -> 0x3446 (TK_NodeUnionRank's popup):
    # `u32` echo, `u16 n`, then n PM_FamilyMember rows.
    members = Reader(client.call(CMD_FAMILY_MEMBER_LIST,
                                struct.pack(">I", role_id)).payload)
    echo = members.u32()
    rows = [read_family_member_row(members) for _ in range(members.u16())]
    failures += not step(
        "cs_family_get_member_list lists the guild's members",
        echo == role_id and [row["roleID"] for row in rows] == [role_id]
        and members.pos == len(members.data),
        f"echo={echo} rows={rows} consumed={members.pos}/{len(members.data)}")

    # 28s'. M37: the owner gets all seven power codes, no pending join
    # applications, and an impeachment list that answers allowed=1 with no rows.
    owner_power, owner_power_ok = family_member_power(client)
    owner_req_status, owner_req_count, owner_req_ok = family_request_list(client)
    owner_imp_allowed, owner_imp_ids, owner_imp_ok = family_impeach_list(client)
    failures += not step(
        "cs_family_get_member_power/request_list/impeach_list answer the owner",
        owner_power == [1, 2, 3, 4, 5, 6, 7] and owner_power_ok
        and owner_req_status == 0 and owner_req_count == 0 and owner_req_ok
        and owner_imp_allowed == 1 and owner_imp_ids == [] and owner_imp_ok,
        f"power={owner_power}/{owner_power_ok} "
        f"request={owner_req_status}/{owner_req_count}/{owner_req_ok} "
        f"impeach={owner_imp_allowed}/{owner_imp_ids}/{owner_imp_ok}")

    # 28t. A second account lists the guild and joins it. The list only answers a
    # role without a guild (TK_LayerCreateUnionList is the 创建/加入 page), and the
    # row is one PM_FamilySummary::create.
    guest_account = account + "g"
    guest = Client(port)
    guest_name = guest_account.encode()
    gr = Reader(guest.call(CMD_LOGIN,
                           struct.pack(">H", len(guest_name)) + guest_name).payload)
    guest_code = gr.u16()
    gr.u8(); gr.u8(); gr.u8(); gr.string()
    guest_role = gr.u64()
    Reader(guest.call(CMD_ROLE_INFO).payload)
    guest_left = Reader(guest.call(CMD_FAMILY_LEAVE).payload).u8()
    guest_list = Reader(guest.call(CMD_FAMILY_GET_LIST,
                                   struct.pack(">BHH", 0, 0, 10)).payload)
    list_type, list_end, list_count = guest_list.u8(), guest_list.u8(), guest_list.u16()
    list_rows = [read_family_summary_row(guest_list) for _ in range(list_count)]
    my_row = next((row for row in list_rows if row["familyID"] == guild["familyID"]), None)
    failures += not step(
        "cs_family_get_list offers another account the guild",
        guest_code == 1 and guest_role > 0 and guest_left in (FAMILY_LEAVE_OK, 1)
        and list_type == 0 and list_end == 1 and my_row is not None
        and my_row["name"] == guild_name and my_row["ownerRole"] == role_id
        and my_row["curNum"] == 1 and my_row["serverID"] == 1
        and guest_list.pos == len(guest_list.data),
        f"code={guest_code} role={guest_role} left={guest_left} type={list_type} "
        f"end={list_end} rows={list_rows} consumed={guest_list.pos}/{len(guest_list.data)}")

    joined = Reader(guest.call(CMD_FAMILY_REQUEST_JOIN,
                               struct.pack(">I", guild["familyID"])).payload)
    join_status, join_flag = joined.u8(), joined.u8()
    join_request, join_family = joined.u32(), joined.u32()
    failures += not step(
        "cs_family_request_join joins the guild (single-player auto-approval)",
        join_status == FAMILY_JOIN_OK and join_flag == 1
        and join_request == 0 and join_family == guild["familyID"]
        and joined.pos == len(joined.data),
        f"status={join_status} flag={join_flag} family={join_family} "
        f"consumed={joined.pos}/{len(joined.data)}")

    # 28t'. The owner's next info frame has both members, and the guest's own frame
    # has the guild too.
    owner_view = Reader(client.call(CMD_FAMILY_INFO).payload)
    owner_view.u8()
    owner_family = read_family_row(owner_view)
    owner_view.u32()  # the request id TK_UnionManager+0xdc
    guest_view = Reader(guest.call(CMD_FAMILY_INFO).payload)
    guest_no_union = guest_view.u8()
    guest_family = read_family_row(guest_view)
    guest_view.u32()
    member_ids = sorted(member["roleID"] for member in owner_family["members"])
    failures += not step(
        "the member rows follow a join for both accounts",
        owner_family["curNum"] == 2 and member_ids == sorted([role_id, guest_role])
        and guest_no_union == 0 and guest_family["familyID"] == guild["familyID"]
        and guest_family["curNum"] == 2
        and sorted(member["familyTitle"] for member in owner_family["members"]) == [0, 1]
        and owner_view.pos == len(owner_view.data)
        and guest_view.pos == len(guest_view.data),
        f"owner cur={owner_family['curNum']} members={member_ids} "
        f"guest noUnion={guest_no_union} cur={guest_family['curNum']}")

    # 28t''. M37: a plain member has no power codes, while both accounts' impeach
    # lists carry the non-owner member's roleID (queryCanImpeach).
    guest_power, guest_power_ok = family_member_power(guest)
    owner_imp2_allowed, owner_imp2_ids, owner_imp2_ok = family_impeach_list(client)
    guest_imp_allowed, guest_imp_ids, guest_imp_ok = family_impeach_list(guest)
    failures += not step(
        "member power is empty and both impeach lists name the member",
        guest_power == [] and guest_power_ok
        and owner_imp2_allowed == 1 and owner_imp2_ids == [guest_role]
        and owner_imp2_ok and guest_imp_allowed == 1
        and guest_imp_ids == [guest_role] and guest_imp_ok,
        f"member_power={guest_power}/{guest_power_ok} "
        f"owner_impeach={owner_imp2_allowed}/{owner_imp2_ids}/{owner_imp2_ok} "
        f"member_impeach={guest_imp_allowed}/{guest_imp_ids}/{guest_imp_ok}")

    # 28t'''+. M38: owner edits notice/slogan; a plain member cannot. The
    # successful replies carry the stored text back (u8 0, u8, string).
    notice_text = "guild notice 38"
    slogan_text = "guild slogan 38"
    notice_status, notice_value, notice_ok = family_change_notice(client, notice_text)
    slogan_status, slogan_value, slogan_ok = family_change_slogan(client, slogan_text)
    denied_notice, denied_notice_value, denied_notice_ok = family_change_notice(
        guest, "not allowed")
    edited_fam = Reader(client.call(CMD_FAMILY_INFO).payload)
    edited_fam.u8()
    edited_family = read_family_row(edited_fam)
    failures += not step(
        "M38 owner edits guild notice/slogan and a member is refused",
        notice_status == 0 and notice_value == notice_text and notice_ok
        and slogan_status == 0 and slogan_value == slogan_text and slogan_ok
        and denied_notice != 0 and denied_notice_value == "" and denied_notice_ok
        and edited_family["notice"] == notice_text
        and edited_family["slogan"] == slogan_text,
        f"notice={notice_status}/{notice_value!r}/{notice_ok} "
        f"slogan={slogan_status}/{slogan_value!r}/{slogan_ok} "
        f"denied={denied_notice}/{denied_notice_value!r}/{denied_notice_ok} "
        f"row_notice={edited_family['notice']!r} "
        f"row_slogan={edited_family['slogan']!r}")

    # 28t''''. M38: promote the guest to vice (code 2), which gives the vice
    # power list [2,4], then demote with the client's title-3 request.
    promote_status, promote_ok = family_change_member_power(
        client, guest_role, FAMILY_TITLE_VICE)
    vice_power, vice_power_ok = family_member_power(guest)
    vice_view = Reader(client.call(CMD_FAMILY_INFO).payload)
    vice_view.u8()
    vice_family = read_family_row(vice_view)
    vice_row = next(m for m in vice_family["members"] if m["roleID"] == guest_role)
    demote_status, demote_ok = family_change_member_power(
        client, guest_role, FAMILY_TITLE_MEMBER_REQUEST)
    member_power2, member_power2_ok = family_member_power(guest)
    demote_view = Reader(client.call(CMD_FAMILY_INFO).payload)
    demote_view.u8()
    demote_family = read_family_row(demote_view)
    demoted_row = next(m for m in demote_family["members"] if m["roleID"] == guest_role)
    member_try_transfer, member_try_transfer_ok = family_change_member_power(
        guest, role_id, FAMILY_TITLE_OWNER)
    after_try = Reader(client.call(CMD_FAMILY_INFO).payload)
    after_try.u8()
    after_try_family = read_family_row(after_try)
    failures += not step(
        "M38 change_member_power promotes/demotes and refuses a member transfer",
        promote_status == FAMILY_CHANGE_POWER_OK and promote_ok
        and vice_power == [2, 4] and vice_power_ok
        and vice_row["familyTitle"] == FAMILY_TITLE_VICE
        and demote_status == FAMILY_CHANGE_POWER_OK and demote_ok
        and member_power2 == [] and member_power2_ok
        and demoted_row["familyTitle"] == 0
        and member_try_transfer != FAMILY_CHANGE_POWER_OK
        and member_try_transfer_ok
        and after_try_family["ownerRole"] == role_id,
        f"promote={promote_status}/{promote_ok} vice_power={vice_power}/"
        f"{vice_power_ok} vice_title={vice_row['familyTitle']} "
        f"demote={demote_status}/{demote_ok} member_power={member_power2}/"
        f"{member_power2_ok} demoted_title={demoted_row['familyTitle']} "
        f"try_transfer={member_try_transfer}/{member_try_transfer_ok} "
        f"owner={after_try_family['ownerRole']}")

    # 28t'''''. M38: the member impeaches the owner (status 1, owner becomes
    # guest), then the new owner transfers ownership back via power=1.
    impeach_status, impeach_ok = family_owner_impeach(guest)
    impeached = Reader(client.call(CMD_FAMILY_INFO).payload)
    impeached.u8()
    impeached_family = read_family_row(impeached)
    impeached_titles = {m["roleID"]: m["familyTitle"]
                        for m in impeached_family["members"]}
    old_owner_power_after = family_member_power(client)
    new_owner_power = family_member_power(guest)
    transfer_back, transfer_back_ok = family_change_member_power(
        guest, role_id, FAMILY_TITLE_OWNER)
    restored = Reader(client.call(CMD_FAMILY_INFO).payload)
    restored.u8()
    restored_family = read_family_row(restored)
    restored_titles = {m["roleID"]: m["familyTitle"]
                       for m in restored_family["members"]}
    failures += not step(
        "M38 owner_impeach hands the guild to the member and transfer restores it",
        impeach_status == FAMILY_IMPEACH_OK and impeach_ok
        and impeached_family["ownerRole"] == guest_role
        and impeached_family["ownerName"] == guest_account
        and impeached_titles.get(guest_role) == FAMILY_TITLE_OWNER
        and impeached_titles.get(role_id) == 0
        and old_owner_power_after == ([], True)
        and new_owner_power == ([1, 2, 3, 4, 5, 6, 7], True)
        and transfer_back == FAMILY_CHANGE_POWER_OK and transfer_back_ok
        and restored_family["ownerRole"] == role_id
        and restored_titles.get(role_id) == FAMILY_TITLE_OWNER
        and restored_titles.get(guest_role) == 0,
        f"impeach={impeach_status}/{impeach_ok} "
        f"owner_after={impeached_family['ownerRole']}/{impeached_family['ownerName']} "
        f"titles={impeached_titles} old_power={old_owner_power_after} "
        f"new_power={new_owner_power} transfer_back={transfer_back}/"
        f"{transfer_back_ok} restored_owner={restored_family['ownerRole']} "
        f"restored_titles={restored_titles}")

    # 28t''''''. M38: a third account joins and is kicked by the owner. The
    # success frame carries the remaining family row; the kicked role reads no
    # union and no power codes.
    kicked_account = account + "gk"
    kicked = Client(port)
    kicked_name = kicked_account.encode()
    kr = Reader(kicked.call(CMD_LOGIN,
                            struct.pack(">H", len(kicked_name)) + kicked_name).payload)
    k_code = kr.u16()
    kr.u8(); kr.u8(); kr.u8(); kr.string()
    kicked_role = kr.u64()
    Reader(kicked.call(CMD_ROLE_INFO).payload)
    kicked.call(CMD_FAMILY_LEAVE)
    kicked_join = Reader(kicked.call(CMD_FAMILY_REQUEST_JOIN,
                                     struct.pack(">I", guild["familyID"])).payload)
    kicked_join_status = kicked_join.u8()
    kick_status, kick_row, kick_ok = family_kick(client, kicked_role)
    kicked_power, kicked_power_ok = family_member_power(kicked)
    kicked_no_union = Reader(kicked.call(CMD_FAMILY_INFO).payload).u8()
    owner_after_kick = Reader(client.call(CMD_FAMILY_INFO).payload)
    owner_after_kick.u8()
    owner_kick_family = read_family_row(owner_after_kick)
    self_kick_status, self_kick_row, self_kick_ok = family_kick(client, role_id)
    kicked.close()
    failures += not step(
        "M38 cs_family_kick removes a member and refuses the owner",
        k_code == 1 and kicked_join_status == FAMILY_JOIN_OK
        and kick_status == 0 and kick_ok and kick_row is not None
        and sorted(m["roleID"] for m in kick_row["members"])
        == sorted([role_id, guest_role])
        and kick_row["curNum"] == 2
        and kicked_power == [] and kicked_power_ok and kicked_no_union == 1
        and sorted(m["roleID"] for m in owner_kick_family["members"])
        == sorted([role_id, guest_role])
        and self_kick_status != 0 and self_kick_row is None and self_kick_ok,
        f"code={k_code} join={kicked_join_status} kick={kick_status}/{kick_ok} "
        f"row={None if kick_row is None else kick_row['curNum']} "
        f"kicked_power={kicked_power}/{kicked_power_ok} "
        f"kicked_no_union={kicked_no_union} "
        f"owner_cur={owner_kick_family['curNum']} self_kick={self_kick_status}/"
        f"{self_kick_ok}")

    # 28t'''''''. M39: get_log_list, raw-name search, invite/cancel/refuse and
    # agree_join. The applicant is a fresh guild-less account; keep the guild
    # at two members after the agree_join check so the 28u leave assertions see
    # the same roster as before.
    applicant_account = account + "g39"
    applicant = Client(port)
    applicant_name = applicant_account.encode()
    ar = Reader(applicant.call(CMD_LOGIN,
                               struct.pack(">H", len(applicant_name)) +
                               applicant_name).payload)
    a_code = ar.u16()
    ar.u8(); ar.u8(); ar.u8(); ar.string()
    applicant_role = ar.u64()
    Reader(applicant.call(CMD_ROLE_INFO).payload)
    a_left = Reader(applicant.call(CMD_FAMILY_LEAVE).payload).u8()
    log_ok = family_get_log_list(client)
    search_status, search_rows, search_ok = family_search_by_name(
        applicant, guild_name)
    search_miss_status, search_miss_rows, search_miss_ok = family_search_by_name(
        applicant, "no-such-guild-39")
    found_row = next((row for row in search_rows
                      if row["familyID"] == guild["familyID"]), None)
    failures += not step(
        "M39 get_log_list is empty and raw-name search finds the guild",
        a_code == 1 and applicant_role > 0 and a_left in (FAMILY_LEAVE_OK, 1)
        and log_ok and search_status == 1 and search_ok and found_row is not None
        and found_row["name"] == guild_name and found_row["curNum"] == 2
        and found_row["ownerRole"] == role_id
        and found_row["notice"] == notice_text
        and found_row["slogan"] == slogan_text
        and search_miss_status == 1 and search_miss_rows == [] and search_miss_ok,
        f"applicant={a_code}/{applicant_role}/{a_left} log={log_ok} "
        f"search={search_status}/{search_ok}/{found_row} "
        f"miss={search_miss_status}/{search_miss_rows}/{search_miss_ok}")

    inv_status, inv_ok = family_invite_request(client, applicant_role)
    inv_self_status, inv_self_ok = family_invite_request(client, role_id)
    inv_member_status, inv_member_ok = family_invite_request(client, guest_role)
    cancel_status, cancel_flag, cancel_fid, cancel_ok = family_cancel_join(
        applicant, guild["familyID"])
    cancel_bad_status, cancel_bad_flag, cancel_bad_fid, cancel_bad_ok = (
        family_cancel_join(applicant, 999999))
    refuse_status, refuse_extra, refuse_ok = family_refuse_join(
        client, applicant_role)
    refuse_member_status, refuse_member_extra, refuse_member_ok = (
        family_refuse_join(client, guest_role))
    member_agree, member_agree_row, member_agree_ok = family_agree_join(
        guest, applicant_role)
    applicant_probe = Reader(applicant.call(CMD_FAMILY_INFO).payload).u8()
    failures += not step(
        "M39 invite/cancel/refuse validate targets and a member cannot agree",
        inv_status == 0 and inv_ok
        and inv_self_status != 0 and inv_self_ok
        and inv_member_status != 0 and inv_member_ok
        and cancel_status == 0 and cancel_flag == 1
        and cancel_fid == guild["familyID"] and cancel_ok
        and cancel_bad_status != 0 and cancel_bad_flag == 1
        and cancel_bad_fid == 999999 and cancel_bad_ok
        and refuse_status == 0 and refuse_extra == 0 and refuse_ok
        and refuse_member_status != 0 and refuse_member_extra is None
        and refuse_member_ok
        and member_agree != 0 and member_agree_row is None and member_agree_ok
        and applicant_probe == 1,
        f"invite={inv_status}/{inv_self_status}/{inv_member_status}/{inv_ok} "
        f"cancel={cancel_status}/{cancel_flag}/{cancel_fid}/{cancel_ok} "
        f"cancel_bad={cancel_bad_status}/{cancel_bad_flag}/{cancel_bad_fid}/"
        f"{cancel_bad_ok} refuse={refuse_status}/{refuse_extra}/{refuse_ok} "
        f"refuse_member={refuse_member_status}/{refuse_member_ok} "
        f"member_agree={member_agree}/{member_agree_row}/{member_agree_ok} "
        f"probe={applicant_probe}")

    agree_status, agree_row, agree_ok = family_agree_join(client, applicant_role)
    app_fam = Reader(applicant.call(CMD_FAMILY_INFO).payload)
    app_no_union = app_fam.u8()
    app_family = read_family_row(app_fam)
    app_fam.u32()
    agree_titles = {m["roleID"]: m["familyTitle"]
                    for m in (agree_row["members"] if agree_row else [])}
    failures += not step(
        "M39 owner agree_join admits the role and shows it to both accounts",
        agree_status == 0 and agree_ok and agree_row is not None
        and agree_row["curNum"] == 3
        and agree_titles == {role_id: FAMILY_TITLE_OWNER,
                             guest_role: 0, applicant_role: 0}
        and app_no_union == 0 and app_family["familyID"] == guild["familyID"]
        and app_family["curNum"] == 3
        and app_fam.pos == len(app_fam.data),
        f"agree={agree_status}/{agree_ok} cur="
        f"{None if agree_row is None else agree_row['curNum']} titles={agree_titles} "
        f"app={app_no_union}/{app_family['familyID']}/{app_family['curNum']} "
        f"consumed={app_fam.pos}/{len(app_fam.data)}")

    applicant_leave = Reader(applicant.call(CMD_FAMILY_LEAVE).payload)
    applicant_leave_status = applicant_leave.u8()
    applicant_leave.u8()
    applicant_leave_row = read_family_row(applicant_leave)
    owner_rest = Reader(client.call(CMD_FAMILY_INFO).payload)
    owner_rest.u8()
    owner_rest_family = read_family_row(owner_rest)
    failures += not step(
        "M39 the agreed member leaves again and the guild returns to two rows",
        applicant_leave_status == FAMILY_LEAVE_OK
        and applicant_leave_row["familyID"] == 0
        and owner_rest_family["curNum"] == 2
        and sorted(m["roleID"] for m in owner_rest_family["members"])
        == sorted([role_id, guest_role]),
        f"status={applicant_leave_status} left="
        f"{applicant_leave_row['familyID']} cur={owner_rest_family['curNum']} "
        f"members={[m['roleID'] for m in owner_rest_family['members']]}")
    applicant.close()

    # M40: StoneWar info is a read-only default frame shared by both
    # PM_StoneWarData and PM_StoneWarInterface; every byte must be consumed.
    stone_owner, stone_owner_ok = stone_info(client)
    stone_guest, stone_guest_ok = stone_info(guest)
    stone_expected = {
        "isopen": 0,
        "protect_end": 0,
        "rest_attack": 0,
        "max_attack": 0,
        "next_rest": 0,
        "rest_protect": 0,
        "chips": [],
        "ten_unlock": 0,
    }
    failures += not step(
        "M40 cs_stone_info answers the default StoneWar info frame and consumes it",
        stone_owner == stone_expected and stone_guest == stone_expected
        and stone_owner_ok and stone_guest_ok,
        f"owner={stone_owner}/{stone_owner_ok} "
        f"guest={stone_guest}/{stone_guest_ok}")

    # M41: ItemManager equip up/down persists the formation gem slot. The
    # fresh role starts with the gem equipped on its first spirit at pos 33.
    ger_info = Reader(client.call(CMD_GER_INFO).payload)
    ger_info.u16()
    ger_info.u16()
    ger_info.u16()  # count
    owner_ger_id = read_ger_record(ger_info)["ger_id"]
    initial_equips = item_equips(client)
    down_bad_status, down_bad_ger, down_bad_pos, down_bad_ok = item_down_equip(
        client, owner_ger_id, FORMATION_GEM_POS + 1)
    down_status, down_ger, down_pos, down_ok = item_down_equip(
        client, owner_ger_id, FORMATION_GEM_POS)
    after_down_equips = item_equips(client)
    up_missing_status, _, _, _, up_missing_ok = item_up_equip(
        client, owner_ger_id, FORMATION_GEM_POS, 999999)
    up_bad_ger_status, _, _, _, up_bad_ger_ok = item_up_equip(
        client, 999999, FORMATION_GEM_POS, FORMATION_GEM)
    up_bad_pos_status, _, _, _, up_bad_pos_ok = item_up_equip(
        client, owner_ger_id, 0, FORMATION_GEM)
    up_status, up_ger, up_pos, up_item, up_ok = item_up_equip(
        client, owner_ger_id, FORMATION_GEM_POS, FORMATION_GEM, owner_ger_id)
    restored_equips = item_equips(client)
    failures += not step(
        "M41 cs_item_down_equip/up_equip validate and persist the gem slot",
        len(initial_equips) == 1
        and initial_equips[0]["item_id"] == FORMATION_GEM
        and initial_equips[0]["ger_id"] == owner_ger_id
        and initial_equips[0]["pos"] == FORMATION_GEM_POS
        and down_bad_status == 2 and down_bad_ger is None and down_bad_pos is None
        and down_bad_ok
        and down_status == 1 and down_ger == owner_ger_id
        and down_pos == FORMATION_GEM_POS and down_ok
        and after_down_equips == []
        and up_missing_status == 2 and up_missing_ok
        and up_bad_ger_status == 3 and up_bad_ger_ok
        and up_bad_pos_status == 4 and up_bad_pos_ok
        and up_status == 1 and up_ger == owner_ger_id
        and up_pos == FORMATION_GEM_POS and up_item == FORMATION_GEM and up_ok
        and len(restored_equips) == 1
        and restored_equips[0]["item_id"] == FORMATION_GEM
        and restored_equips[0]["ger_id"] == owner_ger_id
        and restored_equips[0]["pos"] == FORMATION_GEM_POS,
        f"initial={initial_equips} down_bad={down_bad_status}/{down_bad_ok} "
        f"down={down_status}/{down_ger}/{down_pos}/{down_ok} "
        f"after_down={after_down_equips} "
        f"up_missing={up_missing_status}/{up_missing_ok} "
        f"up_bad_ger={up_bad_ger_status}/{up_bad_ger_ok} "
        f"up_bad_pos={up_bad_pos_status}/{up_bad_pos_ok} "
        f"up={up_status}/{up_ger}/{up_pos}/{up_item}/{up_ok} "
        f"restored={restored_equips}")

    # M41 equipment reinforcement: 10101 is a star-1 Type-1 weapon, so level 1
    # costs floor(80 * 17/100) = 13 金币 and the new level must survive in the
    # bag record (ItemData+0x2a) as well as the sc_item_reinforce reply.
    mail_draw(client, mail_grant(client, MAIL_BOX, MAIL_TID,
                                 "M41 reinforce weapon", 10101, 1))
    reinforce_levels_before = bag_levels(client)
    reinforce_gold_before = read_gold(client)
    reinf_missing_status, _, _, reinf_missing_ok = item_reinforce(
        client, 999999, owner_ger_id)
    reinf_status, reinf_uid, reinf_level, reinf_ok = item_reinforce(
        client, 10101, owner_ger_id)
    reinforce_levels_after = bag_levels(client)
    reinforce_gold_after = read_gold(client)
    failures += not step(
        "M41 cs_item_reinforce charges 13 gold and raises item level to 2",
        reinforce_levels_before.get(10101) == 1
        and reinf_missing_status == 4 and reinf_missing_ok
        and reinf_status == 1 and reinf_uid == 10101 and reinf_level == 2
        and reinf_ok
        and reinforce_levels_after.get(10101) == 2
        and reinforce_gold_before - reinforce_gold_after == 13,
        f"levels={reinforce_levels_before.get(10101)}->"
        f"{reinforce_levels_after.get(10101)} missing={reinf_missing_status}/"
        f"{reinf_missing_ok} reinforce={reinf_status}/{reinf_uid}/"
        f"{reinf_level}/{reinf_ok} gold={reinforce_gold_before}->"
        f"{reinforce_gold_after}")

    # M41 auto-max reinforcement: from level 2 it walks to min(600, role level)
    # or stops when the next level is unaffordable, returning every cumulative
    # new level in order (the client turns them into per-step increments).
    max_cap = min(600, role_snapshot(client)["level"])
    max_gold_before = read_gold(client)
    max_missing_status, _, _, max_missing_ok = item_max_reinforce(
        client, 999999, owner_ger_id)
    max_status, max_uid, max_levels, max_ok = item_max_reinforce(
        client, 10101, owner_ger_id)
    max_after_levels = bag_levels(client)
    max_gold_after = read_gold(client)
    max_final = max_after_levels.get(10101, 0)
    max_again_status, _, _, max_again_ok = item_max_reinforce(
        client, 10101, owner_ger_id)
    max_gold_again = read_gold(client)
    max_expected_again = 3 if max_final >= max_cap else 2
    failures += not step(
        "M41 cs_item_max_reinforce returns cumulative levels and charges gold",
        max_missing_status == 4 and max_missing_ok
        and max_status == 1 and max_uid == 10101 and max_ok
        and max_levels == list(range(3, max_final + 1))
        and max_final > 2
        and max_gold_before - max_gold_after > 0
        and max_again_status == max_expected_again and max_again_ok
        and max_gold_again == max_gold_after,
        f"cap={max_cap} missing={max_missing_status}/{max_missing_ok} "
        f"max=({max_status},{max_uid},{max_levels[:4]}..{max_levels[-2:]},"
        f"{max_ok}) final={max_final} gold={max_gold_before}->"
        f"{max_gold_after} again=({max_again_status}/{max_expected_again},"
        f"{max_gold_again})")

    # M41 spirit auto-max (0x29AB mode 1): 3503 is still the only item equipped
    # on owner_ger.  Every equipped item gets one ItemReinforeResult row whose
    # increments are all 1 (the client replays them backwards).
    auto_unknown_ger, auto_unknown_status, auto_unknown_rows, auto_unknown_ok = \
        item_auto_max_reinforce_for_ger(client, 999999999, 1)
    auto_level_before = bag_levels(client).get(FORMATION_GEM, 0)
    auto_gold_before = read_gold(client)
    auto_level_limit = min(600, role_snapshot(client)["level"])
    auto_ger, auto_status, auto_rows, auto_ok = \
        item_auto_max_reinforce_for_ger(client, owner_ger_id, 1)
    auto_level_after = bag_levels(client).get(FORMATION_GEM, 0)
    auto_gold_after = read_gold(client)
    auto_expected_increments = [1] * max(0, auto_level_after - auto_level_before)
    failures += not step(
        "M41 cs_item_auto_max_reinforce_for_ger upgrades equipped 3503",
        auto_unknown_status == 5 and auto_unknown_rows == [] and auto_unknown_ok
        and auto_ger == owner_ger_id and auto_status == 1 and auto_ok
        and auto_level_before == 1
        and auto_level_after == auto_level_limit
        and len(auto_rows) == 1
        and auto_rows[0] == {"uid": FORMATION_GEM, "type_id": FORMATION_GEM,
                             "result": 1,
                             "increments": auto_expected_increments}
        and auto_gold_before - auto_gold_after > 0,
        f"unknown=({auto_unknown_ger},{auto_unknown_status},"
        f"{auto_unknown_rows},{auto_unknown_ok}) "
        f"ger={auto_ger} status={auto_status} rows={auto_rows} ok={auto_ok} "
        f"level={auto_level_before}->{auto_level_after}/limit={auto_level_limit} "
        f"gold={auto_gold_before}->{auto_gold_after}")

    # M41 equipment enchant refusals (0x299F -> 0x29A0). The fresh role is
    # level 1, so the valid Type-1 weapon 10101 and Type-33 wing 10304 stop at
    # status 7 (等级不足, 元素法阵 opens at 150); the trainer gear 15201 is not
    # one of the six enchantable equipment types (status 6). Nothing is
    # consumed and the ItemData enchant bytes stay zero.
    mail_draw(client, mail_grant(client, MAIL_BOX, MAIL_TID,
                                 "M41 enchant trainer gear", 15201, 1))
    mail_draw(client, mail_grant(client, MAIL_BOX, MAIL_TID,
                                 "M41 enchant wing", 10304, 1))
    enchant_gold_before = read_gold(client)
    enchant_missing = item_enchant(client, 1, 0, 999999)
    enchant_bad_type = item_enchant(client, 99, 0, 10101)
    enchant_unsupported = item_enchant(client, 1, 0, 15201)
    enchant_low_level = item_enchant(client, 1, 0, 10304)
    enchant_gold_after = read_gold(client)
    enchant_bag = bag_enchants(client)
    failures += not step(
        "M41 cs_item_enchant refuses missing/bad type/unsupported/low level",
        enchant_missing == {"status": 2, "ok": True}
        and enchant_bad_type == {"status": 3, "ok": True}
        and enchant_unsupported == {"status": 6, "ok": True}
        and enchant_low_level == {"status": 7, "ok": True}
        and enchant_gold_before == enchant_gold_after
        and enchant_bag.get(10101) == (0, 0)
        and enchant_bag.get(10304) == (0, 0)
        and enchant_bag.get(15201) == (0, 0),
        f"missing={enchant_missing} bad={enchant_bad_type} "
        f"unsupported={enchant_unsupported} low={enchant_low_level} "
        f"gold={enchant_gold_before}->{enchant_gold_after} "
        f"bag={(enchant_bag.get(10101), enchant_bag.get(10304), enchant_bag.get(15201))}")

    # M41 pink equipment up-star (0x5B0F -> 0x5B10). 10801 is idmap tableid 1;
    # 0->1 costs 135 极光星尘 (20425) and 1->2 costs 165. Missing items, non-pink
    # items and an exhausted dust stack answer status 4 (the only error status
    # sc_item_up_star handles besides 0) and leave the bag unchanged.
    mail_draw(client, mail_grant(client, MAIL_BOX, MAIL_TID,
                                 "M41 upstar blade", 10801, 1))
    mail_draw(client, mail_grant(client, MAIL_BOX, MAIL_TID,
                                 "M41 upstar dust", 20425, 300))
    upstar_bad_uid = item_up_star(client, 999999)
    upstar_not_pink = item_up_star(client, 10101)
    upstar_first = item_up_star(client, 10801)
    upstar_bag1 = bag_up_stars(client)
    upstar_items1 = dict(bag_items(client))
    upstar_second = item_up_star(client, 10801)
    upstar_bag2 = bag_up_stars(client)
    upstar_items2 = dict(bag_items(client))
    upstar_empty = item_up_star(client, 10801)
    upstar_bag3 = bag_up_stars(client)
    upstar_items3 = dict(bag_items(client))
    failures += not step(
        "M41 cs_item_up_star consumes 135/165 dust and raises up-star",
        upstar_bad_uid == (4, None, None, True)
        and upstar_not_pink == (4, None, None, True)
        and upstar_first == (0, 10801, 1, True)
        and upstar_bag1.get(10801) == 1
        and upstar_items1.get(20425) == 165
        and upstar_second == (0, 10801, 2, True)
        and upstar_bag2.get(10801) == 2
        and upstar_items2.get(20425, 0) == 0
        and upstar_empty == (4, None, None, True)
        and upstar_bag3.get(10801) == 2
        and upstar_items3.get(20425, 0) == 0,
        f"bad={upstar_bad_uid} not_pink={upstar_not_pink} "
        f"first={upstar_first} bag1=({upstar_bag1.get(10801)},"
        f"{upstar_items1.get(20425)}) second={upstar_second} "
        f"bag2=({upstar_bag2.get(10801)},{upstar_items2.get(20425, 0)}) "
        f"empty={upstar_empty} bag3=({upstar_bag3.get(10801)},"
        f"{upstar_items3.get(20425, 0)})")

    # M41 equipment up-rank (0x2981 -> 0x2982). Missing/mismatched/non-equip
    # requests answer 3/4/5/7. A trainer item consumes a duplicate copy (the
    # client's getCostItem requires the same Name) for 1322 徽章; star-4 normals
    # chain 10407+10413 -> rank 1 (4054 金币) then 10401+10407(rank 1) -> rank 2
    # (12164 = 16218 - 0 - 4054 金币).
    for rank_item, rank_count, rank_title in (
            (20007, 1000000, "M41 uprank gold"),
            (20006, 100000, "M41 uprank badge"),
            (10401, 1, "M41 uprank blade"),
            (10407, 1, "M41 uprank claw"),
            (10413, 1, "M41 uprank scythe"),
            (6007, 2, "M41 uprank trainer stone"),
            (10204, 1, "M41 uprank mismatch wing"),
            (20425, 1, "M41 uprank dust")):
        mail_draw(client, mail_grant(client, MAIL_BOX, MAIL_TID,
                                     rank_title, rank_item, rank_count))
    rank_snap0 = role_snapshot(client)
    rank_missing = item_up_rank(client, 999999, 10407)
    rank_no_material = item_up_rank(client, 10401, 999998)
    rank_mismatch = item_up_rank(client, 10401, 10204)
    rank_not_equip = item_up_rank(client, 20425, 10401)
    rank_trainer = item_up_rank(client, 6007, 6007)
    rank_snap1 = role_snapshot(client)
    rank_first = item_up_rank(client, 10407, 10413)
    rank_snap2 = role_snapshot(client)
    rank_second = item_up_rank(client, 10401, 10407)
    rank_snap3 = role_snapshot(client)
    rank_bag = dict(bag_items(client))
    rank_ranks = bag_ranks(client)
    failures += not step(
        "M41 cs_item_up_rank refuses 3/4/5/7, upgrades trainer and chains ranks",
        rank_missing == {"status": 3, "ok": True}
        and rank_no_material == {"status": 4, "ok": True}
        and rank_mismatch == {"status": 5, "ok": True}
        and rank_not_equip == {"status": 7, "ok": True}
        and rank_trainer == {"status": 1, "uid": 6007, "cost_uid": 0,
                             "level": 1, "rank": 1, "ok": True}
        and rank_snap1["badge"] == rank_snap0["badge"] - 1322
        and rank_snap1["coin"] == rank_snap0["coin"]
        and rank_first == {"status": 1, "uid": 10407, "cost_uid": 10413,
                           "level": 1, "rank": 1, "ok": True}
        and rank_snap2["coin"] == rank_snap1["coin"] - 4054
        and rank_second == {"status": 1, "uid": 10401, "cost_uid": 10407,
                            "level": 1, "rank": 2, "ok": True}
        and rank_snap3["coin"] == rank_snap0["coin"] - 16218
        and rank_bag.get(6007) == 1
        and rank_bag.get(10401) == 1
        and rank_bag.get(10407, 0) == 0
        and rank_bag.get(10413, 0) == 0
        and rank_bag.get(10204) == 1
        and rank_bag.get(20425) == 1
        and rank_ranks.get(6007) == 1
        and rank_ranks.get(10401) == 2
        and rank_ranks.get(10407, 0) == 0
        and rank_ranks.get(10413, 0) == 0,
        f"refuse=({rank_missing},{rank_no_material},{rank_mismatch},"
        f"{rank_not_equip}) trainer={rank_trainer} "
        f"badge={rank_snap0['badge']}->{rank_snap1['badge']} "
        f"first={rank_first} coin={rank_snap1['coin']}->{rank_snap2['coin']} "
        f"second={rank_second} coin2={rank_snap2['coin']}->{rank_snap3['coin']} "
        f"bag=({rank_bag.get(6007)},{rank_bag.get(10401)},"
        f"{rank_bag.get(10407, 0)},{rank_bag.get(10413, 0)},"
        f"{rank_bag.get(10204)},{rank_bag.get(20425)}) "
        f"ranks=({rank_ranks.get(6007)},{rank_ranks.get(10401)},"
        f"{rank_ranks.get(10407, 0)},{rank_ranks.get(10413, 0)})")

    # M41 legendary forge (0x29AE -> 0x29AF): 10719 (阿波罗的光剑) is the
    # rank-10 pink precursor of legendary 10769 (阿图姆的光剑), costtype 1
    # consumes 200 each of 32027..32030. Refusals cover missing/bad-main/
    # low-rank/already/insufficient and must not consume anything. Four same-id
    # up-rank calls walk 10719 from rank 0 -> 1 -> 3 -> 7 -> 10 for 20,780,452
    # 金币; equipping it then forging rekeys item_rank and item_equip to 10769
    # and clears all four material stacks.
    mail_draw(client, mail_grant(client, MAIL_BOX, MAIL_TID,
                                 "M41 legend gold", 20007, 30000000))
    mail_draw(client, mail_grant(client, MAIL_BOX, MAIL_TID,
                                 "M41 legend precursor", 10719, 5))
    mail_draw(client, mail_grant(client, MAIL_BOX, MAIL_TID,
                                 "M41 legend already", 10770, 1))
    mail_draw(client, mail_grant(client, MAIL_BOX, MAIL_TID,
                                 "M41 legend not main", 10101, 1))
    legend_missing = item_make_legend(client, 999999)
    legend_bad_main = item_make_legend(client, 10101)
    legend_low_rank = item_make_legend(client, 10719)
    legend_already = item_make_legend(client, 10770)
    legend_snap0 = role_snapshot(client)
    legend_rank_calls = [item_up_rank(client, 10719, 10719) for _ in range(4)]
    legend_rank_bag = bag_ranks(client)
    legend_equip = item_up_equip(client, owner_ger_id, 1, 10719)
    legend_equips_before = item_equips(client)
    legend_no_material = item_make_legend(client, 10719, owner_ger_id)
    legend_after_refuse_bag = dict(bag_items(client))
    failures += not step(
        "M41 cs_item_make_legend refuses 2/4/6 and stays at 10719 before forging",
        legend_missing == {"status": 2, "ok": True}
        and legend_bad_main == {"status": 4, "ok": True}
        and legend_low_rank == {"status": 4, "ok": True}
        and legend_already == {"status": 5, "ok": True}
        and [call.get("rank") for call in legend_rank_calls] == [1, 3, 7, 10]
        and all(call == {"status": 1, "uid": 10719, "cost_uid": 0,
                         "level": 1, "rank": expected, "ok": True}
                for call, expected in zip(legend_rank_calls,
                                          (1, 3, 7, 10)))
        and legend_rank_bag.get(10719) == 10
        and legend_equip == (1, owner_ger_id, 1, 10719, True)
        and any(row["item_id"] == 10719 and row["ger_id"] == owner_ger_id
                and row["pos"] == 1 for row in legend_equips_before)
        and legend_no_material == {"status": 6, "ok": True}
        and legend_after_refuse_bag.get(10719) == 1
        and legend_after_refuse_bag.get(10770) == 1
        and all(legend_after_refuse_bag.get(mid, 0) == 0
                for mid in (32027, 32028, 32029, 32030)),
        f"refuse=({legend_missing},{legend_bad_main},{legend_low_rank},"
        f"{legend_already},{legend_no_material}) "
        f"calls={legend_rank_calls} ranks={legend_rank_bag.get(10719)} "
        f"equip={legend_equip} equips={legend_equips_before} "
        f"bag=({legend_after_refuse_bag.get(10719)},"
        f"{legend_after_refuse_bag.get(10770, 0)})")

    for legend_material in (32027, 32028, 32029, 32030):
        mail_draw(client, mail_grant(client, MAIL_BOX, MAIL_TID,
                                     f"M41 legend material {legend_material}",
                                     legend_material, 200))
    legend_ok = item_make_legend(client, 10719, owner_ger_id)
    legend_snap1 = role_snapshot(client)
    legend_after_bag = dict(bag_items(client))
    legend_after_ranks = bag_ranks(client)
    legend_after_equips = item_equips(client)
    legend_after_already = item_make_legend(client, 10769)
    failures += not step(
        "M41 cs_item_make_legend consumes 4x200 materials and rekeys 10719->10769",
        legend_ok == {"status": 1, "uid": 10719, "item_id": 10769, "ok": True}
        and legend_snap1["coin"] == legend_snap0["coin"] - 20780452
        and legend_after_bag.get(10719, 0) == 0
        and legend_after_bag.get(10769) == 1
        and legend_after_bag.get(10770) == 1
        and all(legend_after_bag.get(mid, 0) == 0
                for mid in (32027, 32028, 32029, 32030))
        and legend_after_ranks.get(10769) == 10
        and legend_after_ranks.get(10719, 0) == 0
        and any(row["item_id"] == 10769 and row["ger_id"] == owner_ger_id
                and row["pos"] == 1 for row in legend_after_equips)
        and not any(row["item_id"] == 10719 for row in legend_after_equips)
        and legend_after_already == {"status": 5, "ok": True},
        f"ok={legend_ok} coin={legend_snap0['coin']}->{legend_snap1['coin']} "
        f"bag=({legend_after_bag.get(10719, 0)},"
        f"{legend_after_bag.get(10769, 0)},{legend_after_bag.get(10770, 0)},"
        f"{[legend_after_bag.get(mid, 0) for mid in (32027, 32028, 32029, 32030)]}) "
        f"ranks=({legend_after_ranks.get(10769)},{legend_after_ranks.get(10719, 0)}) "
        f"equips={legend_after_equips} again={legend_after_already}")

    # M41 perfect refine (0x29A6 -> 0x29A7): 10769 (rank 10, equipped) advances
    # through xml/item/rank_item_perfect stages 1..5 to rank 15. Stage key is
    # itemRank-9, costs are coin 5m/15m/45m/100m/300m (465m total), rankstone
    # 20044 500/650/900/1250/1700 (5000 total) and 1/2/3/4/5 copies of 10719
    # (reverse legendary_item row legitem). The fifth call then answers 5.
    mail_draw(client, mail_grant(client, MAIL_BOX, MAIL_TID,
                                 "M41 pft coin", 20007, 520000000))
    mail_draw(client, mail_grant(client, MAIL_BOX, MAIL_TID,
                                 "M41 pft material", 10719, 15))
    mail_draw(client, mail_grant(client, MAIL_BOX, MAIL_TID,
                                 "M41 pft low rank", 10720, 1))
    pft_snap0 = role_snapshot(client)
    pft_missing = item_pft_up_rank(client, 999999, [])
    pft_cannot = item_pft_up_rank(client, 10101, [])
    pft_low = item_pft_up_rank(client, 10720, [])
    pft_no_material = item_pft_up_rank(client, 10769, [999998])
    pft_short = item_pft_up_rank(client, 10769, [10719])
    pft_bag0 = dict(bag_items(client))
    pft_ranks0 = bag_ranks(client)
    pft_snap1 = role_snapshot(client)
    failures += not step(
        "M41 cs_item_pft_uprank refuses 2/8/7/3/6 and consumes nothing",
        pft_missing == {"status": 2, "ok": True}
        and pft_cannot == {"status": 8, "ok": True}
        and pft_low == {"status": 7, "ok": True}
        and pft_no_material == {"status": 3, "ok": True}
        and pft_short == {"status": 6, "ok": True}
        and pft_bag0.get(10719) == 15
        and pft_bag0.get(10720) == 1
        and pft_bag0.get(20044, 0) == 0
        and pft_ranks0.get(10769) == 10
        and pft_snap1["coin"] == pft_snap0["coin"],
        f"refuse=({pft_missing},{pft_cannot},{pft_low},{pft_no_material},"
        f"{pft_short}) bag=({pft_bag0.get(10719)},"
        f"{pft_bag0.get(10720)},{pft_bag0.get(20044, 0)}) "
        f"rank={pft_ranks0.get(10769)} coin={pft_snap0['coin']}->"
        f"{pft_snap1['coin']}")

    mail_draw(client, mail_grant(client, MAIL_BOX, MAIL_TID,
                                 "M41 pft rankstone", 20044, 5000))
    pft_chain_snap0 = role_snapshot(client)
    pft_calls = []
    for pft_need in (1, 2, 3, 4, 5):
        pft_calls.append(item_pft_up_rank(client, 10769, [10719] * pft_need,
                                          owner_ger_id))
    pft_chain_snap1 = role_snapshot(client)
    pft_bag1 = dict(bag_items(client))
    pft_ranks1 = bag_ranks(client)
    pft_equips1 = item_equips(client)
    pft_max = item_pft_up_rank(client, 10769, [])
    failures += not step(
        "M41 cs_item_pft_uprank chains rank 10->15 over five stages and refuses 5 at max",
        all(call == {"status": 1, "rank": 11 + idx, "uid": 10769,
                     "materials": [10719] * need, "ok": True}
            for idx, (call, need) in enumerate(zip(pft_calls,
                                                   (1, 2, 3, 4, 5))))
        and pft_chain_snap0["coin"] - pft_chain_snap1["coin"] == 465000000
        and pft_bag1.get(10719, 0) == 0
        and pft_bag1.get(20044, 0) == 0
        and pft_ranks1.get(10769) == 15
        and any(row["item_id"] == 10769 and row["ger_id"] == owner_ger_id
                and row["pos"] == 1 for row in pft_equips1)
        and pft_max == {"status": 5, "ok": True},
        f"calls={pft_calls} coin={pft_chain_snap0['coin']}->"
        f"{pft_chain_snap1['coin']} bag=({pft_bag1.get(10719, 0)},"
        f"{pft_bag1.get(20044, 0)}) rank={pft_ranks1.get(10769)} "
        f"equips={pft_equips1} max={pft_max}")

    # M41 legendary refine (0x29B0 -> 0x29B1): 10769 is now rank 15 and equipped.
    # Stages legendary=101..105 needrank=11..15, costtype 1 maps phyitem1..5 to
    # 32027..32030 and 32035 (200,200,200,200,1000 each stage). Check 2/3/5/6
    # refusals first, then chain levels 1..5 and status 4 at max.
    mail_draw(client, mail_grant(client, MAIL_BOX, MAIL_TID,
                                 "M41 legend precursor", 10719, 1))
    mail_draw(client, mail_grant(client, MAIL_BOX, MAIL_TID,
                                 "M41 legend low rank", 10775, 1))
    leg2_missing = item_legend_uprank(client, 999999)
    leg2_cannot = item_legend_uprank(client, 10719)
    leg2_need = item_legend_uprank(client, 10775)
    leg2_bag0 = dict(bag_items(client))
    leg2_legends0 = bag_legends(client)
    leg2_short = item_legend_uprank(client, 10769)
    failures += not step(
        "M41 cs_legend_uprank refuses 2/3/5/6 and consumes nothing",
        leg2_missing == {"status": 2, "ok": True}
        and leg2_cannot == {"status": 3, "ok": True}
        and leg2_need == {"status": 5, "ok": True}
        and leg2_short == {"status": 6, "ok": True}
        and leg2_bag0.get(10769) == 1
        and leg2_bag0.get(10719) == 1
        and leg2_bag0.get(10775) == 1
        and leg2_bag0.get(32027, 0) == 0
        and leg2_legends0.get(10769, 0) == 0,
        f"refuse=({leg2_missing},{leg2_cannot},{leg2_need},{leg2_short}) "
        f"bag=({leg2_bag0.get(10769)},{leg2_bag0.get(10719)},"
        f"{leg2_bag0.get(10775)},{leg2_bag0.get(32027, 0)}) "
        f"legends={leg2_legends0}")

    for leg2_mid, leg2_count, leg2_title in (
            (32027, 1000, "M41 legend phy1"),
            (32028, 1000, "M41 legend phy2"),
            (32029, 1000, "M41 legend phy3"),
            (32030, 1000, "M41 legend phy4"),
            (32035, 5000, "M41 legend tail")):
        mail_draw(client, mail_grant(client, MAIL_BOX, MAIL_TID,
                                     leg2_title, leg2_mid, leg2_count))
    leg2_calls = [item_legend_uprank(client, 10769, owner_ger_id)
                  for _ in range(5)]
    leg2_bag1 = dict(bag_items(client))
    leg2_legends1 = bag_legends(client)
    leg2_equips1 = item_equips(client)
    leg2_max = item_legend_uprank(client, 10769)
    failures += not step(
        "M41 cs_legend_uprank chains legend 0->5 with 5x(200/200/200/200/1000) "
        "and refuses 4 at max",
        all(call == {"status": 1, "uid": 10769, "level": lvl, "ok": True}
            for lvl, call in enumerate(leg2_calls, 1))
        and all(leg2_bag1.get(mid, 0) == 0
                for mid in (32027, 32028, 32029, 32030, 32035))
        and leg2_legends1.get(10769) == 5
        and any(row["item_id"] == 10769 and row["ger_id"] == owner_ger_id
                and row["pos"] == 1 and row["legend_level"] == 5
                for row in leg2_equips1)
        and leg2_max == {"status": 4, "ok": True}
        and leg2_bag0.get(10719) == 1,
        f"calls={leg2_calls} bag="
        f"{[leg2_bag1.get(mid, 0) for mid in (32027, 32028, 32029, 32030, 32035)]} "
        f"legends={leg2_legends1.get(10769)} equips={leg2_equips1} "
        f"max={leg2_max}")

    # M41 god forge (0x29B8 -> 0x29B9): 10769 is rank 15 + legend level 5
    # and equipped after the legendary-refine slice, so it satisfies
    # xml/item/transformpink's 10769 -> 10801 recipe (32100 x1). 10770 (rank 0)
    # checks the 精炼等级 gate, 10837/15813 check the blackgold rank-100 and
    # trainer rank-10 gates, and 10101 is not in any forge table.
    mail_draw(client, mail_grant(client, MAIL_BOX, MAIL_TID,
                                 "M41 god forge unique", 10837, 1))
    mail_draw(client, mail_grant(client, MAIL_BOX, MAIL_TID,
                                 "M41 god forge trainer", 15813, 1))
    gf_missing = item_god_forge(client, 999999)
    gf_not_god = item_god_forge(client, 10101)
    gf_low_god = item_god_forge(client, 10770)
    gf_low_unique = item_god_forge(client, 10837)
    gf_low_trainer = item_god_forge(client, 15813)
    gf_short = item_god_forge(client, 10769, owner_ger_id)
    gf_bag0 = dict(bag_items(client))
    failures += not step(
        "M41 cs_item_god_forge refuses 2/3/5 and consumes nothing",
        gf_missing == {"status": 2, "ok": True}
        and gf_not_god == {"status": 2, "ok": True}
        and gf_low_god == {"status": 3, "ok": True}
        and gf_low_unique == {"status": 3, "ok": True}
        and gf_low_trainer == {"status": 3, "ok": True}
        and gf_short == {"status": 5, "ok": True}
        and gf_bag0.get(10769) == 1
        and gf_bag0.get(32100, 0) == 0,
        f"refuse=({gf_missing},{gf_not_god},{gf_low_god},{gf_low_unique},"
        f"{gf_low_trainer},{gf_short}) "
        f"bag=({gf_bag0.get(10769)},{gf_bag0.get(32100, 0)})")

    mail_draw(client, mail_grant(client, MAIL_BOX, MAIL_TID,
                                 "M41 god forge material", 32100, 1))
    gf_ok = item_god_forge(client, 10769, owner_ger_id)
    gf_bag1 = dict(bag_items(client))
    gf_equips1 = item_equips(client)
    failures += not step(
        "M41 cs_item_god_forge transforms 10769->10801 and moves the equip row",
        gf_ok == {"status": 1, "uid": 10769, "item_id": 10801, "ok": True}
        and gf_bag1.get(10769, 0) == 0
        and gf_bag1.get(10801) == 2
        and gf_bag1.get(32100, 0) == 0
        and any(row["item_id"] == 10801 and row["ger_id"] == owner_ger_id
                and row["pos"] == 1 for row in gf_equips1)
        and not any(row["item_id"] == 10769 for row in gf_equips1),
        f"ok={gf_ok} bag=({gf_bag1.get(10769, 0)},{gf_bag1.get(10801)},"
        f"{gf_bag1.get(32100, 0)}) equips={gf_equips1}")

    # M41 rune refine (0x29A8 -> 0x29A9): star-6 Type-41 runes 5017/5018/5019
    # share Type+Star so 5018/5019 act as distinct UIDs. First 5018 (rank 0)
    # consumes 5019 (rank 0) -> rank 1 for 16,000,000 coin; then 5017 (rank 0)
    # consumes 5018 (rank 1) -> rank min(10, 0+1+1)=2, cost
    # 41,600,000 - 16,000,000 = 25,600,000. 5020 differs in Type, 5035 in Star.
    for sr_item, sr_title in (
            (5018, "M41 rune main"), (5019, "M41 rune first mat"),
            (5017, "M41 rune second main"), (5020, "M41 rune other type"),
            (5035, "M41 rune other star"), (10719, "M41 rune non-rune")):
        mail_draw(client, mail_grant(client, MAIL_BOX, MAIL_TID, sr_title,
                                     sr_item, 1))
    mail_draw(client, mail_grant(client, MAIL_BOX, MAIL_TID,
                                 "M41 rune coin", 33107, 200000))
    sr_sell = client.call(0x296F,
                          struct.pack(">H", 1) + struct.pack(">Q", 33107))
    assert sr_sell.cmd == 0x2970, hex(sr_sell.cmd)
    drain_pushes(client)
    sr_snap0 = role_snapshot(client)
    sr_bag0 = dict(bag_items(client))
    sr_levels0 = bag_levels(client)
    sr_ranks0 = bag_ranks(client)
    sr_exps0 = bag_item_exps(client)
    sr_missing = item_stone_uprank(client, 999999, 5019)
    sr_not_rune = item_stone_uprank(client, 10719, 5019)
    sr_no_cost = item_stone_uprank(client, 5018, 999999)
    sr_bad_type = item_stone_uprank(client, 5018, 5020)
    sr_bad_star = item_stone_uprank(client, 5018, 5035)
    failures += not step(
        "M41 cs_item_stone_uprank refuses 2/3/5/6 and consumes nothing",
        sr_missing == {"status": 2, "ok": True}
        and sr_not_rune == {"status": 3, "ok": True}
        and sr_no_cost == {"status": 5, "ok": True}
        and sr_bad_type == {"status": 6, "ok": True}
        and sr_bad_star == {"status": 6, "ok": True}
        and dict(bag_items(client)) == sr_bag0
        and bag_levels(client) == sr_levels0
        and bag_ranks(client) == sr_ranks0
        and bag_item_exps(client) == sr_exps0
        and role_snapshot(client)["coin"] == sr_snap0["coin"],
        f"refuse=({sr_missing},{sr_not_rune},{sr_no_cost},"
        f"{sr_bad_type},{sr_bad_star}) coin={sr_snap0['coin']}")

    sr1 = item_stone_uprank(client, 5018, 5019)
    sr1_coin = role_snapshot(client)["coin"]
    sr1_bag = dict(bag_items(client))
    sr1_levels = bag_levels(client)
    sr1_ranks = bag_ranks(client)
    sr1_exps = bag_item_exps(client)
    failures += not step(
        "M41 cs_item_stone_uprank raises 5018 to rank 1 for 16,000,000 coin "
        "and consumes 5019",
        sr1["status"] == 1 and sr1["item_id"] == 5018
        and sr1["level"] == 1 and sr1["rank"] == 1 and sr1["count"] == 1
        and sr1["exp"] == 0 and sr1["uid"] == 5018
        and sr1["cost_uid"] == 5019 and sr1["ok"]
        and sr1_coin == sr_snap0["coin"] - 16000000
        and sr1_bag.get(5019, 0) == 0
        and sr1_bag.get(5018) == 1
        and sr1_levels.get(5018) == 1
        and sr1_ranks.get(5018) == 1
        and sr1_exps.get(5018, 0) == 0,
        f"res={sr1} coin={sr_snap0['coin']}->{sr1_coin} "
        f"bag=({sr1_bag.get(5018)},{sr1_bag.get(5019, 0)}) "
        f"levels={sr1_levels.get(5018)} ranks={sr1_ranks.get(5018)} "
        f"exps={sr1_exps.get(5018, 0)}")

    sr2 = item_stone_uprank(client, 5017, 5018)
    sr2_coin = role_snapshot(client)["coin"]
    sr2_bag = dict(bag_items(client))
    sr2_levels = bag_levels(client)
    sr2_ranks = bag_ranks(client)
    sr2_exps = bag_item_exps(client)
    failures += not step(
        "M41 cs_item_stone_uprank adds material rank: 5017 + rank-1 5018 "
        "becomes rank 2 for 25,600,000 coin",
        sr2["status"] == 1 and sr2["item_id"] == 5017
        and sr2["level"] == 1 and sr2["rank"] == 2 and sr2["count"] == 1
        and sr2["exp"] == 0 and sr2["uid"] == 5017
        and sr2["cost_uid"] == 5018 and sr2["ok"]
        and sr2_coin == sr1_coin - 25600000
        and sr2_bag.get(5018, 0) == 0
        and sr2_bag.get(5017) == 1
        and sr2_levels.get(5017) == 1
        and sr2_ranks.get(5017) == 2
        and sr2_exps.get(5017, 0) == 0,
        f"res={sr2} coin={sr1_coin}->{sr2_coin} "
        f"bag=({sr2_bag.get(5017)},{sr2_bag.get(5018, 0)}) "
        f"levels={sr2_levels.get(5017)} ranks={sr2_ranks.get(5017)} "
        f"exps={sr2_exps.get(5017, 0)}")

    # M41 rune legendary forge (0x29B2 -> 0x29B3): PM_NodeEquipmentTrainLayerLegendMain
    # selectLegendCost requires template Star == 7 and rank > 9. Source 5037
    # (7-star Type-41 rune) advances by four same-id item_up_rank calls to rank
    # 10, then transforms to god Type-73 5063 for 32066 x200; 5057 (7-star
    # Type-59 essence) advances to rank 10 and maps to god Type-79 5061 for
    # 32067 x200. God types 73..80 answer 5 (already legendary).
    mail_draw(client, mail_grant(client, MAIL_BOX, MAIL_TID,
                                 "M41 stone legend gold", 20007, 300000000))
    for sl_item, sl_count, sl_title in (
            (5037, 5, "M41 stone legend rune"),
            (5038, 1, "M41 stone legend low"),
            (5064, 1, "M41 stone legend already"),
            (5057, 5, "M41 stone legend essence")):
        mail_draw(client, mail_grant(client, MAIL_BOX, MAIL_TID, sl_title,
                                     sl_item, sl_count))
    sl_rank_calls = [item_up_rank(client, 5037, 5037) for _ in range(4)]
    sl_ess_rank_calls = [item_up_rank(client, 5057, 5057)
                         for _ in range(4)]
    sl_equip = item_up_equip(client, owner_ger_id, 1, 5037)
    sl_missing = item_stone_legend(client, 999999)
    sl_bad = item_stone_legend(client, 10101)
    sl_low = item_stone_legend(client, 5038)
    sl_already = item_stone_legend(client, 5064)
    sl_short = item_stone_legend(client, 5037, owner_ger_id)
    sl_bag0 = dict(bag_items(client))
    sl_ranks0 = bag_ranks(client)
    sl_equips0 = item_equips(client)
    failures += not step(
        "M41 cs_item_stone_legend refuses 2/4/5/6 and keeps 5037 rank 10 "
        "equipped before forging",
        [call.get("rank") for call in sl_rank_calls] == [1, 3, 7, 10]
        and [call.get("rank") for call in sl_ess_rank_calls] == [1, 3, 7, 10]
        and sl_equip == (1, owner_ger_id, 1, 5037, True)
        and sl_missing == {"status": 2, "ok": True}
        and sl_bad == {"status": 4, "ok": True}
        and sl_low == {"status": 4, "ok": True}
        and sl_already == {"status": 5, "ok": True}
        and sl_short == {"status": 6, "ok": True}
        and sl_bag0.get(5037) == 1
        and sl_bag0.get(5038) == 1
        and sl_bag0.get(5057) == 1
        and sl_bag0.get(5064) == 1
        and sl_bag0.get(32066, 0) == 0
        and sl_bag0.get(32067, 0) == 0
        and sl_ranks0.get(5037) == 10
        and sl_ranks0.get(5057) == 10
        and any(row["item_id"] == 5037 and row["ger_id"] == owner_ger_id
                and row["pos"] == 1 for row in sl_equips0),
        f"ranks={[c.get('rank') for c in sl_rank_calls]}/"
        f"{[c.get('rank') for c in sl_ess_rank_calls]} equip={sl_equip} "
        f"refuse=({sl_missing},{sl_bad},{sl_low},{sl_already},{sl_short}) "
        f"bag={ {k: sl_bag0.get(k, 0) for k in (5037, 5038, 5057, 5064, 32066, 32067)} } "
        f"ranks_map={sl_ranks0} equips={sl_equips0}")

    mail_draw(client, mail_grant(client, MAIL_BOX, MAIL_TID,
                                 "M41 stone legend normal mat", 32066, 200))
    mail_draw(client, mail_grant(client, MAIL_BOX, MAIL_TID,
                                 "M41 stone legend essence mat", 32067, 200))
    sl_ok = item_stone_legend(client, 5037, owner_ger_id)
    sl_bag1 = dict(bag_items(client))
    sl_ranks1 = bag_ranks(client)
    sl_equips1 = item_equips(client)
    failures += not step(
        "M41 cs_item_stone_legend transforms 5037->5063 for 32066x200 and "
        "moves the equip and rank state",
        sl_ok == {"status": 1, "new_uid": 5063, "old_uid": 5037,
                  "pos": 1, "ger_id": owner_ger_id, "ok": True}
        and sl_bag1.get(5037, 0) == 0
        and sl_bag1.get(5063) == 1
        and sl_bag1.get(32066, 0) == 0
        and sl_bag1.get(32067) == 200
        and sl_bag1.get(5038) == 1
        and sl_bag1.get(5057) == 1
        and sl_ranks1.get(5063) == 10
        and sl_ranks1.get(5037, 0) == 0
        and any(row["item_id"] == 5063 and row["ger_id"] == owner_ger_id
                and row["pos"] == 1 for row in sl_equips1)
        and not any(row["item_id"] == 5037 for row in sl_equips1),
        f"res={sl_ok} bag={ {k: sl_bag1.get(k, 0) for k in (5037, 5063, 32066, 32067)} } "
        f"ranks={sl_ranks1} equips={sl_equips1}")

    sl_again = item_stone_legend(client, 5063)
    sl_ess_ok = item_stone_legend(client, 5057)
    sl_bag2 = dict(bag_items(client))
    sl_ranks2 = bag_ranks(client)
    failures += not step(
        "M41 cs_item_stone_legend maps essence 5057->5061 for 32067x200 and "
        "rejects already-legendary 5063",
        sl_again == {"status": 5, "ok": True}
        and sl_ess_ok == {"status": 1, "new_uid": 5061, "old_uid": 5057,
                          "pos": 0, "ger_id": 0, "ok": True}
        and sl_bag2.get(5057, 0) == 0
        and sl_bag2.get(5061) == 1
        and sl_bag2.get(32067, 0) == 0
        and sl_ranks2.get(5061) == 10
        and sl_ranks2.get(5057, 0) == 0
        and sl_bag2.get(5063) == 1,
        f"again={sl_again} ess={sl_ess_ok} "
        f"bag={ {k: sl_bag2.get(k, 0) for k in (5057, 5061, 5063, 32067)} } "
        f"ranks={sl_ranks2}")

    # M41 粉色装备升品 (0x29B6 -> 0x29B7): 10838 uses
    # super_equip_rank_level (rank1=15000, rank2=33000, max100=20010000) and
    # super_equip_rank_cost materials (20101=100, 20102=500, 20104=10000,
    # 21217=20010000). 13002 is blackgold (SubStar=2) with
    # blackgold_equip_rank_level (rank1=100, rank2=200) and 32159=100.
    urp_mail = (
        (10838, 1, "M41 pink rank super"),
        (13002, 1, "M41 pink rank blackgold"),
        (20101, 1, "M41 pink rank exp 100"),
        (20102, 30, "M41 pink rank exp 500"),
        (20104, 2, "M41 pink rank exp 10000"),
        (21217, 1, "M41 pink rank max exp"),
        (32159, 2, "M41 pink rank blackgold mat"),
        (21176, 1, "M41 pink rank stone mat"),
    )
    for urp_item, urp_count, urp_title in urp_mail:
        mail_draw(client, mail_grant(client, MAIL_BOX, MAIL_TID, urp_title,
                                     urp_item, urp_count))
    urp_missing = item_up_rank_pink(client, 999999, 20101, 1)
    urp_nonpink = item_up_rank_pink(client, 10101, 20101, 1)
    urp_wrong = item_up_rank_pink(client, 10838, 21176, 1)
    urp_short = item_up_rank_pink(client, 10838, 20102, 31)
    urp_zero = item_up_rank_pink(client, 10838, 20102, 0)
    urp_bag0 = dict(bag_items(client))
    urp_tiny = item_up_rank_pink(client, 10838, 20101, 1)
    urp_bag1 = dict(bag_items(client))
    urp_ranks1 = bag_ranks(client)
    urp_rots1 = bag_rank_over_tims(client)
    failures += not step(
        "M41 cs_item_up_rank_pink refuses 2/2/5/4/4 and accumulates 100 exp "
        "without increasing rank",
        urp_missing == {"status": 2, "ok": True}
        and urp_nonpink == {"status": 2, "ok": True}
        and urp_wrong == {"status": 5, "ok": True}
        and urp_short == {"status": 4, "ok": True}
        and urp_zero == {"status": 4, "ok": True}
        and urp_bag0.get(10838) == 1
        and urp_bag0.get(13002) == 1
        and urp_bag0.get(20101) == 1
        and urp_bag0.get(20102) == 30
        and urp_bag0.get(20104) == 2
        and urp_bag0.get(21217) == 1
        and urp_bag0.get(32159) == 2
        and urp_bag0.get(21176) == 1
        and urp_tiny == {"status": 1, "uid": 10838, "rank": 0,
                         "rank_over_tim": 100, "ok": True}
        and urp_bag1.get(10838) == 1
        and urp_bag1.get(20101, 0) == 0
        and urp_bag1.get(20102) == 30
        and urp_bag1.get(21176) == 1
        and urp_ranks1.get(10838) == 0
        and urp_rots1.get(10838) == 100,
        f"refuse=({urp_missing},{urp_nonpink},{urp_wrong},{urp_short},"
        f"{urp_zero}) tiny={urp_tiny} "
        f"bag={ {k: urp_bag1.get(k, 0) for k in (10838, 13002, 20101, 20102, 20104, 21217, 32159, 21176)} } "
        f"rank={urp_ranks1.get(10838)} rot={urp_rots1.get(10838)}")

    urp_one = item_up_rank_pink(client, 10838, 20102, 30)
    urp_two = item_up_rank_pink(client, 10838, 20104, 2)
    urp_bg = item_up_rank_pink(client, 13002, 32159, 2)
    urp_bag2 = dict(bag_items(client))
    urp_ranks2 = bag_ranks(client)
    urp_rots2 = bag_rank_over_tims(client)
    failures += not step(
        "M41 cs_item_up_rank_pink raises 10838 rank 0->1->2 with "
        "rankOverTim 15100/35100 and blackgold 13002 rank 0->2 with exp 200",
        urp_one == {"status": 1, "uid": 10838, "rank": 1,
                    "rank_over_tim": 15100, "ok": True}
        and urp_two == {"status": 1, "uid": 10838, "rank": 2,
                        "rank_over_tim": 35100, "ok": True}
        and urp_bg == {"status": 1, "uid": 13002, "rank": 2,
                       "rank_over_tim": 200, "ok": True}
        and urp_bag2.get(20102, 0) == 0
        and urp_bag2.get(20104, 0) == 0
        and urp_bag2.get(32159, 0) == 0
        and urp_ranks2.get(10838) == 2
        and urp_ranks2.get(13002) == 2
        and urp_rots2.get(10838) == 35100
        and urp_rots2.get(13002) == 200,
        f"one={urp_one} two={urp_two} bg={urp_bg} "
        f"bag={ {k: urp_bag2.get(k, 0) for k in (20102, 20104, 32159)} } "
        f"ranks={urp_ranks2} rots={urp_rots2}")

    urp_max = item_up_rank_pink(client, 10838, 21217, 1)
    urp_max_refuse = item_up_rank_pink(client, 10838, 21176, 1)
    urp_bag3 = dict(bag_items(client))
    urp_ranks3 = bag_ranks(client)
    urp_rots3 = bag_rank_over_tims(client)
    failures += not step(
        "M41 cs_item_up_rank_pink clamps 10838 at rank 100 / 20010000 and "
        "rejects further refine with 3 without consuming material",
        urp_max == {"status": 1, "uid": 10838, "rank": 100,
                    "rank_over_tim": 20010000, "ok": True}
        and urp_max_refuse == {"status": 3, "ok": True}
        and urp_bag3.get(10838) == 1
        and urp_bag3.get(13002) == 1
        and urp_bag3.get(21217, 0) == 0
        and urp_bag3.get(21176) == 1
        and urp_ranks3.get(10838) == 100
        and urp_ranks3.get(13002) == 2
        and urp_rots3.get(10838) == 20010000
        and urp_rots3.get(13002) == 200,
        f"max={urp_max} refuse={urp_max_refuse} "
        f"bag={ {k: urp_bag3.get(k, 0) for k in (10838, 13002, 21217, 21176)} } "
        f"ranks={urp_ranks3} rots={urp_rots3}")

    # M41 符石吞噬 (0x2992 -> 0x2993): target 5001 (Type41 star2) starts at
    # exp 0; materials 5002 (base 9), 5030 (Type40 star3 base 72), 5031
    # (Type40 star4 base 300), 5032 (Type40 star5 base 600) and 5033
    # (Type40 star6 base 1200). 5004 is ranked to 1 first to test the
    # base * (rank + 1) multiplier. 5048 is a Type60 star5 essence target and
    # 5049 a Type59 star5 special material (base 600).
    ste_mail = (
        (5001, 1, "M41 stone eat target"),
        (5002, 1, "M41 stone eat mat normal"),
        (5003, 1, "M41 stone eat mat rank"),
        (5004, 2, "M41 stone eat mat rank copies"),
        (5030, 1, "M41 stone eat card star3"),
        (5031, 1, "M41 stone eat card star4"),
        (5032, 1, "M41 stone eat card star5"),
        (5033, 1, "M41 stone eat card star6"),
        (5029, 1, "M41 stone eat exp card target"),
        (5016, 1, "M41 stone eat equipped mat"),
        (5048, 1, "M41 stone eat essence target"),
        (5049, 1, "M41 stone eat essence mat"),
    )
    for ste_item, ste_count, ste_title in ste_mail:
        mail_draw(client, mail_grant(client, MAIL_BOX, MAIL_TID, ste_title,
                                     ste_item, ste_count))
    ste_equip = item_up_equip(client, owner_ger_id, 60, 5016)
    ste_missing_target = item_stone_eat(client, 999999, [5002])
    ste_expcard_target = item_stone_eat(client, 5029, [5002])
    ste_nonrune_target = item_stone_eat(client, 10101, [5002])
    ste_zero = item_stone_eat(client, 5001, [])
    ste_missing_mat = item_stone_eat(client, 5001, [5998])
    ste_self = item_stone_eat(client, 5001, [5001])
    ste_equipped_mat = item_stone_eat(client, 5001, [5016])
    ste_bag0 = dict(bag_items(client))
    ste_levels0 = bag_levels(client)
    ste_exps0 = bag_item_exps(client)
    failures += not step(
        "M41 cs_stone_eat refuses 5/8/5/3/4/3/2 without consuming materials "
        "or changing target exp/level",
        ste_equip == (1, owner_ger_id, 60, 5016, True)
        and ste_missing_target == {"status": 5, "ok": True}
        and ste_expcard_target == {"status": 8, "ok": True}
        and ste_nonrune_target == {"status": 5, "ok": True}
        and ste_zero == {"status": 3, "ok": True}
        and ste_missing_mat == {"status": 4, "ok": True}
        and ste_self == {"status": 3, "ok": True}
        and ste_equipped_mat == {"status": 2, "ok": True}
        and ste_bag0.get(5001) == 1
        and ste_bag0.get(5002) == 1
        and ste_bag0.get(5003) == 1
        and ste_bag0.get(5004) == 2
        and ste_bag0.get(5030) == 1
        and ste_bag0.get(5031) == 1
        and ste_bag0.get(5032) == 1
        and ste_bag0.get(5033) == 1
        and ste_bag0.get(5048) == 1
        and ste_bag0.get(5049) == 1
        and ste_levels0.get(5001) == 1
        and ste_exps0.get(5001, 0) == 0,
        f"equip={ste_equip} refuse=({ste_missing_target},{ste_expcard_target},"
        f"{ste_nonrune_target},{ste_zero},{ste_missing_mat},{ste_self},"
        f"{ste_equipped_mat}) bag={ste_bag0} level={ste_levels0.get(5001)} "
        f"exp={ste_exps0.get(5001)}")

    ste_eat1 = item_stone_eat(client, 5001, [5002, 5030])
    ste_bag1 = dict(bag_items(client))
    ste_levels1 = bag_levels(client)
    ste_exps1 = bag_item_exps(client)
    failures += not step(
        "M41 cs_stone_eat eats 5002 and 5030 into 5001 for 9+72=81 exp and "
        "level 4, removing both materials",
        ste_eat1 == {"status": 1, "uid": 5001, "item_id": 5001,
                     "level": 4, "rank": 0, "count": 1, "exp": 81,
                     "new_exp": 81, "new_level": 4, "ok": True}
        and ste_bag1.get(5001) == 1
        and ste_bag1.get(5002, 0) == 0
        and ste_bag1.get(5030, 0) == 0
        and ste_bag1.get(5031) == 1
        and ste_levels1.get(5001) == 4
        and ste_exps1.get(5001) == 81,
        f"eat={ste_eat1} bag={ {k: ste_bag1.get(k, 0) for k in (5001, 5002, 5030, 5031)} } "
        f"level={ste_levels1.get(5001)} exp={ste_exps1.get(5001)}")

    ste_rank_call = item_up_rank(client, 5004, 5004)
    ste_eat2 = item_stone_eat(client, 5001, [5004])
    ste_levels2 = bag_levels(client)
    ste_exps2 = bag_item_exps(client)
    failures += not step(
        "M41 cs_stone_eat applies material rank multiplier: rank-1 5004 "
        "adds 9*(1+1)=18 exp, moving 5001 to exp 99 / level 4",
        ste_rank_call.get("status") == 1
        and ste_rank_call.get("rank") == 1
        and ste_eat2 == {"status": 1, "uid": 5001, "item_id": 5001,
                         "level": 4, "rank": 0, "count": 1, "exp": 99,
                         "new_exp": 99, "new_level": 4, "ok": True}
        and dict(bag_items(client)).get(5004, 0) == 0
        and ste_levels2.get(5001) == 4
        and ste_exps2.get(5001) == 99,
        f"rank_call={ste_rank_call} eat={ste_eat2} "
        f"bag5004={dict(bag_items(client)).get(5004, 0)} "
        f"level={ste_levels2.get(5001)} exp={ste_exps2.get(5001)}")

    ste_eat3 = item_stone_eat(client, 5001, [5031])
    ste_eat4 = item_stone_eat(client, 5001, [5032])
    ste_eat5 = item_stone_eat(client, 5001, [5033])
    ste_bag3 = dict(bag_items(client))
    ste_levels3 = bag_levels(client)
    ste_exps3 = bag_item_exps(client)
    failures += not step(
        "M41 cs_stone_eat reaches level 10 / exp 990 via 5031+5032 and clamps, "
        "then rejects further eating with 6 without consuming 5033",
        ste_eat3 == {"status": 1, "uid": 5001, "item_id": 5001,
                     "level": 7, "rank": 0, "count": 1, "exp": 399,
                     "new_exp": 399, "new_level": 7, "ok": True}
        and ste_eat4 == {"status": 1, "uid": 5001, "item_id": 5001,
                         "level": 10, "rank": 0, "count": 1, "exp": 990,
                         "new_exp": 990, "new_level": 10, "ok": True}
        and ste_eat5 == {"status": 6, "ok": True}
        and ste_bag3.get(5001) == 1
        and ste_bag3.get(5031, 0) == 0
        and ste_bag3.get(5032, 0) == 0
        and ste_bag3.get(5033) == 1
        and ste_levels3.get(5001) == 10
        and ste_exps3.get(5001) == 990,
        f"eat3={ste_eat3} eat4={ste_eat4} eat5={ste_eat5} "
        f"bag={ {k: ste_bag3.get(k, 0) for k in (5001, 5031, 5032, 5033)} } "
        f"level={ste_levels3.get(5001)} exp={ste_exps3.get(5001)}")

    ste_ess = item_stone_eat(client, 5048, [5049])
    ste_levels4 = bag_levels(client)
    ste_exps4 = bag_item_exps(client)
    failures += not step(
        "M41 cs_stone_eat uses stone_essence_exp for Type60 target 5048 and "
        "special base 600 for Type59 material 5049 -> level 3 / exp 600",
        ste_ess == {"status": 1, "uid": 5048, "item_id": 5048,
                    "level": 3, "rank": 0, "count": 1, "exp": 600,
                    "new_exp": 600, "new_level": 3, "ok": True}
        and dict(bag_items(client)).get(5049, 0) == 0
        and ste_levels4.get(5048) == 3
        and ste_exps4.get(5048) == 600,
        f"ess={ste_ess} bag5049={dict(bag_items(client)).get(5049, 0)} "
        f"level={ste_levels4.get(5048)} exp={ste_exps4.get(5048)}")

    # 28t. M41 treasure refine (cs_item_eat 0x2989 -> sc_item_eat 0x298A).
    # v9.7.1 item table has no legacy treasure Types 4..17/25..32, so the
    # handler accepts any rankable non-rune item; materials must be Star<5,
    # rank 0 and unequipped.
    ie_mail = (
        (10102, 1, "M41 item eat target star1"),
        (10202, 1, "M41 item eat mat star2a"),
        (10205, 1, "M41 item eat mat star2b"),
        (10206, 1, "M41 item eat star5 mat a"),
        (10208, 1, "M41 item eat star5 mat b"),
        (10209, 1, "M41 item eat equipped mat"),
        (10502, 1, "M41 item eat star5 target"),
        (10503, 1, "M41 item eat star5 material"),
        (5034, 1, "M41 item eat nonrankable mat"),
        (5005, 1, "M41 item eat rune mat"),
        (10211, 1, "M41 item eat star5 mat c"),
        (10212, 1, "M41 item eat star5 mat d"),
    )
    for ie_item, ie_count, ie_title in ie_mail:
        mail_draw(client, mail_grant(client, MAIL_BOX, MAIL_TID, ie_title,
                                     ie_item, ie_count))
    ie_equip = item_up_equip(client, owner_ger_id, 61, 10209)
    ie_missing_target = item_eat(client, 999997, [10202])
    ie_missing_mat = item_eat(client, 10102, [999996])
    ie_zero = item_eat(client, 10102, [])
    ie_self = item_eat(client, 10102, [10102])
    ie_dup = item_eat(client, 10102, [10202, 10202])
    ie_equipped_mat = item_eat(client, 10102, [10209])
    ie_nonrankable = item_eat(client, 10102, [5034])
    ie_rune_mat = item_eat(client, 10102, [5005])
    ie_star5_mat = item_eat(client, 10102, [10503])
    ie_bag0 = dict(bag_items(client))
    ie_ranks0 = bag_ranks(client)
    ie_exps0 = bag_item_exps(client)
    failures += not step(
        "M41 cs_item_eat refuses 5/5/3/3/3/2/3/3/3 without consuming or "
        "changing target rank/exp",
        ie_equip == (1, owner_ger_id, 61, 10209, True)
        and ie_missing_target == {"status": 5, "ok": True}
        and ie_missing_mat == {"status": 5, "ok": True}
        and ie_zero == {"status": 3, "ok": True}
        and ie_self == {"status": 3, "ok": True}
        and ie_dup == {"status": 3, "ok": True}
        and ie_equipped_mat == {"status": 2, "ok": True}
        and ie_nonrankable == {"status": 3, "ok": True}
        and ie_rune_mat == {"status": 3, "ok": True}
        and ie_star5_mat == {"status": 3, "ok": True}
        and ie_bag0.get(10102) == 1
        and ie_bag0.get(10202) == 1
        and ie_bag0.get(10205) == 1
        and ie_bag0.get(10206) == 1
        and ie_bag0.get(10208) == 1
        and ie_bag0.get(10209) == 1
        and ie_bag0.get(10502) == 1
        and ie_bag0.get(10503) == 1
        and ie_bag0.get(5034) == 1
        and ie_bag0.get(5005) == 1
        and ie_ranks0.get(10102, 0) == 0
        and ie_exps0.get(10102, 0) == 0,
        f"equip={ie_equip} refuse=({ie_missing_target},{ie_missing_mat},"
        f"{ie_zero},{ie_self},{ie_dup},{ie_equipped_mat},{ie_nonrankable},"
        f"{ie_rune_mat},{ie_star5_mat}) "
        f"bag={ {k: ie_bag0.get(k, 0) for k in (10102,10202,10205,10206,10208,10209,10502,10503,5034,5005)} } "
        f"rank={ie_ranks0.get(10102)} exp={ie_exps0.get(10102)}")

    ie_eat1 = item_eat(client, 10102, [10202, 10205])
    ie_bag1 = dict(bag_items(client))
    ie_ranks1 = bag_ranks(client)
    ie_exps1 = bag_item_exps(client)
    failures += not step(
        "M41 cs_item_eat adds 10 exp per material: 10102 eats 10202+10205 "
        "for exp 20 -> rank 1 and removes both materials",
        ie_eat1 == {"status": 1, "uid": 10102, "rank": 1, "exp": 20,
                    "ok": True}
        and ie_bag1.get(10102) == 1
        and ie_bag1.get(10202, 0) == 0
        and ie_bag1.get(10205, 0) == 0
        and ie_ranks1.get(10102) == 1
        and ie_exps1.get(10102) == 20,
        f"eat={ie_eat1} "
        f"bag={ {k: ie_bag1.get(k, 0) for k in (10102,10202,10205)} } "
        f"rank={ie_ranks1.get(10102)} exp={ie_exps1.get(10102)}")

    ie_eat2 = item_eat(client, 10502, [10206, 10208])
    ie_ranks2 = bag_ranks(client)
    ie_exps2 = bag_item_exps(client)
    failures += not step(
        "M41 cs_item_eat uses the treasure_exp exp5 column for star 5: "
        "10502 reaches exp 20 but stays rank 0 (threshold 40)",
        ie_eat2 == {"status": 1, "uid": 10502, "rank": 0, "exp": 20,
                    "ok": True}
        and dict(bag_items(client)).get(10206, 0) == 0
        and dict(bag_items(client)).get(10208, 0) == 0
        and ie_ranks2.get(10502, 0) == 0
        and ie_exps2.get(10502) == 20,
        f"eat={ie_eat2} rank={ie_ranks2.get(10502)} "
        f"exp={ie_exps2.get(10502)}")

    ie_eat3 = item_eat(client, 10502, [10211])
    ie_exps3 = bag_item_exps(client)
    failures += not step(
        "M41 cs_item_eat accumulates star-5 exp to 30 while rank stays 0",
        ie_eat3 == {"status": 1, "uid": 10502, "rank": 0, "exp": 30,
                    "ok": True}
        and dict(bag_items(client)).get(10211, 0) == 0
        and bag_ranks(client).get(10502, 0) == 0
        and ie_exps3.get(10502) == 30,
        f"eat={ie_eat3} rank={bag_ranks(client).get(10502)} "
        f"exp={ie_exps3.get(10502)}")

    ie_eat4 = item_eat(client, 10502, [10212])
    ie_ranks4 = bag_ranks(client)
    ie_exps4 = bag_item_exps(client)
    failures += not step(
        "M41 cs_item_eat crosses the star-5 threshold at exp 40 -> rank 1",
        ie_eat4 == {"status": 1, "uid": 10502, "rank": 1, "exp": 40,
                    "ok": True}
        and dict(bag_items(client)).get(10212, 0) == 0
        and ie_ranks4.get(10502) == 1
        and ie_exps4.get(10502) == 40,
        f"eat={ie_eat4} rank={ie_ranks4.get(10502)} "
        f"exp={ie_exps4.get(10502)}")

    # 28t'. M41 equipment down rank / restore (cs_item_down_rank 0x29A4 ->
    # sc_item_down_rank 0x29A5). Removes one item_rank and grants the
    # star+10 equipment box (star2 -> item 12). 10201+10207x2 are fresh rank
    # material for this account; 5034 is a non-rankable item.
    for dr_item, dr_count, dr_title in (
            (20007, 1000000, "M41 downrank gold"),
            (10201, 1, "M41 downrank target star2"),
            (10207, 2, "M41 downrank material star2"),
            (10103, 1, "M41 downrank rank0 star1")):
        mail_draw(client, mail_grant(client, MAIL_BOX, MAIL_TID, dr_title,
                                     dr_item, dr_count))
    dr_up1 = item_up_rank(client, 10201, 10207)
    dr_up2 = item_up_rank(client, 10201, 10207)
    dr_missing = item_down_rank(client, 999995)
    dr_bad_type = item_down_rank(client, 5034)
    dr_zero = item_down_rank(client, 10103)
    dr_bag0 = dict(bag_items(client))
    dr_ranks0 = bag_ranks(client)
    failures += not step(
        "M41 cs_item_down_rank refuses missing 3, non-equip 5 and rank0 2 "
        "after raising 10201 to rank 2",
        [dr_up1.get("rank"), dr_up2.get("rank")] == [1, 2]
        and dr_missing == {"status": 3, "ok": True}
        and dr_bad_type == {"status": 5, "ok": True}
        and dr_zero == {"status": 2, "ok": True}
        and dr_bag0.get(10201) == 1
        and dr_bag0.get(10207, 0) == 0
        and dr_bag0.get(5034) == 1
        and dr_bag0.get(10103) == 1
        and dr_bag0.get(12, 0) == 0
        and dr_bag0.get(11, 0) == 0
        and dr_ranks0.get(10201) == 2
        and dr_ranks0.get(10103, 0) == 0
        and dr_ranks0.get(10207, 0) == 0,
        f"up=({dr_up1},{dr_up2}) refuse=({dr_missing},{dr_bad_type},"
        f"{dr_zero}) bag={ {k: dr_bag0.get(k, 0) for k in (10201,10207,5034,10103,12,11)} } "
        f"ranks={ {k: dr_ranks0.get(k, 0) for k in (10201,10207)} }")

    dr_down1 = item_down_rank(client, 10201)
    dr_bag1 = dict(bag_items(client))
    dr_ranks1 = bag_ranks(client)
    failures += not step(
        "M41 cs_item_down_rank lowers 10201 rank 2 -> 1 and grants a "
        "2-star equipment box (item 12)",
        dr_down1 == {"status": 1, "rewards": [(12, 1)], "uid": 10201,
                     "rank": 1, "ok": True}
        and dr_bag1.get(10201) == 1
        and dr_bag1.get(12) == 1
        and dr_ranks1.get(10201) == 1,
        f"down={dr_down1} "
        f"bag={ {k: dr_bag1.get(k, 0) for k in (10201,12)} } "
        f"rank={dr_ranks1.get(10201)}")

    dr_down2 = item_down_rank(client, 10201)
    dr_zero2 = item_down_rank(client, 10201)
    dr_bag2 = dict(bag_items(client))
    dr_ranks2 = bag_ranks(client)
    failures += not step(
        "M41 cs_item_down_rank lowers 10201 rank 1 -> 0, erases rank state, "
        "stacks a second box 12 and then refuses with 2",
        dr_down2 == {"status": 1, "rewards": [(12, 1)], "uid": 10201,
                     "rank": 0, "ok": True}
        and dr_zero2 == {"status": 2, "ok": True}
        and dr_bag2.get(10201) == 1
        and dr_bag2.get(12) == 2
        and dr_ranks2.get(10201, 0) == 0,
        f"down2={dr_down2} zero2={dr_zero2} "
        f"bag={ {k: dr_bag2.get(k, 0) for k in (10201,12)} } "
        f"rank={dr_ranks2.get(10201, 0)}")

    # 28t''. M41 一键换装 (cs_item_auto_up_equip 0x2990 -> 0x2991). The reply is
    # one status byte; mode picks the UI subpage's slot table. 10849/10853/10857
    # are three Type 108 shield cores (slots 35..38) with star 2/3/4, while the
    # trainer items 15307/15407/15507 are Type 50 (slot 121; the shared account
    # may already hold a higher Type 50 item, so the assertion only requires the
    # best Type-50 row in slot 121). The rune 5501
    # (Type 89 slot 34) and Z crystal 17401 (Type 95 slots 20..22) are locked at
    # role level 1; trainer gem 6004 (Type 47 slots 131..133) is locked until 60.
    for ae_item, ae_title in (
            (10849, "M41 auto equip shield star2"),
            (10853, "M41 auto equip shield star3"),
            (10857, "M41 auto equip shield star4"),
            (5501, "M41 auto equip rune locked"),
            (17401, "M41 auto equip Z locked"),
            (15307, "M41 auto equip trainer star2"),
            (15407, "M41 auto equip trainer star3"),
            (15507, "M41 auto equip trainer star4"),
            (6004, "M41 auto equip trainer gem locked")):
        mail_draw(client, mail_grant(client, MAIL_BOX, MAIL_TID, ae_title,
                                     ae_item, 1))
    ae_invalid = item_auto_up_equip(client, 999999, 1)
    ae_mode5 = item_auto_up_equip(client, owner_ger_id, 5)
    ae_locked_rune = item_auto_up_equip(client, owner_ger_id, 2)
    ae_locked_z = item_auto_up_equip(client, owner_ger_id, 4)
    ae_locked_tgem = item_auto_up_equip(client, 1000, 2)
    failures += not step(
        "M41 cs_item_auto_up_equip refuses unknown ger/page 1, no unlocked "
        "slot 2 for rune/Z/trainer-gem pages",
        ae_invalid == (1, True) and ae_mode5 == (1, True)
        and ae_locked_rune == (2, True) and ae_locked_z == (2, True)
        and ae_locked_tgem == (2, True),
        f"invalid={ae_invalid} mode5={ae_mode5} rune={ae_locked_rune} "
        f"z={ae_locked_z} tgem={ae_locked_tgem}")

    ae_mode1 = item_auto_up_equip(client, owner_ger_id, 1)
    ae_equips1 = item_equips(client)
    ae_mode1_again = item_auto_up_equip(client, owner_ger_id, 1)
    failures += not step(
        "M41 cs_item_auto_up_equip mode 1 equips the best star-4 shield core "
        "10857 at slot 35 and then answers 3",
        ae_mode1 == (0, True) and ae_mode1_again == (3, True)
        and any(row["item_id"] == 10857 and row["ger_id"] == owner_ger_id
                and row["pos"] == 35 for row in ae_equips1)
        and not any(row["item_id"] in (10849, 10853) for row in ae_equips1),
        f"mode1={ae_mode1} again={ae_mode1_again} "
        f"rows={[row for row in ae_equips1 if row['item_id'] in (10849,10853,10857)]}")

    ae_trainer1 = item_auto_up_equip(client, 1000, 1)
    ae_equips2 = item_equips(client)
    ae_trainer1_again = item_auto_up_equip(client, 1000, 1)
    ae_trainer_rows2 = [row for row in ae_equips2
                        if row["ger_id"] == 1000 and row["pos"] == 121]
    failures += not step(
        "M41 cs_item_auto_up_equip trainer mode 1 equips the best Type-50 "
        "item at slot 121 and then answers 3",
        ae_trainer1 == (0, True) and ae_trainer1_again == (3, True)
        and len(ae_trainer_rows2) == 1
        and ae_trainer_rows2[0]["item_id"] not in (15307, 15407, 6004),
        f"trainer={ae_trainer1} again={ae_trainer1_again} "
        f"slot121={ae_trainer_rows2}")

    # 28u. A member (not the owner) leaves: the guild survives with one row, and
    # the owner's disband wipes it. sc_family_leacve answers status 0 plus the
    # (now empty) family row.
    guest_leave = Reader(guest.call(CMD_FAMILY_LEAVE).payload)
    guest_leave_status = guest_leave.u8()
    guest_leave.u8()  # +0x08, read and unused by sc_family_leacve
    guest_left_view = read_family_row(guest_leave)
    after_leave = Reader(client.call(CMD_FAMILY_INFO).payload)
    after_leave.u8()
    after_leave_family = read_family_row(after_leave)
    failures += not step(
        "a member's cs_family_leacve leaves the guild standing",
        guest_leave_status == FAMILY_LEAVE_OK and guest_left_view["familyID"] == 0
        and after_leave_family["familyID"] == guild["familyID"]
        and after_leave_family["curNum"] == 1
        and [m["roleID"] for m in after_leave_family["members"]] == [role_id],
        f"status={guest_leave_status} left_id={guest_left_view['familyID']} "
        f"cur={after_leave_family['curNum']}")
    guest.close()

    disband = Reader(client.call(CMD_FAMILY_LEAVE).payload)
    disband_status = disband.u8()
    disband.u8()  # +0x08
    disband_row = read_family_row(disband)
    gone = Reader(client.call(CMD_FAMILY_INFO).payload).u8()
    failures += not step(
        "the owner's cs_family_leacve disbands the guild and the probe reads no union",
        disband_status == FAMILY_LEAVE_OK and disband_row["familyID"] == 0
        and gone == 1 and disband.pos == len(disband.data),
        f"status={disband_status} row={disband_row['familyID']} probe={gone}")

    # 28u'. M37: once the guild is disbanded the power list is empty, the
    # impeachment list answers allowed=0 alone, and request_list stays 0/0.
    gone_power, gone_power_ok = family_member_power(client)
    gone_imp_allowed, gone_imp_ids, gone_imp_ok = family_impeach_list(client)
    gone_req_status, gone_req_count, gone_req_ok = family_request_list(client)
    failures += not step(
        "M37 family frames are well-formed with no guild",
        gone_power == [] and gone_power_ok
        and gone_imp_allowed == 0 and gone_imp_ids == [] and gone_imp_ok
        and gone_req_status == 0 and gone_req_count == 0 and gone_req_ok,
        f"power={gone_power}/{gone_power_ok} "
        f"impeach={gone_imp_allowed}/{gone_imp_ids}/{gone_imp_ok} "
        f"request={gone_req_status}/{gone_req_count}/{gone_req_ok}")

    # 28v. 飞机 state machine: sign -> attack -> refuse -> unrequest. The counters
    # live in the `karos` row (schema v34); 0x39d2 carries the remaining challenges
    # as a u32 into PM_KarosManager+0x240.
    client.pushes.clear()
    sign = Reader(client.call(CMD_KAROS_SIGN).payload)
    sign_status, sign_battles = sign.u8(), sign.u32()
    sign_again = Reader(client.call(CMD_KAROS_SIGN).payload)
    sign_again_status, sign_again_battles = sign_again.u8(), sign_again.u32()
    failures += not step(
        "cs_carlos_sign takes the sign-up once and reports the challenges left",
        sign_status == KAROS_SIGN_OK and sign_battles == KAROS_BATTLES_PER_DAY
        and sign_again_status == KAROS_SIGN_ALREADY
        and sign_again_battles == KAROS_BATTLES_PER_DAY
        and sign.pos == len(sign.data) and sign_again.pos == len(sign_again.data),
        f"first={sign_status}/{sign_battles} second={sign_again_status}/{sign_again_battles}")

    # 28v'. The sign-up's 报名成功 (status 0) is the "成功参与卡洛斯 1 次" trigger:
    # it bumps role_daily key 29 and pushes the two condition-900 daily rows
    # (40052/40070) through 0x4E8C; the already-signed call above adds no second
    # frame or count, and dragon's 902 rows stay claimable from 28h'.
    karos_task_notify = task_notify_rows(client)
    karos_notify_frames = [p for p in client.pushes
                           if p.cmd == CMD_TASK_NOTIFY_CHANGE]
    karos_task_info, karos_task_info_ok = task_info(client)
    karos_task_rows = {task_id: (status, value)
                       for section in karos_task_info
                       for task_id, status, value in section}
    failures += not step(
        "cs_carlos_sign opens daily condition 900 and pushes the two rows once",
        set(karos_task_notify) == {40052, 40070}
        and karos_task_notify.get(40052) == (3, 1)
        and karos_task_notify.get(40070) == (3, 1)
        and len(karos_notify_frames) == 1
        and karos_task_info_ok
        and karos_task_rows.get(40052) == (3, 1)
        and karos_task_rows.get(40070) == (3, 1)
        and karos_task_rows.get(40054) == (3, 1)
        and karos_task_rows.get(40072) == (3, 1),
        f"notify={karos_task_notify} frames={len(karos_notify_frames)} "
        f"rows={ {tid: karos_task_rows.get(tid) for tid in (40052, 40070, 40054, 40072)} }")

    # 28w. 飞机战场: 0x39df -> 0x39e0 is what opens the plane war. status 1 sets
    # PM_KarosManager::isInWar and schedules toShowTip, which creates
    # PM_LayerKarosOpen; that layer asks 0x39e4 and builds PM_LayerKarosMain on the
    # 0x39e5 reply. The mine map is five rows because xml/item/megamine.xml has
    # exactly five templates and getMineTempleteBy(targID) returns null otherwise,
    # which PM_NodeResoucePoint::setData dereferences unchecked.
    war = Reader(client.call(CMD_KAROS_WAR_BASE_INFO).payload)
    war_info = read_karos_war_info(war)
    failures += not step(
        "cs_carlos_war_base_info opens the war and lays out the five mine points",
        war_info["status"] == 1 and war_info["end"] > 0
        and war_info["aPos"] == KAROS_ATTACKER_POS
        and war_info["dPos"] == KAROS_DEFENDER_POS
        and [(m["targID"], m["posX"], m["posY"]) for m in war_info["mines"]]
        == KAROS_MINE_SPOTS
        and all(m["owner"] == 0 and m["ownSec"] == 0 for m in war_info["mines"])
        and all(m["gas"] == KAROS_MINE_GAS and m["defenderNum"] == 1
                for m in war_info["mines"])
        # The players list holds *my* craft: PM_LayerKarosMain::init creates one
        # node per row here and then marks my key as ours, so an empty list renders
        # the mines but no plane.
        and len(war_info["players"]) == 1
        and war_info["players"][0]["roleID"] == role_id
        and war_info["players"][0]["serverID"] == 1
        and (war_info["players"][0]["startX"], war_info["players"][0]["startY"])
        == KAROS_ATTACKER_POS
        and war_info["players"][0]["name"] == account
        and war_info["bombs"] == 0
        and war.pos == len(war.data),
        f"war={ {k: v for k, v in war_info.items() if k != 'mines'} } "
        f"mines={[(m['targID'], m['posX'], m['posY'], m['owner']) for m in war_info['mines']]} "
        f"consumed={war.pos}/{len(war.data)}")

    # 28x. sc_carlos_self @0x140b8ac: one PM_Carlos_Player row + u16 skills. The war
    # layer is created from this reply and dereferences getMyPlayer() on entry, so
    # the row has to be there before the panel opens.
    me = Reader(client.call(CMD_KAROS_SELF).payload)
    my_plane = read_carlos_player_row(me)
    my_skills = me.u16()
    failures += not step(
        "cs_carlos_self hands the war layer its own plane",
        my_plane["roleID"] == role_id and my_plane["serverID"] == 1
        and (my_plane["startX"], my_plane["startY"]) == KAROS_ATTACKER_POS
        and my_plane["endX"] == my_plane["startX"]
        and my_plane["endY"] == my_plane["startY"]
        and my_plane["type"] == KAROS_PLAYER_TYPE_ATTACKER
        and my_plane["blood"] == KAROS_PLANE_BLOOD
        and my_plane["speed"] == KAROS_PLANE_SPEED
        and my_plane["name"] == account
        and my_plane["level"] == role_snapshot(client)["level"]
        # `fly` is the aircraft template id of xml/item/megaaircraft.xml, not a
        # flight flag: getFly() feeds getAirCraftTempleteByID and setTemplete
        # dereferences the template, so 0 crashes the layer on entry.
        and my_plane["power"] > 0 and my_plane["fly"] == KAROS_AIRCRAFT_ID
        and my_plane["targetID"] == 0 and my_plane["rebornSec"] == 0
        and my_plane["startSec"] > 0 and my_plane["attrs"] == []
        and my_skills == 0 and me.pos == len(me.data),
        f"plane={my_plane} skills={my_skills} consumed={me.pos}/{len(me.data)}")

    attack = Reader(client.call(CMD_KAROS_ATTACK,
                                struct.pack(">IIB", 0, 1, KAROS_TEST_MINE)).payload)
    attack_status = attack.u8()
    attack_flag = attack.u16()
    attack_block = read_fight_block(attack)
    failures += not step(
        "cs_carlos_attack answers a real fight block against the mine's defender",
        attack_status in (KAROS_ATTACK_WIN, KAROS_ATTACK_LOSE)
        and attack_flag == KAROS_TEST_MINE
        and len(attack_block["fighters"]) == 2
        and [u["slot"] for u in attack_block["fighters"]] == [1, 0xFF]
        and [u["camp"] for u in attack_block["fighters"]] == [0, 1]
        and all(u["harm"] == 0 for u in attack_block["fighters"])
        and len(attack_block["actions"]) >= 4
        and attack_block["fighters"][0]["extra"]
        == -sum(a["hp_delta"] for a in attack_block["actions"] if a["target"] < 0)
        and attack_block["win"] == (1 if attack_status == KAROS_ATTACK_WIN else 0)
        and attack.pos == len(attack.data),
        f"status={attack_status} mine={attack_flag} win={attack_block['win']} "
        f"consumed={attack.pos}/{len(attack.data)}")

    karos_after = Reader(client.call(CMD_KAROS_INFO).payload)
    karos_now = read_karos_info(karos_after)
    war_after = Reader(client.call(CMD_KAROS_WAR_BASE_INFO).payload)
    war_now = read_karos_war_info(war_after)
    owned = [m["targID"] for m in war_now["mines"] if m["owner"] == KAROS_OWNER_MINE]
    captured = owned == [KAROS_TEST_MINE]
    failures += not step(
        "the attack spends one challenge and the war map shows the mine as mine",
        karos_now["battles"] == KAROS_BATTLES_PER_DAY - 1
        and karos_now["buyLeft"] == KAROS_BUY_MAX
        and karos_now["prices"] == KAROS_BUY_PRICES
        and (captured if attack_status == KAROS_ATTACK_WIN else owned == [])
        and all(m["ownSec"] > 0 for m in war_now["mines"] if m["owner"] == 1)
        and karos_after.pos == len(karos_after.data)
        and war_after.pos == len(war_after.data),
        f"karos={karos_now} owned={owned} status={attack_status} "
        f"consumed={karos_after.pos}/{len(karos_after.data)}")

    own_mine = KAROS_ATTACK_BAD_TARGET if attack_status == KAROS_ATTACK_WIN else None
    if captured:
        own_mine = Reader(client.call(CMD_KAROS_ATTACK,
                                      struct.pack(">IIB", role_id, 1,
                                                  KAROS_TEST_MINE)).payload).u8()
    unknown_mine = Reader(client.call(CMD_KAROS_ATTACK,
                                      struct.pack(">IIB", 0, 1, 250)).payload).u8()
    failures += not step(
        "the attack is refused for a mine the role already holds and an unknown id",
        unknown_mine == KAROS_ATTACK_BAD_TARGET
        and (own_mine == KAROS_ATTACK_BAD_TARGET if captured else True),
        f"own={own_mine} unknown={unknown_mine} captured={captured}")

    # 28y. cs_carlos_buy 0x39d5 -> 0x39d6: u8 status, u16 curBuyTimes, u16 buyLeft.
    # The price is the ladder 0x39d8 published, charged in 钻石 (onAddClick compares
    # getNeedGold against getGold()+getGoldBoune) and a buy also extends the daily
    # challenge cap by one.
    bank_before = role_snapshot(client)["gold"]
    battles_before = karos_now["battles"]
    buy = Reader(client.call(CMD_KAROS_BUY).payload)
    buy_status, buy_times, buy_left = buy.u8(), buy.u16(), buy.u16()
    bank_after = role_snapshot(client)["gold"]
    can_afford = bank_before >= KAROS_BUY_PRICES[0]
    karos_bought = read_karos_info(Reader(client.call(CMD_KAROS_INFO).payload))
    failures += not step(
        "cs_carlos_buy charges the ladder price and adds one challenge",
        (buy_status == KAROS_BUY_OK and can_afford
         and buy_times == 1 and buy_left == KAROS_BUY_MAX - 1
         and bank_after == bank_before - KAROS_BUY_PRICES[0]
         and karos_bought["battles"] == battles_before + 1)
        if can_afford else
        (buy_status == KAROS_BUY_NO_DIAMOND and buy_times == 0
         and buy_left == KAROS_BUY_MAX and bank_after == bank_before),
        f"status={buy_status} times={buy_times} left={buy_left} "
        f"diamond {bank_before} -> {bank_after} battles={karos_bought['battles']} "
        f"consumed={buy.pos}/{len(buy.data)}")

    # 28z. 移动: cs_carlos_mov 0x39e6 (u8 mine id) -> 0x39e7 (u8 status; 3 = 不可前往).
    # The flight is animated by the client from the player row, so a move re-sends my
    # own plane (0x39e5) and sc_carlos_update 0x39ec - the layer only moves a sprite
    # it already has when that update frame is what it reads.
    client.pushes.clear()
    move = Reader(client.call(CMD_KAROS_MOVE, struct.pack(">B", KAROS_MOVE_MINE)).payload)
    move_status = move.u8()
    client.call(CMD_VERSION)  # flush the two pushes queued behind the reply
    move_self = next((p for p in client.pushes if p.cmd == SC_KAROS_SELF), None)
    move_update = next((p for p in client.pushes if p.cmd == SC_KAROS_UPDATE), None)
    moving_plane = None
    if move_self is not None:
        r = Reader(move_self.payload)
        moving_plane = read_carlos_player_row(r)
    moving_update = None
    if move_update is not None:
        moving_update = read_karos_update(move_update.payload)
    target_spot = [s_ for s_ in KAROS_MINE_SPOTS if s_[0] == KAROS_MOVE_MINE][0]
    failures += not step(
        "cs_carlos_mov flies my plane to the mine and re-sends it as 0x39e5/0x39ec",
        move_status == KAROS_MOVE_OK and move.pos == len(move.data)
        and moving_plane is not None and moving_plane["fly"] == KAROS_AIRCRAFT_ID
        and moving_plane["targetID"] == KAROS_MOVE_MINE
        and (moving_plane["startX"], moving_plane["startY"]) == KAROS_ATTACKER_POS
        and (moving_plane["endX"], moving_plane["endY"]) == (target_spot[1], target_spot[2])
        and moving_plane["name"] == account
        and moving_update is not None and moving_update["done"]
        and len(moving_update["players"]) == 1
        and moving_update["players"][0]["roleID"] == role_id
        and moving_update["players"][0]["targetID"] == KAROS_MOVE_MINE
        # 0x39EC replaces the manager's row arrays instead of patching them, so the
        # frame always repeats the whole board: five mines in table order, and the one
        # we are flying to is not ours yet.
        and [m["targID"] for m in moving_update["mines"]]
        == [s_[0] for s_ in KAROS_MINE_SPOTS]
        and all(m["owner"] != KAROS_OWNER_MINE for m in moving_update["mines"]
                if m["targID"] == KAROS_MOVE_MINE),
        f"status={move_status} plane={moving_plane} update={moving_update}")

    # 28z'. Arrival. PM_NodeKarosAirCraft::ticktime fires cs_carlos_mine_detail 0x39e2
    # the moment the animation it computes (distance / speed from startSec) ends, and
    # that is where the server finalises the landing: the plane snaps onto the mine,
    # aGas starts filling at kKarosGasPerSecond and the capture re-arms. The reply
    # 0x39e3 is what builds PM_LayerKarosRab, so its body is the full mine row plus
    # the two (empty) player lists.
    time.sleep(KAROS_TRAVEL_WAIT)
    detail = Reader(client.call(CMD_KAROS_MINE_DETAIL,
                                struct.pack(">B", KAROS_MOVE_MINE)).payload)
    detail_mine = {"targID": detail.u8()}
    detail_mine.update(read_carlos_mine_part(detail))
    detail_flag = detail.u8()
    detail_attackers = detail.u16()
    detail_defenders = detail.u16()
    failures += not step(
        "cs_carlos_mine_detail lands the plane and hands the 抢夺 panel its mine",
        detail_mine["targID"] == KAROS_MOVE_MINE
        and detail_mine["owner"] == KAROS_OWNER_MINE
        and detail_mine["posX"] == 0 and detail_mine["posY"] == 0
        and detail_mine["gas"] == KAROS_MINE_GAS
        and detail_flag == 0 and detail_attackers == 0 and detail_defenders == 0
        and detail.pos == len(detail.data),
        f"mine={detail_mine} flag={detail_flag} "
        f"lists={detail_attackers}/{detail_defenders} "
        f"consumed={detail.pos}/{len(detail.data)}")

    client.pushes.clear()
    own_mine = client.call(CMD_KAROS_OWN_MINE, struct.pack(">B", KAROS_MOVE_MINE))
    client.call(CMD_VERSION)  # pushes ride behind the reply
    arrived_self = next((p for p in client.pushes if p.cmd == SC_KAROS_SELF), None)
    arrived_update = next((p for p in client.pushes if p.cmd == SC_KAROS_UPDATE), None)
    landed = None
    if arrived_self is not None:
        landed = read_carlos_player_row(Reader(arrived_self.payload))
    landed_update = None
    if arrived_update is not None:
        landed_update = read_karos_update(arrived_update.payload)
    war_arrived = read_karos_war_info(
        Reader(client.call(CMD_KAROS_WAR_BASE_INFO).payload))
    at_mine = next((m for m in war_arrived["mines"] if m["targID"] == KAROS_MOVE_MINE), None)
    failures += not step(
        "the 抢夺 poll re-arms the capture and re-sends my parked plane",
        len(own_mine.payload) == 0
        and landed is not None and landed["fly"] == KAROS_AIRCRAFT_ID
        and landed["targetID"] == KAROS_MOVE_MINE
        and (landed["startX"], landed["startY"]) == (target_spot[1], target_spot[2])
        and (landed["endX"], landed["endY"]) == (target_spot[1], target_spot[2])
        and landed_update is not None and landed_update["done"]
        and [m["targID"] for m in landed_update["mines"]]
        == [s_[0] for s_ in KAROS_MINE_SPOTS]
        and [m["targID"] for m in landed_update["mines"]
             if m["owner"] == KAROS_OWNER_MINE] == [KAROS_MOVE_MINE]
        and at_mine is not None and at_mine["owner"] == KAROS_OWNER_MINE
        and at_mine["ownSec"] > 0,
        f"plane={landed} update={landed_update} mine={at_mine}")

    time.sleep(KAROS_COLLECT_WAIT)
    war_mining = read_karos_war_info(
        Reader(client.call(CMD_KAROS_WAR_BASE_INFO).payload))
    mined = next((m for m in war_mining["mines"] if m["targID"] == KAROS_MOVE_MINE), None)
    failures += not step(
        "standing on the mine fills aGas and the capture stays armed",
        mined is not None and mined["aGas"] >= KAROS_GAS_PER_SECOND * KAROS_COLLECT_WAIT
        and mined["gas"] == KAROS_MINE_GAS and mined["ownSec"] > 0,
        f"mine={mined}")

    # 28z'''. The 资源 bar at the top of the war map is summed client-side from the
    # mine rows PM_KarosManager already holds (PM_LayerKarosMain::tikctime ->
    # PM_Carlos_Mine::getAGas), and a parked plane leaves the socket silent - the
    # client has no poll command for it (cs_carlos_ownMine 0x39ea is the 抢夺 panel's
    # click, not a timer). So the server re-announces the board by itself, once per
    # wall-clock second. No request is involved, so the frame can only be read off
    # the socket directly (Client.read_push), with a window wide enough for a tick
    # that a loaded host can stretch past one second.
    def karos_idle_update(timeout: float = 25.0):
        # The reply to the request just made queued its own 0x39EC (the board right
        # after the move), and that frame can still sit in the socket buffer: it is
        # older than the tick being waited for, so drain everything that is already
        # there before asking for a fresh one. The world loop runs the push once per
        # wall-clock second, but it is a 20 TPS loop on a shared host: a swapping
        # machine or an emulator on the same cores stalls it for tens of seconds, so
        # the window is wide and there is one retry.
        for _ in range(2):
            while client.read_push(SC_KAROS_UPDATE, timeout=0.3) is not None:
                pass
            frame = client.read_push(SC_KAROS_UPDATE, timeout=timeout)
            if frame is not None:
                return read_karos_update(frame.payload)
        return None

    last_a = karos_idle_update()
    time.sleep(1.2)   # make sure the next frame carries at least one more tick
    last_b = karos_idle_update()
    mine_a = next((m for m in last_a["mines"] if m["targID"] == KAROS_MOVE_MINE),
                  None) if last_a is not None else None
    mine_b = next((m for m in last_b["mines"] if m["targID"] == KAROS_MOVE_MINE),
                  None) if last_b is not None else None
    failures += not step(
        "a collecting plane is re-announced by the server without any request",
        last_a is not None and last_b is not None
        and last_a["done"] and last_b["done"]
        and len(last_a["players"]) == 1 and len(last_b["players"]) == 1
        and len(last_a["mines"]) == len(KAROS_MINE_SPOTS)
        and len(last_b["mines"]) == len(KAROS_MINE_SPOTS)
        and mine_a is not None and mine_b is not None
        and mine_a["owner"] == KAROS_OWNER_MINE
        and mine_b["owner"] == KAROS_OWNER_MINE
        and mine_b["aGas"] > mine_a["aGas"]
        and mine_b["aGas"] <= KAROS_MINE_GAS
        and mine_b["ownSec"] > 0,
        f"a={None if last_a is None else (len(last_a['mines']), [m['targID'] for m in last_a['mines']])} "
        f"b={None if last_b is None else (len(last_b['mines']), [m['targID'] for m in last_b['mines']])} "
        f"mine1={mine_a} mine2={mine_b}")

    # 28z''. cs_carlos_mov_stop 0x39f1 (empty) -> 0x39f2 (empty, the client's parser
    # is a stub): the plane stays where it is and stops collecting.
    client.pushes.clear()
    stop = client.call(CMD_KAROS_MOVE_STOP)
    client.call(CMD_VERSION)  # pushes ride behind the reply
    stop_self = next((p for p in client.pushes if p.cmd == SC_KAROS_SELF), None)
    stopped = None
    if stop_self is not None:
        stopped = read_carlos_player_row(Reader(stop_self.payload))
    failures += not step(
        "cs_carlos_mov_stop parks the plane and ends the collection",
        len(stop.payload) == 0 and stopped is not None
        and stopped["fly"] == KAROS_AIRCRAFT_ID and stopped["targetID"] == 0
        and (stopped["startX"], stopped["startY"]) == (target_spot[1], target_spot[2]),
        f"reply={stop.payload!r} plane={stopped}")

    # 28z''''. The client's only arrival signal is PM_NodeKarosAirCraft::ticktime's
    # cs_carlos_mine_detail 0x39e2, and that node stops ticking as soon as the war
    # layer goes away (or the frame is lost), which used to leave the plane circling a
    # mine it had already reached. The server knows when the hop was due, so flying
    # somewhere and never sending 0x39e2 must still end with the mine captured.
    orphan_spot = [s_ for s_ in KAROS_MINE_SPOTS if s_[0] == KAROS_ORPHAN_MINE][0]
    orphan_move = Reader(client.call(CMD_KAROS_MOVE,
                                     struct.pack(">B", KAROS_ORPHAN_MINE)).payload).u8()
    time.sleep(KAROS_TRAVEL_WAIT + 1.5)
    orphan_update = karos_idle_update()
    orphan_mine = None
    if orphan_update is not None:
        orphan_mine = [m for m in orphan_update["mines"]
                       if m["targID"] == KAROS_ORPHAN_MINE]
        orphan_mine = orphan_mine[0] if orphan_mine else None
    failures += not step(
        "a hop the client never closes lands on the server's own clock",
        orphan_move == KAROS_MOVE_OK and orphan_mine is not None
        and orphan_mine["owner"] == KAROS_OWNER_MINE
        and orphan_mine["ownSec"] > 0,
        f"move={orphan_move} spot={orphan_spot} update={orphan_update is not None} "
        f"mine={orphan_mine}")

    unrequest = Reader(client.call(CMD_KAROS_UNREQUEST).payload)
    unrequest_status = unrequest.u8()
    unrequest_again = Reader(client.call(CMD_KAROS_UNREQUEST).payload).u8()
    attack_unsigned = Reader(client.call(CMD_KAROS_ATTACK,
                                         struct.pack(">IIB", 0, 1,
                                                     KAROS_TEST_MINE)).payload).u8()
    war_closed = read_karos_war_info(Reader(client.call(CMD_KAROS_WAR_BASE_INFO).payload))
    failures += not step(
        "cs_carlos_unrequest clears the sign-up, the war and the attack gate",
        unrequest_status == KAROS_UNREQUEST_OK and unrequest_again == 0
        and attack_unsigned == KAROS_ATTACK_NOT_SIGNED
        and war_closed["status"] == 0 and war_closed["end"] == 0
        and len(war_closed["mines"]) == len(KAROS_MINE_SPOTS)
        and unrequest.pos == len(unrequest.data),
        f"unrequest={unrequest_status}/{unrequest_again} attack={attack_unsigned} "
        f"war={war_closed['status']}/{war_closed['end']}")

    # 29a. 聊天 (PM_TalkDataSource). cs_talk_world 0x3139 = `u8 channel, string text`
    # -> 0x313a `u8 status`; the line itself rides 0x3141 to every logged-in
    # session. 28u disbanded the guild, so this block creates one again: that is
    # what makes the row's familyName/familyTitle checkable.
    def talk_request(channel: int, text_bytes: bytes) -> bytes:
        return bytes([channel]) + struct.pack(">H", len(text_bytes)) + text_bytes

    def send_talk(target: "Client", channel: int, text_bytes: bytes) -> int:
        reply = target.call(CMD_TALK_WORLD, talk_request(channel, text_bytes))
        return Reader(reply.payload).u8()

    def talk_list(target: "Client", channel: int) -> tuple:
        reader = Reader(target.call(CMD_TALK_LIST, bytes([channel])).payload)
        seen_channel, count = reader.u8(), reader.u16()
        rows = [read_talk_row(reader) for _ in range(count)]
        return seen_channel, rows, reader

    def wait_talk_tail(target: "Client", expected: str, timeout: float = 6.0):
        """The newest 0x3141 whose last row is `expected`.

        A broadcast can land on either side of the sender's own reply (the tick
        loop writes it from another thread), so the echo of my own line may still
        be sitting in the socket when I start waiting for someone else's. Skip
        whatever is not the line asked for instead of trusting arrival order.
        """
        deadline = time.time() + timeout
        while time.time() < deadline:
            remaining = max(0.05, deadline - time.time())
            frame = target.read_push(SC_TALK_LIST, timeout=remaining)
            if frame is None:
                return None
            reader = Reader(frame.payload)
            reader.u8()
            rows = [read_talk_row(reader) for _ in range(reader.u16())]
            if rows and rows[-1]["text"] == expected:
                return rows
        return None

    chat_guild_name = "聊天" + account[:4]
    chat_name_bytes = chat_guild_name.encode()
    chat_create = Reader(client.call(
        CMD_FAMILY_CREATE,
        struct.pack(">H", len(chat_name_bytes)) + chat_name_bytes + bytes([1])).payload)
    chat_create_status = chat_create.u8()
    read_family_row(chat_create)
    chat_guild = Reader(client.call(CMD_FAMILY_INFO).payload)
    chat_guild.u8()
    chat_guild_row = read_family_row(chat_guild)
    # The ring is memory-only, so a second vs run against the same server sees the
    # previous lines; the text carries a unique tail so "the last row is mine"
    # stays true either way.
    talk_tail = str(int(time.time() * 1000))[-6:]
    world_text = f"hello {account[:6]} {talk_tail}".encode()
    world_send_status = send_talk(client, TALK_CHANNEL_WORLD, world_text)
    history_channel, history_rows, history = talk_list(client, TALK_CHANNEL_WORLD)
    last = history_rows[-1] if history_rows else {}
    failures += not step(
        "cs_talk_world posts a world line and 0x3141 carries it back with the guild tag",
        chat_create_status == FAMILY_CREATE_OK
        and chat_guild_row["name"] == chat_guild_name
        and world_send_status == TALK_STATUS_OK
        and history_channel == TALK_CHANNEL_WORLD and history_rows
        and last.get("channel") == TALK_CHANNEL_WORLD
        and last.get("roleName") == role_name and last.get("roleID") == role_id
        and last.get("familyName") == chat_guild_name
        # 客户端 obj_chat_unit1.ccbi 没有 m_pTitle：familyTitle/roleTitle 只要
        # 能查到模板就会在 onResetWnd 里解引用空指针，所以服务端统一发 0xFF。
        and last.get("familyTitle") == 0xFF and last.get("roleTitle") == 0xFF
        and last.get("text") == world_text.decode()
        and last.get("timestamp", 0) > 0 and last.get("head") == 0
        and last.get("isMail") == 0
        and history.pos == len(history.data),
        f"create={chat_create_status} guild={chat_guild_row['name']} "
        f"send={world_send_status} channel={history_channel} n={len(history_rows)} "
        f"last={last} consumed={history.pos}/{len(history.data)}")

    # 29b. The second account receives the line **while sitting idle**: the server
    # writes 0x3141 from the tick loop (<100 ms) instead of waiting for the peer's
    # next request, which is what makes the 世界 tab refresh on its own.
    chatters = Client(port)
    chatter_account = account + "t"
    chatter_name = chatter_account.encode()
    ch = Reader(chatters.call(CMD_LOGIN,
                              struct.pack(">H", len(chatter_name)) + chatter_name).payload)
    ch.u16()
    ch.u8()
    ch.u8()
    ch.u8()
    ch.string()
    chatter_role = ch.u64()
    Reader(chatters.call(CMD_ROLE_INFO).payload)
    # The client asks for cs_talk_recent_list at every scene load (onLoadingScene);
    # that is how a fresh session backfills the ring.
    loaded_channel, loaded_rows, _ = talk_list(chatters, TALK_CHANNEL_WORLD)
    # A line sent *after* the second account is online is the one the tick loop
    # pushes to it without any request on its side.
    world_text2 = f"second {account[:6]} {talk_tail}".encode()
    second_status = send_talk(client, TALK_CHANNEL_WORLD, world_text2)
    delivered_rows = wait_talk_tail(chatters, world_text2.decode())
    delivered = delivered_rows is not None
    delivered_row = delivered_rows[-1] if delivered_rows else {}
    # The broadcast is a *delta* frame (n=1), not the whole ring: the client's
    # sc_talk_recent_list appends every row into a CCArray with no dedupe, so a
    # full ring per message would draw the old lines again in the original panel.
    # The history reply in 29a still carries the ring; this is the discriminator.
    delivered_delta = delivered and len(delivered_rows) == 1
    delivered_ok = (delivered_row.get("channel") == TALK_CHANNEL_WORLD
                    and delivered_row.get("text") == world_text2.decode())
    reply_text = ("hi from " + chatter_account[-6:]).encode()
    reply_status = send_talk(chatters, TALK_CHANNEL_WORLD, reply_text)
    back_rows = wait_talk_tail(client, reply_text.decode())
    back = back_rows is not None
    back_row = back_rows[-1] if back_rows else {}
    failures += not step(
        "a second account receives the world line and its own line comes back",
        loaded_channel == TALK_CHANNEL_WORLD
        and loaded_rows and loaded_rows[-1]["text"] == world_text.decode()
        and second_status == TALK_STATUS_OK
        and delivered is not None and delivered_ok and delivered_delta
        and delivered_row.get("roleName") == role_name
        and delivered_row.get("familyName") == chat_guild_name
        and reply_status == TALK_STATUS_OK
        and back and back_row.get("roleName") == chatter_account
        and back_row.get("roleID") == chatter_role
        and back_row.get("text") == reply_text.decode()
        and back_row.get("familyName") == "",
        f"load={[r['text'] for r in loaded_rows]} second={second_status} "
        f"push={delivered_row.get('text')} delta={delivered_delta} "
        f"reply={reply_status} back={back_row.get('text')} "
        f"from={back_row.get('roleName')}")

    # 29c. The four refusals the server owns. 0x313a only ever carries a status
    # byte (sc_talk_world re-shows the sender's last TK_Message for 2..6), so the
    # assertion is the status number itself.
    empty_status = send_talk(client, TALK_CHANNEL_WORLD, b"")
    bad_channel = send_talk(client, 9, b"hi")
    too_long = send_talk(client, TALK_CHANNEL_WORLD, b"a" * 200)
    guest_guild = send_talk(chatters, TALK_CHANNEL_GUILD, b"hi")
    chatters.close()
    # 29d. Leave the database where 28u found it: vs runs twice against the same
    # db, and a leftover guild would make 28r's create fail on the second pass.
    chat_disband = Reader(client.call(CMD_FAMILY_LEAVE).payload)
    chat_disband_status = chat_disband.u8()
    chat_disband.u8()
    chat_disband_row = read_family_row(chat_disband)
    failures += not step(
        "cs_talk_world refuses empty, unknown-channel, oversized and guild-less sends",
        empty_status == TALK_STATUS_EMPTY and bad_channel == TALK_STATUS_BAD_CHANNEL
        and too_long == TALK_STATUS_TOO_LONG and guest_guild == TALK_STATUS_NO_GUILD
        and chat_disband_status == FAMILY_LEAVE_OK
        and chat_disband_row["familyID"] == 0,
        f"empty={empty_status} channel={bad_channel} long={too_long} "
        f"guild={guest_guild} disband={chat_disband_status}")

    # 30a. 好友送体力 (TK_FriendManager). A friend is every other persisted role,
    # exactly like the arena roster, so the list is the roster and there is no
    # 申请/同意 flow to implement.
    def friend_list(target: "Client", list_type: int = 1) -> tuple:
        reader = Reader(target.call(CMD_FRIEND_GET_LIST, bytes([list_type])).payload)
        seen_type, count = reader.u8(), reader.u16()
        rows = [read_friend_row(reader) for _ in range(count)]
        return seen_type, rows, reader.u8(), reader.u8(), reader

    def friend_row_of(rows, role_id):
        for row in rows:
            if row["roleID"] == role_id:
                return row
        return None

    def send_friend_energy(target: "Client", role_id: int) -> int:
        return Reader(target.call(CMD_FRIEND_SEND_ENERGY,
                                  struct.pack(">I", role_id)).payload).u8()

    def claim_friend_energy(target: "Client", role_ids: list) -> tuple:
        body = struct.pack(">H", len(role_ids)) + b"".join(struct.pack(">I", r) for r in role_ids)
        reader = Reader(target.call(CMD_FRIEND_GIVE_ENERGY, body).payload)
        status, count = reader.u8(), reader.u16()
        claimed = [reader.u32() for _ in range(count)]
        return status, claimed, reader.u8(), reader

    helpers = Client(port)
    # 复用聊天切片里的第二个账号（真实存在、且没有任何好友标记），这样这一节
    # 不会为每轮 vs 再添一个 role 行——竞技场的 5 行窗口容不下太多 2000 分角色。
    helper_account = account + "t"
    helper_name = helper_account.encode()
    hf = Reader(helpers.call(CMD_LOGIN,
                             struct.pack(">H", len(helper_name)) + helper_name).payload)
    hf.u16()
    hf.u8()
    hf.u8()
    hf.u8()
    hf.string()
    helper_role = hf.u64()
    Reader(helpers.call(CMD_ROLE_INFO).payload)
    list_type, rows, claimed_last, claim_limit, list_reader = friend_list(client)
    helper_row = friend_row_of(rows, helper_role)
    failures += not step(
        "cs_friend_get_list renders the other roles as friends",
        list_type == 1 and helper_row is not None
        and helper_row["name"] == helper_account and helper_row["level"] >= 1
        and helper_row["canSendEnergy"] == 0 and helper_row["canGiveEnergy"] == 0
        and claim_limit == FRIEND_ENERGY_LIMIT and claimed_last == 0
        and list_reader.pos == len(list_reader.data),
        f"type={list_type} rows={len(rows)} helper={helper_row} "
        f"last={claimed_last} limit={claim_limit} "
        f"consumed={list_reader.pos}/{len(list_reader.data)}")

    # 30a1. 推荐/申请加好友列表 (0x2dba -> 0x2dbb): this server treats every
    # other role as an existing friend, so parseExploreFriend receives n=0 and
    # the panel opens empty instead of hitting the unread stub frame.
    add_count, add_rows, add_ok = friend_add_list(client)
    failures += not step(
        "cs_friend_get_add_list answers parseExploreFriend with an empty list",
        add_count == 0 and add_rows == [] and add_ok,
        f"count={add_count} rows={add_rows} consumed={add_ok}")

    # 30a2. 好友搜索 (0x2dc8 -> 0x2dc9): search persisted role names by substring
    # and return parseExploreFriend rows; self is excluded and canAdd is 0
    # because every other role is already a friend in this model.
    explore_count, explore_rows, explore_ok = friend_explore(client, helper_account)
    explore_row = explore_rows[0] if len(explore_rows) == 1 else None
    miss_count, miss_rows, miss_ok = friend_explore(
        client, helper_account + "_no_such_name")
    self_count, self_rows, self_ok = friend_explore(client, account)
    failures += not step(
        "cs_friend_explore searches other roles and returns parseExploreFriend rows",
        explore_count == 1 and explore_row is not None and explore_ok
        and helper_row is not None
        and explore_row["roleID"] == helper_role
        and explore_row["name"] == helper_account
        and explore_row["isMale"] == 1
        and explore_row["level"] >= 1
        and explore_row["title"] == 0
        and explore_row["fightPower"] == helper_row["fightPower"]
        and explore_row["logoutTime"] == 0
        and explore_row["location"] == ""
        and explore_row["head"] == 0
        and explore_row["canAdd"] == 0
        and miss_count == 0 and miss_rows == [] and miss_ok
        and self_count == len(self_rows) and self_ok
        and all(row["roleID"] != role_id for row in self_rows),
        f"count={explore_count} row={explore_row} helper={helper_row} "
        f"miss={miss_count}/{miss_rows}/{miss_ok} "
        f"self={self_count}/{self_rows}/{self_ok}")

    # 30a3. 王者Boss折扣券 (0x4895 -> 0x4896): no ticket model, so both lists
    # are empty and the leading scalar is 0.
    ticket_scalar, active_tickets, used_tickets, ticket_ok = (
        titleboss_discount_ticket_info(client, 0))
    failures += not step(
        "cs_titleboss_discount_ticket_info answers two empty discount ticket lists",
        ticket_scalar == 0 and active_tickets == [] and used_tickets == []
        and ticket_ok,
        f"scalar={ticket_scalar} active={active_tickets} used={used_tickets} "
        f"consumed={ticket_ok}")

    # 30a4. 拳动信息 (0x5CF9 -> 0x5CFA): no punch activity model, so the event
    # is closed, fight count is 0 and both arrays are empty.
    punch_start, punch_end, punch_fights, punch_ranks, punch_icons, punch_ok = (
        punch_info(client))
    failures += not step(
        "cs_punch_info answers a closed event with empty rank and icon lists",
        punch_start == 0 and punch_end == 0 and punch_fights == 0
        and punch_ranks == [] and punch_icons == [] and punch_ok,
        f"start={punch_start} end={punch_end} fights={punch_fights} "
        f"ranks={punch_ranks} icons={punch_icons} consumed={punch_ok}")

    # 30b. 送体力: status 1 + the same id back, and the sender's row flips to
    # canSendEnergy = 2 (今天送过了), which is what the 已送 label reads.
    client.pushes.clear()
    send_status = send_friend_energy(client, helper_role)
    send_notify = task_notify_rows(client)
    _, rows, _, _, _ = friend_list(client)
    sent_row = friend_row_of(rows, helper_role)
    again_status = send_friend_energy(client, helper_role)
    self_status = send_friend_energy(client, role_id)
    unknown_status = send_friend_energy(client, 987654)
    failures += not step(
        "cs_friend_send_energy marks the row 已送 and refuses repeats",
        send_status == FRIEND_SEND_OK
        and sent_row is not None and sent_row["canSendEnergy"] == 2
        and again_status == FRIEND_SEND_REFUSED
        and self_status == FRIEND_SEND_REFUSED
        and unknown_status == FRIEND_SEND_NO_ROLE,
        f"send={send_status} row={sent_row} again={again_status} "
        f"self={self_status} unknown={unknown_status}")
    friend_task_ids = sorted(tid for tid, row in task_table().items()
                             if row["type"] == 2 and row["condition"][0] == 3009)
    failures += not step(
        "friend energy send bumps role_daily 6 and the 3009 daily rows follow",
        len(friend_task_ids) == 4
        and all(send_notify.get(tid) == (2, 1) for tid in friend_task_ids),
        f"ids={friend_task_ids} notify="
        f"{ {tid: send_notify.get(tid) for tid in friend_task_ids} }")
    drain_pushes(client)

    # 30c. 领取: the receiver sees the sender as canGiveEnergy = 1 (the 0x2ddf push
    # also arrives on this socket before the claim's own reply), claims it, gets
    # +5 体力 and the frame reports the claimed id plus today's claim count.
    _, helper_rows, _, _, _ = friend_list(helpers)
    giveaway_row = friend_row_of(helper_rows, role_id)
    claimed_push = helpers.read_push(SC_FRIEND_SEND_ENERGY_ME, timeout=3.0)
    pushed_from = None
    if claimed_push is not None:
        pushed_from = Reader(claimed_push.payload).u32()
    energy_before = role_snapshot(helpers)["energy"]
    give_status, claimed_ids, claim_last, claim_reader = claim_friend_energy(helpers, [role_id])
    energy_after = role_snapshot(helpers)["energy"]
    _, helper_rows_after, _, _, _ = friend_list(helpers)
    after_row = friend_row_of(helper_rows_after, role_id)
    # 再领一次：pending 已经清掉，回包必须是 0 条。
    repeat_status, repeat_ids, _, _ = claim_friend_energy(helpers, [role_id])
    failures += not step(
        "cs_friend_give_energy pays 5 体力, clears the flag and counts the claim",
        giveaway_row is not None and giveaway_row["canGiveEnergy"] == 1
        and pushed_from == role_id
        and give_status == FRIEND_GIVE_OK and claimed_ids == [role_id]
        and energy_after == energy_before + FRIEND_ENERGY_PER_CLAIM
        and after_row is not None and after_row["canGiveEnergy"] == 0
        and after_row["canSendEnergy"] == 0  # 领取不给「已送」打标，还能反送
        and claim_last >= 1
        and claim_reader.pos == len(claim_reader.data)
        and repeat_status == FRIEND_GIVE_OK and repeat_ids == [],
        f"row={giveaway_row} push_from={pushed_from} give={give_status} "
        f"claimed={claimed_ids} energy={energy_before}->{energy_after} "
        f"after={after_row} last={claim_last} repeat={repeat_ids}")

    # 30d. 一键送 (0x2de5 -> 0x2de6) and 一键领 (0x2de3 -> 0x2de1): the two batch
    # paths share the per-row frames, and the first one has nothing left to send.
    # 30d. 一键送 (0x2de5 -> 0x2de6) / 一键领 (0x2de3 -> 0x2de1)。一键领走的是
    # 逐行领取那帧（0x2de1），所以这里先用助手反向送一次，让它有一条真的可领。
    reverse_send = send_friend_energy(helpers, role_id)
    energy_before_all = role_snapshot(client)["energy"]
    give_all = Reader(client.call(CMD_FRIEND_GIVE_ALL).payload)
    all_give_status, all_give_count = give_all.u8(), give_all.u16()
    all_give_ids = [give_all.u32() for _ in range(all_give_count)]
    all_give_last = give_all.u8()
    energy_after_all = role_snapshot(client)["energy"]
    # 再领一次就是空批次；一键送同样：第一遍有活干，第二遍没有。
    give_all_again = Reader(client.call(CMD_FRIEND_GIVE_ALL).payload)
    again_status, again_count = give_all_again.u8(), give_all_again.u16()
    again_ids = [give_all_again.u32() for _ in range(again_count)]
    client.pushes.clear()
    all_send = Reader(client.call(CMD_FRIEND_SEND_ALL).payload)
    all_send_status, all_send_count = all_send.u8(), all_send.u16()
    all_send_ids = [all_send.u32() for _ in range(all_send_count)]
    send_all_notify = task_notify_rows(client)
    all_send_again_status = Reader(client.call(CMD_FRIEND_SEND_ALL).payload).u8()
    empty_type, empty_rows, _, _, empty_reader = friend_list(client, 2)
    send_all_info, send_all_info_done = task_info(client)
    send_all_rows = {tid: (st, val) for section in send_all_info
                     for tid, st, val in section}
    drain_pushes(client)
    failures += not step(
        "the 一键领/一键送 frames claim every pending row and then report an empty batch",
        reverse_send == FRIEND_SEND_OK
        and all_give_status == FRIEND_GIVE_OK and all_give_ids == [helper_role]
        and all_give_last == 1 and give_all.pos == len(give_all.data)
        and energy_after_all == energy_before_all + FRIEND_ENERGY_PER_CLAIM
        and again_status == FRIEND_GIVE_OK and again_ids == []
        and all_send_status == 1 and all_send_ids
        and helper_role not in all_send_ids
        and all_send_again_status == 0
        and empty_type == 2 and empty_rows == []
        and empty_reader.pos == len(empty_reader.data),
        f"reverse={reverse_send} giveAll={all_give_status}/{all_give_ids} "
        f"last={all_give_last} energy={energy_before_all}->{energy_after_all} "
        f"again={again_status}/{again_ids} sendAll={all_send_status}/{all_send_ids} "
        f"sendAllAgain={all_send_again_status} type2={empty_rows}")
    expected_sent = 1 + len(all_send_ids)
    failures += not step(
        "friend send-all pushes the 3009 rows with the new today count",
        len(friend_task_ids) == 4
        and send_all_info_done
        and all(send_all_notify.get(tid)
                == (3 if expected_sent >= task_table()[tid]["condition"][1] else 2,
                    min(expected_sent, task_table()[tid]["condition"][1]))
                for tid in friend_task_ids)
        and all(send_all_rows.get(tid) == send_all_notify.get(tid)
                for tid in friend_task_ids),
        f"sent={expected_sent} ids={friend_task_ids} "
        f"notify={ {tid: send_all_notify.get(tid) for tid in friend_task_ids} } "
        f"rows={ {tid: send_all_rows.get(tid) for tid in friend_task_ids} }")

    # 30e. 关机再开：今天的 flags 在 friend_energy 里，不在内存里。助手这一侧已经
    # 领过，所以它的行必须还是 canSendEnergy = 2（自己送出去的标记）。
    _, rows_final, _, _, _ = friend_list(client)
    final_row = friend_row_of(rows_final, helper_role)
    helpers.close()
    failures += not step(
        "the friend flags survive a re-read (persisted per day, not per process)",
        final_row is not None and final_row["canSendEnergy"] == 2,
        f"row={final_row}")

    # 31a. 飞机赛季排行榜 (0x3a01 -> 0x3a02). The board is every role whose `karos`
    # row signed up, ordered by the cumulative plane damage the war already wrote
    # (step 20/21). The helper signs up now with damage 0 so the frame has a second
    # row, and the last row of the frame is always the caller even when it is not
    # on the board. 上赛季 is not tracked, so its frame is an empty board plus the
    # caller's zero row. 30e closed the friend socket, so log the helper back in.
    helpers = login_extra(helper_account)
    helpers.call(CMD_KAROS_SIGN, b"\x00")
    # 21 收尾用 0x39ff 取消了报名，所以板子上现在只有助手。重新报名才能验「自己的行
    # 在板子上且名次吻合」——飞机战场每天重开这一步是面板自己会发的。
    client.call(CMD_KAROS_SIGN)
    board = Reader(client.call(CMD_KAROS_RANK, bytes([KAROS_RANK_SEASON_NOW])).payload)
    board_status, board_season = board.u8(), board.u8()
    board_year, board_season_no = board.u32(), board.u32()
    board_rows = [read_karos_rank_row(board) for _ in range(board.u16())]
    board_self = read_karos_rank_row(board)
    my_row = next((row for row in board_rows if row["role_id"] == role_id), None)
    helper_board = next((row for row in board_rows if row["role_id"] == helper_role), None)
    board_ranks = [row["rank"] for row in board_rows]
    board_scores = [row["score"] for row in board_rows]
    failures += not step(
        "cs_carlos_rank_list ranks signed roles by plane damage and appends self",
        board_status == 1 and board_season == KAROS_RANK_SEASON_NOW
        and board_year >= 2020 and 1 <= board_season_no <= 4
        and board_rows and board_ranks == list(range(1, len(board_rows) + 1))
        and all(a >= b for a, b in zip(board_scores, board_scores[1:]))
        and my_row is not None and my_row["score"] > 0
        and board_self["role_id"] == role_id
        and board_self["rank"] == my_row["rank"]
        and board_self["score"] == my_row["score"]
        and helper_board is not None and helper_board["score"] == 0
        and all(row["plane"] == KAROS_AIRCRAFT_ID for row in board_rows)
        and board.pos == len(board.data),
        f"status={board_status} season={board_season} "
        f"header={board_year}/{board_season_no} "
        f"rows={[(r['role_id'], r['rank'], r['score']) for r in board_rows]} "
        f"self={board_self} helper={helper_board}")

    last = Reader(client.call(CMD_KAROS_RANK, bytes([KAROS_RANK_SEASON_LAST])).payload)
    last_status, last_season = last.u8(), last.u8()
    last.u32(), last.u32()
    last_count = last.u16()
    last_self = read_karos_rank_row(last)
    failures += not step(
        "the 上赛季 tab answers an empty board with a zero self row",
        last_status == 1 and last_season == KAROS_RANK_SEASON_LAST and last_count == 0
        and last_self["role_id"] == role_id and last_self["rank"] == 0
        and last_self["score"] == 0 and last.pos == len(last.data),
        f"status={last_status} season={last_season} count={last_count} "
        f"self={last_self} consumed={last.pos}/{len(last.data)}")

    # 32. 扭蛋/宝箱商店 (TK_ShopManager, 0x2EE3/0x2EE7/0x2EEB/0x2EEF/0x2EF1).
    # This is the real closure behind the Q1 popup probe: the panel asks for the
    # three cards, the item currencies and the daily free counters on open, then
    # either spends a free pull or charges the currency/diamond and shows the
    # returned rewards. The three boxes are 24001 精灵, 24002 精灵装备 and 24100
    # 训练师装备 (xml/shop/box prices 400/4000, with 24100 falling back to it).
    box_info = box_shop_info(client)
    failures += not step(
        "cs_box_shop_info lists the three gacha cards in tab order with 400/4000 prices",
        box_info == [(BOX_SPIRIT, 400, 4000, 1, 0, 0),
                     (BOX_SPIRIT_EQUIP, 400, 4000, 1, 0, 0),
                     (BOX_TRAINER_EQUIP, 400, 4000, 1, 0, 0)],
        f"rows={box_info}")
    box_count = box_get_count(client)
    failures += not step(
        "cs_box_get_spirit_equip_count reports the nine currency/cost figures",
        box_count == [1, 1, BOX_ITEM_SPIRIT, 1, BOX_ITEM_SPIRIT_EQUIP, 1,
                      1, BOX_ITEM_TRAINER_EQUIP, 1],
        f"figures={box_count}")
    free_before = box_free_info(client)
    failures += not step(
        "cs_box_free_info starts at five item freebies and one diamond freebie per tab",
        free_before == [0, 0, 0, 0, 0, 0, 5, 1], f"free={free_before}")

    # Five free item pulls (freeId 1 = 精灵 item mode) pay 3-5 star non-light
    # spirits and the sixth is refused with status 2 (used-up tip 20000220).
    client.pushes.clear()
    free_spirits = []
    free_statuses = []
    for _ in range(5):
        status, rewards = box_free_open(client, 1)
        free_statuses.append(status)
        free_spirits.extend(rewards)
    sixth_status, sixth_rewards = box_free_open(client, 1)
    free_ger_adds = ger_adds(client)
    general_meta = box_general_meta()
    failures += not step(
        "five free spirit pulls pay 3-5 star spirits and the sixth is refused",
        free_statuses == [1] * 5 and sixth_status == 2 and sixth_rewards == []
        and len(free_spirits) == 5
        and all(t == 7 and cnt == 1 for t, _, cnt in free_spirits)
        and all(general_meta.get(gid, (0, 1))[1] == 0
                and 3 <= general_meta.get(gid, (0, 0))[0] <= 5
                for _, gid, _ in free_spirits),
        f"statuses={free_statuses}/{sixth_status} rewards={free_spirits}")
    failures += not step(
        "free spirit pulls push sc_ger_new_list for the new bag spirits",
        len(free_ger_adds) == 5
        and [g["type_id"] for g in free_ger_adds]
        == [gid for _, gid, _ in free_spirits]
        and all(g["ger_id"] > 0 and 3 <= g["star"] <= 5 for g in free_ger_adds),
        f"pushed={[(g['ger_id'], g['type_id'], g['star']) for g in free_ger_adds]} "
        f"rewards={free_spirits}")

    # One free diamond pull (freeId 11) pulls from the 4-5 star band, and the
    # updated counters show both maxima still at 5/1 for the other tabs.
    d_status, d_rewards = box_free_open(client, 11)
    d_again_status, _ = box_free_open(client, 11)
    free_after_spirit = box_free_info(client)
    failures += not step(
        "a free diamond pull pays a 4-5 star spirit and the next one is refused",
        d_status == 1 and d_again_status == 2 and len(d_rewards) == 1
        and d_rewards[0][0] == 7
        and 4 <= general_meta.get(d_rewards[0][1], (0, 0))[0] <= 5
        and general_meta.get(d_rewards[0][1], (0, 1))[1] == 0
        and free_after_spirit == [5, 1, 0, 0, 0, 0, 5, 1],
        f"status={d_status}/{d_again_status} rewards={d_rewards} "
        f"free={free_after_spirit}")

    # The other two tabs have independent free counters: freeId 2 = 精灵装备
    # item mode, freeId 100 = 训练师装备 item mode. Equipment draws return item
    # rewards (type 6) from the right item types: 50..55 (精灵装备) / 94..95
    # (Z 钥石/纯晶 = 训练师装备).
    equip_status, equip_rewards = box_free_open(client, 2)
    trainer_status, trainer_rewards = box_free_open(client, 100)
    item_meta = box_item_meta()
    def equip_ok(row: tuple[int, int, int], types: range, star_lo: int, star_hi: int) -> bool:
        wire_type, item_id, cnt = row
        meta = item_meta.get(item_id)
        return (wire_type == 6 and cnt == 1 and meta is not None
                and meta[0] in types and star_lo <= meta[1] <= star_hi)
    failures += not step(
        "the equipment tabs draw from their own item pools and free counters",
        equip_status == 1 and trainer_status == 1
        and len(equip_rewards) == 1 and equip_ok(equip_rewards[0], range(50, 56), 2, 6)
        and len(trainer_rewards) == 1 and equip_ok(trainer_rewards[0], range(94, 96), 4, 7)
        and box_free_info(client) == [5, 1, 1, 0, 1, 0, 5, 1],
        f"equip={equip_status}/{equip_rewards} trainer={trainer_status}/{trainer_rewards} "
        f"free={box_free_info(client)}")

    # Paid item pulls: 精灵球 (20001) is the 精灵 item currency. The daily-sign
    # roll can independently grant 20001 before this section, so spend any such
    # starting stack first; otherwise the "empty wallet" refusal below turns into
    # a random test failure unrelated to the gacha path.
    while dict(bag_items(client)).get(BOX_ITEM_SPIRIT, 0) > 0:
        drain_status, _ = box_shop(client, BOX_SPIRIT, 0)
        if drain_status != 1:
            break
    client.pushes.clear()
    # Before any currency is granted, a paid pull is refused with status 5 (道具不足).
    empty_status, _ = box_shop(client, BOX_SPIRIT, 0)
    failures += not step(
        "a paid item pull without the currency is refused with status 5",
        empty_status == 5, f"status={empty_status}")

    # Grant 11 精灵球: one single pull (mode 0) spends 1 and pays 1 spirit, then
    # the item ten-pull (mode 4) spends 10 and pays 10 spirits.
    item_mail = mail_grant(client, MAIL_BOX, MAIL_TID, "gacha balls", BOX_ITEM_SPIRIT, 11)
    mail_draw(client, item_mail)
    bag_before_box = dict(bag_items(client))
    client.pushes.clear()
    single_status, single_rewards = box_shop(client, BOX_SPIRIT, 0)
    single_updates = item_counts(client)
    single_ger_adds = ger_adds(client)
    bag_after_single = dict(bag_items(client))
    client.pushes.clear()
    ten_status, ten_rewards = box_shop(client, BOX_SPIRIT, 4)
    ten_updates = item_counts(client)
    ten_deletes = item_deletes(client)
    ten_ger_adds = ger_adds(client)
    bag_after_ten = dict(bag_items(client))
    failures += not step(
        "paid item single/ten pulls spend 1/10 currency and pay 1/10 spirits",
        single_status == 1 and len(single_rewards) == 1
        and single_rewards[0][0] == 7
        and 3 <= general_meta.get(single_rewards[0][1], (0, 0))[0] <= 5
        and bag_after_single.get(BOX_ITEM_SPIRIT, 0)
        == bag_before_box.get(BOX_ITEM_SPIRIT, 0) - 1
        and ten_status == 1 and len(ten_rewards) == 10
        and all(t == 7 and cnt == 1
                and 3 <= general_meta.get(gid, (0, 0))[0] <= 5
                for t, gid, cnt in ten_rewards)
        and bag_after_ten.get(BOX_ITEM_SPIRIT, 0)
        == bag_before_box.get(BOX_ITEM_SPIRIT, 0) - 11,
        f"single={single_status}/{single_rewards} ten={ten_status}/"
        f"{[(t, g, c) for t, g, c in ten_rewards]} "
        f"balls={bag_before_box.get(BOX_ITEM_SPIRIT, 0)}->"
        f"{bag_after_single.get(BOX_ITEM_SPIRIT, 0)}->"
        f"{bag_after_ten.get(BOX_ITEM_SPIRIT, 0)}")
    failures += not step(
        "paid item pulls push the new stack count and delete_notify when it empties",
        single_updates.get(BOX_ITEM_SPIRIT)
        == (0x2976, bag_after_single.get(BOX_ITEM_SPIRIT, 0))
        and BOX_ITEM_SPIRIT not in ten_updates
        and ten_deletes == [BOX_ITEM_SPIRIT],
        f"single={single_updates.get(BOX_ITEM_SPIRIT)} "
        f"ten={ten_updates.get(BOX_ITEM_SPIRIT)} deletes={ten_deletes}")
    failures += not step(
        "paid spirit single/ten pulls push sc_ger_new_list for every new spirit",
        len(single_ger_adds) == 1
        and single_ger_adds[0]["type_id"] == single_rewards[0][1]
        and len(ten_ger_adds) == 10
        and [g["type_id"] for g in ten_ger_adds]
        == [gid for _, gid, _ in ten_rewards]
        and all(g["ger_id"] > 0 and 3 <= g["star"] <= 5
                for g in single_ger_adds + ten_ger_adds),
        f"single={[(g['ger_id'], g['type_id']) for g in single_ger_adds]} "
        f"ten={[(g['ger_id'], g['type_id']) for g in ten_ger_adds]} "
        f"rewards={single_rewards}/{ten_rewards}")

    # Diamond pulls: 5000 diamonds are enough for one 精灵装备 single (cost1
    # 400 -> 4-7 star equipment) and one ten-pull (cost10 4000 -> ten items).
    diamond_mail = mail_grant(client, MAIL_BOX, MAIL_TID, "gacha diamonds",
                             20008, 5000)
    mail_draw(client, diamond_mail)
    diamond_before_box = role_snapshot(client)["gold"]
    ds_status, ds_rewards = box_shop(client, BOX_SPIRIT_EQUIP, 1)
    diamond_after_single = role_snapshot(client)["gold"]
    dt_status, dt_rewards = box_shop(client, BOX_SPIRIT_EQUIP, 2)
    diamond_after_ten = role_snapshot(client)["gold"]
    failures += not step(
        "paid diamond single/ten pulls charge cost1/cost10 and pay equipment items",
        ds_status == 1 and len(ds_rewards) == 1
        and equip_ok(ds_rewards[0], range(50, 56), 4, 7)
        and diamond_after_single == diamond_before_box - 400
        and dt_status == 1 and len(dt_rewards) == 10
        and all(equip_ok(row, range(50, 56), 4, 7) for row in dt_rewards)
        and diamond_after_ten == diamond_before_box - 4400,
        f"single={ds_status}/{ds_rewards} ten={dt_status}/{len(dt_rewards)} "
        f"diamond={diamond_before_box}->{diamond_after_single}->{diamond_after_ten}")

    # Spend the rest down below 400 with 4000-diamond ten-pulls, then drain
    # any leftover 400-diamond singles so a single pull is refused with status
    # 3 (钻石不足). Unknown box ids and modes answer 4.
    drain_statuses = []
    while role_snapshot(client)["gold"] >= 4000:
        drain_statuses.append(box_shop(client, BOX_SPIRIT_EQUIP, 2)[0])
    while role_snapshot(client)["gold"] >= 400:
        drain_statuses.append(box_shop(client, BOX_SPIRIT_EQUIP, 1)[0])
    short_status, _ = box_shop(client, BOX_SPIRIT_EQUIP, 1)
    bad_mode_status, _ = box_shop(client, BOX_SPIRIT_EQUIP, 9)
    bad_box_status, _ = box_shop(client, 424242, 0)
    diamond_left = role_snapshot(client)["gold"]
    failures += not step(
        "insufficient diamonds answer 3 and unknown box/mode answer 4",
        all(status == 1 for status in drain_statuses) and short_status == 3
        and 0 <= diamond_left < 400
        and bad_mode_status == 4 and bad_box_status == 4,
        f"drain={drain_statuses} short={short_status} "
        f"bad={bad_mode_status}/{bad_box_status} diamond={diamond_left}")

    # Slice 2: cs_box_item 0x2EE1 / cs_box_item_multi 0x2EED open Type 24 boxes
    # from xml/item; cs_box_shopboxdtl 0x2EF4 carries 9 refresh timestamps.
    day_end = local_day_end()
    dtl = box_shopboxdetail(client)
    failures += not step(
        "cs_box_shopboxdtl answers nine daily refresh timestamps (3 cards x 3 modes)",
        len(dtl) == 9 and all(abs(v - day_end) <= 2 for v in dtl),
        f"day_end={day_end} values={dtl}")

    bad_item, bad_rewards, bad_box = box_item(client, BOX_ITEM_SPIRIT)
    unknown_item, unknown_rewards, unknown_box = box_item(client, 42424)
    zero_status, zero_rewards, zero_box = box_item_multi(client, BOX_COIN_1000, 0)
    nonbox_status, nonbox_rewards, nonbox_box = box_item_multi(client, 20008, 1)
    failures += not step(
        "cs_box_item/cs_box_item_multi refuse non-box items, unknown ids and zero counts",
        bad_item == 2 and bad_rewards == [] and bad_box == 0
        and unknown_item == 2 and unknown_rewards == [] and unknown_box == 0
        and zero_status == 2 and zero_rewards == [] and zero_box == 0
        and nonbox_status == 2 and nonbox_rewards == [] and nonbox_box == 0,
        f"bad={bad_item}/{bad_rewards}/{bad_box} "
        f"unknown={unknown_item}/{unknown_rewards}/{unknown_box} "
        f"zero={zero_status}/{zero_rewards}/{zero_box} "
        f"nonbox={nonbox_status}/{nonbox_rewards}/{nonbox_box}")

    coin_box_mail = mail_grant(client, MAIL_BOX, MAIL_TID, "box coin",
                               BOX_COIN_1000, 6)
    mail_draw(client, coin_box_mail)
    bag_before_box_open = dict(bag_items(client))
    coin_before_box_open = role_snapshot(client)["coin"]
    client.pushes.clear()
    single_box_status, single_box_rewards, single_box_id = box_item(client, BOX_COIN_1000)
    single_coin_frame = next((p for p in client.pushes if p.cmd == 0x277D), None)
    single_box_coin_push = Reader(single_coin_frame.payload).u64() if single_coin_frame else None
    single_box_item_pushes = item_pushes(client)
    single_box_deletes = item_deletes(client)
    coin_after_single_box = role_snapshot(client)["coin"]
    bag_after_single_box = dict(bag_items(client))
    failures += not step(
        "cs_box_item opens one 金币*1000 box: status 1, coin row, trailing box id",
        single_box_status == 1 and single_box_rewards == [(1, 0, 1000)]
        and single_box_id == BOX_COIN_1000
        and coin_after_single_box == coin_before_box_open + 1000
        and single_box_coin_push == coin_after_single_box
        and bag_before_box_open.get(BOX_COIN_1000, 0) == 6
        and bag_after_single_box.get(BOX_COIN_1000, 0) == 5
        and not any(item_id == BOX_COIN_1000 for _, _, item_id, _ in single_box_item_pushes)
        and not single_box_deletes,
        f"status={single_box_status} rewards={single_box_rewards} id={single_box_id} "
        f"coin={coin_before_box_open}->{coin_after_single_box} push={single_box_coin_push} "
        f"bag={bag_before_box_open.get(BOX_COIN_1000, 0)}->"
        f"{bag_after_single_box.get(BOX_COIN_1000, 0)} deletes={single_box_deletes}")

    client.pushes.clear()
    multi_box_status, multi_box_rewards, multi_box_id = box_item_multi(
        client, BOX_COIN_1000, 5)
    multi_coin_frame = next((p for p in client.pushes if p.cmd == 0x277D), None)
    multi_box_coin_push = Reader(multi_coin_frame.payload).u64() if multi_coin_frame else None
    multi_box_item_pushes = item_pushes(client)
    multi_box_deletes = item_deletes(client)
    coin_after_multi_box = role_snapshot(client)["coin"]
    bag_after_multi_box = dict(bag_items(client))
    failures += not step(
        "cs_box_item_multi aggregates five boxes into one coin row and drains the stack",
        multi_box_status == 1 and multi_box_rewards == [(1, 0, 5000)]
        and multi_box_id == BOX_COIN_1000
        and coin_after_multi_box == coin_after_single_box + 5000
        and multi_box_coin_push == coin_after_multi_box
        and bag_after_multi_box.get(BOX_COIN_1000, 0) == 0
        and not any(item_id == BOX_COIN_1000 for _, _, item_id, _ in multi_box_item_pushes)
        and not multi_box_deletes,
        f"status={multi_box_status} rewards={multi_box_rewards} id={multi_box_id} "
        f"coin={coin_after_single_box}->{coin_after_multi_box} push={multi_box_coin_push} "
        f"bag={bag_after_multi_box.get(BOX_COIN_1000, 0)} deletes={multi_box_deletes}")

    equip_box_mail = mail_grant(client, MAIL_BOX, MAIL_TID, "box equip",
                                BOX_EQUIP_STAR1, 2)
    mail_draw(client, equip_box_mail)
    bag_before_equip_box = dict(bag_items(client))
    client.pushes.clear()
    ebox_status, ebox_rewards, ebox_id = box_item_multi(client, BOX_EQUIP_STAR1, 2)
    ebox_item_pushes = item_pushes(client)
    ebox_deletes = item_deletes(client)
    bag_after_equip_box = dict(bag_items(client))
    failures += not step(
        "cs_box_item_multi on a 1星装备箱 pays two Type 50..55 1★ items and pushes them",
        ebox_status == 1 and ebox_id == BOX_EQUIP_STAR1
        and sum(count for _, _, count in ebox_rewards) == 2
        and all(wire_type == 6 and item_meta.get(item_id) is not None
                and item_meta[item_id][0] in range(50, 56)
                and item_meta[item_id][1] == 1
                for wire_type, item_id, _ in ebox_rewards)
        and all(bag_after_equip_box.get(item_id, 0)
                == bag_before_equip_box.get(item_id, 0) + count
                for _, item_id, count in ebox_rewards)
        and bag_after_equip_box.get(BOX_EQUIP_STAR1, 0) == 0
        and {item_id for _, _, item_id, _ in ebox_item_pushes}
        == {item_id for _, item_id, _ in ebox_rewards}
        and not ebox_deletes,
        f"status={ebox_status} rewards={ebox_rewards} id={ebox_id} "
        f"pushes={ebox_item_pushes} deletes={ebox_deletes} "
        f"bag={bag_before_equip_box} -> {bag_after_equip_box}")

    egg_box_mail = mail_grant(client, MAIL_BOX, MAIL_TID, "box spirit egg",
                              BOX_SPIRIT_EGG_7, 2)
    mail_draw(client, egg_box_mail)
    client.pushes.clear()
    egg_status, egg_rewards, egg_box_id = box_item_multi(client, BOX_SPIRIT_EGG_7, 2)
    egg_ger_adds = ger_adds(client)
    egg_deletes = item_deletes(client)
    bag_after_egg_box = dict(bag_items(client))
    egg_expanded = [type_id for _, type_id, count in egg_rewards for _ in range(count)]
    failures += not step(
        "cs_box_item_multi on a 7星精灵蛋 pays two non-light 7★ spirits and pushes them",
        egg_status == 1 and egg_box_id == BOX_SPIRIT_EGG_7
        and sum(count for _, _, count in egg_rewards) == 2
        and all(wire_type == 7
                and general_meta.get(type_id, (0, 1))[1] == 0
                and general_meta.get(type_id, (0, 0))[0] == 7
                for wire_type, type_id, _ in egg_rewards)
        and bag_after_egg_box.get(BOX_SPIRIT_EGG_7, 0) == 0
        and len(egg_ger_adds) == 2
        and sorted(g["type_id"] for g in egg_ger_adds) == sorted(egg_expanded)
        and not egg_deletes,
        f"status={egg_status} rewards={egg_rewards} id={egg_box_id} "
        f"gers={[(g['ger_id'], g['type_id'], g['star']) for g in egg_ger_adds]} "
        f"deletes={egg_deletes} bag={bag_after_egg_box.get(BOX_SPIRIT_EGG_7, 0)}")

    # Legacy TK_ShopBoxTemplete four commands (M27 legacy; the old
    # PM_LayerCardBoxShop panel is dead code in this build, so these are covered
    # at protocol level). Offers are deterministic per role/day/box/slot and the
    # per-slot counter lives in role_daily keys 17..25; view/refresh return the
    # exact pending rows that get/free_get pays.
    legacy_view0_status, legacy_view0 = box_shop_view(client, BOX_SPIRIT, 0)
    legacy_refresh_status, legacy_refresh, legacy_refresh_time = box_shop_refresh(
        client, BOX_SPIRIT, 0)
    legacy_view1_status, legacy_view1 = box_shop_view(client, BOX_SPIRIT, 0)
    failures += not step(
        "legacy box_shop_view/refresh return 3-5★ spirit offers and refresh feeds view",
        legacy_view0_status == 1 and len(legacy_view0) == 1
        and legacy_view0[0][0] == 7 and legacy_view0[0][2] == 1
        and general_meta.get(legacy_view0[0][1], (0, 1))[1] == 0
        and 3 <= general_meta.get(legacy_view0[0][1], (0, 0))[0] <= 5
        and legacy_refresh_status == 1 and len(legacy_refresh) == 1
        and legacy_view1_status == 1 and legacy_view1 == legacy_refresh
        and abs(legacy_refresh_time - local_day_end()) <= 2,
        f"view0={legacy_view0_status}/{legacy_view0} "
        f"refresh={legacy_refresh_status}/{legacy_refresh}/{legacy_refresh_time} "
        f"view1={legacy_view1_status}/{legacy_view1}")

    bad_legacy_view = box_shop_view(client, 424242, 0)
    bad_legacy_view_mode = box_shop_view(client, BOX_SPIRIT, 9)
    bad_legacy_refresh = box_shop_refresh(client, 424242, 0)
    bad_legacy_refresh_mode = box_shop_refresh(client, BOX_SPIRIT, 9)
    bad_legacy_get = box_shop_get(client, 424242, 0)
    bad_legacy_get_mode = box_shop_get(client, BOX_SPIRIT, 9)
    bad_legacy_free = box_free_get(client, 7)
    failures += not step(
        "legacy box commands refuse unknown box/mode/freeId with a bare status 3",
        bad_legacy_view[0] == 3 and bad_legacy_view_mode[0] == 3
        and bad_legacy_refresh[0] == 3 and bad_legacy_refresh[1] == []
        and bad_legacy_refresh[2] == 0
        and bad_legacy_refresh_mode[0] == 3
        and bad_legacy_refresh_mode[1] == []
        and bad_legacy_get == 3 and bad_legacy_get_mode == 3
        and bad_legacy_free == 3,
        f"view={bad_legacy_view}/{bad_legacy_view_mode} "
        f"refresh={bad_legacy_refresh}/{bad_legacy_refresh_mode} "
        f"get={bad_legacy_get}/{bad_legacy_get_mode} free={bad_legacy_free}")

    legacy_ball_mail = mail_grant(client, MAIL_BOX, MAIL_TID, "legacy balls",
                                  BOX_ITEM_SPIRIT, 11)
    mail_draw(client, legacy_ball_mail)
    bag_before_legacy_get = dict(bag_items(client))
    legacy_preview_status, legacy_preview = box_shop_view(client, BOX_SPIRIT, 0)
    client.pushes.clear()
    legacy_get_status = box_shop_get(client, BOX_SPIRIT, 0)
    legacy_get_gers = ger_adds(client)
    bag_after_legacy_get = dict(bag_items(client))
    failures += not step(
        "legacy box_shop_get item single spends one ball and pays the view preview",
        legacy_preview_status == 1 and len(legacy_preview) == 1
        and legacy_preview[0][0] == 7
        and legacy_get_status == 1
        and bag_after_legacy_get.get(BOX_ITEM_SPIRIT, 0)
        == bag_before_legacy_get.get(BOX_ITEM_SPIRIT, 0) - 1
        and len(legacy_get_gers) == 1
        and legacy_get_gers[0]["type_id"] == legacy_preview[0][1]
        and 3 <= legacy_get_gers[0]["star"] <= 5
        and legacy_get_gers[0]["star"]
        == general_meta.get(legacy_preview[0][1], (0, 0))[0],
        f"preview={legacy_preview_status}/{legacy_preview} "
        f"get={legacy_get_status}/{[g['type_id'] for g in legacy_get_gers]} "
        f"balls={bag_before_legacy_get.get(BOX_ITEM_SPIRIT, 0)}->"
        f"{bag_after_legacy_get.get(BOX_ITEM_SPIRIT, 0)}")

    legacy_diamond_mail = mail_grant(client, MAIL_BOX, MAIL_TID, "legacy diamonds",
                                     20008, 5000)
    mail_draw(client, legacy_diamond_mail)
    diamond_before_legacy = role_snapshot(client)["gold"]
    legacy_dp_status, legacy_dp_preview = box_shop_view(client, BOX_SPIRIT_EQUIP, 1)
    bag_before_legacy_diamond = dict(bag_items(client))
    client.pushes.clear()
    legacy_ds_status = box_shop_get(client, BOX_SPIRIT_EQUIP, 1)
    legacy_ds_pushes = item_pushes(client)
    bag_after_legacy_diamond = dict(bag_items(client))
    diamond_after_legacy = role_snapshot(client)["gold"]
    failures += not step(
        "legacy box_shop_get diamond single charges 400 and pays the view preview",
        legacy_dp_status == 1 and len(legacy_dp_preview) == 1
        and legacy_dp_preview[0][0] == 6
        and equip_ok(legacy_dp_preview[0], range(50, 56), 4, 7)
        and legacy_ds_status == 1
        and diamond_after_legacy == diamond_before_legacy - 400
        and bag_after_legacy_diamond.get(legacy_dp_preview[0][1], 0)
        == bag_before_legacy_diamond.get(legacy_dp_preview[0][1], 0) + 1
        and any(item_id == legacy_dp_preview[0][1]
                for _, _, item_id, _ in legacy_ds_pushes),
        f"preview={legacy_dp_status}/{legacy_dp_preview} "
        f"get={legacy_ds_status} diamond={diamond_before_legacy}->"
        f"{diamond_after_legacy} pushes={legacy_ds_pushes}")

    bag_before_legacy_denied = dict(bag_items(client))
    legacy_denied_status = box_shop_get(client, BOX_TRAINER_EQUIP, 0)
    bag_after_legacy_denied = dict(bag_items(client))
    failures += not step(
        "legacy box_shop_get without the trainer currency is refused with status 3 and no state change",
        bag_before_legacy_denied.get(BOX_ITEM_TRAINER_EQUIP, 0) == 0
        and legacy_denied_status == 3
        and bag_after_legacy_denied == bag_before_legacy_denied,
        f"status={legacy_denied_status} "
        f"trainer_item={bag_before_legacy_denied.get(BOX_ITEM_TRAINER_EQUIP, 0)}->"
        f"{bag_after_legacy_denied.get(BOX_ITEM_TRAINER_EQUIP, 0)}")

    legacy_free_one = box_free_get(client, 1)
    free_before_legacy = box_free_info(client)
    bag_before_legacy_free = dict(bag_items(client))
    legacy_fp_status, legacy_fp_preview = box_shop_view(client, BOX_SPIRIT_EQUIP, 1)
    client.pushes.clear()
    legacy_free_status = box_free_get(client, 2)
    legacy_free_pushes = item_pushes(client)
    bag_after_legacy_free = dict(bag_items(client))
    free_after_legacy = box_free_info(client)
    legacy_free_again = box_free_get(client, 2)
    failures += not step(
        "legacy box_free_get(2) pays the diamond-equip preview, bumps itemTime2 and refuses the second",
        legacy_free_one == 2
        and legacy_fp_status == 1 and len(legacy_fp_preview) == 1
        and legacy_fp_preview[0][0] == 6
        and equip_ok(legacy_fp_preview[0], range(50, 56), 4, 7)
        and legacy_free_status == 1
        and bag_after_legacy_free.get(legacy_fp_preview[0][1], 0)
        == bag_before_legacy_free.get(legacy_fp_preview[0][1], 0) + 1
        and any(item_id == legacy_fp_preview[0][1]
                for _, _, item_id, _ in legacy_free_pushes)
        and free_after_legacy[3] == free_before_legacy[3] + 1
        and free_after_legacy[:3] == free_before_legacy[:3]
        and free_after_legacy[4:] == free_before_legacy[4:]
        and legacy_free_again == 2,
        f"free1={legacy_free_one} preview={legacy_fp_status}/{legacy_fp_preview} "
        f"free={legacy_free_status} info={free_before_legacy}->{free_after_legacy} "
        f"again={legacy_free_again} pushes={legacy_free_pushes}")

    # B2 活动中心/日常. The list reply is the fixed 10-type FunctionManager order
    # (501..520 == 0x1F5..0x208), the small login pushes are zeroed shapes, and
    # 招财 / 活动中心领体力 / tvcard are local loops with task counters 2012/130.
    ids = (0x1F6, 0x1F5, 0x202, 0x1FE, 0x1FA, 0x1FC, 0x1F9, 0x1FD, 0x1FF, 0x208)
    task_defs = task_table()
    alist = activity_list(client)
    alist_ok = (len(alist) == 10 and [row[0] for row in alist] == list(ids)
                and all(row[1].startswith("btn_event_") and row[1].endswith(".png")
                        and row[3] == 1 and row[4] == 0 and row[5] == 1
                        for row in alist))
    labels = {row[0]: row[2] for row in alist}
    info_r = Reader(client.call(CMD_ACTIVITY_INFO, struct.pack(">I", 0x1F6)).payload)
    info_id = info_r.u32(); info_type = info_r.u8(); info_title = info_r.string()
    info_units = info_r.u16(); info_start = info_r.u32(); info_stop = info_r.u32()
    info_tv = info_r.u16(); info_tail = (info_r.u8(), info_r.u8())
    info_consumed = info_r.pos == len(info_r.data)
    emperor = Reader(client.call(CMD_ACTIVITY_SIGN_EMPEROR_INFO).payload)
    emperor_bytes = (emperor.u8(), emperor.u8(), emperor.u8(), emperor.u8())
    emperor_name = emperor.string()
    idol = Reader(client.call(CMD_IDOLKING_INFO).payload)
    idol_u32, idol_n = idol.u32(), idol.u16()
    park2 = Reader(client.call(CMD_GER_PARK_TIME, struct.pack(">B", 2)).payload)
    park_echo = park2.u8(); park_start = park2.u32()
    park_end = park2.u32(); park_level = park2.u16()
    park0 = Reader(client.call(CMD_GER_PARK_TIME, struct.pack(">B", 0)).payload)
    park0_echo = park0.u8()
    question = Reader(client.call(CMD_QUESTIONNAIRE_INFO, struct.pack(">I", 1)).payload)
    questionnaire = [question.u32() for _ in range(5)]
    coin_value, coin_times = role_buy_coin_value(client)
    failures += not step(
        "activity list/park/idolking/questionnaire/coin-value replies match their parsers",
        alist_ok and labels.get(0x1F6) == "招财" and labels.get(0x1F5) == "体力泉水"
        and labels.get(0x1FA) == "神兵天降" and labels.get(0x208) == "成长基金"
        and info_id == 0x1F6 and info_type == 0 and info_title == ""
        and info_units == 0 and info_start == 0 and info_stop == 0
        and info_tv == 0 and info_tail == (0, 0) and info_consumed
        and emperor_bytes == (0, 0, 0, 0) and emperor_name == ""
        and idol_u32 == 0 and idol_n == 0
        and park_echo == 2 and park_start < park_end and park_level == 1
        and park0_echo == 0 and park0.pos == 1 and park0.data == b"\x00"
        and questionnaire == [0, 0, 0, 0, 0]
        and coin_value == 30000 and coin_times == 10,
        f"rows={[(r[0], r[2]) for r in alist]} info={info_id}/{info_units}/"
        f"{info_consumed} park={park_echo}/{park_start}/{park_end}/{park_level} "
        f"park0={park0_echo}/{park0.data!r} coin={coin_value}/{coin_times} "
        f"emperor={emperor_bytes}/{emperor_name!r} idol={idol_u32}/{idol_n} "
        f"q={questionnaire} title={info_title!r} labels={labels}")

    # 招财: one top-up keeps the wallet solvent after the gacha steps; vip0 allows
    # two purchases and the role_buyenergy coinbug ladder charges 1 then 2 钻.
    b2_topup = mail_grant(client, MAIL_BOX, MAIL_TID, "b2 topup", 20008, 1000)
    mail_draw(client, b2_topup)
    snap_coin_pre = role_snapshot(client)
    client.pushes.clear()
    first_coin = role_multi_buy_energy(client, 5, 1)
    snap_coin_post = role_snapshot(client)
    notify_coin = task_notify_rows(client)
    second_coin = role_multi_buy_energy(client, 5, 1)
    snap_coin_two = role_snapshot(client)
    third_coin = role_multi_buy_energy(client, 5, 1)
    snap_coin_three = role_snapshot(client)
    info_coin, _ = task_info(client)
    rows_coin = {tid: (st, val) for section in info_coin for tid, st, val in section}
    coin_task_ids = sorted(tid for tid, row in task_defs.items()
                           if row["condition"][0] == 2012 and row["type"] == 2)
    coin_ach_ids = sorted(tid for tid, row in task_defs.items()
                          if row["condition"][0] == 2012 and row["type"] == 3)
    failures += not step(
        "招财 stops at the vip0 coinbuymax=2 allowance and daily task 2012 caps at 2 progress",
        first_coin["status"] == 1 and first_coin["type"] == 5
        and first_coin["rows"] == [(30000, 1)]
        and first_coin["coin_buy_times"] == snap_coin_pre["coin_buy_times"] + 1
        and snap_coin_post["coin"] == snap_coin_pre["coin"] + 30000
        and snap_coin_post["gold"] == snap_coin_pre["gold"] - 1
        and notify_coin.get(40022) == (2, 1)
        and second_coin["status"] == 1 and second_coin["coin_buy_times"] == 2
        and snap_coin_two["coin"] == snap_coin_post["coin"] + 30000
        and snap_coin_two["gold"] == snap_coin_post["gold"] - 1
        and third_coin["status"] == 3 and third_coin["type"] == 5
        and snap_coin_three["coin"] == snap_coin_two["coin"]
        and snap_coin_three["gold"] == snap_coin_two["gold"]
        and len(coin_task_ids) == 4 and len(coin_ach_ids) == 9
        and all(rows_coin.get(tid) == (2, 2) for tid in coin_task_ids)
        and all(rows_coin.get(tid) == (2, min(2, task_defs[tid]["condition"][1]))
                for tid in coin_ach_ids),
        f"first={first_coin} second={second_coin} third={third_coin} "
        f"coin={snap_coin_pre['coin']}->{snap_coin_post['coin']}->"
        f"{snap_coin_two['coin']}->{snap_coin_three['coin']} "
        f"diamond={snap_coin_pre['gold']}->{snap_coin_post['gold']}->"
        f"{snap_coin_two['gold']} 2012={[rows_coin.get(t) for t in coin_task_ids]} "
        f"ach={[rows_coin.get(t) for t in coin_ach_ids]} notify={notify_coin}")

    # Multi-buy energy shares the same 0x279C frame (type 1) and must leave the
    # 131/145 counters and the energy bar in sync.
    snap_energy_pre = role_snapshot(client)
    energy_multi = role_multi_buy_energy(client, 1, 1)
    snap_energy_post = role_snapshot(client)
    failures += not step(
        "energy multi-buy (0x279A type 1) raises energy and energy_buy_times",
        energy_multi["status"] == 1 and energy_multi["type"] == 1
        and energy_multi["rows"] == [(120, 1)]
        and snap_energy_post["energy"] == min(65535, snap_energy_pre["energy"] + 120)
        and snap_energy_post["energy_buy_times"] == snap_energy_pre["energy_buy_times"] + 1
        and snap_energy_post["gold"] < snap_energy_pre["gold"],
        f"status={energy_multi['status']} type={energy_multi['type']} "
        f"rows={energy_multi['rows']} energy={snap_energy_pre['energy']}->"
        f"{snap_energy_post['energy']} times={snap_energy_pre['energy_buy_times']}->"
        f"{snap_energy_post['energy_buy_times']} diamond={snap_energy_pre['gold']}->"
        f"{snap_energy_post['gold']}")

    # 活动中心领体力: four slots at 00:00..24:00, each 60 energy; claiming marks
    # isGet=2, bumps role_daily key 16 mask + key 15 count, pushes 0x2782 and
    # 0x4E8C, and makes the four task-130 rows claimable.
    slots_before = activity_energy(client)
    snap_get_pre = role_snapshot(client)
    client.pushes.clear()
    get_status = role_get_energy(client, 1)
    snap_get_post = role_snapshot(client)
    notify_get = task_notify_rows(client)
    get_again = role_get_energy(client, 1)
    get_bad = role_get_energy(client, 5)
    slots_after = activity_energy(client)
    get2_status = role_get_energy(client, 2)
    info_get, _ = task_info(client)
    rows_get = {tid: (st, val) for section in info_get for tid, st, val in section}
    energy_task_ids = sorted(tid for tid, row in task_defs.items()
                            if row["condition"][0] == 130 and row["type"] == 2)
    failures += not step(
        "活动中心领体力 (0x278E/0x2EA7) marks the slot, adds 60 energy and opens task 130",
        len(slots_before) == 4
        and all(row[2] == 60 and row[3] == 0 for row in slots_before)
        and get_status == 1 and get_again == 3 and get_bad == 4 and get2_status == 1
        and snap_get_post["energy"] == min(65535, snap_get_pre["energy"] + 60)
        and slots_after[0][3] == 2 and slots_after[1][3] == 0
        and slots_after[0][0] < slots_after[0][1]
        and notify_get.get(40025) == (3, 1)
        and len(energy_task_ids) == 4
        and all(rows_get.get(tid) == (3, 1) for tid in energy_task_ids),
        f"slots={[(r[2], r[3]) for r in slots_before]}->"
        f"{[(r[2], r[3]) for r in slots_after]} get={get_status}/{get_again}/{get_bad}"
        f"/{get2_status} energy={snap_get_pre['energy']}->{snap_get_post['energy']} "
        f"130={[rows_get.get(t) for t in energy_task_ids]}")

    # Claim one of the four condition-130 rows: xml/task 40025 pays 15 活跃度 +
    # 3000 徽章 (rewardType 2 on item 20006 maps to badge in the reward writer).
    bag_before_130 = dict(bag_items(client))
    wallet_before_130 = role_snapshot(client)
    claim_130 = task_operate(client, 2, 40025)
    bag_after_130 = dict(bag_items(client))
    wallet_after_130 = role_snapshot(client)
    want_130_activity = sum(count for item_id, count in task_defs[40025]["rewards"]
                            if item_id == 20038)
    failures += not step(
        "the daily task row 40025 claims and pays its xml/task reward once",
        claim_130["status"] == 4 and claim_130["trailing"] == 0
        and claim_130["rewards"] and claim_130["task_id"] == 40025
        and bag_after_130.get(20038, 0)
        == bag_before_130.get(20038, 0) + want_130_activity
        and wallet_after_130["badge"] == wallet_before_130["badge"] + 3000
        and wallet_after_130["coin"] == wallet_before_130["coin"],
        f"claim={claim_130} activity={bag_before_130.get(20038, 0)}->"
        f"{bag_after_130.get(20038, 0)} badge={wallet_before_130['badge']}->"
        f"{wallet_after_130['badge']} coin={wallet_before_130['coin']}->"
        f"{wallet_after_130['coin']}")

    # tvcard (0x1FA / activatys 506): info carries 4 turned=0 cards + one diamond
    # cost; select returns the refreshed 4-card list + the revealed card and pays
    # its coin reward. Bad indices answer status != 1 with count 0.
    tinfo = tvcard_info(client)
    snap_card_pre = role_snapshot(client)
    client.pushes.clear()
    tselect = tvcard_select(client, 1)
    snap_card_post = role_snapshot(client)
    _ = currency_pushes(client)
    card_coin_push = next((Reader(p.payload).u64() for p in client.pushes
                           if p.cmd == 0x277D), None)
    tbad = tvcard_select(client, 4)
    failures += not step(
        "tvcard info/select answer PM_TvCard_Info + PM_RewardInfo and pay the selected card",
        tinfo["id"] == 0x1FA and len(tinfo["cards"]) == 4
        and all(c["turned"] == 0 and c["reward"]["coin"] == [1000, 2000, 3000, 5000][i]
                and c["reward"]["items"] == [] and c["reward"]["gers"] == []
                for i, c in enumerate(tinfo["cards"]))
        and len(tinfo["costs"]) == 1 and tinfo["costs"][0]["gold"] == 50
        and tselect["status"] == 1 and tselect["count"] == 4
        and len(tselect["cards"]) == 4
        and tselect["selected"]["reward"]["coin"] == 2000
        and snap_card_post["coin"] == snap_card_pre["coin"] + 2000
        and card_coin_push == snap_card_post["coin"]
        and tbad["status"] == 2 and tbad["count"] == 0,
        f"id={tinfo['id']} cards={[c['reward']['coin'] for c in tinfo['cards']]} "
        f"cost={tinfo['costs']} select={tselect['status']}/{tselect['selected']} "
        f"bad={tbad} coin={snap_card_pre['coin']}->{snap_card_post['coin']} "
        f"push={card_coin_push}")

    # B3: 其余高命中桩对应的原面板.
    # 0x2d51 five kinds: spirits are star*10000000 + gerId; item/cloth/frame lists
    # come from real role/xml data. 0x608e/0x4015 query the persisted flag maps and
    # 0x6090/0x4017 set them. 0x348b returns 20 knockout fights (5 per area),
    # 0x38a8 answers 0x38ad with an empty recent list. 0x41a3 now reports the
    # real brood seats, which are empty on a fresh role with no 饲育 career.
    snap_b3 = role_snapshot(client)
    gather = {kind: gather_get_list(client, kind) for kind in (1, 2, 3, 4, 5)}
    meta_b3 = box_general_meta()
    g1 = gather[1]
    g1_decoded = [(row // 10000000, row - (row // 10000000) * 10000000) for row in g1["rows"]]
    bag_b3 = dict(bag_items(client))
    g2 = gather[2]; g3 = gather[3]; g4 = gather[4]; g5 = gather[5]
    flag_q0 = pkq_book_bit_flag(client, 2)
    flag_s = pkq_book_set_bit_flag(client, 2, 1)
    flag_q1 = pkq_book_bit_flag(client, 2)
    main_q0 = maintask_bit_flag(client, 7)
    main_s = maintask_set_bit_flag(client, 7, 1)
    main_q1 = maintask_bit_flag(client, 7)
    races = race2_knockout(client, 3)
    horn1 = trumpet_recent(client, 1)
    horn2 = trumpet_recent(client, 2)
    rear_product = trainer_rear_info(client, 1)
    rear_brood = trainer_rear_info(client, 0)
    failures += not step(
        "B3 加载面板: gather_get_list/宝典/主线/王者争霸/喇叭/孵蛋 answer their real parsers",
        all(g["kind"] == kind and g["consumed"] for kind, g in gather.items())
        and g1["count"] > 0
        and all(1 <= shape <= 3 and 0 < ger_id <= 0xFFFF
                and ger_id in meta_b3
                and meta_b3[ger_id][0] >= shape
                and (meta_b3[ger_id][0] == shape or shape == 3)
                for shape, ger_id in g1_decoded)
        and set(g2["rows"]) == set(g3["rows"])
        and all(row in bag_b3 for row in g2["rows"])
        and g4["count"] == 0
        and g5["rows"] == list(range(1, 118))
        and flag_q0 == (2, 0) and flag_s == (2, 1) and flag_q1 == (2, 1)
        and main_q0 == (7, 0) and main_s == (7, 1) and main_q1 == (7, 1)
        and races["consumed"] and races["count"] == 20
        and races["rows"][0]["fighters"][0]["role_id"] == snap_b3["uid"]
        and races["rows"][0]["fighters"][0]["name"] == snap_b3["name"]
        and all(len(row["fighters"]) == 2 and 31 <= row["fight_type"] <= 34
                and row["rec_id"] != 0 and row["timestamp"] > 0
                for row in races["rows"])
        and sorted({row["fight_type"] for row in races["rows"]}) == [31, 32, 33, 34]
        and all(row["fight_type"] // 10 == 3 for row in races["rows"])
        and horn1["cmd"] == 0x38AD and horn1["kind"] == 1 and horn1["count"] == 0
        and horn1["consumed"]
        and horn2["cmd"] == 0x38AD and horn2["kind"] == 2 and horn2["count"] == 0
        and horn2["consumed"]
        and rear_product["flag"] == 1 and rear_product["which"] == 1
        and rear_product["consumed"] and rear_product["rows"] == []
        and rear_brood["flag"] == 1 and rear_brood["which"] == 2
        and rear_brood["rows"] == [] and rear_brood["consumed"],
        f"g1={len(g1['rows'])}/{g1_decoded[:2]} g2={len(g2['rows'])} "
        f"g3={len(g3['rows'])} g4={g4['count']} g5={g5['count']}/{g5['rows'][:1]}"
        f"/{g5['rows'][-1:]} flags={flag_q0}->{flag_s}->{flag_q1} "
        f"main={main_q0}->{main_s}->{main_q1} races={races['count']}/"
        f"{races['consumed']} horn={horn1}/{horn2} "
        f"product={rear_product} brood={rear_brood}")

    # M54 A2 切片 10 饲育 (PM_BroodManager 0x41A1/0x41A3/0x41A6/0x41A8/0x41AA):
    # a fresh role has no 饲育 career, so both machine lists and the brief are
    # empty/idle and every mutation is refused without consuming anything.
    brood_brief0 = trainer_rear_brief(client)
    brood_info_p = trainer_rear_info(client, 1)
    brood_info_b = trainer_rear_info(client, 2)
    brood_bad_product = trainer_rear_insert(
        client, 0, 1, [snap_b3["first_ger"], 999999])
    brood_bad_egg = trainer_rear_insert(client, 0, 2, [31001])
    brood_bad_mature = trainer_rear_mature(client, 1, 0)
    brood_bad_accel = trainer_rear_accelerate(client, 1, 0, 5)
    failures += not step(
        "M54 饲育: fresh role has no seats; brief/info empty and insert/"
        "mature/accelerate refuse without consuming",
        brood_brief0 == {"produce": 1, "brood": 1, "consumed": True}
        and brood_info_p == {"flag": 1, "which": 1, "rows": [],
                             "consumed": True}
        and brood_info_b == {"flag": 1, "which": 2, "rows": [],
                             "consumed": True}
        and brood_bad_product == {"status": 2, "slot": 0, "kind": 1,
                                  "consumed": True}
        and brood_bad_egg == {"status": 2, "slot": 0, "kind": 2,
                              "consumed": True}
        and brood_bad_mature == {"status": 2, "kind": 1, "slot": 0,
                                 "rewards": [], "consumed": True}
        and brood_bad_accel == {"status": 2, "kind": 1, "slot": 0,
                                "end": None, "consumed": True},
        f"brief={brood_brief0} info={brood_info_p}/{brood_info_b} "
        f"insert={brood_bad_product}/{brood_bad_egg} mature={brood_bad_mature} "
        f"accel={brood_bad_accel}")

    # M54 A2 切片 11 协调训练师 (PM_BalanceTrainerManager 0x54D8/0x54DA):
    # info must always answer the 57 position_to_ger rows with their 5 body
    # parts; fresh role state is level 0 / exp 0, level_max 5, need 80 and the
    # level-0 attribute value. The material command refuses invalid target/
    # position, non-cap empty lists, quality != 0 / wrong-level spirits (mail
    # grants carry quality 7) and unknown uids without consuming anything.
    bt = login_extra(account + "bt39")
    bt_uid = role_snapshot(bt)["uid"]
    bt_bad = Reader(bt.call(CMD_BALANCE_TRAINER_LEVELUP, b"\x00").payload)
    bt_bad_status = bt_bad.u32()
    bt_bad_consumed = bt_bad.pos == len(bt_bad.data)
    bt_info0 = balance_trainer_info(bt)
    bt_mat_draw = mail_draw(bt, mail_grant(
        bt, MAIL_BOX, MAIL_TID, "bt mat 7010", 0, 0, 7010, 1))
    bt_mat_uid = next(g["ger_id"] for g in all_ger_records(bt)
                      if g["type_id"] == 7010)
    bt_no_target = balance_trainer_levelup(bt, 9999, 2, [])
    bt_no_part = balance_trainer_levelup(bt, 7130, 1, [])
    bt_bad_pos = balance_trainer_levelup(bt, 7130, 99, [])
    bt_empty_early = balance_trainer_levelup(bt, 7130, 2, [])
    bt_unknown_mat = balance_trainer_levelup(bt, 7130, 2, [999999999])
    bt_q7_mat = balance_trainer_levelup(bt, 7130, 2, [bt_mat_uid])
    bt_dup_mat = balance_trainer_levelup(bt, 7130, 2,
                                         [bt_mat_uid, bt_mat_uid])
    bt_info1 = balance_trainer_info(bt)
    bt_recs0 = {row["ger_type"]: row for row in bt_info0["records"]}
    bt_recs1 = {row["ger_type"]: row for row in bt_info1["records"]}
    bt_7130 = bt_recs0.get(7130, {})
    bt_7130_parts = bt_7130.get("parts", [])
    bt_rec_ok = (
        sorted(bt_recs0) == sorted(
            [7130, 7180, 7190, 7200, 7210, 7220, 7230, 7240, 7250, 7260,
             7270, 7280, 7290, 7300, 7310, 7320, 7330, 7340, 7350, 7360]
            + [27130, 27180, 27190, 27200, 27210, 27220, 27230, 27240,
               27250, 27260, 27270, 27280, 27290, 27300, 27310, 27320,
               27330, 27340, 27350, 27360]
            + list(range(37010, 37350, 20)))
        and all(row["table_id"] != 0 and len(row["parts"]) == 5
                for row in bt_info0["records"])
        and all(part["level"] == 0 and part["exp"] == 0
                and part["level_max"] == 5 and part["need"] == 80
                and part["reward"] == {
                    "coin": 0, "role_exp": 0, "ger_exp": 0, "gold": 0,
                    "reputation": 0, "items": [], "gers": []}
                and part["attr_type"] in range(37, 43)
                and part["attr_value"] == 0
                for row in bt_info0["records"] for part in row["parts"])
        and bt_7130.get("table_id") == 1
        and [(p["position"], p["attr_type"]) for p in bt_7130_parts]
        == [(2, 38), (3, 39), (4, 40), (5, 41), (6, 42)]
        and bt_info0["consumed"] and bt_info1["consumed"]
        and bt_info0["records"] == bt_info1["records"])
    failures += not step(
        "M54 协调训练师: info answers 57 templates x 5 body parts with level-0/"
        "need-80 rows; low/malformed/quality-7/unknown material requests refuse "
        "without state change",
        bt_bad_status == 2 and bt_bad_consumed
        and bt_mat_draw == 1 and bt_mat_uid > 0
        and bt_no_target == {"status": 2, "ger_type": None, "position": None,
                             "record": None, "consumed": True}
        and bt_no_part == {"status": 2, "ger_type": None, "position": None,
                           "record": None, "consumed": True}
        and bt_bad_pos == {"status": 2, "ger_type": None, "position": None,
                           "record": None, "consumed": True}
        and bt_empty_early == {"status": 2, "ger_type": None, "position": None,
                               "record": None, "consumed": True}
        and bt_unknown_mat == {"status": 2, "ger_type": None, "position": None,
                               "record": None, "consumed": True}
        and bt_q7_mat == {"status": 2, "ger_type": None, "position": None,
                          "record": None, "consumed": True}
        and bt_dup_mat == {"status": 2, "ger_type": None, "position": None,
                           "record": None, "consumed": True}
        and bt_rec_ok,
        f"bad={bt_bad_status}/{bt_bad_consumed} draw={bt_mat_draw}/"
        f"{bt_mat_uid} replies={bt_no_target}/{bt_no_part}/{bt_bad_pos}/"
        f"{bt_empty_early}/{bt_unknown_mat}/{bt_q7_mat}/{bt_dup_mat} "
        f"count={bt_info0['count']} rec_ok={bt_rec_ok} "
        f"7130={bt_7130}")
    bt.close()

    # M54 A2 切片 12 精灵养成 (PM_RaiseManager): all 15 request/response pairs
    # use explicit non-adjacent ids. A fresh account starts at state 1 with no
    # scenes attached; get_pet(1,0) hands out the free starter, replace(0)
    # switches the manager to state 2, and every pet block carries the 5-key
    # attribute map + satiety/growth/status/timers/quality. Feeding uses the
    # bag uid (item id in the MVP), 32129 gives growth experience (max level 38
    # at 80000) and increments feed_count; 20021 evolves to 20022 once level>35,
    # feed_count>100 and the 体质/智慧 difference<40 are all met.
    pr = login_extra(account + "pr40")
    pr_info0 = pet_raise_info(pr)
    pr_get_free = pet_raise_get_pet(pr, 1, 0)
    pr_starter_uid = pr_get_free["uid"]
    pr_starter_ger = pr_get_free["ger_id"]
    pr_info_wait = pet_raise_info(pr)
    pr_replace = pet_raise_replace(pr, 0)
    pr_info1 = pet_raise_info(pr)
    pr_bad_free = pet_raise_free(pr, 2, pr_starter_uid)
    pr_bad_get_scene = pet_raise_get_pet(pr, 2, 0)
    pr_egg_draw = mail_draw(pr, mail_grant(
        pr, MAIL_BOX, MAIL_TID, "pet raise eggs", 32132, 400))
    pr_food_draw = mail_draw(pr, mail_grant(
        pr, MAIL_BOX, MAIL_TID, "pet raise exp food", 32129, 200))
    drain_pushes(pr)
    # Replace the starter with a 20021 (conditions are all level/feed/attr-diff
    # driven) by freeing unlucky egg hatches; the loop is capped well above the
    # 1/22 geometric mean.
    pet_uid = pr_starter_uid
    pet_ger = pr_starter_ger
    pr_egg_tries = 0
    if pet_ger != 20021:
        pr_egg_tries = 1
        assert pet_raise_free(pr, 1, pet_uid) == 0
        while pr_egg_tries < 400:
            hatched = pet_raise_get_pet(pr, 1, 32132)
            assert hatched["status"] == 0, hatched
            pet_uid = hatched["uid"]
            pet_ger = hatched["ger_id"]
            if pet_ger == 20021:
                break
            assert pet_raise_free(pr, 1, pet_uid) == 0
            pr_egg_tries += 1
        drain_pushes(pr)
    pr_feed_bad_item = pet_raise_feed(pr, 999999, 1, 1, pet_uid)
    pr_feed_bad_pet = pet_raise_feed(pr, 32129, 1, 1, 65535)
    pr_replace_again = pet_raise_replace(pr, 0)
    pr_feed1 = pet_raise_feed(pr, 32129, 100, 1, pet_uid)
    pr_feed2 = pet_raise_feed(pr, 32129, 60, 1, pet_uid)
    pr_feed_counts = item_counts(pr)
    pr_info_fed = pet_raise_info(pr)
    pr_upinfo = pet_raise_upgrade_info(pr, 1, pet_uid)
    pr_up = pet_raise_upgrade(pr, 1, pet_uid)
    pr_upinfo_final = pet_raise_upgrade_info(pr, 1, pet_uid)
    pr_info_final = pet_raise_info(pr)
    pr_all = pet_raise_all_pet(pr)
    pr_my = pet_raise_my_pet(pr)
    pr_master = pet_raise_pet_master(pr, 0)
    pr_rank = pet_raise_rank(pr, 1)
    pr_adv_bad_map = pet_raise_adventure(pr, 999, 1, pet_uid)
    pr_adv_bad_scene = pet_raise_adventure(pr, 1, 2, pet_uid)
    pr_adv = pet_raise_adventure(pr, 1, 1, pet_uid)
    pr_info_adv = pet_raise_info(pr)
    pr_adv_award_early = pet_raise_adventure_award(pr, 1)
    pr_unlock = pet_raise_unlock_scene(pr, 2)
    pr_unlock_bad = pet_raise_unlock_scene(pr, 1)
    pr_end_bad = pet_raise_end_reward(pr, 1)
    pr_feed_starter_ger = (
        pr_info0["state"] == 1 and pr_info0["scene_count"] == 0
        and pr_info0["current_pet"] == 0 and pr_info0["consumed"]
        and pr_get_free["status"] == 0 and pr_get_free["quality"] == 1
        and 20011 <= pr_starter_ger <= 30073
        and pr_get_free["consumed"]
        and pr_info_wait["state"] == 1
        and pr_info_wait["current_pet"] == pr_starter_uid
        and pr_info_wait["scene_count"] == 0 and pr_replace == 0
        and pr_info1["state"] == 2 and pr_info1["scene_count"] == 1
        and pr_info1["scenes"][0]["scene_id"] == 1
        and pr_info1["scenes"][0]["status"] == 1
        and len(pr_info1["scenes"][0]["pets"]) == 1
        and pr_info1["scenes"][0]["pets"][0]["uid"] == pr_starter_uid
        and pr_info1["scenes"][0]["pets"][0]["level"] == 1
        and pr_info1["scenes"][0]["pets"][0]["growth"] == 0
        and pr_info1["consumed"]
        and pr_bad_free == 1 and pr_bad_get_scene["status"] == 1
        and pr_egg_draw == 1 and pr_food_draw == 1
        and pet_ger == 20021 and pr_egg_tries < 400
        and pr_replace_again == 0
        and pr_feed_bad_item["pet_uid"] == pet_uid
        and pr_feed_bad_item["satiety"] == 0
        and pr_feed_bad_item["feed_count"] == 0
        and pr_feed_bad_pet["feed_count"] == 0
        and pr_feed1["pet_uid"] == pet_uid and pr_feed1["satiety"] == 200
        and pr_feed1["satiety_end"] != 0
        and pr_feed1["feed_count"] == 100 and pr_feed1["consumed"]
        and pr_feed2["satiety"] == 200
        and pr_feed2["feed_count"] == 160
        and pr_feed_counts.get(32129) == (0x2976, 40)
        and pr_info_fed["consumed"]
        and pr_info_fed["scenes"][0]["pets"][0]["level"] == 38
        and pr_info_fed["scenes"][0]["pets"][0]["growth"] == 80000
        and pr_info_fed["scenes"][0]["pets"][0]["status"] == 3
        and pr_upinfo["pet_uid"] == pet_uid
        and pr_upinfo["lists"] == [[], [1, 2, 3], [1, 2, 3]]
        and pr_upinfo["consumed"]
        and pr_up["status"] == 0 and pr_up["pet_uid"] == pet_uid
        and pr_up["ger_id"] == 20022
        and pr_up["bonus"] == {1: 10, 2: 10, 3: 10, 4: 10, 5: 10}
        and pr_up["attrs"] == {1: 10, 2: 10, 3: 10, 4: 10, 5: 10}
        and pr_up["feed_count"] == 160 and pr_up["consumed"]
        and pr_upinfo_final["pet_uid"] == pet_uid
        and pr_upinfo_final["lists"] == [] and pr_upinfo_final["consumed"]
        and pr_info_final["evolved"] == 1
        and pr_info_final["scenes"][0]["pets"][0]["ger_id"] == 20022
        and pr_info_final["scenes"][0]["pets"][0]["quality"] == 2
        and pr_info_final["scenes"][0]["pets"][0]["status"] == 4
        and pr_info_final["scenes"][0]["pets"][0]["attrs"]
        == {1: 10, 2: 10, 3: 10, 4: 10, 5: 10}
        and pr_all == {"count": 1, "gers": [20022], "consumed": True}
        and pr_my["count"] == 1 and pr_my["consumed"]
        and pr_my["rows"][0]["ger_id"] == 20022
        and pr_my["rows"][0]["level"] == 38
        and pr_my["rows"][0]["growth"] == 80000
        and pr_my["rows"][0]["flag"] == 0
        and pr_my["rows"][0]["value"] == 32124
        and pr_my["rows"][0]["item_count"] == 4
        and pr_master["count"] == 1 and pr_master["consumed"]
        and pr_master["rows"][0]["rank"] == 1
        and pr_master["rows"][0]["score"] == 8000
        and pr_master["rows"][0]["name"] != ""
        and pr_rank["type"] == 1 and pr_rank["count"] == 0
        and len(pr_rank["rows"]) == 1 and pr_rank["consumed"]
        and pr_adv_bad_map["status"] == 1
        and pr_adv_bad_scene["status"] == 1
        and pr_adv["status"] == 0 and pr_adv["scene_id"] == 1
        and pr_adv["cost"] == 3600 and pr_adv["free"] == 1
        and pr_adv["end"] > 0 and pr_adv["consumed"]
        and pr_info_adv["scenes"][0]["adv_status"] == 2
        and pr_info_adv["scenes"][0]["adv_map"] == 1
        and pr_info_adv["scenes"][0]["adv_pet"] == pet_uid
        and pr_info_adv["scenes"][0]["adv_end"] == pr_adv["end"]
        and pr_adv_award_early["status"] == 1
        and pr_adv_award_early["consumed"]
        and pr_unlock == 1 and pr_unlock_bad == 0
        and pr_end_bad["status"] == 1 and pr_end_bad["consumed"])
    failures += not step(
        "M54 精灵养成: info/get_pet/free/feed/upgrade_info/upgrade/all_pet/"
        "my_pet/pet_master/rank/adventure/unlock/end_reward honor explicit "
        "ids, 5-key attrs, 32129 growth, 20021->20022 evolution and refusal "
        "shapes",
        pr_feed_starter_ger,
        f"info0={pr_info0} get_free={pr_get_free} wait={pr_info_wait} "
        f"rep={pr_replace} info1={pr_info1} tries={pr_egg_tries} "
        f"feed1={pr_feed1} feed2={pr_feed2} up={pr_up} "
        f"upinfo={pr_upinfo} upinfo_final={pr_upinfo_final} "
        f"final={pr_info_final} all={pr_all} my={pr_my} master={pr_master} "
        f"rank={pr_rank} adv={pr_adv} adv_early={pr_adv_award_early} "
        f"unlock={pr_unlock}/{pr_unlock_bad} end={pr_end_bad}")
    pr.close()

    # B4 飞机升阶/技能 (0x39d3 -> 0x39d4, 0x3a08 -> 0x3a09). The skill rows come
    # from Type-105 unlock items in the bag and the upgrade cost from the current
    # megaaircraft template's updateneed.
    sign_b4 = Reader(client.call(CMD_KAROS_SIGN).payload).u8()
    for item_id in (KAROS_SKILL_ITEM_HIDE_LV1, KAROS_SKILL_ITEM_SHIELD_LV1,
                    KAROS_SKILL_ITEM_TIME_LV1):
        mail_draw(client, mail_grant(client, MAIL_BOX, MAIL_TID, "B4 skill",
                                     item_id, 1))
    self_b4 = Reader(client.call(CMD_KAROS_SELF).payload)
    plane_b4, skills_b4 = read_karos_self(self_b4)
    skill_shape_ok = (
        plane_b4["fly"] == KAROS_AIRCRAFT_ID
        and plane_b4["speed"] == KAROS_PLANE_SPEED
        and [(s["pos"], s["skill_id"], s["use_time"], s["cd"]) for s in skills_b4]
        == [(1, 1001, 0, 240), (2, 1002, 0, 240), (3, 1006, 0, 0)]
        and self_b4.pos == len(self_b4.data))
    use = Reader(client.call(CMD_KAROS_USE_PLANE_SKILL,
                             struct.pack(">BII", 1, 0, 0)).payload)
    use_status = use.u8()
    use_pos = use_time = 0
    if use_status == KAROS_SKILL_OK:
        use_pos, use_time = use.u8(), use.u32()
    use_cd = Reader(client.call(CMD_KAROS_USE_PLANE_SKILL,
                                struct.pack(">BII", 1, 0, 0)).payload)
    cd_status = use_cd.u8()
    passive = Reader(client.call(CMD_KAROS_USE_PLANE_SKILL,
                                 struct.pack(">BII", 3, 0, 0)).payload)
    passive_status = passive.u8()
    invalid = Reader(client.call(CMD_KAROS_USE_PLANE_SKILL,
                                 struct.pack(">BII", 4, 0, 0)).payload)
    invalid_status = invalid.u8()
    self_after_skill = Reader(client.call(CMD_KAROS_SELF).payload)
    _, skills_after_skill = read_karos_self(self_after_skill)
    failures += not step(
        "B4 0x3a08/0x3a09 uses an unlocked slot, sets useTime and refuses "
        "cooldown/passive/unknown",
        sign_b4 in (KAROS_SIGN_OK, KAROS_SIGN_ALREADY)
        and skill_shape_ok
        and use_status == KAROS_SKILL_OK and use_pos == 1
        and use.pos == len(use.data)
        and int(time.time()) <= use_time <= int(time.time()) + 260
        and cd_status == KAROS_SKILL_COOLDOWN and len(use_cd.data) == 1
        and passive_status == KAROS_SKILL_PASSIVE and len(passive.data) == 1
        and invalid_status == KAROS_SKILL_INVALID and len(invalid.data) == 1
        and skills_after_skill[0]["use_time"] == use_time
        and skills_after_skill[1]["use_time"] == 0
        and skills_after_skill[2]["use_time"] == 0,
        f"sign={sign_b4} plane={plane_b4} skills={skills_b4} "
        f"use={use_status}/{use_pos}/{use_time} cd={cd_status} "
        f"passive={passive_status} invalid={invalid_status} "
        f"after={skills_after_skill}")

    mail_draw(client, mail_grant(client, MAIL_BOX, MAIL_TID, "B4 gold",
                                 20007, KAROS_UPGRADE_1_GOLD))
    mail_draw(client, mail_grant(client, MAIL_BOX, MAIL_TID, "B4 diamond",
                                 20008, KAROS_UPGRADE_1_DIAMOND))
    wallet_before_up = role_snapshot(client)
    up = Reader(client.call(CMD_KAROS_PLANE_UPLEVEL).payload)
    up_status = up.u8()
    info_up = read_karos_info(Reader(client.call(CMD_KAROS_INFO).payload))
    wallet_after_up = role_snapshot(client)
    self_up = Reader(client.call(CMD_KAROS_SELF).payload)
    plane_up, skills_up = read_karos_self(self_up)
    war_up = read_karos_war_info(
        Reader(client.call(CMD_KAROS_WAR_BASE_INFO).payload))
    failures += not step(
        "B4 0x39d3/0x39d4 charges xml/item/megaaircraft updateneed and upgrades "
        "the plane row",
        up_status == KAROS_UPLEVEL_OK and up.pos == len(up.data)
        and info_up["plane"] == KAROS_AIRCRAFT_ID_2
        and plane_up["fly"] == KAROS_AIRCRAFT_ID_2
        and plane_up["speed"] == KAROS_AIRCRAFT_SPEED_2
        and war_up["players"][0]["fly"] == KAROS_AIRCRAFT_ID_2
        and war_up["players"][0]["speed"] == KAROS_AIRCRAFT_SPEED_2
        and wallet_after_up["coin"] == wallet_before_up["coin"] - KAROS_UPGRADE_1_GOLD
        and wallet_after_up["gold"] == wallet_before_up["gold"] - KAROS_UPGRADE_1_DIAMOND
        and len(skills_up) == 3 and self_up.pos == len(self_up.data),
        f"status={up_status} info={info_up} before={wallet_before_up} "
        f"after={wallet_after_up} plane={plane_up} war={war_up['players']} "
        f"skills={skills_up}")

    poor = login_extra(account + "_b4poor")
    poor_up = Reader(poor.call(CMD_KAROS_PLANE_UPLEVEL).payload).u8()
    poor_info = read_karos_info(Reader(poor.call(CMD_KAROS_INFO).payload))
    poor.close()
    failures += not step(
        "B4 0x39d4 refuses an upgrade when the updateneed is unaffordable",
        poor_up == KAROS_UPLEVEL_NO_RES and poor_info["plane"] == KAROS_PLANE_LEVEL,
        f"status={poor_up} info={poor_info}")

    # B4 tail: 特殊飞机状态 (0x3a33), 选展示飞机 (0x3a06 -> 0x3a07) and 换/解锁
    # (0x3a31 -> 0x3a32). 0x3a33 is pushed on every 0x39d7 reply, and the client
    # manager fills +0x140 (planeID -> validTime, -1 permanent) / +0x210.
    now_tail = int(time.time())
    bag_tail_before = dict(bag_items(client))
    for label, key_item in (("B4t 7d", KAROS_KEY_PLANE11_7D),
                            ("B4t limit2 perm", KAROS_KEY_PLANE8_PERM),
                            ("B4t perm", KAROS_KEY_PLANE9_PERM)):
        mail_draw(client, mail_grant(client, MAIL_BOX, MAIL_TID, label,
                                     key_item, 1))
    bag_tail_granted = dict(bag_items(client))
    client.pushes.clear()
    info_tail = read_karos_info(Reader(client.call(CMD_KAROS_INFO).payload))
    client.call(CMD_VERSION)
    push_tail_init = [p for p in client.pushes if p.cmd == SC_KAROS_PLANE_STATE]
    state_tail_init = read_karos_plane_state(Reader(push_tail_init[-1].payload)) \
        if push_tail_init else None

    sel_locked_reader = Reader(client.call(CMD_KAROS_PLANE_SELECT,
                                           struct.pack(">B", 12)).payload)
    sel_locked = sel_locked_reader.u8()
    sel_locked_pos = sel_locked_reader.pos
    client.pushes.clear()
    chg7_reader = Reader(client.call(
        CMD_KAROS_PLANE_CHANGE, struct.pack(">Q", KAROS_KEY_PLANE11_7D)).payload)
    chg7 = chg7_reader.u8()
    chg7_pos = chg7_reader.pos
    info_chg7 = read_karos_info(Reader(client.call(CMD_KAROS_INFO).payload))
    client.call(CMD_VERSION)
    state_chg7 = [read_karos_plane_state(Reader(p.payload))
                  for p in client.pushes if p.cmd == SC_KAROS_PLANE_STATE]
    entries_chg7 = dict(state_chg7[-1]["entries"]) if state_chg7 else {}
    deleted_chg7 = [p for p in client.pushes if p.cmd == 0x297B]
    bag_tail_after_7 = dict(bag_items(client))
    exp7 = entries_chg7.get(11, 0)

    client.pushes.clear()
    sel7_reader = Reader(client.call(CMD_KAROS_PLANE_SELECT,
                                     struct.pack(">B", 11)).payload)
    sel7 = sel7_reader.u8()
    sel7_pos = sel7_reader.pos
    client.call(CMD_VERSION)
    state_sel7 = [read_karos_plane_state(Reader(p.payload))
                  for p in client.pushes if p.cmd == SC_KAROS_PLANE_STATE]
    state_sel7 = state_sel7[-1] if state_sel7 else None

    client.pushes.clear()
    sel2_reader = Reader(client.call(CMD_KAROS_PLANE_SELECT,
                                     struct.pack(">B", 2)).payload)
    sel2 = sel2_reader.u8()
    sel2_pos = sel2_reader.pos
    client.call(CMD_VERSION)
    state_sel2 = [read_karos_plane_state(Reader(p.payload))
                  for p in client.pushes if p.cmd == SC_KAROS_PLANE_STATE]
    state_sel2 = state_sel2[-1] if state_sel2 else None

    client.pushes.clear()
    chg30_reader = Reader(client.call(
        CMD_KAROS_PLANE_CHANGE, struct.pack(">Q", KAROS_KEY_PLANE8_PERM)).payload)
    chg30 = chg30_reader.u8()
    chg30_pos = chg30_reader.pos
    client.pushes.clear()
    chg_perm_reader = Reader(client.call(
        CMD_KAROS_PLANE_CHANGE, struct.pack(">Q", KAROS_KEY_PLANE9_PERM)).payload)
    chg_perm = chg_perm_reader.u8()
    chg_perm_pos = chg_perm_reader.pos
    info_chg = read_karos_info(Reader(client.call(CMD_KAROS_INFO).payload))
    client.call(CMD_VERSION)
    state_chg = [read_karos_plane_state(Reader(p.payload))
                 for p in client.pushes if p.cmd == SC_KAROS_PLANE_STATE]
    entries_chg = dict(state_chg[-1]["entries"]) if state_chg else {}
    deleted_chg = []
    for p in client.pushes:
        if p.cmd == 0x297B:
            rr = Reader(p.payload)
            deleted_chg += [rr.u64() for _ in range(rr.u16())]
    bag_tail_after_perm = dict(bag_items(client))

    client.pushes.clear()
    sel9_reader = Reader(client.call(CMD_KAROS_PLANE_SELECT,
                                     struct.pack(">B", 9)).payload)
    sel9 = sel9_reader.u8()
    sel9_pos = sel9_reader.pos
    client.call(CMD_VERSION)
    state_sel9 = [read_karos_plane_state(Reader(p.payload))
                  for p in client.pushes if p.cmd == SC_KAROS_PLANE_STATE]
    state_sel9 = state_sel9[-1] if state_sel9 else None

    # A second permanent key is refused with status 4 and is not consumed.
    mail_draw(client, mail_grant(client, MAIL_BOX, MAIL_TID, "B4t perm dup",
                                 KAROS_KEY_PLANE9_PERM, 1))
    client.pushes.clear()
    chg_owned_reader = Reader(client.call(
        CMD_KAROS_PLANE_CHANGE, struct.pack(">Q", KAROS_KEY_PLANE9_PERM)).payload)
    chg_owned = chg_owned_reader.u8()
    chg_owned_pos = chg_owned_reader.pos
    bag_tail_owned = dict(bag_items(client))

    # A non-key item / unknown uid cannot unlock anything.
    mail_draw(client, mail_grant(client, MAIL_BOX, MAIL_TID, "B4t non-key",
                                 KAROS_SKILL_ITEM_HIDE_LV1, 1))
    bag_tail_nonkey_before = dict(bag_items(client))
    client.pushes.clear()
    chg_unknown_reader = Reader(client.call(
        CMD_KAROS_PLANE_CHANGE,
        struct.pack(">Q", KAROS_SKILL_ITEM_HIDE_LV1)).payload)
    chg_unknown = chg_unknown_reader.u8()
    chg_unknown_pos = chg_unknown_reader.pos
    chg_missing_reader = Reader(client.call(
        CMD_KAROS_PLANE_CHANGE, struct.pack(">Q", 999999)).payload)
    chg_missing = chg_missing_reader.u8()
    chg_missing_pos = chg_missing_reader.pos
    bag_tail_nonkey_after = dict(bag_items(client))

    # A second 7-day key extends an active rental from its current expiry.
    mail_draw(client, mail_grant(client, MAIL_BOX, MAIL_TID, "B4t 7d again",
                                 KAROS_KEY_PLANE11_7D, 1))
    client.pushes.clear()
    chg7b = Reader(client.call(
        CMD_KAROS_PLANE_CHANGE, struct.pack(">Q", KAROS_KEY_PLANE11_7D)).payload).u8()
    info_chg7b = read_karos_info(Reader(client.call(CMD_KAROS_INFO).payload))
    client.call(CMD_VERSION)
    state_chg7b = [read_karos_plane_state(Reader(p.payload))
                   for p in client.pushes if p.cmd == SC_KAROS_PLANE_STATE]
    entries_chg7b = dict(state_chg7b[-1]["entries"]) if state_chg7b else {}
    exp7b = entries_chg7b.get(11, 0)
    bag_tail_final = dict(bag_items(client))

    now_tail_end = int(time.time())
    tail_checks = [
        ("grant7", bag_tail_granted.get(KAROS_KEY_PLANE11_7D, 0)
         == bag_tail_before.get(KAROS_KEY_PLANE11_7D, 0) + 1),
        ("grant8", bag_tail_granted.get(KAROS_KEY_PLANE8_PERM, 0)
         == bag_tail_before.get(KAROS_KEY_PLANE8_PERM, 0) + 1),
        ("grant9", bag_tail_granted.get(KAROS_KEY_PLANE9_PERM, 0)
         == bag_tail_before.get(KAROS_KEY_PLANE9_PERM, 0) + 1),
        ("info_plane", info_tail["plane"] == KAROS_AIRCRAFT_ID_2),
        ("init_state", state_tail_init is not None
         and state_tail_init["special"] == 0),
        ("locked", sel_locked == KAROS_PLANE_SELECT_REJECTED
         and sel_locked_pos == 1),
        ("chg7", chg7 == KAROS_PLANE_CHANGE_OK and chg7_pos == 1),
        ("entries7", entries_chg7.keys() == {11}),
        ("exp7", now_tail + KAROS_RENTAL_7D - 5 <= exp7
         <= now_tail_end + KAROS_RENTAL_7D + 5),
        ("info_chg7", info_chg7["plane"] == KAROS_AIRCRAFT_ID_2),
        ("deleted7", len(deleted_chg7) == 1),
        ("bag7", bag_tail_after_7.get(KAROS_KEY_PLANE11_7D, 0) == 0),
        ("sel7", sel7 == KAROS_PLANE_SELECT_OK and sel7_pos == 1),
        ("state_sel7", state_sel7 is not None
         and state_sel7["special"] == 11
         and dict(state_sel7["entries"]) == {11: exp7}),
        ("sel2", sel2 == KAROS_PLANE_SELECT_OK and sel2_pos == 1),
        ("state_sel2", state_sel2 is not None
         and state_sel2["special"] == 0),
        ("chg30", chg30 == KAROS_PLANE_CHANGE_OK and chg30_pos == 1),
        ("chg_perm", chg_perm == KAROS_PLANE_CHANGE_OK
         and chg_perm_pos == 1),
        ("entries_chg", entries_chg == {
            8: KAROS_PLANE_PERMANENT_U32,
            9: KAROS_PLANE_PERMANENT_U32, 11: exp7}),
        ("deleted_chg", sorted(deleted_chg) == sorted([
            KAROS_KEY_PLANE8_PERM, KAROS_KEY_PLANE9_PERM])),
        ("bag30", bag_tail_after_perm.get(KAROS_KEY_PLANE8_PERM, 0) == 0),
        ("bag_perm", bag_tail_after_perm.get(KAROS_KEY_PLANE9_PERM, 0) == 0),
        ("sel9", sel9 == KAROS_PLANE_SELECT_OK and sel9_pos == 1),
        ("state_sel9", state_sel9 is not None
         and state_sel9["special"] == 9
         and dict(state_sel9["entries"])[9] == KAROS_PLANE_PERMANENT_U32),
        ("owned", chg_owned == KAROS_PLANE_CHANGE_OWNED
         and chg_owned_pos == 1
         and bag_tail_owned.get(KAROS_KEY_PLANE9_PERM, 0) == 1),
        ("unknown", chg_unknown == KAROS_PLANE_CHANGE_UNKNOWN_KEY
         and chg_unknown_pos == 1
         and chg_missing == KAROS_PLANE_CHANGE_NO_ITEM
         and chg_missing_pos == 1
         and bag_tail_nonkey_after.get(KAROS_SKILL_ITEM_HIDE_LV1, 0)
         == bag_tail_nonkey_before.get(KAROS_SKILL_ITEM_HIDE_LV1, 0)),
        ("chg7b", chg7b == KAROS_PLANE_CHANGE_OK
         and exp7b == exp7 + KAROS_RENTAL_7D
         and dict(state_chg7b[-1]["entries"])[8]
         == KAROS_PLANE_PERMANENT_U32
         and dict(state_chg7b[-1]["entries"])[9]
         == KAROS_PLANE_PERMANENT_U32
         and bag_tail_final.get(KAROS_KEY_PLANE11_7D, 0) == 0),
    ]
    failures += not step(
        "B4 tail 0x3a06/0x3a31/0x3a33: unlock keys fill plane_valid and "
        "special display state",
        all(ok for _, ok in tail_checks),
        f"failed={[name for name, ok in tail_checks if not ok]} "
        f"init={state_tail_init} locked={sel_locked} chg7={chg7} "
        f"entries7={entries_chg7} exp7={exp7} sel7={sel7}/{state_sel7} "
        f"sel2={sel2}/{state_sel2} chg30={chg30} chgperm={chg_perm} "
        f"entries={entries_chg} del={deleted_chg} "
        f"sel9={sel9}/{state_sel9} owned={chg_owned} "
        f"unknown={chg_unknown} missing={chg_missing} "
        f"chg7b={chg7b} exp7b={exp7b} bag7b={bag_tail_final.get(KAROS_KEY_PLANE11_7D)} "
        f"times={now_tail}/{exp7}/{now_tail_end}")

    # B4 tail 2: 飞机装配/改装 (PM_PlaneEquipManager, schema v42).
    # 0x5b0b -> 0x5b0c reports all 55 templates x four slots; 0x5b05/0x5b07
    # equip and remove a Type-105 item; 0x5b0d -> 0x5b0e composes five copies
    # (mode 0 = selected id, mode 1 = every same Star/SubStar family) for the
    # xml/plane_equip_combine gold cost.
    for label, item_id, count in (("plane A", PLANE_ITEM_A, 5),
                                  ("plane B", PLANE_ITEM_B, 5),
                                  ("plane C", PLANE_ITEM_C, 5),
                                  ("plane D", PLANE_ITEM_D, 1)):
        mail_draw(client, mail_grant(client, MAIL_BOX, MAIL_TID, label, item_id, count))
    bag_plane_before = dict(bag_items(client))
    plane_rows_before = bag_rows(client)
    plane_a_rows = [row for row in plane_rows_before if row[1] == PLANE_ITEM_A]
    client.pushes.clear()
    plane_info0_reader = Reader(client.call(CMD_PLANE_EQUIP_INFO).payload)
    plane_info0 = read_plane_equip_info(plane_info0_reader)
    plane_info0_tail = plane_info0_reader.pos == len(plane_info0_reader.data)
    plane_info0_shape = (
        sorted(plane_info0) == list(range(6, 56))
        and all(len(slots) == PLANE_EQUIP_SLOTS
                and [row[0] for row in slots] == [1, 2, 3, 4]
                and all(row[1] == 1 and row[2] == 0 for row in slots)
                for slots in plane_info0.values()))

    client.pushes.clear()
    eq1_reader = Reader(client.call(
        CMD_PLANE_EQUIP,
        struct.pack(">HHQH", 6, 1, PLANE_ITEM_A, 0)).payload)
    eq1_status = eq1_reader.u8()
    eq1_plane, eq1_slot, eq1_uid = 0, 0, 0
    if eq1_status == PLANE_EQUIP_OK:
        eq1_plane, eq1_slot, eq1_uid = eq1_reader.u16(), eq1_reader.u16(), eq1_reader.u64()
    eq1_pos = eq1_reader.pos == len(eq1_reader.data)
    eq_info_push = [read_plane_equip_info(Reader(p.payload))
                    for p in client.pushes if p.cmd == SC_PLANE_EQUIP_INFO]
    info_eq1 = read_plane_equip_info(Reader(client.call(CMD_PLANE_EQUIP_INFO).payload))
    eq1_map = info_eq1.get(6, [])

    client.pushes.clear()
    eq_move_reader = Reader(client.call(
        CMD_PLANE_EQUIP,
        struct.pack(">HHQH", 6, 3, PLANE_ITEM_A, 6)).payload)
    eq_move = eq_move_reader.u8()
    eq_move_plane, eq_move_slot, eq_move_uid = 0, 0, 0
    if eq_move == PLANE_EQUIP_OK:
        eq_move_plane, eq_move_slot, eq_move_uid = (
            eq_move_reader.u16(), eq_move_reader.u16(), eq_move_reader.u64())
    eq_move_pos = eq_move_reader.pos == len(eq_move_reader.data)
    eq_move_pushes = [read_plane_equip_info(Reader(p.payload))
                      for p in client.pushes if p.cmd == SC_PLANE_EQUIP_INFO]
    info_eq_move = read_plane_equip_info(
        Reader(client.call(CMD_PLANE_EQUIP_INFO).payload))
    move_map = info_eq_move.get(6, [])

    # A second equip of the same item in the same slot is idempotent; invalid
    # slots/items answer status 1 and only one byte.
    same_reader = Reader(client.call(
        CMD_PLANE_EQUIP,
        struct.pack(">HHQH", 6, 3, PLANE_ITEM_A, 6)).payload)
    eq_same, eq_same_pos = same_reader.u8(), same_reader.pos
    bad_slot_reader = Reader(client.call(
        CMD_PLANE_EQUIP,
        struct.pack(">HHQH", 6, 5, PLANE_ITEM_A, 6)).payload)
    eq_bad_slot, eq_bad_slot_pos = bad_slot_reader.u8(), bad_slot_reader.pos
    bad_item_reader = Reader(client.call(
        CMD_PLANE_EQUIP,
        struct.pack(">HHQH", 6, 1, 999999, 6)).payload)
    eq_bad_item, eq_bad_item_pos = bad_item_reader.u8(), bad_item_reader.pos
    # Templates 1..5 have no plane_equip_sign row: the slot cell would lookup a
    # null icon. They must not be emitted in info or accept an equip.
    bad_plane_reader = Reader(client.call(
        CMD_PLANE_EQUIP,
        struct.pack(">HHQH", 2, 1, PLANE_ITEM_A, 0)).payload)
    eq_bad_plane, eq_bad_plane_pos = bad_plane_reader.u8(), bad_plane_reader.pos

    # Equipped items cannot be composed (status 3, bag unchanged).
    bag_eq_before = dict(bag_items(client))
    eq_compose_reader = Reader(client.call(
        CMD_PLANE_EQUIP_COMPOSE,
        struct.pack(">BQ", 0, PLANE_ITEM_A)).payload)
    compose_equipped, compose_equipped_pos = eq_compose_reader.u8(), eq_compose_reader.pos
    bag_eq_after = dict(bag_items(client))

    client.pushes.clear()
    down_reader = Reader(client.call(
        CMD_PLANE_DOWN_EQUIP,
        struct.pack(">HH", 6, 3)).payload)
    down_status = down_reader.u8()
    down_plane, down_slot, down_uid = 0, 0, 0
    if down_status == PLANE_EQUIP_OK:
        down_plane, down_slot, down_uid = down_reader.u16(), down_reader.u16(), down_reader.u64()
    down_pos = down_reader.pos == len(down_reader.data)
    down_pushes = [read_plane_equip_info(Reader(p.payload))
                   for p in client.pushes if p.cmd == SC_PLANE_EQUIP_INFO]
    info_down = read_plane_equip_info(
        Reader(client.call(CMD_PLANE_EQUIP_INFO).payload))
    down_map = info_down.get(6, [])

    # mode 0: five of one id -> next level, charged PLANE_COMBINE_COST gold.
    wallet_plane_before = role_snapshot(client)
    client.pushes.clear()
    comp0_reader = Reader(client.call(
        CMD_PLANE_EQUIP_COMPOSE,
        struct.pack(">BQ", 0, PLANE_ITEM_A)).payload)
    comp0_status, comp0_pos = comp0_reader.u8(), comp0_reader.pos
    comp0_pushes = list(client.pushes)
    wallet_plane_after = role_snapshot(client)
    bag_comp0 = dict(bag_items(client))
    # not enough copies (only one D) -> status 4; unknown id -> status 3.
    bag_short_before = dict(bag_items(client))
    comp_short_reader = Reader(client.call(
        CMD_PLANE_EQUIP_COMPOSE,
        struct.pack(">BQ", 0, PLANE_ITEM_D)).payload)
    comp_short, comp_short_pos = comp_short_reader.u8(), comp_short_reader.pos
    cop_short_no_bag_change = bag_short_before == dict(bag_items(client))
    comp_bad_reader = Reader(client.call(
        CMD_PLANE_EQUIP_COMPOSE,
        struct.pack(">BQ", 0, 999999)).payload)
    comp_bad, comp_bad_pos = comp_bad_reader.u8(), comp_bad_reader.pos

    # mode 1: groups every Type-105 stack sharing Star/SubStar (B and C, star 5)
    # and composes both full sets in one request.
    client.pushes.clear()
    comp1_reader = Reader(client.call(
        CMD_PLANE_EQUIP_COMPOSE,
        struct.pack(">BQ", 1, PLANE_ITEM_B)).payload)
    comp1_status, comp1_pos = comp1_reader.u8(), comp1_reader.pos
    wallet_comp1 = role_snapshot(client)
    bag_comp1 = dict(bag_items(client))
    comp1_again_reader = Reader(client.call(
        CMD_PLANE_EQUIP_COMPOSE,
        struct.pack(">BQ", 1, PLANE_ITEM_D)).payload)
    comp1_again, comp1_again_pos = comp1_again_reader.u8(), comp1_again_reader.pos

    # Equip the produced Lv3 item and read it back, then a new client session
    # still sees the row (in-process reconnect, not a server restart).
    client.pushes.clear()
    eq_lv3_reader = Reader(client.call(
        CMD_PLANE_EQUIP,
        struct.pack(">HHQH", 6, 1, PLANE_TARGET_A, 0)).payload)
    eq_lv3, eq_lv3_pos = eq_lv3_reader.u8(), eq_lv3_reader.pos
    if eq_lv3 == PLANE_EQUIP_OK:
        eq_lv3_reader.u16(); eq_lv3_reader.u16(); eq_lv3_reader.u64()
        eq_lv3_pos = eq_lv3_reader.pos == len(eq_lv3_reader.data)
    client.close()
    client = login_extra(account)
    info_reconnect = read_plane_equip_info(
        Reader(client.call(CMD_PLANE_EQUIP_INFO).payload))
    reconnect_map = info_reconnect.get(6, [])

    # poor account: five copies but no gold -> status 2, bag unchanged.
    plane_poor = login_extra(account + "_planepoor")
    mail_draw(plane_poor, mail_grant(plane_poor, MAIL_BOX, MAIL_TID,
                                     "plane poor", PLANE_ITEM_A, 5))
    poor_wallet = role_snapshot(plane_poor)
    poor_bag_before = dict(bag_items(plane_poor))
    poor_comp_reader = Reader(plane_poor.call(
        CMD_PLANE_EQUIP_COMPOSE,
        struct.pack(">BQ", 0, PLANE_ITEM_A)).payload)
    poor_comp, poor_comp_pos = poor_comp_reader.u8(), poor_comp_reader.pos
    poor_bag_after = dict(bag_items(plane_poor))
    plane_poor.close()

    comp0_bag_pushes = [parse_bag_payload(p.payload)
                        for p in comp0_pushes if p.cmd == 0x2984]
    plan_comp0_bag = {item_id: count for _uid, item_id, count
                      in (comp0_bag_pushes[0] if comp0_bag_pushes else [])}
    plane_checks = [
        ("split_rows", len(plane_a_rows) == 5
         and all(row[2] == 1 for row in plane_a_rows)
         and len({row[0] for row in plane_a_rows}) == 5
         and plane_a_rows[0][0] == PLANE_ITEM_A
         and all(row[0] >= 0x100000000 for row in plane_a_rows[1:])
         and bag_plane_before.get(PLANE_ITEM_A) == 5),
        ("comp0_refresh", len(comp0_bag_pushes) == 1
         and plan_comp0_bag.get(PLANE_ITEM_A, 0) == 0
         and plan_comp0_bag.get(PLANE_TARGET_A, 0) == 1
         and not any(p.cmd == 0x2976 for p in comp0_pushes)),
        ("info0_shape", plane_info0_shape and plane_info0_tail),
        ("eq1", eq1_status == PLANE_EQUIP_OK and eq1_pos
         and (eq1_plane, eq1_slot, eq1_uid) == (6, 1, PLANE_ITEM_A)),
        ("eq1_push", len(eq_info_push) == 1
         and eq_info_push[0].get(6, [])[0] == (1, 1, PLANE_ITEM_A)),
        ("info_eq1", eq1_map[0] == (1, 1, PLANE_ITEM_A)
         and all(row[2] == 0 for row in eq1_map[1:])),
        ("eq_move", eq_move == PLANE_EQUIP_OK and eq_move_pos
         and (eq_move_plane, eq_move_slot, eq_move_uid) == (6, 3, PLANE_ITEM_A)),
        ("eq_move_push", len(eq_move_pushes) == 1
         and eq_move_pushes[0].get(6, [])[2] == (3, 1, PLANE_ITEM_A)
         and eq_move_pushes[0].get(6, [])[0][2] == 0),
        ("move_map", move_map[0][2] == 0 and move_map[2] == (3, 1, PLANE_ITEM_A)),
        ("same", eq_same == PLANE_EQUIP_OK and eq_same_pos),
        ("bad_slot", eq_bad_slot == PLANE_EQUIP_REJECTED and eq_bad_slot_pos == 1),
        ("bad_item", eq_bad_item == PLANE_EQUIP_REJECTED and eq_bad_item_pos == 1),
        ("bad_plane", eq_bad_plane == PLANE_EQUIP_REJECTED and eq_bad_plane_pos == 1),
        ("compose_equipped", compose_equipped == PLANE_EQUIP_COMPOSE_INVALID
         and compose_equipped_pos == 1 and bag_eq_before == bag_eq_after),
        ("down", down_status == PLANE_EQUIP_OK and down_pos
         and (down_plane, down_slot, down_uid) == (6, 3, PLANE_ITEM_A)),
        ("down_push", len(down_pushes) == 1
         and down_pushes[0].get(6, [])[2][2] == 0),
        ("down_map", all(row[2] == 0 for row in down_map)),
        ("comp0", comp0_status == PLANE_EQUIP_OK and comp0_pos
         and bag_comp0.get(PLANE_ITEM_A, 0) == 0
         and bag_comp0.get(PLANE_TARGET_A, 0) == 1
         and wallet_plane_after["coin"]
         == wallet_plane_before["coin"] - PLANE_COMBINE_COST),
        ("comp_short", comp_short == PLANE_EQUIP_COMPOSE_NOT_ENOUGH
         and comp_short_pos == 1 and cop_short_no_bag_change),
        ("comp_bad", comp_bad == PLANE_EQUIP_COMPOSE_INVALID and comp_bad_pos == 1),
        ("comp1", comp1_status == PLANE_EQUIP_OK and comp1_pos
         and bag_comp1.get(PLANE_ITEM_B, 0) == 0
         and bag_comp1.get(PLANE_ITEM_C, 0) == 0
         and bag_comp1.get(PLANE_TARGET_B, 0) == 1
         and bag_comp1.get(PLANE_TARGET_C, 0) == 1
         and wallet_comp1["coin"]
         == wallet_plane_after["coin"] - 2 * PLANE_COMBINE_COST),
        ("comp1_again", comp1_again == PLANE_EQUIP_COMPOSE_NOT_ENOUGH
         and comp1_again_pos == 1),
        ("eq_lv3", eq_lv3 == PLANE_EQUIP_OK and eq_lv3_pos),
        ("reconnect", reconnect_map[0] == (1, 1, PLANE_TARGET_A)),
        ("poor", poor_wallet["coin"] < PLANE_COMBINE_COST
         and poor_comp == PLANE_EQUIP_COMPOSE_NO_GOLD and poor_comp_pos == 1
         and poor_bag_after == poor_bag_before),
    ]
    failures += not step(
        "B4 tail 2 0x5b05/0x5b07/0x5b0b/0x5b0d: plane equip info, equip/move/down "
        "and compose batch",
        all(ok for _, ok in plane_checks),
        f"failed={[name for name, ok in plane_checks if not ok]} "
        f"info0={len(plane_info0)} eq1={eq1_status}/{eq1_plane}/{eq1_slot}/{eq1_uid} "
        f"move={eq_move}/{eq_move_plane}/{eq_move_slot}/{eq_move_uid} "
        f"down={down_status}/{down_plane}/{down_slot}/{down_uid} "
        f"comp0={comp0_status} comp1={comp1_status} again={comp1_again} "
        f"bags=({bag_comp0.get(PLANE_ITEM_A)},{bag_comp0.get(PLANE_TARGET_A)},"
        f"{bag_comp1.get(PLANE_ITEM_B)},{bag_comp1.get(PLANE_TARGET_B)},"
        f"{bag_comp1.get(PLANE_TARGET_C)}) "
        f"wallet={wallet_plane_before['coin']}->{wallet_plane_after['coin']}->"
        f"{wallet_comp1['coin']} poor={poor_comp}/{poor_wallet['coin']}")

    # B4 tail 3: remaining PM_KarosManager report/chat/season/reborn commands.
    # 0x39f6 -> 0x39fb is the non-adjacent chat pair; 0x39f7/0x39f9/0x39ed/
    # 0x39ef/0x39fd/0x3a04 answer with their normal +1 frames.
    sign_tail3 = Reader(client.call(CMD_KAROS_SIGN).payload).u8()
    talk_before_r = Reader(client.call(CMD_KAROS_GET_TALK).payload)
    talk_before = [read_karos_talk_row(talk_before_r)
                   for _ in range(talk_before_r.u16())]
    talk_before_eof = talk_before_r.pos == len(talk_before_r.data)

    client.pushes.clear()
    talk_text = b"tail3 hello"
    # cs_carlos_talk uses SerBuffer::Write(buf, len), i.e. a u16 length prefix.
    talk_reply_r = Reader(client.call(
        CMD_KAROS_TALK, struct.pack(">H", len(talk_text)) + talk_text).payload)
    talk_reply = read_karos_talk_row(talk_reply_r)
    talk_reply_eof = talk_reply_r.pos == len(talk_reply_r.data)

    talk_after_r = Reader(client.call(CMD_KAROS_GET_TALK).payload)
    talk_after = [read_karos_talk_row(talk_after_r)
                  for _ in range(talk_after_r.u16())]
    talk_after_eof = talk_after_r.pos == len(talk_after_r.data)

    now_tail3 = int(time.time())
    season_r = Reader(client.call(CMD_KAROS_SEASON_INFO).payload)
    season_status, season_end = season_r.u8(), season_r.u32()
    season_eof = season_r.pos == len(season_r.data)

    rank_r = Reader(client.call(CMD_KAROS_GET_RANK).payload)
    report_rows = [read_karos_rank_dtl_row(rank_r) for _ in range(rank_r.u16())]
    rank_eof = rank_r.pos == len(rank_r.data)
    my_report = next((row for row in report_rows if row["role_id"] == role_id), None)

    dtl_payload = client.call(
        CMD_KAROS_ROLE_DTL, struct.pack(">II", role_id, 1)).payload
    replay_payload = client.call(
        CMD_KAROS_REPLAY, struct.pack(">Q", 12345)).payload
    reborn_payload = client.call(CMD_KAROS_REBORN).payload

    failures += not step(
        "B4 tail 3 0x39f6/0x39f7/0x39f9/0x39ed/0x39ef/0x39fd/0x3a04: chat, "
        "report rank, role detail, replay, reborn and season info",
        sign_tail3 in (KAROS_SIGN_OK, KAROS_SIGN_ALREADY)
        and talk_before_eof and talk_before_eof
        and talk_reply == {"role_id": role_id, "name": account,
                           "text": "tail3 hello", "ext": 0}
        and talk_reply_eof
        and talk_after_eof and len(talk_after) == len(talk_before) + 1
        and talk_after[-1] == talk_reply
        and season_status == 1 and season_eof
        and now_tail3 < season_end <= now_tail3 + 370 * 86400
        and rank_eof and report_rows and my_report is not None
        and all(row["server"] == 1 for row in report_rows)
        and my_report["name"] == account
        and dtl_payload == b"\x00" * 8
        and replay_payload == bytes([KAROS_REPLAY_UNAVAILABLE])
        and reborn_payload == bytes([KAROS_REBORN_OK]),
        f"sign={sign_tail3} before={talk_before}/{talk_before_eof} "
        f"reply={talk_reply}/{talk_reply_eof} "
        f"after={talk_after}/{talk_after_eof} season={season_status}/"
        f"{season_end}/{season_eof} report={report_rows}/{rank_eof} "
        f"dtl={dtl_payload!r} replay={replay_payload!r} "
        f"reborn={reborn_payload!r}")

    # B6 概率公示面板 (0x5B69/0x5B6C/0x5B70). Read-only tables mirroring the
    # self-built gacha/box weights; probabilities are in 0.01% units (10000=100%).
    snap_b6_before = role_snapshot(client)
    rate_classes = rate_info(client)
    rate_results = {cid: rate_class(client, cid) for cid, _ in rate_classes}
    rate_loaded = {cid: groups for cid, (_, groups) in rate_results.items()}
    rate_class_echoes = {cid: echoed for cid, (echoed, _) in rate_results.items()}
    gacha_groups = rate_loaded.get(1, [])
    want_gacha = [
        [(3, 7000), (4, 2500), (5, 500)],
        [(4, 7500), (5, 2500)],
        [(2, 2500), (3, 3500), (4, 2500), (5, 1000), (6, 500)],
        [(4, 3000), (5, 4000), (6, 2000), (7, 1000)],
        [(4, 3500), (5, 3500), (6, 2000), (7, 1000)],
        [(5, 3500), (6, 3500), (7, 3000)],
    ]
    failures += not step(
        "B6 cs_rate_info/cs_rate_class serve the four classes and exact 扭蛋 star weights",
        rate_classes == [(1, "扭蛋概率"), (2, "装备礼盒"), (3, "精灵蛋"), (4, "其他礼盒")]
        and all(rate_class_echoes[cid] == cid for cid, _ in rate_classes)
        and len(gacha_groups) == 6
        and all(all(item["id"] == 0 and item["name"]
                    and item["type"] == (0 if index < 2 else 1)
                    and item["count"] == 0 for item in group["items"])
                and [(int(item["name"].split("星")[0]), item["probability"])
                     for item in group["items"]] == want
                and sum(item["probability"] for item in group["items"]) == 10000
                for index, (group, want) in enumerate(zip(gacha_groups, want_gacha))),
        f"classes={rate_classes} echoes={rate_class_echoes} "
        f"gacha={[[(i['name'], i['probability']) for i in g['items']] for g in gacha_groups]}")

    equip_groups = rate_loaded.get(2, [])
    egg_groups = rate_loaded.get(3, [])
    other_groups = rate_loaded.get(4, [])
    meta_item = box_item_meta()
    meta_ger = box_general_meta()
    star_counts = {}
    for ger_id, (star, is_light) in meta_ger.items():
        if ger_id and not is_light:
            star_counts[star] = star_counts.get(star, 0) + 1
    want_other_ids = [70, 71, 72, 73, 74, 75, 76,
                      134, 135, 136, 137, 158, 159, 160, 161, 21510]
    coin_group = next((g for g in other_groups if g["id"] == 21510), None)
    failures += not step(
        "B6 礼盒 classes serve every modelled box pool in 万分比 with pool rows summing to 100%",
        [g["id"] for g in equip_groups] == list(range(11, 18))
        and all(all(item["id"] > 0 and item["type"] == 1
                    and meta_item.get(item["id"], (0, 0))[0] in (50, 51, 52, 53, 54, 55)
                    for item in group["items"])
                and sum(item["probability"] for item in group["items"]) == 10000
                for group in equip_groups)
        and [g["id"] for g in egg_groups] == list(range(21, 27))
        and all(len(group["items"]) == 1
                and group["items"][0]["id"] == 0
                and group["items"][0]["probability"] == 10000
                and group["items"][0]["type"] == 0
                and f"{star_counts.get(box_id - 19, -1)}种等概率" in group["items"][0]["name"]
                for group, box_id in zip(egg_groups, range(21, 27)))
        and [g["id"] for g in other_groups] == want_other_ids
        and all(all(item["id"] > 0 and item["type"] == 1
                    and meta_item.get(item["id"], (0, 0))[0] in (94, 95)
                    for item in group["items"])
                and sum(item["probability"] for item in group["items"]) == 10000
                for group in other_groups if group["id"] != 21510)
        and coin_group is not None and len(coin_group["items"]) == 1
        and coin_group["items"][0] == {"id": 0, "name": "金币", "probability": 10000,
                                       "count": 1000, "type": 1},
        f"equip={[(g['id'], len(g['items']), sum(i['probability'] for i in g['items'])) for g in equip_groups]} "
        f"eggs={[(g['id'], g['items']) for g in egg_groups]} "
        f"other={[(g['id'], len(g['items']), sum(i['probability'] for i in g['items'])) for g in other_groups]}")

    bad_echo, bad_groups = rate_class(client, 99)
    s1_ids, s1_kw, s1_groups = rate_search(client, "1")
    s0_ids, s0_kw, s0_groups = rate_search(client, "no-such-rate")
    sid_ids, sid_kw, sid_groups = rate_search(client, "unmatched", [12])
    failures += not step(
        "B6 cs_rate_search filters by keyword/id and an unknown class answers 0 groups",
        bad_echo == 99 and bad_groups == []
        and s1_ids == [] and s1_kw == "1" and len(s1_groups) > 0
        and any(group["id"] == 11 for group in s1_groups)
        and any(group["id"] == 21510 for group in s1_groups)
        and all(group["items"] for group in s1_groups)
        and s0_ids == [] and s0_kw == "no-such-rate" and s0_groups == []
        and sid_ids == [12] and sid_kw == "unmatched"
        and [group["id"] for group in sid_groups] == [12],
        f"bad=({bad_echo},{len(bad_groups)}) s1=({s1_ids},{s1_kw},"
        f"{[(g['id'], len(g['items'])) for g in s1_groups]}) "
        f"s0={s0_groups} sid={[(g['id'], len(g['items'])) for g in sid_groups]}")

    failures += not step(
        "B6 probability disclosure is read-only",
        role_snapshot(client) == snap_b6_before,
        f"before={snap_b6_before} after={role_snapshot(client)}")

    # 成长主线任务 (M16 slice 6, xml/maintasks, PM_SevenGrowManager 0x4011/0x4013).
    # The card only ever draws manager array[0], so the server walks the 331-row
    # table sequentially: current = first unclaimed row. This role ended the run
    # at level 5 with chapter 1 cleared, so 1001 (level 2), 1002 (chapter 1) and
    # 1003 (level 5) are claimable while 1004 (上阵2只精灵, the MVP fields one)
    # stops at 1/2.
    def parse_main_row(data: bytes):
        rr = Reader(data)
        row = (rr.u32(), rr.u64(), rr.u8())
        return row, rr.pos == len(rr.data)

    def draw_main(task_id: int):
        data = client.call(CMD_MAINTASK_DRAW, struct.pack(">I", task_id)).payload
        rr = Reader(data)
        status = rr.u8()
        rows = dsign_rewards(rr, rr.u16()) if status == 1 else []
        return status, rows, len(data), rr.pos == len(rr.data)

    client.pushes.clear()
    snap_p1 = role_snapshot(client)
    bag_p1_before = dict(bag_items(client))
    main0_payload = client.call(CMD_MAINTASK_INFO).payload
    info0, main0_eof = parse_main_row(main0_payload)

    def expect_next_push(row):
        frame = client.read_push(SC_MAINTASK_INFO, timeout=1.0)
        if frame is None:
            return None
        pushed, eof = parse_main_row(frame.payload)
        return pushed if eof and pushed == row else (pushed, eof)

    draw_unknown = draw_main(9999)
    draw_not_open = draw_main(1005)
    draw_1001 = draw_main(1001)
    push_after_1001 = expect_next_push((1002, 1, 1))
    info_after_1001 = parse_main_row(client.call(CMD_MAINTASK_INFO).payload)
    draw_1002 = draw_main(1002)
    push_after_1002 = expect_next_push((1003, 1, 1))
    draw_1003 = draw_main(1003)
    push_after_1003 = expect_next_push((1004, 1, 0))
    info_after_1003 = parse_main_row(client.call(CMD_MAINTASK_INFO).payload)
    draw_1004 = draw_main(1004)
    draw_1001_again = draw_main(1001)
    draw_1005_again = draw_main(1005)
    bag_p1_after = dict(bag_items(client))
    snap_p1_after = role_snapshot(client)

    want_1001 = [(1, 500000, 500000), (6, 20072, 600), (6, 20073, 600)]
    want_1002 = [(1, 4000000, 4000000), (6, 20072, 400), (6, 20073, 400)]
    want_1003 = [(1, 1000000, 1000000), (6, 20072, 650), (6, 20073, 650)]
    p1_checks = [
        ("level", snap_p1["level"] >= 5),
        ("info0", main0_eof and info0 == (1001, 1, 1)),
        ("unknown", draw_unknown == (2, [], 1, True)),
        ("not_open", draw_not_open == (5, [], 1, True)),
        ("draw_1001", draw_1001 == (1, want_1001, 1 + 2 + len(want_1001) * 5,
                                     True)),
        ("push_1001", push_after_1001 == (1002, 1, 1)),
        ("info_1001", info_after_1001[1] and info_after_1001[0] == (1002, 1, 1)),
        ("draw_1002", draw_1002[0] == 1 and draw_1002[1] == want_1002
         and draw_1002[3]),
        ("push_1002", push_after_1002 == (1003, 1, 1)),
        ("draw_1003", draw_1003[0] == 1 and draw_1003[1] == want_1003
         and draw_1003[3]),
        ("push_1003", push_after_1003 == (1004, 1, 0)),
        ("info_1003", info_after_1003[1] and info_after_1003[0] == (1004, 1, 0)),
        ("draw_1004_unfinished", draw_1004 == (4, [], 1, True)),
        ("draw_1001_again", draw_1001_again == (3, [], 1, True)),
        ("draw_1005_again", draw_1005_again == (5, [], 1, True)),
        ("wallet",
         snap_p1_after["coin"] == snap_p1["coin"] + 500000 + 4000000 + 1000000
         and bag_p1_after.get(20072, 0) == bag_p1_before.get(20072, 0) + 1650
         and bag_p1_after.get(20073, 0) == bag_p1_before.get(20073, 0) + 1650),
    ]
    failures += not step(
        "M16 slice 6 0x4011/0x4013: 成长主线任务 serves the current row, pays "
        "1001-1003 in order, pushes the next row, and refuses 2/3/4/5",
        all(ok for _, ok in p1_checks),
        f"failed={[name for name, ok in p1_checks if not ok]} "
        f"info0={info0}/{main0_eof} unknown={draw_unknown} "
        f"not_open={draw_not_open} d1001={draw_1001} push1={push_after_1001} "
        f"info1={info_after_1001} d1002={draw_1002} push2={push_after_1002} "
        f"d1003={draw_1003} push3={push_after_1003} info3={info_after_1003} "
        f"d1004={draw_1004} again={draw_1001_again}/{draw_1005_again} "
        f"coin={snap_p1['coin']}->{snap_p1_after['coin']}")

    # 传奇扭蛋 (PM_TicketInterface, M27 slice 8). A fresh role has 0 点券, so
    # vertical_slice checks the info frame and the refusal paths; the paid
    # success path (seeded ticket + SIGKILL persistence) is phase 56 of
    # persistence_check because it needs a stop/UPDATE/restart to seed the wallet.
    ticket_snap_before = role_snapshot(client)
    client.pushes.clear()
    ticket_info = box_ticket_info(client)
    ticket_denied = box_ticket_shop(client, 1)
    ticket_bad_mode = box_ticket_shop(client, 9)
    ticket_snap_after = role_snapshot(client)
    ticket_pushes = [p for p in client.pushes
                     if p.cmd in (SC_ROLE_UPDATE_TICKET, 0x28EA)]
    failures += not step(
        "M27 slice 8 0x2F00/0x2EFE: 传奇扭蛋 advertises 280/2800 点券 and "
        "refuses a draw when the wallet is empty",
        ticket_info == (TICKET_COST_ONE, TICKET_COST_TEN)
        and ticket_denied == (2, [])
        and ticket_bad_mode == (2, [])
        and ticket_snap_before["ticket"] == 0
        and ticket_snap_after == ticket_snap_before
        and ticket_pushes == [],
        f"info={ticket_info} denied={ticket_denied} bad={ticket_bad_mode} "
        f"ticket={ticket_snap_before.get('ticket')}->"
        f"{ticket_snap_after.get('ticket')} pushes={[hex(p.cmd) for p in ticket_pushes]}")

    # 旧签到 (113, PM_DailyRewardDataManager, schema v47). A fresh role can sign
    # day 1 through cs_sign_reward(1, 1); the cumulative box success path needs
    # five signed days and is covered by phase 57 of persistence_check.
    legacy_info0 = legacy_sign_info(client)
    legacy_snap_before = role_snapshot(client)
    legacy_bag_before = dict(bag_items(client))
    client.pushes.clear()
    legacy_sign1 = legacy_sign(client, 1, 1)
    legacy_snap_after = role_snapshot(client)
    legacy_bag_after = dict(bag_items(client))
    legacy_info1 = legacy_sign_info(client)
    legacy_repeat = legacy_sign(client, 1, 1)
    legacy_skip = legacy_sign(client, 1, 3)
    legacy_next_same_day = legacy_sign(client, 1, 2)
    legacy_sum_early = legacy_sign(client, 2, 5)
    legacy_sum_bad = legacy_sign(client, 2, 7)
    legacy_bad_type = legacy_sign(client, 3, 1)
    legacy_snap_end = role_snapshot(client)
    month_days = len(legacy_info0.get("month", []))
    want_rows = [(kind, value) for kind, value, _ in legacy_sign1["rewards"]]
    want_day1 = sign_day_rewards(1)
    legacy_coin_delta = sum(value for kind, value, _ in legacy_sign1["rewards"]
                            if kind == 1)
    legacy_checks = [
        ("info0_status", legacy_info0["status"] == 1
         and legacy_info0.get("consumed", False)),
        ("month_rows", 28 <= month_days <= 31
         and [row["sign"] for row in legacy_info0["month"]]
         == list(range(1, month_days + 1))
         and all([(k, v) for k, v, _ in row["rewards"]] == sign_day_rewards(row["sign"])
                 for row in legacy_info0["month"])
         and all(row["is_get"] == 0 for row in legacy_info0["month"])),
        ("sum_rows", [row["sign"] for row in legacy_info0["sums"]]
         == list(range(5, month_days + 1, 5))
         and all(row["is_get"] == 0 for row in legacy_info0["sums"])),
        ("initial", legacy_info0["signed"] == 0 and legacy_info0["today"] == 0),
        ("sign1", legacy_sign1["status"] == 1 and legacy_sign1["type"] == 1
         and legacy_sign1["sign"] == 1 and want_rows == want_day1
         and legacy_sign1["consumed"]),
        ("sign1_wallet",
         legacy_snap_after["coin"] == legacy_snap_before["coin"] + legacy_coin_delta
         and all(legacy_bag_after.get(20007, 0) == legacy_bag_before.get(20007, 0)
                 if kind != 6 else
                 legacy_bag_after.get(item_id, 0)
                 == legacy_bag_before.get(item_id, 0) + count
                 for kind, item_id, count in legacy_sign1["rewards"])),
        ("info1", legacy_info1["signed"] == 1 and legacy_info1["today"] == 1
         and legacy_info1["month"][0]["is_get"] == 1
         and all(row["is_get"] == 0 for row in legacy_info1["month"][1:])
         and all(row["is_get"] == 0 for row in legacy_info1["sums"])),
        ("repeat", legacy_repeat == {"status": 2, "type": 1, "sign": 1,
                                     "rewards": [], "consumed": True}),
        ("skip", legacy_skip == {"status": 2, "type": 1, "sign": 3,
                                 "rewards": [], "consumed": True}),
        ("same_day_next", legacy_next_same_day == {"status": 2, "type": 1, "sign": 2,
                                                   "rewards": [], "consumed": True}),
        ("sum_early", legacy_sum_early == {"status": 2, "type": 2, "sign": 5,
                                           "rewards": [], "consumed": True}),
        ("sum_bad", legacy_sum_bad == {"status": 2, "type": 2, "sign": 7,
                                       "rewards": [], "consumed": True}),
        ("bad_type", legacy_bad_type == {"status": 2, "type": 3, "sign": 1,
                                         "rewards": [], "consumed": True}),
        ("no_side_effect", legacy_snap_end == legacy_snap_after),
    ]
    failures += not step(
        "旧签到 0x50DD/0x50E0: advertises the month + cumulative lists, pays "
        "day 1 once, and refuses repeats, skips and unearned boxes",
        all(ok for _, ok in legacy_checks),
        f"failed={[name for name, ok in legacy_checks if not ok]} "
        f"days={month_days} info0=({legacy_info0.get('status')},"
        f"{legacy_info0.get('signed')},{legacy_info0.get('today')}) "
        f"sign1=({legacy_sign1['status']},{legacy_sign1['type']},"
        f"{legacy_sign1['sign']},{want_rows}) repeat={legacy_repeat} "
        f"skip={legacy_skip} next={legacy_next_same_day} "
        f"sum_early={legacy_sum_early} sum_bad={legacy_sum_bad} "
        f"bad={legacy_bad_type} info1=({legacy_info1.get('signed')},"
        f"{legacy_info1.get('today')}) "
        f"coin={legacy_snap_before['coin']}->{legacy_snap_after['coin']}")

    # 109 商店补齐: encounter/refresh/seed/pay-type/family-limit/payExt.
    # The mystery and union-coin shops are synthesized client-side (initShopData),
    # not <ShopItem> rows, so cs_shop_encounter lists them with the 37/725 goods
    # rows no table shop claims. cs_shop_refresh deducts 50 of the shop's own
    # currency (diamond for 6666, 公会货币 for 50000) and returns the new goods
    # list; the union success path is seeded in persistence_check phase 58.
    diamond_mail = mail_grant(client, MAIL_BOX, MAIL_TID, "shop wallet", 20008, 500)
    failures += not step("the shop-wallet diamond mail arrives",
                         mail_draw(client, diamond_mail) == 1,
                         "mail_draw failed")
    enc_rows, enc_threshold = shop_encounter(client)
    enc_ids = [row[0] for row in enc_rows]
    enc_rows_again, _ = shop_encounter(client)
    now = int(time.time())
    failures += not step(
        "cs_shop_encounter lists 6666 (37 goods) and 50000 (725 goods) with "
        "stable refresh times and the 50 公会货币 threshold",
        enc_ids == [SHOP_MYSTERY_ID, SHOP_UNION_COIN_ID]
        and len(enc_rows[0][2]) == 37 and len(enc_rows[1][2]) == 725
        and all(now < row[1] <= now + 86400 + 60 for row in enc_rows)
        and enc_rows_again == enc_rows
        and enc_threshold == SHOP_UNION_REFRESH_COST,
        f"ids={enc_ids} goods={[len(r[2]) for r in enc_rows]} "
        f"refresh={[r[1] for r in enc_rows]} again={[r[1] for r in enc_rows_again]} "
        f"threshold={enc_threshold} now={now}")
    failures += not step(
        "cs_shop_refresh refuses an unknown shop and the 公会货币 shop while broke",
        shop_refresh(client, 0)[0] == 2
        and shop_refresh(client, SHOP_UNION_COIN_ID)[0] == 2,
        f"unknown={shop_refresh(client, 0)[0]} "
        f"union={shop_refresh(client, SHOP_UNION_COIN_ID)[0]}")
    snap_before_refresh = role_snapshot(client)
    client.pushes.clear()
    refresh_status, refresh_rows = shop_refresh(client, SHOP_MYSTERY_ID)
    _, _, refresh_diamond_push = currency_pushes(client)
    snap_after_refresh = role_snapshot(client)
    failures += not step(
        "cs_shop_refresh(6666) charges 50 钻石, returns the 37 goods and pushes "
        "the new 钻石 count (0x277F)",
        refresh_status == 1 and len(refresh_rows) == 1
        and refresh_rows[0][0] == SHOP_MYSTERY_ID
        and refresh_rows[0][2] == enc_rows[0][2]
        and now + 6 * 3600 - 60 <= refresh_rows[0][1] <= now + 6 * 3600 + 60
        and snap_after_refresh["gold"]
        == snap_before_refresh["gold"] - SHOP_MYSTERY_REFRESH_COST
        and refresh_diamond_push == snap_after_refresh["gold"],
        f"status={refresh_status} rows={refresh_rows[:1]} "
        f"diamond={snap_before_refresh['gold']}->{snap_after_refresh['gold']} "
        f"push={refresh_diamond_push}")
    after_enc, _ = shop_encounter(client)
    failures += not step(
        "cs_shop_encounter reports the new 6666 refresh time after a refresh",
        after_enc[0][1] == refresh_rows[0][1]
        and after_enc[1][1] == enc_rows[1][1],
        f"before={enc_rows[0][1]} after={after_enc[0][1]} "
        f"union={after_enc[1][1]}/{enc_rows[1][1]}")
    seed_rows = shop_seed(client)
    failures += not step(
        "cs_shop_seed returns 6676's five seed rows (types 1..5, price 0, "
        "harvest 1)",
        [row[0] for row in seed_rows] == [1, 2, 3, 4, 5]
        and [row[2] for row in seed_rows] == SHOP_SEED_GOODS
        and all(row[1] == 0 and row[3] == 1 for row in seed_rows),
        f"rows={seed_rows}")
    pay_cmd, pay_payload = shop_set_pay_type(client, 1, 2, [7, 8])
    failures += not step(
        "cs_shop_set_pay_type consumes its payload and answers empty 0x29ED",
        pay_cmd == SC_SHOP_SET_PAY_TYPE and pay_payload == b"",
        f"cmd={hex(pay_cmd)} payload={pay_payload!r}")
    family_status, family_rows = shop_family_limit_info(client)
    failures += not step(
        "cs_shop_family_limit_info returns four RewardData rows with 0 use_times",
        family_status == 1 and len(family_rows) == 4
        and [row["shop_id"] for row in family_rows] == [1, 2, 3, 4]
        and all(row["use_times"] == 0 for row in family_rows)
        and all(row["buy_times_limit"] == 1 for row in family_rows)
        and all(row["cost"] > 0 for row in family_rows)
        and all(row["reward"][5] and row["reward"][6] == []
                for row in family_rows),
        f"status={family_status} rows={family_rows}")
    family_snap_before = role_snapshot(client)
    family_buy_broke = shop_family_limit_buy(client, 1)
    family_buy_bad = shop_family_limit_buy(client, 9)
    family_snap_after = role_snapshot(client)
    _, family_rows_after = shop_family_limit_info(client)
    failures += not step(
        "cs_shop_family_lilmit_buy refuses an empty 公会货币 wallet and an "
        "unknown shop without touching the role",
        family_buy_broke == 3 and family_buy_bad == 6
        and family_snap_after == family_snap_before
        and [row["use_times"] for row in family_rows_after] == [0, 0, 0, 0],
        f"broke={family_buy_broke} bad={family_buy_bad} "
        f"used={[row['use_times'] for row in family_rows_after]}")
    failures += not step(
        "cs_role_newLimit_all answers an empty list",
        role_new_limit_all(client) == [], f"rows={role_new_limit_all(client)}")
    pay_ext_cmd, pay_ext_value = activity_get_pay_ext_info(client)
    failures += not step(
        "cs_activity_get_payExt_info is answered by 0x2793 (not 0x2EBD)",
        pay_ext_cmd == SC_ROLE_UPDATE_PAY_INFO and pay_ext_value == 0,
        f"cmd={hex(pay_ext_cmd)} value={pay_ext_value}")

    # 115 分解炉 (ItemManager 0x2994/0x2997/0x2999/0x299B/0x299D). Grant a
    # few materials through mail; the reward popup's 奥义结晶 row is display-only
    # and the wallet push 0x27D8 moves Role::resolve_coin.
    def ger_records() -> list[dict]:
        rr = Reader(client.call(CMD_GER_INFO).payload)
        rr.u16(); rr.u16()
        return [read_ger_record(rr) for _ in range(rr.u16())]

    for label, item_id, amount in (
            ("decompose equip", 10101, 20), ("decompose rune", 5047, 1),
            ("decompose trainer", 6001, 1), ("decompose book", 11001, 2),
            ("decompose potion", DECOMPOSE_POTION, 3)):
        mid = mail_grant(client, MAIL_BOX, MAIL_TID, label, item_id, amount)
        assert mail_draw(client, mid) == 1, label
    cost_status, cost_rows = item_decompose_again_cost(client)
    money_status, money_cost = item_decompose_by_money_cost(client)
    failures += not step(
        "cs_item_decompose_again_cost quotes 1 还原药剂 and by_money_cost quotes "
        "30 钻石",
        cost_status == 1 and cost_rows == [(6, DECOMPOSE_POTION, 1)]
        and money_status == 1 and money_cost == DECOMPOSE_DIAMOND_COST,
        f"again_cost=({cost_status},{cost_rows}) "
        f"money_cost=({money_status},{money_cost})")

    bag_dec0 = dict(bag_items(client))
    snap_dec0 = role_snapshot(client)
    bad_empty = item_decompose(client, [])
    bad_kind = item_decompose(client, [(2, 5047)])  # 5047 is kind 3
    bad_eleven = item_decompose(client, [(2, 10101)] * 11)
    snap_dec_bad = role_snapshot(client)
    bag_dec_bad = dict(bag_items(client))
    failures += not step(
        "cs_item_decompose refuses an empty list, a wrong category and more "
        "than 10 furnace items without touching the role",
        bad_empty[0] == 2 and bad_kind[0] == 2 and bad_eleven[0] == 2
        and snap_dec_bad == snap_dec0 and bag_dec_bad == bag_dec0,
        f"empty={bad_empty} wrong_kind={bad_kind} eleven={bad_eleven[0]} "
        f"bag_same={bag_dec_bad == bag_dec0} snap_same={snap_dec_bad == snap_dec0}")

    gers_before = ger_records()
    ger_uid = gers_before[0]["ger_id"]
    entries = [(2, 10101), (3, 5047), (4, 6001), (1, ger_uid)]
    client.pushes.clear()
    dec_status, dec_id, dec_rows = item_decompose(client, entries)
    dec_wallet_push = wallet_pushes(client).get(0x27D8)
    dec_badge_push = currency_pushes(client)[1]
    snap_dec1 = role_snapshot(client)
    bag_dec1 = dict(bag_items(client))
    gers_after = ger_records()

    def reward_sum(rows, kind, item_id=None):
        return sum(c for k, i, c in rows
                   if k == kind and (item_id is None or i == item_id))

    dec_badge1 = reward_sum(dec_rows, 3)
    dec_resolve1 = reward_sum(dec_rows, 6, DECOMPOSE_RESOLVE)
    dec_items1 = decompose_bag_rewards(dec_rows)
    want_rewards = {DECOMPOSE_MAGIC_FRUIT, DECOMPOSE_MOON_STONE, 20101, 21179}
    failures += not step(
        "cs_item_decompose consumes 1 精灵/装备/符文/训练师装备, returns a "
        "decomposeID and category rewards (0x2995)",
        dec_status == 1 and dec_id != 0 and bool(dec_rows)
        and dec_badge1 > 0 and dec_resolve1 > 0
        and want_rewards.issubset(dec_items1)
        and snap_dec1["badge"] == snap_dec0["badge"] + dec_badge1
        and snap_dec1["resolve_coin"] == snap_dec0["resolve_coin"] + dec_resolve1
        and dec_wallet_push == snap_dec1["resolve_coin"]
        and dec_badge_push == snap_dec1["badge"]
        and bag_dec1.get(10101, 0) == bag_dec0.get(10101, 0) - 1
        and bag_dec1.get(5047, 0) == bag_dec0.get(5047, 0) - 1
        and bag_dec1.get(6001, 0) == bag_dec0.get(6001, 0) - 1
        and ger_uid not in {g["ger_id"] for g in gers_after}
        and all(bag_dec1.get(i, 0) == bag_dec0.get(i, 0) + c
                for i, c in dec_items1.items()),
        f"status={dec_status} id={dec_id} rows={dec_rows} "
        f"badge={snap_dec0['badge']}->{snap_dec1['badge']} "
        f"resolve={snap_dec0['resolve_coin']}->{snap_dec1['resolve_coin']} "
        f"wallet_push={dec_wallet_push} badge_push={dec_badge_push} "
        f"bag_ok={all(bag_dec1.get(i, 0) == bag_dec0.get(i, 0) + c for i, c in dec_items1.items())} "
        f"bag10101={bag_dec0.get(10101, 0)}->{bag_dec1.get(10101, 0)} "
        f"gers={len(gers_before)}->{len(gers_after)}")

    client.pushes.clear()
    again_status, again_id, again_rows = item_decompose_again(client, dec_id)
    again_wallet_push = wallet_pushes(client).get(0x27D8)
    snap_dec2 = role_snapshot(client)
    bag_dec2 = dict(bag_items(client))
    dec_badge2 = reward_sum(again_rows, 3)
    dec_resolve2 = reward_sum(again_rows, 6, DECOMPOSE_RESOLVE)
    dec_items2 = decompose_bag_rewards(again_rows)
    replaced_ids = set(dec_items1) | set(dec_items2)
    again_bag_ok = all(
        bag_dec2.get(i, 0) == bag_dec1.get(i, 0) - dec_items1.get(i, 0)
        + dec_items2.get(i, 0) for i in replaced_ids)
    failures += not step(
        "cs_item_decompose_again consumes 1 还原药剂, replaces the old reward "
        "set and returns a new decomposeID",
        again_status == 1 and again_id != 0 and again_id != dec_id
        and bool(again_rows)
        and bag_dec2.get(DECOMPOSE_POTION, 0)
        == bag_dec1.get(DECOMPOSE_POTION, 0) - 1
        and snap_dec2["badge"] == snap_dec1["badge"] - dec_badge1 + dec_badge2
        and snap_dec2["resolve_coin"]
        == snap_dec1["resolve_coin"] - dec_resolve1 + dec_resolve2
        and again_wallet_push == snap_dec2["resolve_coin"]
        and again_bag_ok,
        f"status={again_status} id={again_id} rows={again_rows} "
        f"potion={bag_dec1.get(DECOMPOSE_POTION, 0)}->"
        f"{bag_dec2.get(DECOMPOSE_POTION, 0)} "
        f"badge={snap_dec1['badge']}->{snap_dec2['badge']} "
        f"resolve={snap_dec1['resolve_coin']}->{snap_dec2['resolve_coin']} "
        f"bag_ok={again_bag_ok}")

    stale_status, _, stale_rows = item_decompose_again(client, dec_id)
    failures += not step(
        "cs_item_decompose_again refuses the stale decomposeID",
        stale_status == 2 and stale_rows == [],
        f"stale={stale_status}")

    snap_dec3 = role_snapshot(client)
    bag_dec3 = dict(bag_items(client))
    client.pushes.clear()
    money_dec_status, money_dec_rows = item_decompose_by_money(client)
    money_wallet_push = wallet_pushes(client).get(0x27D8)
    money_coin_push = currency_pushes(client)
    snap_dec4 = role_snapshot(client)
    bag_dec4 = dict(bag_items(client))
    dec_badge3 = reward_sum(money_dec_rows, 3)
    dec_resolve3 = reward_sum(money_dec_rows, 6, DECOMPOSE_RESOLVE)
    dec_items3 = decompose_bag_rewards(money_dec_rows)
    money_replaced_ids = set(dec_items2) | set(dec_items3)
    money_bag_ok = all(
        bag_dec4.get(i, 0) == bag_dec3.get(i, 0) - dec_items2.get(i, 0)
        + dec_items3.get(i, 0) for i in money_replaced_ids)
    failures += not step(
        "cs_item_decompose_by_money charges 30 钻石, replaces the rewards "
        "without spending a 还原药剂 and pushes the wallet",
        money_dec_status == 1 and bool(money_dec_rows)
        and snap_dec4["gold"] == snap_dec3["gold"] - DECOMPOSE_DIAMOND_COST
        and money_coin_push[2] == snap_dec4["gold"]
        and bag_dec4.get(DECOMPOSE_POTION, 0)
        == bag_dec3.get(DECOMPOSE_POTION, 0)
        and snap_dec4["badge"] == snap_dec3["badge"] - dec_badge2 + dec_badge3
        and snap_dec4["resolve_coin"]
        == snap_dec3["resolve_coin"] - dec_resolve2 + dec_resolve3
        and money_wallet_push == snap_dec4["resolve_coin"]
        and money_bag_ok,
        f"status={money_dec_status} rows={money_dec_rows} "
        f"diamond={snap_dec3['gold']}->{snap_dec4['gold']} "
        f"potion={bag_dec3.get(DECOMPOSE_POTION, 0)}->"
        f"{bag_dec4.get(DECOMPOSE_POTION, 0)} "
        f"badge={snap_dec3['badge']}->{snap_dec4['badge']} "
        f"resolve={snap_dec3['resolve_coin']}->{snap_dec4['resolve_coin']} "
        f"bag_ok={money_bag_ok}")

    snap_book0 = role_snapshot(client)
    bag_book0 = dict(bag_items(client))
    book_status, book_id, book_rows = item_decompose(client, [(5, 11001)])
    snap_book1 = role_snapshot(client)
    bag_book1 = dict(bag_items(client))
    no_pending_status, no_pending_rows = item_decompose_by_money(client)
    failures += not step(
        "kind 5 decomposes a 特性书 through xml/decompose_book into 修行积分 "
        "and leaves the wallets alone",
        book_status == 1 and book_id != 0
        and book_rows == [(6, 20132, 800)]
        and bag_book1.get(11001, 0) == bag_book0.get(11001, 0) - 1
        and bag_book1.get(20132, 0) == bag_book0.get(20132, 0) + 800
        and snap_book1["badge"] == snap_book0["badge"]
        and snap_book1["resolve_coin"] == snap_book0["resolve_coin"]
        and no_pending_status == 2 and no_pending_rows == [],
        f"status={book_status} id={book_id} rows={book_rows} "
        f"bag11001={bag_book0.get(11001, 0)}->{bag_book1.get(11001, 0)} "
        f"bag20132={bag_book0.get(20132, 0)}->{bag_book1.get(20132, 0)} "
        f"by_money_empty={no_pending_status}")

    # 103 合成炉 (PM_ComposeInterface / PM_ComposeMgr): 0x3397/0x3399 info,
    # 0x3391 cs_combine_do (kinds 1/2/3/4/5/6/8/9), 0x339C mega, 0x339E birds,
    # 0x33A0 evolution, 0x28EF/0x28F1/0x28F3 mirror. Run on a fresh role so the
    # wallet, bag and spirit list start from the documented level-1 defaults.
    co = Client(port)
    co.call(CMD_VERSION)
    co_name = (account + "c103").encode()
    co_login = Reader(co.call(CMD_LOGIN,
                              struct.pack(">H", len(co_name)) + co_name).payload)
    co_code = co_login.u16()
    drain_pushes(co)

    def co_grant_item(item_id: int, count: int) -> None:
        mid = mail_grant(co, MAIL_BOX, MAIL_TID, "combine item", item_id, count)
        assert mail_draw(co, mid) == 1, (item_id, count)

    def co_grant_ger(ger_id: int, count: int) -> None:
        mid = mail_grant(co, MAIL_BOX, MAIL_TID, "combine ger", 0, 0,
                         ger_id, count)
        assert mail_draw(co, mid) == 1, (ger_id, count)

    def co_gers() -> list[dict]:
        rr = Reader(co.call(CMD_GER_INFO).payload)
        rr.u16(); rr.u16()
        return [read_ger_record(rr) for _ in range(rr.u16())]

    def co_bag() -> dict[int, int]:
        return dict(bag_items(co))

    def co_wallet() -> tuple[int, int]:
        snap = role_snapshot(co)
        return snap["coin"], snap["gold"]

    def co_frames() -> list[int]:
        co.call(CMD_VERSION)
        cmds = [p.cmd for p in co.pushes]
        co.pushes.clear()
        return cmds

    info_deadline, info_name, info_ger_stars, info_item_stars = combine_info(co)
    mega_rows = combine_mega_info(co)
    failures += not step(
        "cs_combine_info is empty and cs_combine_mega_info carries 20 full rows",
        co_code == 1 and info_deadline == 0 and info_name == ""
        and info_ger_stars == [] and info_item_stars == []
        and len(mega_rows) == 20
        and any(row["mega"] == 7190 for row in mega_rows)
        and all(len(row["config"]) == 3 for row in mega_rows),
        f"login={co_code} info={info_deadline}/{info_name!r}/"
        f"{info_ger_stars}/{info_item_stars} megas={len(mega_rows)} "
        f"ids={[row['mega'] for row in mega_rows][:5]}")

    # A failed combine must not charge or consume anything: no 金币 for the
    # 3-item stone compose, no recipe for a missing template, and an unknown
    # kind (10) is reported as 6 (Unsupported).
    co_grant_item(5013, 3)
    drain_pushes(co)
    bag_f0, wallet_f0 = co_bag(), co_wallet()
    stone_nocoin = combine_do(co, 5, 0, 0, [5013, 5013, 5013])
    recipe_missing = combine_do(co, 1, 9999, 2, [])
    unsupported = combine_do(co, 10, 0, 0, [])
    empty_kind = combine_do(co, 5, 0, 0, [])
    failures += not step(
        "cs_combine_do refuses an unaffordable stone compose, an unknown recipe, "
        "unknown kind 10 and an empty stone request without touching the role",
        stone_nocoin == 2 and recipe_missing == 4 and unsupported == 6
        and empty_kind == 1 and co_bag() == bag_f0 and co_wallet() == wallet_f0,
        f"nocoin={stone_nocoin} recipe={recipe_missing} kind7={unsupported} "
        f"empty={empty_kind} bag_same={co_bag() == bag_f0} "
        f"wallet_same={co_wallet() == wallet_f0}")

    # Kind 5: 3 x 5-star Type 41..44 family item -> one random 6-star item
    # from the same family, 10M 金币 (matches PM_LayerStoneCompose's 10.00百万).
    co_grant_item(20007, 10000000)
    drain_pushes(co)
    bag_s0, wallet_s0 = co_bag(), co_wallet()
    stone_status = combine_do(co, 5, 0, 0, [5013, 5013, 5013])
    stone_gers, stone_equips = combine_pushes(co)
    bag_s1, wallet_s1 = co_bag(), co_wallet()
    stone_item = stone_equips[0][0] if len(stone_equips) == 1 else 0
    stone_meta = box_item_meta().get(stone_item, (0, 0))
    failures += not step(
        "kind 5 stone compose charges 10M 金币 and pushes one 6-star "
        "Type 41..44 equipment via 0x3394",
        stone_status == 0 and stone_gers == [] and len(stone_equips) == 1
        and 41 <= stone_meta[0] <= 44 and stone_meta[1] == 6
        and stone_equips[0][1:] == (1, 0, 6)
        and bag_s1.get(5013, 0) == bag_s0.get(5013, 0) - 3
        and bag_s1.get(stone_item, 0) == bag_s0.get(stone_item, 0) + 1
        and wallet_s1 == (wallet_s0[0] - 10000000, wallet_s0[1]),
        f"status={stone_status} equips={stone_equips} meta={stone_meta} "
        f"bag5013={bag_s0.get(5013)}->{bag_s1.get(5013)} "
        f"wallet={wallet_s0}->{wallet_s1}")

    # Kind 5 also accepts three different type ids from the same 5-star family,
    # matching the UI auto-add (5013 + 5014 + 5015) and its 10M cost label.
    co_grant_item(5013, 1)
    co_grant_item(5014, 1)
    co_grant_item(5015, 1)
    co_grant_item(20007, 10000000)
    drain_pushes(co)
    bag_m0, wallet_m0 = co_bag(), co_wallet()
    mixed_status = combine_do(co, 5, 0, 0, [5013, 5014, 5015])
    mixed_gers, mixed_equips = combine_pushes(co)
    bag_m1, wallet_m1 = co_bag(), co_wallet()
    mixed_item = mixed_equips[0][0] if len(mixed_equips) == 1 else 0
    mixed_meta = box_item_meta().get(mixed_item, (0, 0))
    failures += not step(
        "kind 5 stone compose accepts mixed type ids in one 5-star family "
        "and charges 10M 金币",
        mixed_status == 0 and mixed_gers == [] and len(mixed_equips) == 1
        and 41 <= mixed_meta[0] <= 44 and mixed_meta[1] == 6
        and mixed_equips[0][1:] == (1, 0, 6)
        and all(bag_m1.get(i, 0) == bag_m0.get(i, 0) - 1
                for i in (5013, 5014, 5015))
        and bag_m1.get(mixed_item, 0) == bag_m0.get(mixed_item, 0) + 1
        and wallet_m1 == (wallet_m0[0] - 10000000, wallet_m0[1]),
        f"status={mixed_status} equips={mixed_equips} meta={mixed_meta} "
        f"bag={[bag_m0.get(i) for i in (5013, 5014, 5015)]}->"
        f"{[bag_m1.get(i) for i in (5013, 5014, 5015)]} "
        f"wallet={wallet_m0}->{wallet_m1}")

    # Kind 1 item recipe 1501: 2 x 10504 -> 10507 for 200,000 金币.
    co_grant_item(10504, 2)
    co_grant_item(20007, 200000)
    drain_pushes(co)
    bag_r0, wallet_r0 = co_bag(), co_wallet()
    recipe_status = combine_do(co, 1, 1501, 2, [10504, 10504])
    recipe_gers, recipe_equips = combine_pushes(co)
    bag_r1, wallet_r1 = co_bag(), co_wallet()
    failures += not step(
        "cs_combine_do kind 1 item recipe 1501 spends its 2 materials and "
        "200,000 金币 and pushes 10507",
        recipe_status == 0 and recipe_gers == []
        and recipe_equips == [(10507, 1, 0, 5)]
        and bag_r1.get(10504, 0) == bag_r0.get(10504, 0) - 2
        and bag_r1.get(10507, 0) == bag_r0.get(10507, 0) + 1
        and wallet_r1 == (wallet_r0[0] - 200000, wallet_r0[1]),
        f"status={recipe_status} equips={recipe_equips} wallet={wallet_r0}->{wallet_r1}")

    # Kind 1 spirit recipe 701: 3 x 7030 -> 7090 (7-star) for 5M 金币.
    co_grant_item(7030, 3)
    co_grant_item(20007, 5000000)
    drain_pushes(co)
    bag_g0, wallet_g0 = co_bag(), co_wallet()
    uids_before = {g["ger_id"] for g in co_gers()}
    ger_recipe_status = combine_do(co, 1, 701, 1, [7030, 7030, 7030])
    ger_recipe_gers, ger_recipe_equips = combine_pushes(co)
    gers_after_recipe = co_gers()
    mirror_row = next((g for g in gers_after_recipe
                       if g["ger_id"] not in uids_before), None)
    mirror_uid = mirror_row["ger_id"] if mirror_row is not None else 0
    failures += not step(
        "cs_combine_do kind 1 spirit recipe 701 pushes a 7-star 7090 via "
        "0x3393 and consumes its 3 materials",
        ger_recipe_status == 0 and ger_recipe_equips == []
        and ger_recipe_gers == [(7090, 1, 7)]
        and mirror_row is not None and mirror_row["type_id"] == 7090
        and mirror_row["star"] == 7
        and co_bag().get(7030, 0) == bag_g0.get(7030, 0) - 3
        and co_wallet() == (wallet_g0[0] - 5000000, wallet_g0[1]),
        f"status={ger_recipe_status} push={ger_recipe_gers} row={mirror_row} "
        f"bag7030={bag_g0.get(7030)}->{co_bag().get(7030)}")

    # Kinds 2/3/4 random combine (category 2 Item, 5-star inputs -> 6-star
    # output): single kind 2, single kind 3 and a 10-item kind 4 batch.
    co_grant_item(10501, 5)
    co_grant_item(20007, 10000000)
    drain_pushes(co)
    bag_rnd0 = co_bag()
    wallet_rnd0 = co_wallet()
    rand2_status = combine_do(co, 2, 0, 2, [10501] * 5)
    rand2_gers, rand2_equips = combine_pushes(co)
    bag_rnd1, wallet_rnd1 = co_bag(), co_wallet()
    rand2_item = rand2_equips[0][0] if len(rand2_equips) == 1 else 0
    rand2_meta = box_item_meta().get(rand2_item, (0, 0))
    failures += not step(
        "kind 2 random combine (category 2) charges 500,000 金币 and pushes one "
        "6-star non-speed/non-energy item",
        rand2_status == 0 and rand2_gers == [] and len(rand2_equips) == 1
        and rand2_meta[0] not in (61, 62, 108, 109, 110, 111)
        and rand2_meta[1] == 6
        and rand2_equips[0][1:] == (1, 0, 6)
        and bag_rnd1.get(10501, 0) == bag_rnd0.get(10501, 0) - 5
        and wallet_rnd1 == (wallet_rnd0[0] - 500000, wallet_rnd0[1]),
        f"status={rand2_status} equips={rand2_equips} meta={rand2_meta} "
        f"wallet={wallet_rnd0}->{wallet_rnd1}")

    co_grant_item(10501, 3)
    co_grant_item(20007, 1000000)
    drain_pushes(co)
    bag_rnd2 = co_bag()
    wallet_rnd2 = co_wallet()
    rand3_status = combine_do(co, 3, 0, 2, [10501] * 3)
    _, rand3_equips = combine_pushes(co)
    rand3_meta = box_item_meta().get(rand3_equips[0][0], (0, 0)) if rand3_equips else (0, 0)
    failures += not step(
        "kind 3 72专场 category-2 combine consumes three same-star items and "
        "charges one 500,000 金币 cost cell",
        rand3_status == 0 and len(rand3_equips) == 1
        and rand3_meta[0] not in (61, 62, 108, 109, 110, 111)
        and rand3_meta[1] == 6
        and rand3_equips[0][1:] == (1, 0, 6)
        and co_bag().get(10501, 0) == bag_rnd2.get(10501, 0) - 3
        and co_wallet() == (wallet_rnd2[0] - 500000, wallet_rnd2[1]),
        f"status={rand3_status} equips={rand3_equips} meta={rand3_meta} "
        f"bag10501={bag_rnd2.get(10501)}->{co_bag().get(10501)} "
        f"wallet={wallet_rnd2}->{co_wallet()}")

    co_grant_item(10501, 10)
    co_grant_item(20007, 2000000)
    drain_pushes(co)
    bag_batch0 = co_bag()
    wallet_batch0 = co_wallet()
    rand4_status = combine_do(co, 4, 0, 2, [10501] * 10)
    _, rand4_equips = combine_pushes(co)
    batch_metas = [box_item_meta().get(row[0], (0, 0)) for row in rand4_equips]
    failures += not step(
        "kind 4 batch random combine consumes 10 inputs, charges 1M 金币 and "
        "pushes two 6-star category-2 outputs",
        rand4_status == 0 and len(rand4_equips) == 2
        and all(row[1:] == (1, 0, 6) for row in rand4_equips)
        and all(meta[0] not in (61, 62, 108, 109, 110, 111)
                and meta[1] == 6 for meta in batch_metas)
        and co_bag().get(10501, 0) == 0
        and bag_batch0.get(10501, 0) == 10
        and co_wallet() == (wallet_batch0[0] - 1000000, wallet_batch0[1]),
        f"status={rand4_status} equips={rand4_equips} bag10501="
        f"{bag_batch0.get(10501)}->{co_bag().get(10501)} "
        f"wallet={wallet_batch0}->{co_wallet()}")

    # xml/item/RandomCombine Item star 1..4 cells are zero-cost; a star-3
    # category-2 combine must still be accepted and only consume materials.
    co_grant_item(10313, 5)
    drain_pushes(co)
    bag_zero0, wallet_zero0 = co_bag(), co_wallet()
    zero_status = combine_do(co, 2, 0, 2, [10313] * 5)
    zero_gers, zero_equips = combine_pushes(co)
    zero_meta = box_item_meta().get(zero_equips[0][0], (0, 0)) if zero_equips else (0, 0)
    failures += not step(
        "kind 2 category-2 star-3 random combine accepts the zero 金币 cost cell "
        "and pushes one 4-star equipment",
        zero_status == 0 and zero_gers == [] and len(zero_equips) == 1
        and zero_meta[0] not in (61, 62, 108, 109, 110, 111)
        and zero_meta[1] == 4
        and zero_equips[0][1:] == (1, 0, 4)
        and co_bag().get(10313, 0) == bag_zero0.get(10313, 0) - 5
        and co_wallet() == wallet_zero0,
        f"status={zero_status} equips={zero_equips} meta={zero_meta} "
        f"bag10313={bag_zero0.get(10313)}->{co_bag().get(10313)} "
        f"wallet={wallet_zero0}->{co_wallet()}")

    # 72专场 category 1 is gated to 2转 (wire quality 20) spirits; three
    # ordinary 5-star 5020 must be refused without touching the wallet.
    co_grant_ger(5020, 3)
    co_grant_item(20007, 1000000)
    drain_pushes(co)
    gers_before_rg = co_gers()
    all_5020 = [g["ger_id"] for g in gers_before_rg if g["type_id"] == 5020]
    rand_ger_uids = all_5020[-3:]
    starter_uid = all_5020[0]
    wallet_rg0 = co_wallet()
    rand_ger_status = combine_do(co, 3, 0, 1, rand_ger_uids)
    rand_ger_gers, rand_ger_equips = combine_pushes(co)
    gers_rg = co_gers()
    failures += not step(
        "kind 3 72专场 category-1 refuses non-2转 spirits and keeps every row",
        rand_ger_status == 4 and rand_ger_gers == [] and rand_ger_equips == []
        and {g["ger_id"] for g in gers_rg}
        == {g["ger_id"] for g in gers_before_rg}
        and starter_uid in {g["ger_id"] for g in gers_rg}
        and co_wallet() == wallet_rg0,
        f"status={rand_ger_status} push={rand_ger_gers} "
        f"starter={starter_uid} wallet={wallet_rg0}->{co_wallet()}")

    # Kind 6: 3 x 16401 + 10M 金币 -> 16501.
    co_grant_item(16401, 3)
    co_grant_item(20007, 10000000)
    drain_pushes(co)
    bag_z0, wallet_z0 = co_bag(), co_wallet()
    z_status = combine_do(co, 6, 16501, 0, [16401, 16401, 16401])
    z_gers, z_equips = combine_pushes(co)
    bag_z1, wallet_z1 = co_bag(), co_wallet()
    failures += not step(
        "kind 6 trainer Z-equipment compose spends 3 x 16401 and 10M 金币 and "
        "pushes 16501",
        z_status == 0 and z_gers == [] and z_equips == [(16501, 1, 0, 5)]
        and bag_z1.get(16401, 0) == bag_z0.get(16401, 0) - 3
        and bag_z1.get(16501, 0) == bag_z0.get(16501, 0) + 1
        and wallet_z1 == (wallet_z0[0] - 10000000, wallet_z0[1]),
        f"status={z_status} equips={z_equips} wallet={wallet_z0}->{wallet_z1}")

    # Kind 7 阵型装备升级 (PM_LayerFormationEquipLevelup): the same recipe row
    # is selected from the target's item id instead of param2; the count is 3.
    co_grant_item(16401, 3)
    co_grant_item(20007, 10000000)
    drain_pushes(co)
    bag_z2, wallet_z2 = co_bag(), co_wallet()
    form_z_status = combine_do(co, 7, 0, 0, [16401, 16401, 16401])
    form_z_gers, form_z_equips = combine_pushes(co)
    bag_z3, wallet_z3 = co_bag(), co_wallet()
    failures += not step(
        "kind 7 formation equip levelup spends 3 x 16401 and 10M 金币 and "
        "pushes 16501",
        form_z_status == 0 and form_z_gers == []
        and form_z_equips == [(16501, 1, 0, 5)]
        and bag_z3.get(16401, 0) == bag_z2.get(16401, 0) - 3
        and bag_z3.get(16501, 0) == bag_z2.get(16501, 0) + 1
        and wallet_z3 == (wallet_z2[0] - 10000000, wallet_z2[1]),
        f"status={form_z_status} equips={form_z_equips} "
        f"wallet={wallet_z2}->{wallet_z3}")

    # Kind 8 alpha compose: 47230 + 47250 + 100 each of 20843/20844 -> 38010.
    co_grant_ger(47230, 1)
    co_grant_ger(47250, 1)
    co_grant_item(20843, 100)
    co_grant_item(20844, 100)
    drain_pushes(co)
    bag_a0, wallet_a0 = co_bag(), co_wallet()
    gers_a0 = co_gers()
    alpha_uids = [g["ger_id"] for g in gers_a0 if g["type_id"] in (47230, 47250)]
    alpha_status = combine_do(co, 8, 0, 0, alpha_uids)
    alpha_gers, alpha_equips = combine_pushes(co)
    gers_a1 = co_gers()
    alpha_uid_out = next((g["ger_id"] for g in gers_a1
                          if g["type_id"] == 38010), 0)
    failures += not step(
        "kind 8 alpha compose consumes the two chip stacks and both spirits and "
        "pushes 38010 (8-star)",
        alpha_status == 0 and len(alpha_uids) == 2 and alpha_equips == []
        and alpha_gers == [(38010, 1, 8)] and alpha_uid_out != 0
        and not (set(alpha_uids) & {g["ger_id"] for g in gers_a1})
        and co_bag().get(20843, 0) == bag_a0.get(20843, 0) - 100
        and co_bag().get(20844, 0) == bag_a0.get(20844, 0) - 100
        and co_wallet() == wallet_a0,
        f"status={alpha_status} uids={alpha_uids} push={alpha_gers} "
        f"bag={bag_a0.get(20843)}->{co_bag().get(20843)} "
        f"wallet={wallet_a0}->{co_wallet()}")

    # Kind 9 gates: four 47150 at level 1 + 100 x 22056 must be refused because
    # the sorted level ladder is 0/100/200/300; nothing is consumed.
    co_grant_ger(47150, 4)
    co_grant_item(22056, 100)
    drain_pushes(co)
    nirvana_uids = [g["ger_id"] for g in co_gers() if g["type_id"] == 47150]
    bag_n0 = co_bag()
    nirvana_low = combine_do(co, 9, 0, 0, nirvana_uids[:4])
    failures += not step(
        "kind 9 远古涅槃 refuses four level-1 47150 without consuming the 100 "
        "凤凰精血石",
        len(nirvana_uids) == 4 and nirvana_low == 4
        and co_bag().get(22056, 0) == bag_n0.get(22056, 0)
        and len([g for g in co_gers() if g["type_id"] == 47150]) == 4,
        f"status={nirvana_low} uids={nirvana_uids} "
        f"stone={co_bag().get(22056)}")

    # Mega: starter 5020 -> 7190 (xml/description/mega row 5020/7190).
    starter_row = next(g for g in co_gers() if g["ger_id"] == starter_uid)
    mega_status = combine_do_mega(co, 7190, starter_uid)
    mega_pushes = co_frames()
    gers_m1 = co_gers()
    mega_row = next((g for g in gers_m1 if g["ger_id"] == starter_uid), None)
    repeat_mega = combine_do_mega(co, 7190, 999999)
    failures += not step(
        "cs_combine_do_mega turns starter 5020 into 7190 and pushes 0x28BE + "
        "0x28EA; a stale uid is refused with 5",
        starter_row["type_id"] == 5020 and mega_status == 0
        and 0x28BE in mega_pushes and 0x28EA in mega_pushes
        and mega_row is not None and mega_row["type_id"] == 7190
        and mega_row["star"] == 7 and repeat_mega == 5,
        f"status={mega_status} pushes={[hex(c) for c in mega_pushes]} "
        f"row={mega_row} repeat={repeat_mega}")

    # Birds decompose: two 47150 -> 2 x 22057; one 38060 -> 22058. Also check
    # cs_combine_evolution lists 38060 as evolved and drops it after decompose.
    bag_b0 = co_bag()
    bird_status = combine_decompose_birds(co, COMBINE_NIRVANA_BASE, nirvana_uids[:2])
    bird_pushes = co_frames()
    bag_b1 = co_bag()
    failures += not step(
        "cs_combine_decompose_birds 47150 consumes two spirits, pays 2 x 22057 "
        "and pushes 0x28BE + 0x2984",
        bird_status == (1, 2)
        and bag_b1.get(COMBINE_NIRVANA_FRAGMENT, 0)
        == bag_b0.get(COMBINE_NIRVANA_FRAGMENT, 0) + 2
        and bird_pushes.count(0x28BE) == 2 and 0x2984 in bird_pushes
        and not (set(nirvana_uids[:2]) & {g["ger_id"] for g in co_gers()}),
        f"status={bird_status} pushes={[hex(c) for c in bird_pushes]} "
        f"frag={bag_b0.get(COMBINE_NIRVANA_FRAGMENT)}->"
        f"{bag_b1.get(COMBINE_NIRVANA_FRAGMENT)}")

    co_grant_ger(COMBINE_NIRVANA_TARGET, 1)
    drain_pushes(co)
    target_rows = [g for g in co_gers() if g["type_id"] == COMBINE_NIRVANA_TARGET]
    target_uid = target_rows[0]["ger_id"] if target_rows else 0
    evolution_before = combine_evolution(co)
    bag_b2 = co_bag()
    target_bird = combine_decompose_birds(co, COMBINE_NIRVANA_TARGET, [target_uid])
    evolution_after = combine_evolution(co)
    failures += not step(
        "cs_combine_evolution lists only evolved 38060 uids with flag 1 and "
        "cs_combine_decompose_birds 38060 pays one 22058",
        target_uid != 0 and evolution_before == [(target_uid, 1)]
        and target_bird == (1, 1)
        and co_bag().get(COMBINE_NIRVANA_COMPLETE, 0)
        == bag_b2.get(COMBINE_NIRVANA_COMPLETE, 0) + 1
        and evolution_after == [],
        f"target={target_uid} before={evolution_before} status={target_bird} "
        f"after={evolution_after}")

    # Mirror: 7-star 7090 converts to a random 7010..7200 form. Each call to
    # convert only stages the pending state; commit(1) replaces the type and
    # charges 2000 钻石 while commit(2) abandons it for free.
    co_grant_item(20008, 5000)
    drain_pushes(co)
    mirror_info0 = ger_mirror_info(co)
    wallet_m0 = co_wallet()
    mirror_code, mirror_new = ger_mirror_convert(co, mirror_uid)
    mirror_info1 = ger_mirror_info(co)
    commit_done = ger_mirror_commit(co, 1)
    mirror_commit_pushes = co_frames()
    wallet_m1 = co_wallet()
    gers_m2 = co_gers()
    mirror_row_after = next((g for g in gers_m2 if g["ger_id"] == mirror_uid), None)
    mirror_info2 = ger_mirror_info(co)
    failures += not step(
        "cs_ger_mirror_info advertises 500/1000/2000, convert stages a 7010..7200 "
        "type and commit(1) replaces it for 2000 钻石",
        mirror_info0 == (0, 0, [500, 1000, 2000])
        and mirror_code == 1 and mirror_new is not None
        and 7010 <= mirror_new <= 7200 and mirror_new != 7090
        and mirror_info1 == (mirror_uid, mirror_new, [500, 1000, 2000])
        and commit_done == 1 and mirror_info2 == (0, 0, [500, 1000, 2000])
        and mirror_row_after is not None
        and mirror_row_after["type_id"] == mirror_new
        and mirror_row_after["star"] == 7
        and 0x28EA in mirror_commit_pushes
        and wallet_m1 == (wallet_m0[0], wallet_m0[1] - 2000),
        f"info0={mirror_info0} code={mirror_code} new={mirror_new} "
        f"info1={mirror_info1} commit={commit_done} info2={mirror_info2} "
        f"row={mirror_row_after} wallet={wallet_m0}->{wallet_m1}")

    second_code, second_new = ger_mirror_convert(co, mirror_uid)
    wallet_m2 = co_wallet()
    abandon = ger_mirror_commit(co, 2)
    row_after_abandon = next((g for g in co_gers() if g["ger_id"] == mirror_uid), None)
    missing_convert, _ = ger_mirror_convert(co, 999999)
    missing_commit = ger_mirror_commit(co, 1)
    alpha_row = next((g for g in co_gers() if g["type_id"] == 38010), None)
    bad_star_code, _ = ger_mirror_convert(co, alpha_row["ger_id"] if alpha_row else 0)
    failures += not step(
        "mirror commit(2) abandons without charging, a missing uid answers 3 and "
        "an 8-star spirit answers 4",
        second_code == 1 and second_new is not None
        and abandon == 2 and row_after_abandon is not None
        and row_after_abandon["type_id"] == mirror_row_after["type_id"]
        and co_wallet() == wallet_m2 and ger_mirror_info(co)[0] == 0
        and missing_convert == 3 and missing_commit == 3
        and bad_star_code == 4,
        f"second={second_code}/{second_new} abandon={abandon} "
        f"row={row_after_abandon} wallet={wallet_m2}->{co_wallet()} "
        f"missing={missing_convert}/{missing_commit} bad_star={bad_star_code}")

    # Mirror tier comes from the template's 5/6/7-star field, not from
    # gerQuallity: a fresh 5-star 5020 must convert inside 5010..5150 for 500
    # diamonds, and commit must keep gerQuallity unchanged.
    drain_pushes(co)
    before_m5_uids = {g["ger_id"] for g in co_gers()}
    co_grant_ger(5020, 1)
    m5_row = next((g for g in co_gers() if g["ger_id"] not in before_m5_uids), None)
    m5_uid = m5_row["ger_id"] if m5_row is not None else 0
    wallet_5a = co_wallet()
    m5_code, m5_new = ger_mirror_convert(co, m5_uid)
    m5_commit = ger_mirror_commit(co, 1)
    combine_pushes(co)
    wallet_5b = co_wallet()
    m5_after = next((g for g in co_gers() if g["ger_id"] == m5_uid), None)
    failures += not step(
        "mirror convert uses the 5-star template tier (5010..5150, 500 "
        "diamonds) and commit preserves gerQuallity",
        m5_row is not None and m5_row["type_id"] == 5020
        and m5_row["star"] == 5
        and m5_code == 1 and m5_new is not None
        and 5010 <= m5_new <= 5150 and m5_new != 5020
        and m5_commit == 1
        and m5_after is not None and m5_after["type_id"] == m5_new
        and m5_after["star"] == 5
        and wallet_5b == (wallet_5a[0], wallet_5a[1] - 500),
        f"row={m5_row} code={m5_code}/{m5_new} commit={m5_commit} "
        f"after={m5_after} wallet={wallet_5a}->{wallet_5b}")

    # 404 膜拜钻石兽 (TK_LayerUnionOrz / TK_UnionManager, schema v49):
    # cs_family_worship 0x343a -> 0x343b, cs_family_worship_fight 0x343c ->
    # 0x343d, cs_family_worship_info 0x343e -> 0x343f, cs_family_worship_limit
    # 0x3443 -> 0x3444; pushes 0x3440/0x3441/0x3442; the active type-6 task and
    # its daily reset. Run on a fresh role so the guild and worship day start
    # clean.
    wo = Client(port)
    wo.call(CMD_VERSION)
    wo_name = (account + "w404").encode()
    wo_login = Reader(wo.call(CMD_LOGIN,
                              struct.pack(">H", len(wo_name)) + wo_name).payload)
    wo_code = wo_login.u16()
    drain_pushes(wo)

    def wo_frames() -> list[int]:
        wo.call(CMD_VERSION)
        cmds = [p.cmd for p in wo.pushes]
        wo.pushes.clear()
        return cmds

    def wo_grant_item(item_id: int, count: int) -> None:
        mid = mail_grant(wo, MAIL_BOX, MAIL_TID, "worship item", item_id, count)
        assert mail_draw(wo, mid) == 1, (item_id, count)

    def wo_grant_ger(ger_id: int, count: int) -> None:
        mid = mail_grant(wo, MAIL_BOX, MAIL_TID, "worship ger", 0, 0,
                         ger_id, count)
        assert mail_draw(wo, mid) == 1, (ger_id, count)

    def wo_bag() -> dict[int, int]:
        return dict(bag_items(wo))

    def wo_gers(ger_id: int) -> int:
        rr = Reader(wo.call(CMD_GER_INFO).payload)
        rr.u16(); rr.u16()
        return sum(1 for _ in range(rr.u16())
                   if read_ger_record(rr)["type_id"] == ger_id)

    def wo_tasks() -> tuple[list[tuple[int, int, int]], bool]:
        sections, consumed = task_info(wo)
        return sections[4], consumed

    def wo_info() -> tuple[int, int, int, bool]:
        return family_worship_info(wo)

    def wo_claim(task_id: int):
        row = task_table()[task_id]
        want = task_wire_rewards(row["rewards"])
        before = role_snapshot(wo)
        before_bag = wo_bag()
        wo.pushes.clear()
        claim = task_operate(wo, 2, task_id)
        pushes = wo_frames()
        after = role_snapshot(wo)
        after_bag = wo_bag()
        coin_add = sum(c for i, c in row["rewards"] if i == 20007)
        diamond_add = sum(c for i, c in row["rewards"] if i == 20008)
        badge_add = sum(c for i, c in row["rewards"] if i == 20006)
        item_add = {}
        for item_id, count in row["rewards"]:
            if item_id in (20006, 20007, 20008, 20041):
                continue
            item_add[item_id] = item_add.get(item_id, 0) + count
        ok = (claim["type"] == row["type"] and claim["task_id"] == task_id
              and claim["status"] == 4 and claim["trailing"] == 0
              and [(kind, value) for kind, value, _ in claim["rewards"]] == want
              and after["coin"] == before["coin"] + coin_add
              and after["gold"] == before["gold"] + diamond_add
              and after["badge"] == before["badge"] + badge_add
              and all(after_bag.get(i, 0) == before_bag.get(i, 0) + c
                      for i, c in item_add.items())
              and 0x4E8C in pushes)
        return ok, claim, pushes, before, after, before_bag, after_bag

    info0 = wo_info()
    limit0 = family_worship_limit(wo)
    wg0 = family_worship(wo, 1)
    wf0 = family_worship_fight(wo)
    rows0, rows0_ok = wo_tasks()
    failures += not step(
        "404 no-guild probes answer zeros and cs_family_worship/fight refuse "
        "with 2 and 3 without an active task",
        wo_code == 1 and info0 == (0, 0, 0, True)
        and limit0 == (0, 0, 0, True)
        and wg0 == {"type": 1, "result": 2, "task_id": 0, "consumed": True}
        and wf0 == {"status": 3, "consumed": True}
        and rows0 == [] and rows0_ok,
        f"code={wo_code} info={info0} limit={limit0} worship={wg0} "
        f"fight={wf0} wor={rows0}")

    # Fund and create the guild through the same commands the 28r block uses.
    # payWithDiamond=1 charges the 300 diamonds only, so funding just the
    # diamond leaves the 金币 wallet empty for the refresh refusal above.
    mail_draw(wo, mail_grant(wo, MAIL_BOX, 0, "worship guild diamond", 20008,
                             FAMILY_CREATE_DIAMOND))
    wo.call(CMD_FAMILY_LEAVE)
    gname = ("膜拜" + account[:6]).encode()
    cbody = struct.pack(">H", len(gname)) + gname + bytes([1])
    created = Reader(wo.call(CMD_FAMILY_CREATE, cbody).payload)
    create_status = created.u8()
    guild = read_family_row(created)
    created.u32()
    limit1 = family_worship_limit(wo)
    info1 = wo_info()
    failures += not step(
        "cs_family_create enables cs_family_worship_limit (3/10/1000) and "
        "cs_family_worship_info starts at zero",
        create_status == FAMILY_CREATE_OK and guild["familyID"] > 0
        and limit1 == (3, 10, 1000, True)
        and info1 == (0, 0, 0, True),
        f"create={create_status} guild={guild.get('familyID')} "
        f"limit={limit1} info={info1}")

    no_gold_refresh = family_worship(wo, 2)
    failures += not step(
        "cs_family_worship refresh refuses an empty wallet with result 5",
        no_gold_refresh == {"type": 2, "result": 5, "task_id": 0,
                            "consumed": True},
        f"result={no_gold_refresh}")

    # First worship assigns 61001 (condition 800, claimable immediately), bumps
    # the personal and guild counters to 1, adds 5 diamonds to the guild pool
    # and pushes 0x3440/0x3441/0x3442 plus the daily 125 task notify.
    drain_pushes(wo)
    wallet_w0 = role_snapshot(wo)
    worship1 = family_worship(wo, 1)
    push_w1 = wo_frames()
    info_w1 = wo_info()
    rows_w1, rows_w1_ok = wo_tasks()
    active_refuse = family_worship(wo, 1)
    wrong_fight = family_worship_fight(wo)
    failures += not step(
        "first cs_family_worship type 1 assigns 61001, bumps 1/1/5 and pushes "
        "0x3440, 0x3441, 0x3442 and 0x4e8c",
        worship1 == {"type": 1, "result": 1, "task_id": 61001,
                     "consumed": True}
        and info_w1 == (1, 1, 5, True)
        and rows_w1 == [(61001, 3, 1)] and rows_w1_ok
        and active_refuse == {"type": 1, "result": 5, "task_id": 0,
                              "consumed": True}
        and wrong_fight == {"status": 3, "consumed": True}
        and all(cmd in push_w1 for cmd in
                (SC_FAMILY_WORSHIP_SELF, SC_FAMILY_WORSHIP_REFRESH_FIGHT_REWARD,
                 SC_FAMILY_WORSHIP_FAMILY)),
        f"worship={worship1} info={info_w1} rows={rows_w1} "
        f"activeRefuse={active_refuse} wrongFight={wrong_fight} "
        f"pushes={[hex(c) for c in push_w1]} wallet={wallet_w0['coin']}")

    # Three type-1 worships/claims (daily cap 3), then a fourth is refused
    # with result 3. 61001-61003 pay 金币/金币/徽章 from xml/task.
    gift_ok = True
    gift_detail = []
    for tid in (61001, 61002, 61003):
        if tid != 61001:
            drain_pushes(wo)
            r = family_worship(wo, 1)
            wo_frames()
            rows_now, _ = wo_tasks()
            if not (r["result"] == 1 and r["task_id"] == tid
                    and rows_now == [(tid, 3, 1)]):
                gift_ok = False
                gift_detail.append(("worship", tid, r, rows_now))
        ok, claim, pushes, before, after, bb, ab = wo_claim(tid)
        if not ok:
            gift_ok = False
            gift_detail.append(("claim", tid, claim, before["coin"],
                                after["coin"], pushes))
        rows_after_claim, _ = wo_tasks()
        if rows_after_claim != []:
            gift_ok = False
            gift_detail.append(("rows", tid, rows_after_claim))
    info_after3 = wo_info()
    fourth_worship = family_worship(wo, 1)
    failures += not step(
        "three type-1 worships claim 61001-61003 and the fourth is refused "
        "with the personal daily cap 3 (info 3/3/15)",
        gift_ok and info_after3 == (3, 3, 15, True)
        and fourth_worship == {"type": 1, "result": 3, "task_id": 0,
                               "consumed": True},
        f"ok={gift_ok} detail={gift_detail} info={info_after3} "
        f"fourth={fourth_worship}")

    # Remaining gift tasks 61004-61008 are reached by type-2 refresh (1000 金币
    # each); the guild's worship counters stay at 3/15.
    refresh_gift_ok = True
    refresh_detail = []
    for tid in (61004, 61005, 61006, 61007, 61008):
        drain_pushes(wo)
        before = role_snapshot(wo)
        r = family_worship(wo, 2)
        pushes = wo_frames()
        after = role_snapshot(wo)
        rows_now, _ = wo_tasks()
        ok, claim, claim_pushes, _, _, _, _ = wo_claim(tid)
        if not (r == {"type": 2, "result": 1, "task_id": tid, "consumed": True}
                and after["coin"] == before["coin"] - 1000
                and rows_now == [(tid, 3, 1)]
                and any(cmd in pushes for cmd in (0x277D, 0x277F))
                and ok):
            refresh_gift_ok = False
            refresh_detail.append((tid, r, before["coin"], after["coin"],
                                   rows_now, claim, [hex(c) for c in pushes]))
    failures += not step(
        "type-2 refresh walks 61004-61008 for 1000 金币 each and leaves the "
        "worship counters at 3/3/15",
        refresh_gift_ok and wo_info() == (3, 3, 15, True),
        f"ok={refresh_gift_ok} detail={refresh_detail} info={wo_info()}")

    # 62001-62004 collect spirits (condition 801): exchange 4/5 two-star and
    # 4/5 four-star spirits for 5/7-star spirit boxes (items 24/26).
    ger_tasks = ((62001, 2010, 4, 24, 1), (62002, 2010, 5, 24, 2),
                 (62003, 4010, 4, 26, 1), (62004, 4010, 5, 26, 2))
    ger_collect_ok = True
    ger_collect_detail = []
    for tid, ger_id, need, reward_item, reward_count in ger_tasks:
        wo_grant_ger(ger_id, need)
        drain_pushes(wo)
        before_ger = wo_gers(ger_id)
        before_bag = wo_bag()
        r = family_worship(wo, 2)
        wo_frames()
        rows_now, _ = wo_tasks()
        ok, claim, claim_pushes, _, _, _, after_bag = wo_claim(tid)
        after_ger = wo_gers(ger_id)
        rows_after, _ = wo_tasks()
        if not (r["result"] == 1 and r["task_id"] == tid
                and before_ger == need and rows_now == [(tid, 3, need)]
                and ok and after_ger == 0 and rows_after == []
                and after_bag.get(reward_item, 0)
                == before_bag.get(reward_item, 0) + reward_count
                and 0x28BE in claim_pushes):
            ger_collect_ok = False
            ger_collect_detail.append((tid, r, before_ger, rows_now, claim,
                                       after_ger, after_bag.get(reward_item, 0),
                                       [hex(c) for c in claim_pushes]))
    failures += not step(
        "62001-62004 exchange 4/5 two-star and 4/5 four-star spirits, consume "
        "them via 0x28be and pay 24/26 boxes",
        ger_collect_ok,
        f"ok={ger_collect_ok} detail={ger_collect_detail}")

    # 63001-63004 collect 0-rank equipment (condition 802): exchange 4/5
    # two-star and 4/5 four-star type-50 items for 5/7-star equipment boxes
    # (items 15/17).
    equip_tasks = ((63001, 15301, 4, 15, 1), (63002, 15301, 5, 15, 2),
                   (63003, 15501, 4, 17, 1), (63004, 15501, 5, 17, 2))
    equip_collect_ok = True
    equip_collect_detail = []
    for tid, item_id, need, reward_item, reward_count in equip_tasks:
        wo_grant_item(item_id, need)
        drain_pushes(wo)
        before_bag = wo_bag()
        r = family_worship(wo, 2)
        wo_frames()
        rows_now, _ = wo_tasks()
        ok, claim, claim_pushes, _, _, _, after_bag = wo_claim(tid)
        rows_after, _ = wo_tasks()
        if not (r["result"] == 1 and r["task_id"] == tid
                and before_bag.get(item_id, 0) == need
                and rows_now == [(tid, 3, need)]
                and ok and after_bag.get(item_id, 0) == 0 and rows_after == []
                and after_bag.get(reward_item, 0)
                == before_bag.get(reward_item, 0) + reward_count):
            equip_collect_ok = False
            equip_collect_detail.append(
                (tid, r, before_bag.get(item_id, 0), rows_now, claim,
                 after_bag.get(item_id, 0), after_bag.get(reward_item, 0),
                 [hex(c) for c in claim_pushes]))
    failures += not step(
        "63001-63004 exchange 4/5 two-star and 4/5 four-star 0-rank equipment, "
        "consume the stacks and pay 15/17 boxes",
        equip_collect_ok and wo_info() == (3, 3, 15, True),
        f"ok={equip_collect_ok} detail={equip_collect_detail} info={wo_info()}")

    # 64001 以武会友 (condition 803): the refresh reaches it after the first 16
    # tasks are claimed, the fight returns sc_fight_request + reward without
    # paying until cs_task_operate claims it, and 0x3441/0x4e8c follow.
    drain_pushes(wo)
    r640 = family_worship(wo, 2)
    rows640, _ = wo_tasks()
    drain_pushes(wo)
    fight = family_worship_fight(wo)
    fight_pushes = wo_frames()
    rows_after_fight, _ = wo_tasks()
    reward640 = fight.get("reward", 0)
    second_fight = family_worship_fight(wo)
    failures += not step(
        "64001 challenge returns status 1 with the fight replay and a 1..15 "
        "diamond reward, marks the task claimable and refuses a second fight "
        "with 4",
        r640 == {"type": 2, "result": 1, "task_id": 64001, "consumed": True}
        and rows640 == [(64001, 2, 0)]
        and fight["status"] == 1 and fight["consumed"] and fight["echo"] == 0
        and len(fight["fight"]["fighters"]) >= 2
        and fight["fight"]["win"] in (0, 1)
        and 1 <= reward640 <= 15
        and rows_after_fight == [(64001, 3, 1)]
        and second_fight == {"status": 4, "consumed": True}
        and SC_FAMILY_WORSHIP_REFRESH_FIGHT_REWARD in fight_pushes
        and 0x4E8C in fight_pushes,
        f"refresh={r640} rows={rows640} fight={fight.get('status')} "
        f"reward={reward640} rowsAfter={rows_after_fight} "
        f"second={second_fight} pushes={[hex(c) for c in fight_pushes]}")

    before_claim = role_snapshot(wo)
    before_info = wo_info()
    wo.pushes.clear()
    claim640 = task_operate(wo, 2, 64001)
    claim640_pushes = wo_frames()
    after_claim = role_snapshot(wo)
    after_info = wo_info()
    rows_after_claim640, _ = wo_tasks()
    after_refresh = family_worship(wo, 2)
    claim640_ok = (
        claim640["type"] == 6 and claim640["task_id"] == 64001
        and claim640["status"] == 4 and claim640["trailing"] == 0
        and [(k, v) for k, v, _ in claim640["rewards"]] == [(2, reward640)]
        and after_claim["gold"] == before_claim["gold"] + reward640
        and before_info == (3, 3, 15, True)
        and after_info == (3, 3, 15 - reward640, True)
        and rows_after_claim640 == []
        and 0x4E8C in claim640_pushes
        and SC_FAMILY_WORSHIP_FAMILY in claim640_pushes
        and SC_FAMILY_WORSHIP_REFRESH_FIGHT_REWARD in claim640_pushes
        and after_refresh == {"type": 2, "result": 6, "task_id": 0,
                              "consumed": True})
    failures += not step(
        "claiming 64001 pays the fight reward in diamonds, drains the guild "
        "pool, pushes 0x3442/0x3441/0x4e8c and leaves no eligible refresh task",
        claim640_ok,
        f"claim={claim640} reward={reward640} "
        f"diamond={before_claim['gold']}->{after_claim['gold']} "
        f"info={before_info}->{after_info} rows={rows_after_claim640} "
        f"refresh={after_refresh} pushes={[hex(c) for c in claim640_pushes]}")

    wo.close()

    # 404 refresh with an active task: the card's 刷新 button sends type 2 while
    # a task is on screen, so it must charge 1000 金币 and replace the active
    # row with the next eligible task (removing the old row first) instead of
    # refusing. Use a fresh role so its worship sequence and guild stay clean.
    wr = Client(port)
    wr.call(CMD_VERSION)
    wr_name = (account + "w404r").encode()
    wr_login = Reader(wr.call(CMD_LOGIN,
                              struct.pack(">H", len(wr_name)) + wr_name).payload)
    wr_code = wr_login.u16()
    drain_pushes(wr)
    mail_draw(wr, mail_grant(wr, MAIL_BOX, 0, "worship refresh coin",
                             20007, 10000))
    mail_draw(wr, mail_grant(wr, MAIL_BOX, 0, "worship refresh diamond",
                             20008, FAMILY_CREATE_DIAMOND))
    wr.call(CMD_FAMILY_LEAVE)
    wr_gname = ("膜拜R" + account[:5]).encode()
    wr_body = struct.pack(">H", len(wr_gname)) + wr_gname + bytes([1])
    wr_created = Reader(wr.call(CMD_FAMILY_CREATE, wr_body).payload)
    wr_create_status = wr_created.u8()
    read_family_row(wr_created)
    wr_created.u32()
    task_info(wr)
    wr_first = family_worship(wr, 1)
    wr_before = role_snapshot(wr)
    wr.pushes.clear()
    wr_refresh = family_worship(wr, 2)
    wr_after = role_snapshot(wr)
    wr_frames = [p.cmd for p in wr.pushes]
    wr_rows_all, wr_rows_ok = task_info(wr)
    wr_rows = wr_rows_all[4]
    wr_info = family_worship_info(wr)
    wr.close()
    failures += not step(
        "404 type-2 refresh replaces an active task for 1000 金币 and pushes "
        "0x4e8c plus the wallet refresh",
        wr_code == 1 and wr_create_status == FAMILY_CREATE_OK
        and wr_first == {"type": 1, "result": 1, "task_id": 61001,
                         "consumed": True}
        and wr_refresh == {"type": 2, "result": 1, "task_id": 61002,
                           "consumed": True}
        and wr_rows == [(61002, 3, 1)] and wr_rows_ok
        and wr_info == (1, 1, 5, True)
        and wr_after["coin"] == wr_before["coin"] - 1000
        and wr_after["gold"] == wr_before["gold"]
        and 0x4E8C in wr_frames
        and (0x277D in wr_frames or 0x277F in wr_frames),
        f"code={wr_code} create={wr_create_status} first={wr_first} "
        f"refresh={wr_refresh} rows={wr_rows} info={wr_info} "
        f"coin={wr_before['coin']}->{wr_after['coin']} "
        f"diamond={wr_before['gold']}->{wr_after['gold']} "
        f"pushes={[hex(c) for c in wr_frames]}")

    helpers.close()

    # 110 联系GM (PM_FeedBackInterface, function type 0x6e): open probe and the
    # two-string feedback submission. Run on a fresh role so its 600s server-side
    # throttle is clean; malformed bodies and empty title/content are refused
    # with a single u8 status 1, the first real report answers 0 and a repeat
    # within 600s answers 1 again.
    gm = Client(port)
    gm.call(CMD_VERSION)
    gm_name = (account + "gm110").encode()
    gm_login = Reader(gm.call(CMD_LOGIN,
                              struct.pack(">H", len(gm_name)) + gm_name).payload)
    gm_code = gm_login.u16()
    drain_pushes(gm)
    gm_open = role_suggest_open(gm)
    gm_empty = gm.call(CMD_ROLE_SUGGEST)
    gm_empty_title = gm.call(
        CMD_ROLE_SUGGEST,
        struct.pack(">H", 0) + struct.pack(">H", 4) + b"body")
    gm_empty_content = gm.call(
        CMD_ROLE_SUGGEST,
        struct.pack(">H", 4) + b"title" + struct.pack(">H", 0))
    gm_truncated = gm.call(
        CMD_ROLE_SUGGEST,
        struct.pack(">H", 4) + b"title" + struct.pack(">H", 8) + b"xy")
    gm_invalid_ok = (
        gm_empty.cmd == SC_ROLE_SUGGEST and gm_empty.payload == b"\x01"
        and gm_empty_title.cmd == SC_ROLE_SUGGEST
        and gm_empty_title.payload == b"\x01"
        and gm_empty_content.cmd == SC_ROLE_SUGGEST
        and gm_empty_content.payload == b"\x01"
        and gm_truncated.cmd == SC_ROLE_SUGGEST
        and gm_truncated.payload == b"\x01")
    failures += not step(
        "110 cs_role_suggest_open answers 1 and cs_role_suggest refuses empty, "
        "blank or truncated string pairs with status 1",
        gm_code == 1 and gm_open == (1, True) and gm_invalid_ok,
        f"code={gm_code} open={gm_open} empty={gm_empty.cmd}/{gm_empty.payload!r} "
        f"emptyTitle={gm_empty_title.payload!r} "
        f"emptyContent={gm_empty_content.payload!r} "
        f"truncated={gm_truncated.payload!r}")

    feedback_title = "联系GM反馈".encode()
    feedback_content = "110 feedback test".encode()
    gm_first = role_suggest(gm, feedback_title, feedback_content)
    failures += not step(
        "110 cs_role_suggest accepts a title/content pair with status 0",
        gm_first == (0, True),
        f"first={gm_first}")

    gm_repeat = role_suggest(gm, b"second title", b"second content")
    failures += not step(
        "110 a second cs_role_suggest inside the 600s window is refused with "
        "status 1",
        gm_repeat == (1, True),
        f"repeat={gm_repeat}")
    gm.close()

    # 111 家园收尾 (M33, schema v51): the seven 0x5145..0x515a commands. Run
    # on a fresh role so the 7 own tasks / 5 bounties start from the server's
    # seed and the 家园点 wallet starts at 0. Each mutation must be saved before
    # the reply; the protocol slice checks the frames and the derived state.
    hm = Client(port)
    hm.call(CMD_VERSION)
    hm_name_text = account + "hm33"
    hm_name = hm_name_text.encode()
    hm_login = Reader(hm.call(CMD_LOGIN, struct.pack(">H", len(hm_name)) + hm_name).payload)
    hm_code = hm_login.u16()
    hm_login.u8(); hm_login.u8(); hm_login.u8(); hm_login.string()
    hm_uid = hm_login.u64()
    hm_role_name = hm_login.string()
    drain_pushes(hm)
    hm_snap0 = role_snapshot(hm)

    ginfo = Reader(hm.call(CMD_GER_INFO).payload)
    ginfo.u16(); ginfo.u16()
    hm_ger_rows = [read_ger_record(ginfo) for _ in range(ginfo.u16())]
    hm_ger_uid = hm_ger_rows[0]["ger_id"]

    def hm_ger_total() -> int:
        rr = Reader(hm.call(CMD_GER_INFO).payload)
        rr.u16(); rr.u16()
        return rr.u16()

    own_rows, own_done = home_task_info(hm)
    bounty_rows0, accept0, accept_max0, bounty_done = home_bounty_info(hm)
    failures += not step(
        "cs_home_task_info lists 7 own tasks and cs_home_bounty_task_info lists "
        "5 bounties with accept 0/3 and role field 51 point 0",
        hm_code == 1 and own_done and bounty_done and hm_snap0["consumed"]
        and hm_snap0["homeland_point"] == 0
        and [row["template_id"] for row in own_rows] == list(range(101, 108))
        and [row["quality"] for row in own_rows] == list(range(1, 8))
        and all(row["state"] == 1 and row["target_num"] == 3
                and len(row["targets"]) == 3 and len(row["ger_types"]) == 3
                and len(row["ger_qualities"]) == 3 and len(row["ger_levels"]) == 3
                and row["role_id"] == hm_uid and row["owner_role_id"] == hm_uid
                and row["point"] > 0 and row["owner_name"] != ""
                for row in own_rows)
        and [row["template_id"] for row in bounty_rows0] == list(range(201, 206))
        and all(row["state"] == 3 and row["timeout"] > 0
                and row["role_id"] == row["owner_role_id"]
                and row["owner_role_id"] != hm_uid
                for row in bounty_rows0)
        and accept0 == 0 and accept_max0 == 3,
        f"code={hm_code} own={len(own_rows)}/{own_done} "
        f"templates={[row['template_id'] for row in own_rows]} "
        f"bounty={len(bounty_rows0)}/{bounty_done} accept={accept0}/{accept_max0} "
        f"point={hm_snap0.get('homeland_point')}")

    # Own task: op 1 start (state 2) selects three spirit uids; op 3 stop
    # returns it to state 1 with assignee=owner and clears the uids; op 2 is
    # the 悬赏 action and rejects state 2.
    own_start = home_task_operate(hm, 1, 101, own_rows[0]["role_id"],
                                 [hm_ger_uid, hm_ger_uid, hm_ger_uid])
    own_start_push = next((p for p in hm.pushes
                           if p.cmd == SC_HOME_TASK_INFO), None)
    hm.pushes.clear()
    own_push_rows1, own_push_done1 = (
        parse_home_task_info(own_start_push.payload)
        if own_start_push is not None else ([], False))
    own_rows1, own_done1 = home_task_info(hm)
    own_post_during = home_task_operate(hm, 2, 101, hm_uid, [])
    own_stop = home_task_operate(hm, 3, 101, hm_uid, [])
    own_stop_push = next((p for p in hm.pushes
                          if p.cmd == SC_HOME_TASK_INFO), None)
    hm.pushes.clear()
    own_push_rows2, own_push_done2 = (
        parse_home_task_info(own_stop_push.payload)
        if own_stop_push is not None else ([], False))
    own_rows2, own_done2 = home_task_info(hm)
    failures += not step(
        "cs_home_task_operate starts an own task (u8,u32,u16,u64xN,u32 wire), "
        "rejects 悬赏 while state 2, stops back to state 1 and pre-pushes 0x514c",
        own_start == 1 and own_done1 and own_rows1[0]["state"] == 2
        and own_rows1[0]["role_id"] == hm_uid
        and own_rows1[0]["timeout"] > 0
        and own_rows1[0]["ger_uids"] == [hm_ger_uid] * 3
        and own_push_done1 and len(own_push_rows1) == 7
        and own_push_rows1[0]["state"] == 2
        and own_push_rows1[0]["ger_uids"] == [hm_ger_uid] * 3
        and own_post_during == 2
        and own_stop == 1 and own_done2 and own_rows2[0]["state"] == 1
        and own_rows2[0]["role_id"] == own_rows[0]["owner_role_id"]
        and own_rows2[0]["timeout"] == 0 and own_rows2[0]["ger_uids"] == []
        and own_push_done2 and len(own_push_rows2) == 7
        and own_push_rows2[0]["state"] == 1
        and own_push_rows2[0]["ger_uids"] == [],
        f"start={own_start} row={own_rows1[0] if own_rows1 else None} "
        f"push1={own_push_rows1[0] if own_push_rows1 else None} "
        f"post_during={own_post_during} "
        f"stop={own_stop} back={own_rows2[0] if own_rows2 else None} "
        f"push2={own_push_rows2[0] if own_push_rows2 else None}")

    # Own task op 2 is 悬赏上架: state 1 -> state 3, assignee=self, timeout set,
    # clears selected gers, pre-pushes 0x514c and does NOT award 家园点.
    own2_post = home_task_operate(hm, 2, 102, hm_uid, [])
    own2_task_push = next((p for p in hm.pushes
                           if p.cmd == SC_HOME_TASK_INFO), None)
    own2_push_rows, own2_push_done = (
        parse_home_task_info(own2_task_push.payload)
        if own2_task_push is not None else ([], False))
    own2_point_push = [Reader(p.payload).u32() for p in hm.pushes
                       if p.cmd == SC_ROLE_UPDATE_HOMELAND]
    hm.pushes.clear()
    own_rows3, own_done3 = home_task_info(hm)
    hm_snap_own = role_snapshot(hm)
    own_start_posted = home_task_operate(hm, 1, 102, hm_uid, [hm_ger_uid] * 3)
    hm.pushes.clear()
    failures += not step(
        "cs_home_task_operate op 2 posts an own task as 悬赏 (state 3), "
        "pre-pushes 0x514c and leaves 家园点 at 0",
        own2_post == 1 and own_done3 and own_rows3[1]["state"] == 3
        and own_rows3[1]["role_id"] == hm_uid
        and own_rows3[1]["timeout"] > 0
        and own_rows3[1]["ger_uids"] == []
        and own2_push_done and len(own2_push_rows) == 7
        and own2_push_rows[1]["state"] == 3
        and own2_push_rows[1]["timeout"] > 0
        and own2_point_push == []
        and hm_snap_own["homeland_point"] == hm_snap0["homeland_point"]
        and own_start_posted == 2,
        f"post={own2_post} row={own_rows3[1] if len(own_rows3) > 1 else None} "
        f"push={own2_push_rows[1] if len(own2_push_rows) > 1 else None} "
        f"point_push={own2_point_push} point={hm_snap_own.get('homeland_point')} "
        f"start_posted={own_start_posted}")

    # Bounty: three concurrent accepts (state 4), the fourth is status 6
    # (accept max); stop returns the accepted bounty to state 3 and frees a slot.
    started = [home_task_operate(hm, 1, row["template_id"], row["owner_role_id"],
                                 [hm_ger_uid] * 3)
               for row in bounty_rows0[:3]]
    b1, acc1, _, bdone1 = home_bounty_info(hm)
    fourth = home_task_operate(hm, 1, bounty_rows0[3]["template_id"],
                               bounty_rows0[3]["owner_role_id"], [hm_ger_uid] * 3)
    stop203 = home_task_operate(hm, 3, 203, b1[2]["role_id"], [])
    b2, acc2, _, bdone2 = home_bounty_info(hm)
    start204 = home_task_operate(hm, 1, 204, bounty_rows0[3]["owner_role_id"],
                                 [hm_ger_uid] * 3)
    b3, acc3, _, bdone3 = home_bounty_info(hm)
    failures += not step(
        "cs_home_bounty_task_info accepts three bounties as state 4, answers 6 "
        "at the accept cap and freeing one lets the next start",
        started == [1, 1, 1] and bdone1 and acc1 == 3
        and all(row["state"] == 4 and row["role_id"] == hm_uid
                and row["timeout"] > 0 for row in b1[:3])
        and fourth == 6 and stop203 == 1 and bdone2 and acc2 == 2
        and b2[2]["state"] == 3
        and b2[2]["role_id"] == b2[2]["owner_role_id"]
        and b2[2]["timeout"] > 0
        and start204 == 1 and bdone3 and acc3 == 3
        and b3[3]["state"] == 4 and b3[3]["role_id"] == hm_uid,
        f"started={started} acc1={acc1} fourth={fourth} stop203={stop203} "
        f"acc2={acc2} start204={start204} acc3={acc3} "
        f"states={[r['state'] for r in b3]}")

    # op 2 only posts own state-1 tasks; accepted bounties reject it. op 3 only
    # stops state 2 own tasks or accepted state 4 bounties, not a posted state 3.
    hm.pushes.clear()
    commit_bounty = home_task_operate(hm, 2, 201, hm_uid, [])
    stop_own_posted = home_task_operate(hm, 3, 102, hm_uid, [])
    hm.call(CMD_VERSION)
    point_pushes = [Reader(payload.payload).u32() for payload in hm.pushes
                    if payload.cmd == SC_ROLE_UPDATE_HOMELAND]
    b4, acc4, _, bdone4 = home_bounty_info(hm)
    hm_snap_tasks = role_snapshot(hm)
    failures += not step(
        "cs_home_task_operate rejects 悬赏 on bounties and stop on posted own "
        "tasks, and settlement waits for the timer (no 0x279f yet)",
        commit_bounty == 2 and stop_own_posted == 2 and bdone4 and acc4 == 3
        and [row["state"] for row in b4] == [4, 4, 3, 4, 3]
        and point_pushes == []
        and hm_snap_tasks["homeland_point"] == hm_snap0["homeland_point"],
        f"commit_bounty={commit_bounty} stop_posted={stop_own_posted} "
        f"acc4={acc4} states={[r['state'] for r in b4]} pushes={point_pushes} "
        f"point={hm_snap_tasks['homeland_point']}")

    # cs_home_up_stage 0x5145: gates stage 1 by building types 1..3 at level 10
    # and item 20045=990000 (or the same amount of 家园点). Fail first, buy the
    # levels with gold mail, then fund 20045 mail and consume the item wallet.
    up_fail0 = home_up_stage(hm)
    up_fail_point = role_snapshot(hm)["homeland_point"]
    for _ in range(14):
        mail_grant(hm, MAIL_BOX, MAIL_TID, "home build gold", 20007, 60000)
    mail_draw_all(hm)
    build_results = []
    for build_type in (1, 2, 3):
        for _ in range(10):
            rr = Reader(hm.call(CMD_HOME_BUILD, struct.pack(">I", build_type)).payload)
            res = rr.u8()
            if res == 1:
                for _ in range(rr.u16()):
                    rr.u32(); rr.u32(); rr.u32()
            build_results.append(res)
    mail_grant(hm, MAIL_BOX, MAIL_TID, "home stage item", 20045, 990000)
    mail_draw_all(hm)
    bag_before_up = dict(bag_items(hm))
    hm.pushes.clear()
    up_status = home_up_stage(hm)
    hm.call(CMD_VERSION)
    stage_push = next((p for p in hm.pushes if p.cmd == SC_HOME_INFO), None)
    stage_push_point = [Reader(p.payload).u32() for p in hm.pushes
                        if p.cmd == SC_ROLE_UPDATE_HOMELAND]
    bag_after_up = dict(bag_items(hm))
    stage_after, builds_after, win_rate_after, stage_done = read_home_info(
        Reader(hm.call(CMD_HOME_INFO).payload))
    point_after_up = role_snapshot(hm)["homeland_point"]
    up_fail1 = home_up_stage(hm)
    point_after_fail1 = role_snapshot(hm)["homeland_point"]
    pushed_stage = None
    if stage_push is not None:
        pr = Reader(stage_push.payload)
        pushed_stage = (pr.u8(), pr.pos <= len(pr.data))
    failures += not step(
        "cs_home_up_stage refuses unmet gates, consumes 990000 家园物资 (20045) "
        "at stage 1, pushes sc_home_info and reaches stage 2",
        up_fail0 == 2 and up_fail_point == hm_snap0["homeland_point"]
        and build_results == [1] * 30
        and up_status == 1 and stage_push is not None
        and pushed_stage is not None and pushed_stage[0] == 2
        and stage_push_point == []
        and bag_before_up.get(20045, 0) >= 990000
        and bag_after_up.get(20045, 0) == bag_before_up.get(20045, 0) - 990000
        and stage_done and stage_after == 2
        and all(next(b for b in builds_after if b["type"] == t)["level"] == 10
                for t in (1, 2, 3))
        and point_after_up == hm_snap0["homeland_point"]
        and up_fail1 == 2 and point_after_fail1 == point_after_up,
        f"fail0={up_fail0} builds={set(build_results)} up={up_status} "
        f"push={pushed_stage} point_push={stage_push_point} "
        f"bag45={bag_before_up.get(20045, 0)}->{bag_after_up.get(20045, 0)} "
        f"stage={stage_after}/{stage_done} point={point_after_up} "
        f"fail1={up_fail1}/{point_after_fail1}")

    # Cirrus info/fight: flag 0 = own list; the eight rows carry XML levels and
    # flattened rewards. Fight answers status 1 + echo u16 + fight block and
    # marks isWin 1 so the client's 0x5155 handler refreshes the list.
    cirrus_flag, cirrus_rows, cirrus_done = home_cirrus_info(hm, 0)
    fight_status, fight_block, fight_done = home_cirrus_fight(hm, 1)
    cirrus_flag1, cirrus_rows1, cirrus_done1 = home_cirrus_info(hm, 0)
    row1 = cirrus_rows[0] if cirrus_rows else {}
    failures += not step(
        "cs_home_cirrus_info exposes eight XML rows and cs_home_cirrus_fight "
        "starts index 1 and sets isWin 1",
        cirrus_flag == 0 and cirrus_done and len(cirrus_rows) == 8
        and [row["cirrus_index"] for row in cirrus_rows] == list(range(1, 9))
        and all(row["is_win"] == 0 and row["timestamp"] == 0 and row["ger_id"] == 0
                and row["cost_type"] == 0 for row in cirrus_rows)
        and row1.get("need_role_level") == 55 and row1.get("need_cirrus_level") == 1
        and row1.get("need_tili", 0) > 0 and row1.get("need_gold", 0) > 0
        and row1.get("ger_type") in (7029, 7019, 7059, 7049, 7039, 7089)
        and row1.get("reward", {}).get("gold") == 100
        and len(row1.get("reward", {}).get("items", [])) == 10
        and len(row1.get("reward", {}).get("gers", [])) == 2
        and fight_status == 1 and fight_done and fight_block is not None
        and len(fight_block["fighters"]) >= 2 and len(fight_block["actions"]) > 0
        and fight_block["win"] in (0, 1)
        and cirrus_done1 and cirrus_rows1[0]["is_win"] == 1
        and cirrus_rows1[0]["timestamp"] == 0
        and cirrus_rows1[0]["ger_id"] == 0,
        f"info={cirrus_flag}/{len(cirrus_rows)}/{cirrus_done} row1={row1} "
        f"fight={fight_status}/{fight_done} times={fight_block and [len(fight_block['actions'])]} "
        f"rows1={cirrus_rows1[0] if cirrus_rows1 else None}")

    # op 1 (TiLi) starts production, takes needTiLi energy and shows a timer;
    # op 3 claims the row's reward (diamond + items + gers) and sets isWin 3.
    need_tili = cirrus_rows1[0]["need_tili"]
    hm_snap_before_op = role_snapshot(hm)
    drain_pushes(hm)  # drop the 0x2782 that follows cs_role_info
    op_tili = home_cirrus_operate(hm, 1, 1, hm_ger_uid)
    hm.call(CMD_VERSION)
    energy_push = next((p for p in hm.pushes if p.cmd == 0x2782), None)
    hm_snap_after_op = role_snapshot(hm)
    _, cirrus_rows2, cirrus_done2 = home_cirrus_info(hm, 0)
    bag_before_claim = dict(bag_items(hm))
    gers_before_claim = hm_ger_total()
    hm.pushes.clear()
    claim_status = home_cirrus_operate(hm, 3, 1, hm_ger_uid)
    hm.call(CMD_VERSION)
    new_gers = ger_adds(hm)
    claim_point_pushes = [Reader(p.payload).u32() for p in hm.pushes
                          if p.cmd == SC_ROLE_UPDATE_HOMELAND]
    bag_after_claim = dict(bag_items(hm))
    hm_snap_claim = role_snapshot(hm)
    gers_after_claim = hm_ger_total()
    _, cirrus_rows3, cirrus_done3 = home_cirrus_info(hm, 0)
    claim_again = home_cirrus_operate(hm, 3, 1, hm_ger_uid)
    expected_bag = dict(bag_before_claim)
    for item in cirrus_rows2[0]["reward"]["items"]:
        expected_bag[item["type_id"]] = expected_bag.get(item["type_id"], 0) + item["num"]
    failures += not step(
        "cs_home_cirrus_operate op 1 spends TiLi and op 3 claims the row reward "
        "(diamond/items/gers) and isWin 3",
        op_tili == 1 and hm_snap_after_op["energy"] == hm_snap_before_op["energy"] - need_tili
        and energy_push is not None and Reader(energy_push.payload).u16() == hm_snap_after_op["energy"]
        and cirrus_done2 and cirrus_rows2[0]["is_win"] == 1
        and cirrus_rows2[0]["timestamp"] > 0
        and cirrus_rows2[0]["cost_type"] == 1
        and cirrus_rows2[0]["ger_id"] == hm_ger_uid
        and claim_status == 1 and claim_point_pushes == []
        and hm_snap_claim["gold"] == hm_snap_after_op["gold"] + cirrus_rows2[0]["reward"]["gold"]
        and bag_after_claim == expected_bag
        and gers_after_claim == gers_before_claim + len(cirrus_rows2[0]["reward"]["gers"])
        and [g["type_id"] for g in new_gers]
        == [r["type_id"] for r in cirrus_rows2[0]["reward"]["gers"]]
        and cirrus_done3 and cirrus_rows3[0]["is_win"] == 3
        and cirrus_rows3[0]["timestamp"] == 0 and cirrus_rows3[0]["ger_id"] == 0
        and claim_again == 2,
        f"op1={op_tili} energy={hm_snap_before_op['energy']}->{hm_snap_after_op['energy']} "
        f"epush={None if energy_push is None else Reader(energy_push.payload).u16()} "
        f"row2={cirrus_rows2[0] if cirrus_rows2 else None} claim={claim_status} "
        f"ppush={claim_point_pushes} "
        f"gold={hm_snap_after_op['gold']}->{hm_snap_claim['gold']} "
        f"bag_ok={bag_after_claim == expected_bag} "
        f"bag={bag_before_claim}->{bag_after_claim} expected={expected_bag} "
        f"gers={gers_before_claim}->{gers_after_claim} new={[g['type_id'] for g in new_gers]} "
        f"row3={cirrus_rows3[0] if cirrus_rows3 else None} done3={cirrus_done3} again={claim_again}")

    # Fight index 2: op 2 (diamond/gold) first refuses with 3 when diamonds are
    # short, then pays needGold diamonds and saves costType 2.
    fight2_status, fight2_block, fight2_done = home_cirrus_fight(hm, 2)
    _, cirrus_rows4, _ = home_cirrus_info(hm, 0)
    need_gold = cirrus_rows4[1]["need_gold"]
    op_gold_short = home_cirrus_operate(hm, 2, 2, hm_ger_uid)
    mail_grant(hm, MAIL_BOX, MAIL_TID, "cirrus diamonds", 20008, 5000)
    mail_draw_all(hm)
    hm_snap_before_gold = role_snapshot(hm)
    drain_pushes(hm)
    op_gold = home_cirrus_operate(hm, 2, 2, hm_ger_uid)
    hm.call(CMD_VERSION)
    gold_push = next((p for p in hm.pushes if p.cmd == 0x277F), None)
    hm_snap_after_gold = role_snapshot(hm)
    _, cirrus_rows5, cirrus_done5 = home_cirrus_info(hm, 0)
    failures += not step(
        "cs_home_cirrus_operate op 2 refuses when diamonds < needGold and "
        "spends diamonds when funded",
        fight2_status == 1 and fight2_done and fight2_block is not None
        and cirrus_rows4[1]["is_win"] == 1 and op_gold_short == 3
        and op_gold == 1
        and hm_snap_after_gold["gold"] == hm_snap_before_gold["gold"] - need_gold
        and gold_push is not None
        and Reader(gold_push.payload).u32() == hm_snap_after_gold["gold"]
        and cirrus_done5 and cirrus_rows5[1]["is_win"] == 1
        and cirrus_rows5[1]["timestamp"] > 0
        and cirrus_rows5[1]["cost_type"] == 2
        and cirrus_rows5[1]["ger_id"] == hm_ger_uid,
        f"fight2={fight2_status}/{fight2_done} needGold={need_gold} "
        f"short={op_gold_short} op2={op_gold} "
        f"diamond={hm_snap_before_gold['gold']}->{hm_snap_after_gold['gold']} "
        f"row={cirrus_rows5[1] if len(cirrus_rows5) > 1 else None}")

    # cs_home_exchange: 100 points per unit, both counts add up; invalid and
    # insufficient requests answer 2. The timed settlement that funds a
    # successful exchange is exercised in persistence_check phase 63.
    hm_snap_ex0 = role_snapshot(hm)
    bag_before_ex = dict(bag_items(hm))
    hm.pushes.clear()
    ex_invalid = home_exchange(hm, 1001, 0)
    ex_zero = home_exchange(hm, 0, 0)
    ex_short = home_exchange(hm, 2, 3)
    hm.call(CMD_VERSION)
    ex_point_pushes = [Reader(p.payload).u32() for p in hm.pushes
                       if p.cmd == SC_ROLE_UPDATE_HOMELAND]
    bag_after_ex = dict(bag_items(hm))
    hm_snap_ex1 = role_snapshot(hm)
    failures += not step(
        "cs_home_exchange rejects >1000, zero and insufficient point requests",
        ex_invalid == 2 and ex_zero == 2 and ex_short == 2
        and ex_point_pushes == []
        and hm_snap_ex1["homeland_point"] == hm_snap_ex0["homeland_point"]
        and bag_after_ex == bag_before_ex,
        f"point={hm_snap_ex0['homeland_point']} invalid={ex_invalid} "
        f"zero={ex_zero} short={ex_short} pushes={ex_point_pushes} "
        f"bag={bag_before_ex.get(20045, 0)}->{bag_after_ex.get(20045, 0)}")

    hm.close()

    # 114 成就 (xml/task type 3, PM_LayerAchievementWnd): the client's 个人成就
    # tab reuses cs_task_get_info/cs_task_operate and the six-list cache, so this
    # runs on a fresh role to check the condition evaluation and the new 0x4E8C
    # type-3 push. 2002 (竞技场名次达到 N) is already met at the default ladder
    # rank 2000, 2001 follows FightPowerOf, 2005 reports the single fielded
    # spirit, and conditions the server does not model stay at (2, 0).
    ach = Client(port)
    ach.call(CMD_VERSION)
    ach_name = (account + "ach114").encode()
    ach_login = Reader(ach.call(CMD_LOGIN,
                                struct.pack(">H", len(ach_name)) + ach_name).payload)
    ach_code = ach_login.u16()
    ach_login.u8(); ach_login.u8(); ach_login.u8(); ach_login.string()
    ach_login.u64(); ach_login.string()
    drain_pushes(ach)
    ach_ger_reader = Reader(ach.call(CMD_GER_INFO).payload)
    ach_ger_reader.u16(); ach_ger_reader.u16()
    ach_gers = [read_ger_record(ach_ger_reader)
                for _ in range(ach_ger_reader.u16())]
    ach_power = ach_gers[0]["fight_power"] if ach_gers else 0
    tasks_114 = task_table()
    ach_info, ach_info_ok = task_info(ach)
    ach_rows = {tid: (status, value) for section in ach_info
                for tid, status, value in section}
    ach_noon_ids = sorted(tid for tid, row in tasks_114.items()
                          if row["type"] == 3 and row["condition"][0] == 2203)
    ach_night_ids = sorted(tid for tid, row in tasks_114.items()
                           if row["type"] == 3 and row["condition"][0] == 2202)
    ach_pushes_after_info = [p for p in ach.pushes
                             if p.cmd == CMD_TASK_NOTIFY_CHANGE]
    failures += not step(
        "成就 tab reuses cs_task_get_info and reports the 114 conditions honestly",
        ach_code == 1 and ach_info_ok
        and len(ach_info[2]) == sum(1 for row in tasks_114.values()
                                    if row["type"] == 3)
        and ach_rows.get(20031) == ((3 if ach_power >= 5000 else 2),
                                    min(ach_power, 5000))
        and ach_rows.get(20059) == (3, 2000)
        and ach_rows.get(20060) == (2, 0)
        and ach_rows.get(20040) == (2, 1)
        and ach_rows.get(20044) == (2, 0)
        and ach_rows.get(20056) == (2, 0)
        and ach_rows.get(20049) == (2, 0)
        and ach_rows.get(20180) == (2, 0)
        and len(ach_noon_ids) == 7 and len(ach_night_ids) == 7
        and all(ach_rows.get(tid) == (2, 0)
                for tid in ach_noon_ids + ach_night_ids)
        and ach_pushes_after_info == [],
        f"code={ach_code} consumed={ach_info_ok} "
        f"rows={len(ach_info[2] if len(ach_info) > 2 else [])} power={ach_power} "
        f"20031={ach_rows.get(20031)} 20059={ach_rows.get(20059)} "
        f"20040={ach_rows.get(20040)} pushes={len(ach_pushes_after_info)}")

    # Clearing chapter 1001 makes 20085 (104 通关第1章) claimable; the handler's
    # save is followed by a type-3 0x4E8C row. A later battle must not push the
    # same status-3 row again, or updateTask would replay the 成就完成 popup.
    def ach_notify_frames(cli: "Client") -> list[tuple[int, dict, list, bool]]:
        cli.call(CMD_VERSION)  # flush pushes queued behind the reply
        out = []
        for push in cli.pushes:
            if push.cmd != CMD_TASK_NOTIFY_CHANGE:
                continue
            r = Reader(push.payload)
            kind = r.u8()
            rows = {r.u32(): (r.u8(), r.u32()) for _ in range(r.u16())}
            removed = [r.u32() for _ in range(r.u16())]
            out.append((kind, rows, removed, r.pos == len(r.data)))
        return out

    ach.pushes.clear()
    ach_f1 = challenge(ach, 1, DUNGEON_1)
    if ach_f1["win"] == 0:
        ach_f1 = challenge(ach, 1, DUNGEON_1)
    ach_f2 = challenge(ach, 1, DUNGEON_2)
    if ach_f2["win"] == 0:
        ach_f2 = challenge(ach, 1, DUNGEON_2)
    ach_clear_frames = ach_notify_frames(ach)
    ach_clear_type3 = [frame for frame in ach_clear_frames if frame[0] == 3]
    ach.pushes.clear()
    challenge(ach, 1, DUNGEON_1)
    ach_repeat_frames = ach_notify_frames(ach)
    ach_repeat_20085 = [frame for frame in ach_repeat_frames if frame[0] == 3
                        and 20085 in frame[1]]
    failures += not step(
        "clearing chapter 1001 pushes achievement 20085 once via 0x4E8C type 3",
        ach_f1["win"] == 1 and ach_f2["win"] == 1
        and len(ach_clear_type3) == 1
        and ach_clear_type3[0][1] == {20085: (3, 1)}
        and ach_clear_type3[0][2] == [] and ach_clear_type3[0][3]
        and ach_repeat_20085 == [],
        f"wins={ach_f1['win']}/{ach_f2['win']} frames={ach_clear_frames} "
        f"repeat={ach_repeat_frames}")

    # 20059 (竞技场名次达到 2000) claims through the same cs_task_operate and pays
    # its xml/task row; a second request refuses with status 4 and no rewards.
    ach_claim = task_operate(ach, 2, 20059)
    ach_claim_repeat = task_operate(ach, 2, 20059)
    ach_info_after, ach_after_ok = task_info(ach)
    ach_rows_after = {tid: (status, value) for section in ach_info_after
                      for tid, status, value in section}
    want_ach_rewards = task_wire_rewards(tasks_114[20059]["rewards"])
    failures += not step(
        "成就 20059 claims once and answers 4 with its xml/task rewards",
        ach_claim["type"] == tasks_114[20059]["type"]
        and ach_claim["task_id"] == 20059 and ach_claim["status"] == 4
        and ach_claim["trailing"] == 0
        and [(kind, value) for kind, value, _ in ach_claim["rewards"]]
        == want_ach_rewards
        and ach_claim_repeat["status"] == 4
        and ach_claim_repeat["rewards"] == []
        and ach_claim_repeat["trailing"] == 0
        and ach_after_ok and ach_rows_after.get(20059) == (4, 2000)
        and ach_rows_after.get(20085) == (3, 1),
        f"claim={ach_claim} repeat={ach_claim_repeat} "
        f"want={want_ach_rewards} rows={ach_rows_after.get(20059)}/"
        f"{ach_rows_after.get(20085)} consumed={ach_after_ok}")

    ach.close()

    # 查看他人信息 (M35). TK_TeamData sends (roleID, serverID, flag) and answers
    # through TK_DataTeamCompare::read (offline target loaded from SQLite via
    # ResolveHomeRole); PM_SpriteKingInterface/TK_TeamData 0x28CA opens
    # PM_LayerRoleCompare through PM_RoleCompareDataMgr::Read. Both detail
    # parsers read more sections than protocol.yaml lists, so parse the whole
    # frame and assert it is consumed exactly.
    # M36 王者争霸基础帧: open/close ack, empty season info, replay reload ack.
    oc_open = race2_openclose(client, 1)
    oc_close = race2_openclose(client, 0)
    oc_reject = race2_openclose(client, 2)
    r2_info = race2_info(client)
    r2_rec = race2_get_fight_rec(client, 0x1020304)
    r2_ok = (oc_open == (0x3486, b"\x01")
             and oc_close == (0x3486, b"\x00")
             and oc_reject == (0x3486, b"\x01")
             and r2_info["cmd"] == 0x3482 and r2_info["size"] == 11
             and r2_info["stage"] == 0 and r2_info["groups"] == 0
             and r2_info["signup"] == 0 and r2_info["stage_flag"] == 0
             and r2_info["fighters"] == 0 and r2_info["last_replay"] == 0
             and r2_info["consumed"]
             and r2_rec == (0x3497, b""))
    failures += not step(
        "0x3485/0x3481/0x3496 race2 openclose echoes, info is the exact "
        "11-byte empty season and get_fight_rec acks with empty 0x3497",
        r2_ok,
        f"oc={oc_open}/{oc_close}/{oc_reject} info={r2_info} rec={r2_rec}")

    viewer = login_extra(account + "_vo")
    drain_pushes(viewer)
    view_target_id = role_id
    view_snap = role_snapshot(client)
    view_gers, view_gers_ok = read_gers(client)
    view_want_gers = view_gers[:8]
    view_power = view_want_gers[0]["fight_power"] if view_want_gers else 0
    viewer_gers, viewer_gers_ok = read_gers(viewer)

    def read_view_team(cli: "Client", cmd: int, target_id: int) -> dict:
        payload = (struct.pack(">IHB", target_id, 0, 0)
                   if cmd == CMD_GER_VIEW_OTHER else struct.pack(">I", target_id))
        response = cli.call(cmd, payload)
        r = Reader(response.payload)
        out = {"cmd": response.cmd, "role_id": r.u32(), "name": r.string(),
               "level": r.u16(), "power": r.u128(), "count": r.u16()}
        out["gers"] = [read_ger_record(r) for _ in range(out["count"])]
        swaps = r.u16()
        out["swaps"] = [(r.u64(), r.u8()) for _ in range(swaps)]
        out["consumed"] = r.pos == len(r.data)
        return out

    def read_view_detail(cli: "Client", target_id: int) -> dict:
        response = cli.call(CMD_GER_VIEW_OTHER_DTL,
                            struct.pack(">IHB", target_id, 0, 0))
        r = Reader(response.payload)
        out = {"cmd": response.cmd, "role_id": r.u32(), "name": r.string(),
               "sex": r.u8(), "level": r.u16(), "power": r.u128()}
        count = r.u16()
        out["gers"] = [read_ger_record(r) for _ in range(count)]
        out["equips"] = r.u16()
        if out["equips"]:
            for _ in range(out["equips"]):
                r.u64(); r.u16(); r.u16(); r.u8(); r.u64(); r.u8()
                r.u32(); r.u32(); r.u8(); r.u8(); r.u8(); r.u16()
                attrs = r.u16()
                for _ in range(attrs):
                    r.u8(); r.u8(); r.u32()
                r.u16(); r.u16(); r.u64()
        out["swaps"] = r.u16()
        out["lieutenants"] = r.u16()
        out["scalars"] = (r.u32(), r.u8(), r.u32(), r.u32(), r.u32())
        out["crystal_rows"] = r.u16()
        out["online_rows"] = r.u16()
        out["consumed"] = r.pos == len(r.data)
        return out

    view_missing = 0x7FFFFFF1
    v_ger = read_view_team(viewer, CMD_GER_VIEW_OTHER, view_target_id)
    v_team = read_view_team(viewer, CMD_TEAM_VIEW_OTHER, view_target_id)
    v_missing = read_view_team(viewer, CMD_GER_VIEW_OTHER, view_missing)
    v_self = read_view_team(viewer, CMD_GER_VIEW_OTHER, viewer.role_uid)
    v_dtl = read_view_detail(viewer, view_target_id)
    v_dtl_missing = read_view_detail(viewer, view_missing)
    v_team_dtl = viewer.call(CMD_TEAM_VIEW_OTHER_DTL,
                             struct.pack(">I", view_target_id))
    team_ok = (v_ger["cmd"] == 0x28B4 and v_team["cmd"] == 0x34D8
               and v_ger["role_id"] == view_target_id
               and v_ger["name"] == view_snap["name"]
               and v_ger["level"] == view_snap["level"]
               and v_ger["power"] == view_power
               and v_ger["count"] == len(view_want_gers)
               and v_ger["gers"] == view_want_gers
               and v_ger["swaps"] == [] and v_ger["consumed"]
               and v_team["role_id"] == v_ger["role_id"]
               and v_team["name"] == v_ger["name"]
               and v_team["level"] == v_ger["level"]
               and v_team["power"] == v_ger["power"]
               and v_team["gers"] == v_ger["gers"]
               and v_team["swaps"] == [] and v_team["consumed"])
    missing_ok = (v_missing["cmd"] == 0x28B4
                  and v_missing["role_id"] == view_missing
                  and v_missing["name"] == "" and v_missing["level"] == 0
                  and v_missing["power"] == 0 and v_missing["count"] == 0
                  and v_missing["swaps"] == [] and v_missing["consumed"])
    self_ok = (v_self["role_id"] == viewer.role_uid
               and v_self["name"] == viewer.role_name
               and v_self["count"] == 1 and v_self["gers"] == viewer_gers
               and v_self["power"] == viewer_gers[0]["fight_power"]
               and v_self["swaps"] == [] and v_self["consumed"])
    failures += not step(
        "0x28B3/0x34D7 team compare returns the live target, self, an empty "
        "missing frame and 0x34D9 an empty body",
        view_gers_ok and viewer_gers_ok and team_ok and missing_ok and self_ok
        and v_team_dtl.cmd == 0x34DA and v_team_dtl.payload == b"",
        f"ger={v_ger['role_id']}/{v_ger['name']}/{v_ger['level']}/{v_ger['power']}/"
        f"{v_ger['count']} want={view_target_id}/{view_snap['name']}/"
        f"{view_snap['level']}/{view_power}/{len(view_want_gers)} "
        f"team_ok={team_ok} missing={v_missing} self={v_self['name']}/"
        f"{v_self['count']}/{self_ok} dtl={v_team_dtl.cmd}/{len(v_team_dtl.payload)}")

    dtl_ok = (v_dtl["cmd"] == 0x28CB and v_dtl["role_id"] == view_target_id
              and v_dtl["name"] == view_snap["name"] and v_dtl["sex"] == 1
              and v_dtl["level"] == view_snap["level"]
              and v_dtl["power"] == view_power
              and v_dtl["gers"] == view_want_gers
              and v_dtl["equips"] == 0 and v_dtl["swaps"] == 0
              and v_dtl["lieutenants"] == 0 and v_dtl["scalars"] == (0, 0, 0, 0, 0)
              and v_dtl["crystal_rows"] == 0 and v_dtl["online_rows"] == 0
              and v_dtl["consumed"])
    dtl_missing_ok = (v_dtl_missing["cmd"] == 0x28CB
                      and v_dtl_missing["role_id"] == view_missing
                      and v_dtl_missing["name"] == "" and v_dtl_missing["sex"] == 1
                      and v_dtl_missing["level"] == 0
                      and v_dtl_missing["power"] == 0
                      and v_dtl_missing["gers"] == []
                      and v_dtl_missing["equips"] == 0
                      and v_dtl_missing["swaps"] == 0
                      and v_dtl_missing["lieutenants"] == 0
                      and v_dtl_missing["scalars"] == (0, 0, 0, 0, 0)
                      and v_dtl_missing["crystal_rows"] == 0
                      and v_dtl_missing["online_rows"] == 0
                      and v_dtl_missing["consumed"])
    failures += not step(
        "0x28CA role compare detail carries the target trainer/gers and "
        "zero-fills unmodelled equip/crystal/online sections",
        dtl_ok and dtl_missing_ok,
        f"detail={v_dtl['role_id']}/{v_dtl['name']}/{v_dtl['level']}/"
        f"{v_dtl['power']}/{len(v_dtl['gers'])} equips={v_dtl['equips']} "
        f"swaps={v_dtl['swaps']} lieu={v_dtl['lieutenants']} "
        f"scalars={v_dtl['scalars']} crystal={v_dtl['crystal_rows']} "
        f"online={v_dtl['online_rows']} consumed={v_dtl['consumed']} "
        f"missing={v_dtl_missing['name']}/{v_dtl_missing['consumed']}")

    # M46f phase 2: 觉醒协议 on a fresh role. The level-1 starter (5020, star 5)
    # is regular class (slot 1 open, slot 2 needs star 10). Mail grants 金币,
    # 觉醒石 and one duplicate spirit, then cs_awake_ger 0x5079 activates slot 1,
    # recast 0x507B rolls two candidates for 6 觉醒石, exchange 0x507D applies
    # one, and cancel 0x5080 clears a second pending list.
    aw = login_extra(account + "_awake")
    drain_pushes(aw)

    def awake_gers() -> dict:
        rr = Reader(aw.call(CMD_GER_INFO).payload)
        rr.u16(); rr.u16()
        out = {}
        for _ in range(rr.u16()):
            uid = rr.u64(); type_id = rr.u16(); star = rr.u16(); rr.u16()
            rr.u64(); rr.u64(); rr.u128(); rr.u64(); rr.u64()
            rows = []
            for _ in range(rr.u16()):
                slot = rr.u8(); skill = rr.u32(); active = rr.u8()
                ids = tuple(rr.u32() for _ in range(rr.u16()))
                rows.append((slot, skill, active, ids))
            for _ in range(rr.u16()):
                rr.u8(); rr.u32(); rr.u32()
            rr.u32(); rr.u32(); rr.u8(); rr.u8(); rr.u64()
            for _ in range(rr.u16()):
                rr.u8(); rr.u8(); rr.u32()
            out[uid] = {"type_id": type_id, "star": star, "awake": rows}
        assert rr.pos == len(rr.data)
        return out

    def awake_item_count(item_id: int) -> int:
        return dict(bag_items(aw)).get(item_id, 0)

    aw_mid1 = mail_grant(aw, MAIL_BOX, MAIL_TID, "awake gold", 20007, 100000000)
    aw_mid2 = mail_grant(aw, MAIL_BOX, MAIL_TID, "awake stone", 20043, 1000)
    aw_mid3 = mail_grant(aw, MAIL_BOX, MAIL_TID, "awake dup", 0, 0, 5020, 1)
    aw_draws = [mail_draw(aw, mid) for mid in (aw_mid1, aw_mid2, aw_mid3)]
    drain_pushes(aw)
    aw_before = awake_gers()
    aw_starter = next(uid for uid, g in aw_before.items() if g["type_id"] == 5020)
    aw_dup = next(uid for uid, g in aw_before.items()
                  if g["type_id"] == 5020 and uid != aw_starter)
    aw_coin0 = role_snapshot(aw)["coin"]
    aw_act_r = Reader(aw.call(0x5079, struct.pack(">QB", aw_starter, 1)).payload)
    aw_act_status = aw_act_r.u8(); aw_skill = aw_act_r.u32()
    aw_act_uid = aw_act_r.u64(); aw_act_slot = aw_act_r.u8()
    aw_act_done = aw_act_r.pos == len(aw_act_r.data)
    aw_after = awake_gers()
    aw_slot2 = Reader(aw.call(0x5079, struct.pack(">QB", aw_starter, 2)).payload).u8()
    failures += not step(
        "0x5079 cs_awake_ger activates slot 1, consumes duplicate + 20M gold + "
        "200 stones and rejects star-gated slot 2",
        len(aw_before) == 2 and aw_draws == [1, 1, 1]
        and aw_act_status == 1 and aw_skill > 0 and aw_act_uid == aw_starter
        and aw_act_slot == 1 and aw_act_done
        and aw_after[aw_starter]["awake"] == [(1, aw_skill, 0, ())]
        and aw_dup not in aw_after and len(aw_after) == 1
        and role_snapshot(aw)["coin"] == aw_coin0 - 20000000
        and awake_item_count(20043) == 800 and aw_slot2 == 4,
        f"draws={aw_draws} gers={len(aw_before)}->{len(aw_after)} "
        f"status={aw_act_status} skill={aw_skill} uid={aw_act_uid}/{aw_act_slot} "
        f"done={aw_act_done} awake={aw_after.get(aw_starter)} "
        f"coin={aw_coin0}->{role_snapshot(aw)['coin']} "
        f"stones={awake_item_count(20043)} slot2={aw_slot2}")

    aw_recast_r = Reader(aw.call(
        0x507B, struct.pack(">QBB", aw_starter, 1, 2)).payload)
    aw_recast_status = aw_recast_r.u8(); aw_recast_n = aw_recast_r.u16()
    aw_recast_ids = tuple(aw_recast_r.u32() for _ in range(aw_recast_n))
    aw_recast_uid = aw_recast_r.u64(); aw_recast_slot = aw_recast_r.u8()
    aw_recast_done = aw_recast_r.pos == len(aw_recast_r.data)
    aw_pending = awake_gers()[aw_starter]["awake"]
    failures += not step(
        "0x507B cs_awake_recast_ger charges 3x2 stones and stores two distinct "
        "pending candidates alongside the active skill",
        aw_recast_status == 1 and aw_recast_n == 2 and len(set(aw_recast_ids)) == 2
        and all(x > 0 for x in aw_recast_ids)
        and aw_recast_uid == aw_starter and aw_recast_slot == 1 and aw_recast_done
        and aw_pending == [(1, aw_skill, 0, aw_recast_ids)]
        and awake_item_count(20043) == 794,
        f"status={aw_recast_status} n={aw_recast_n} ids={aw_recast_ids} "
        f"uid={aw_recast_uid}/{aw_recast_slot}/{aw_recast_done} "
        f"pending={aw_pending} stones={awake_item_count(20043)}")

    aw_bad_ex = Reader(aw.call(
        0x507D, struct.pack(">QBI", aw_starter, 1, 999999)).payload).u8()
    aw_chosen = aw_recast_ids[0] if aw_recast_ids[0] != aw_skill else aw_recast_ids[1]
    aw_ex_r = Reader(aw.call(
        0x507D, struct.pack(">QBI", aw_starter, 1, aw_chosen)).payload)
    aw_ex_status = aw_ex_r.u8(); aw_ex_uid = aw_ex_r.u64()
    aw_ex_slot = aw_ex_r.u8(); aw_ex_skill = aw_ex_r.u32()
    aw_ex_done = aw_ex_r.pos == len(aw_ex_r.data)
    aw_after_ex = awake_gers()[aw_starter]["awake"]
    aw_recast2_r = Reader(aw.call(
        0x507B, struct.pack(">QBB", aw_starter, 1, 1)).payload)
    aw_recast2_ok = (aw_recast2_r.u8() == 1 and aw_recast2_r.u16() == 1)
    aw_recast2_id = aw_recast2_r.u32() if aw_recast2_ok else 0
    aw_recast2_r.u64(); aw_recast2_r.u8()
    aw_cancel_r = Reader(aw.call(
        0x5080, struct.pack(">QB", aw_starter, 1)).payload)
    aw_cancel_status = aw_cancel_r.u8(); aw_cancel_uid = aw_cancel_r.u64()
    aw_cancel_slot = aw_cancel_r.u8(); aw_cancel_done = aw_cancel_r.pos == len(aw_cancel_r.data)
    aw_final = awake_gers()[aw_starter]["awake"]
    failures += not step(
        "0x507D exchanges to a pending candidate (rejecting non-candidates) and "
        "0x5080 cancels pending picks while keeping the active skill",
        aw_bad_ex == 4 and aw_ex_status == 1 and aw_ex_uid == aw_starter
        and aw_ex_slot == 1 and aw_ex_skill == aw_chosen and aw_ex_done
        and aw_after_ex == [(1, aw_chosen, 0, ())]
        and aw_recast2_ok and aw_recast2_id > 0 and aw_cancel_status == 1
        and aw_cancel_uid == aw_starter and aw_cancel_slot == 1 and aw_cancel_done
        and aw_final == [(1, aw_chosen, 0, ())],
        f"bad={aw_bad_ex} ex={aw_ex_status}/{aw_ex_uid}/{aw_ex_slot}/"
        f"{aw_ex_skill}/{aw_ex_done} after_ex={aw_after_ex} "
        f"recast2={aw_recast2_ok}/{aw_recast2_id} "
        f"cancel={aw_cancel_status}/{aw_cancel_uid}/{aw_cancel_slot}/"
        f"{aw_cancel_done} final={aw_final}")
    aw.close()

    # M46g 奖章协议: handbook/task/info/wear/trans/up/break/destroy/psionics.
    md = login_extra(account + "_medal")
    drain_pushes(md)

    def medal_handbook() -> tuple[int, list[tuple[int, int]]]:
        rr = Reader(md.call(0x4D5B).payload)
        comb_show = rr.u8()
        rows = [(rr.u32(), rr.u8()) for _ in range(rr.u16())]
        assert rr.pos == len(rr.data)
        return comb_show, rows

    def medal_infos() -> list[dict]:
        rr = Reader(md.call(0x4D59).payload)
        rows = []
        for _ in range(rr.u16()):
            row = {
                "uid": rr.u64(), "ger": rr.u64(), "slot": rr.u8(),
                "item": rr.u32(), "q": rr.u16(), "lvl": rr.u16(),
                "sub": rr.u16(), "kind": rr.u8(),
            }
            row["attrs"] = [(rr.u8(), rr.u64()) for _ in range(rr.u16())]
            row["skills"] = [rr.u32() for _ in range(rr.u16())]
            row["norm"] = [(rr.u8(), rr.u64()) for _ in range(rr.u16())]
            row["alpha"] = [(rr.u16(), rr.u64()) for _ in range(rr.u16())]
            rows.append(row)
        assert rr.pos == len(rr.data)
        return rows

    def medal_tasks() -> list[dict]:
        rr = Reader(md.call(0x4D5D).payload)
        rows = []
        for _ in range(rr.u16()):
            # p_medal_task: client checks need (+0x20) <= progress (+0x24)
            # before cs_medal_get and sc_medal_task_progress updates +0x24.
            row = {
                "id": rr.u32(), "type": rr.u8(), "need": rr.u32(),
                "prog": rr.u32(), "claimed": rr.u8(), "reward": rr.u32(),
                "extra": rr.u8(),
            }
            row["list"] = [rr.u64() for _ in range(rr.u16())]
            rows.append(row)
        assert rr.pos == len(rr.data)
        return rows

    def medal_psionics() -> tuple[list[int], list[tuple[int, list[int]]]]:
        rr = Reader(md.call(0x4D62).payload)
        active = [rr.u32() for _ in range(rr.u16())]
        inactive = []
        for _ in range(rr.u16()):
            cid = rr.u32()
            req = [rr.u32() for _ in range(rr.u16())]
            inactive.append((cid, req))
        assert rr.pos == len(rr.data)
        return active, inactive

    md_comb_show, md_handbook = medal_handbook()
    md_tasks0 = medal_tasks()
    md_bad_get = Reader(md.call(0x4D5F, struct.pack(">I", 999)).payload).u8()
    md_active_reply = md.call(0x4D64, struct.pack(">I", 43001))
    md_comb_show2, md_handbook2 = medal_handbook()
    md_active_seen = dict(md_handbook2)
    # Task rows derive from medal_handbook_list.condition: PM_LayerMedalRewardUnit
    # ::getTaskDesc renders text 80821000+type and type 4 resolves list[0]; the
    # four "活动获得" medals (43027..43030) are not task rows.
    md_task_expect = {
        1: (17, 888, 0), 2: (16, 50, 0), 3: (8, 50, 0), 4: (18, 1, 0),
        5: (17, 8888, 0), 6: (16, 200, 0), 7: (5, 200, 0), 8: (19, 1, 0),
        9: (21, 888, 0), 10: (4, 20, 21517), 11: (5, 1000, 0),
        12: (20, 1000, 0), 13: (21, 8888, 0), 14: (4, 50, 21514),
        15: (2, 1000, 0), 16: (20, 5000, 0), 17: (21, 15000, 0),
        18: (4, 50, 21518), 19: (2, 5000, 0), 20: (20, 10000, 0),
        21: (7, 2000, 0), 22: (6, 50, 0), 23: (6, 150, 0),
        24: (11, 100, 0), 25: (13, 500, 0), 26: (12, 50, 0),
    }
    failures += not step(
        "cs_medal_handbook exposes 30 unseen rows, cs_medal_get_list 26 typed "
        "task rows and cs_medal_active marks 43001 seen",
        md_comb_show == 1 and len(md_handbook) == 30
        and all(item == 43001 + i and state == 0
                for i, (item, state) in enumerate(md_handbook))
        and md_active_reply.cmd == 0x4D65 and md_active_reply.payload == b""
        and md_comb_show2 == 1 and md_active_seen.get(43001) == 1
        and sum(state for _, state in md_handbook2) == 1
        and len(md_tasks0) == 26 and md_bad_get == 1
        and all(t["id"] == i and t["type"] == md_task_expect[i][0]
                and t["need"] == md_task_expect[i][1]
                and t["prog"] == md_task_expect[i][1]
                and t["claimed"] == 0 and t["reward"] == 43000 + i
                and t["extra"] == 0
                and t["list"] == ([md_task_expect[i][2]]
                                  if md_task_expect[i][2] else [])
                for i, t in enumerate(md_tasks0, 1)),
        f"entries={len(md_handbook)} comb={md_comb_show}/{md_comb_show2} "
        f"seen={md_active_seen.get(43001)} tasks={len(md_tasks0)} "
        f"first={md_tasks0[0] if md_tasks0 else None}")

    md_get_r = Reader(md.call(0x4D5F, struct.pack(">I", 1)).payload)
    md_get_status = md_get_r.u8(); md_get_task = md_get_r.u32()
    md_get_done = md_get_r.pos == len(md_get_r.data)
    md_get_again = Reader(md.call(0x4D5F, struct.pack(">I", 1)).payload).u8()
    md_infos = medal_infos()
    md_push = next((p for p in md.pushes if p.cmd == 0x4D66), None)
    failures += not step(
        "cs_medal_get pays task 1's 43001 medal once, pushes sc_medal_add and "
        "returns the rolled normal attribute in 515000..600000",
        md_get_status == 0 and md_get_task == 1 and md_get_done
        and md_get_again == 2 and len(md_infos) == 1
        and md_infos[0]["item"] == 43001 and md_infos[0]["kind"] == 0
        and md_infos[0]["ger"] == 0 and md_infos[0]["slot"] == 0
        and md_infos[0]["lvl"] == 1
        and md_infos[0]["attrs"] and 515000 <= md_infos[0]["attrs"][0][1] <= 600000
        and md_infos[0]["skills"] == [43001]
        and md_infos[0]["norm"] == md_infos[0]["attrs"]
        and md_infos[0]["alpha"] == []
        and md_push is not None and Reader(md_push.payload).u16() == 1,
        f"get={md_get_status}/{md_get_task}/{md_get_done} again={md_get_again} "
        f"infos={md_infos} push={md_push.cmd if md_push else None}")

    md_ger_r = Reader(md.call(0x28A1).payload)
    md_ger_r.u16(); md_ger_r.u16(); md_ger_count = md_ger_r.u16()
    md_ger_uid = md_ger_r.u64()
    md_medal_uid = md_infos[0]["uid"]
    md_wear_r = Reader(md.call(
        0x4D68, struct.pack(">QQBBB", md_medal_uid, md_ger_uid, 7, 1, 0)).payload)
    md_wear = (md_wear_r.u8(), md_wear_r.u64(), md_wear_r.u64(),
               md_wear_r.u8(), md_wear_r.u8(), md_wear_r.u8())
    md_wear_done = md_wear_r.pos == len(md_wear_r.data)
    md_worn = medal_infos()
    md_ps0 = medal_psionics()
    # PM_MedalManager::sc_medal_psionics reads a second segment per inactive
    # formation as {u32 comboId, u16 requiredCount, requiredCount * u32 medalId};
    # the full 7-row catalog order is part of the wire contract.
    md_ps_expected = [
        (1, [43001, 43002, 43005]),
        (2, [43003, 43004, 43006]),
        (3, [43007, 43008, 43011]),
        (4, [43007, 43011, 43010]),
        (5, [43009, 43010, 43013, 43014]),
        (6, [43012, 43015, 43016, 43018]),
        (7, [43012, 43016, 43019, 43020]),
    ]
    failures += not step(
        "cs_medal_wear puts the medal on spirit slot 7 (normal UI pos=7) and "
        "cs_medal_psionics lists 7 inactive formations with their item requirements",
        md_ger_count >= 1 and md_wear == (0, md_medal_uid, md_ger_uid, 7, 1, 0)
        and md_wear_done and len(md_worn) == 1
        and md_worn[0]["ger"] == md_ger_uid and md_worn[0]["slot"] == 7
        and md_ps0[0] == [] and md_ps0[1] == md_ps_expected,
        f"ger={md_ger_count}/{md_ger_uid} wear={md_wear}/{md_wear_done} "
        f"worn={md_worn} psionics={md_ps0}")

    md_tr_r = Reader(md.call(
        0x4D6A, struct.pack(">QB", md_medal_uid, 1)).payload)
    md_tr = (md_tr_r.u8(), md_tr_r.u64(), md_tr_r.u8())
    md_tr_done = md_tr_r.pos == len(md_tr_r.data)
    md_alpha = medal_infos()[0]
    md_same = Reader(md.call(
        0x4D6A, struct.pack(">QB", md_medal_uid, 1)).payload).u8()
    md_bad_kind = Reader(md.call(
        0x4D6A, struct.pack(">QB", md_medal_uid, 3)).payload).u8()
    md_tr_shadow = Reader(md.call(
        0x4D6A, struct.pack(">QB", md_medal_uid, 2)).payload).u8()
    md_shadow = medal_infos()[0]
    md_tr_normal = Reader(md.call(
        0x4D6A, struct.pack(">QB", md_medal_uid, 0)).payload).u8()
    md_normal = medal_infos()[0]
    failures += not step(
        "cs_medal_trans converts normal->alpha->shadow->normal, rerolling the "
        "attribute in each handbook row's range and rejecting same/invalid kind",
        md_tr == (0, md_medal_uid, 1) and md_tr_done
        and md_alpha["kind"] == 1 and md_alpha["attrs"]
        and 100 <= md_alpha["attrs"][0][1] <= 120 and md_alpha["alpha"] != []
        and md_alpha["norm"] == [] and md_same == 2 and md_bad_kind == 2
        and md_tr_shadow == 0 and md_shadow["kind"] == 2
        and md_tr_normal == 0 and md_normal["kind"] == 0
        and 515000 <= md_normal["attrs"][0][1] <= 600000,
        f"tr={md_tr}/{md_tr_done} alpha={md_alpha} same={md_same} "
        f"bad={md_bad_kind} shadow={md_shadow} normal={md_normal}")

    md_bp_mail = mail_grant(md, MAIL_BOX, MAIL_TID, "medal blueprint", 44001, 1)
    md_bp_draw = mail_draw(md, md_bp_mail)
    md_bp_before = dict(bag_items(md)).get(44001, 0)
    md_up_reply = md.call(0x4D6C, struct.pack(">QB", md_medal_uid, 1))
    md_up_level = medal_infos()[0]["lvl"]
    md_bp_after = dict(bag_items(md)).get(44001, 0)
    md_break_reply = md.call(0x4D6E, struct.pack(">Q", md_medal_uid))
    md_after_break = medal_infos()
    md_bp_refund = dict(bag_items(md)).get(44001, 0)
    md_get2 = Reader(md.call(0x4D5F, struct.pack(">I", 2)).payload).u8()
    md_infos2 = medal_infos()
    md_uid2 = md_infos2[0]["uid"] if md_infos2 else 0
    md_destroy_reply = md.call(0x4D70, struct.pack(">Q", md_uid2))
    md_after_destroy = medal_infos()
    md_bp2 = dict(bag_items(md)).get(44002, 0)
    failures += not step(
        "cs_medal_up spends a 43001 blueprint for level 2, cs_medal_break "
        "dismantles for a blueprint and cs_medal_destroy deletes without refund",
        md_bp_draw == 1 and md_bp_before == 1
        and md_up_reply.cmd == 0x4D6D and md_up_reply.payload == b""
        and md_up_level == 2 and md_bp_after == 0
        and md_break_reply.cmd == 0x4D6F and md_break_reply.payload == b""
        and md_after_break == [] and md_bp_refund == 1
        and md_get2 == 0 and md_uid2 > 0
        and md_destroy_reply.cmd == 0x4D71
        and md_destroy_reply.payload == b"" and md_after_destroy == []
        and md_bp2 == 0,
        f"bp={md_bp_before}/{md_bp_after}/{md_bp_refund}/{md_bp2} "
        f"up={md_up_reply.payload} lvl={md_up_level} break={md_after_break} "
        f"get2={md_get2} destroy={md_after_destroy}")

    # Claim tasks 3,4,6, wear all three on distinct slots and check formation 2
    # (43003,43004,43006) activates in cs_medal_psionics.
    md_claims = []
    for tid in (3, 4, 6):
        rr = Reader(md.call(0x4D5F, struct.pack(">I", tid)).payload)
        md_claims.append((rr.u8(), rr.u32()))
    md_combo_medals = {m["item"]: m["uid"] for m in medal_infos()}
    md_slot = 0
    md_wear_statuses = []
    for item in (43003, 43004, 43006):
        rr = Reader(md.call(0x4D68, struct.pack(
            ">QQBBB", md_combo_medals[item], md_ger_uid, md_slot, 1, 0)).payload)
        md_wear_statuses.append(rr.u8())
        md_slot += 1
    md_ps_combo = medal_psionics()
    md_tasks_after = medal_tasks()
    failures += not step(
        "three worn medals 43003/43004/43006 activate formation 2 and the "
        "claimed task rows report claimed=1",
        md_claims == [(0, 3), (0, 4), (0, 6)]
        and md_wear_statuses == [0, 0, 0]
        and 2 in md_ps_combo[0] and len(md_ps_combo[1]) == 6
        and md_tasks_after[0]["id"] == 1 and md_tasks_after[0]["claimed"] == 1
        and md_tasks_after[2]["claimed"] == 1
        and md_tasks_after[3]["claimed"] == 1 and md_tasks_after[5]["claimed"] == 1,
        f"claims={md_claims} wears={md_wear_statuses} psionics={md_ps_combo} "
        f"tasks={[(t['id'], t['claimed']) for t in md_tasks_after[:6]]}")

    # M46g follow-up from the device capture: normal detail sends pos=7 and
    # shadow detail sends pos=0..7 with mirror=1, so wear slots are 0..7.
    # sc_medal_wear statuses: 1 slot occupied, 2 cannot wear here (star gate /
    # subtype / invalid slot), 3 unknown medal, 4 unknown spirit.
    md_slot_claims = []
    for tid in (5, 7, 21):
        rr = Reader(md.call(0x4D5F, struct.pack(">I", tid)).payload)
        md_slot_claims.append((rr.u8(), rr.u32()))
    md_slot_medals = {m["item"]: m["uid"] for m in medal_infos()}
    md_slot3 = Reader(md.call(0x4D68, struct.pack(
        ">QQBBB", md_slot_medals[43005], md_ger_uid, 3, 1, 0)).payload).u8()
    # The mirage main-team branch sends the same wear request once per scanned
    # slot; a repeat on the same gem must stay idempotent (status 0).
    md_repeat_wear = Reader(md.call(0x4D68, struct.pack(
        ">QQBBB", md_slot_medals[43005], md_ger_uid, 3, 1, 0)).payload).u8()
    md_slot_medal_info = next(
        m for m in medal_infos() if m["item"] == 43005)
    md_same_slot = Reader(md.call(0x4D68, struct.pack(
        ">QQBBB", md_slot_medals[43021], md_ger_uid, 3, 1, 0)).payload).u8()
    md_same_subtype = Reader(md.call(0x4D68, struct.pack(
        ">QQBBB", md_slot_medals[43007], md_ger_uid, 4, 1, 0)).payload).u8()
    md_alpha_trans = Reader(md.call(0x4D6A, struct.pack(
        ">QB", md_slot_medals[43021], 1)).payload).u8()
    md_alpha_gate = Reader(md.call(0x4D68, struct.pack(
        ">QQBBB", md_slot_medals[43021], md_ger_uid, 4, 1, 0)).payload).u8()
    md_pos_eight = Reader(md.call(0x4D68, struct.pack(
        ">QQBBB", md_slot_medals[43021], md_ger_uid, 8, 1, 0)).payload).u8()
    md_pos_max = Reader(md.call(0x4D68, struct.pack(
        ">QQBBB", md_slot_medals[43021], md_ger_uid, 255, 1, 0)).payload).u8()
    md_missing_medal = Reader(md.call(0x4D68, struct.pack(
        ">QQBBB", 999999, md_ger_uid, 4, 1, 0)).payload).u8()
    md_missing_ger = Reader(md.call(0x4D68, struct.pack(
        ">QQBBB", md_slot_medals[43021], 999999, 4, 1, 0)).payload).u8()
    failures += not step(
        "cs_medal_wear accepts slot 3, rejects slot 8/255 and enforces status "
        "1 same slot, 2 same subtype/alpha star gate, 3 unknown medal, 4 unknown spirit",
        md_slot_claims == [(0, 5), (0, 7), (0, 21)]
        and md_slot3 == 0 and md_repeat_wear == 0
        and md_slot_medal_info["slot"] == 3
        and md_slot_medal_info["ger"] == md_ger_uid
        and md_same_slot == 1 and md_same_subtype == 2
        and md_alpha_trans == 0 and md_alpha_gate == 2
        and md_pos_eight == 2 and md_pos_max == 2
        and md_missing_medal == 3 and md_missing_ger == 4,
        f"claims={md_slot_claims} slot3={md_slot3}/{md_repeat_wear}/"
        f"{md_slot_medal_info} "
        f"same_slot={md_same_slot} same_subtype={md_same_subtype} "
        f"alpha={md_alpha_trans}/{md_alpha_gate} "
        f"pos8/255={md_pos_eight}/{md_pos_max} "
        f"missing={md_missing_medal}/{md_missing_ger}")

    # Formations depend only on worn medal items: removing one required medal
    # moves formation 2 back to inactive, re-wearing it restores the buff.
    md_combo_uid6 = md_slot_medals[43006]
    md_unwear = Reader(md.call(0x4D68, struct.pack(
        ">QQBBB", md_combo_uid6, md_ger_uid, 2, 0, 0)).payload).u8()
    md_ps_off = medal_psionics()
    md_rewear = Reader(md.call(0x4D68, struct.pack(
        ">QQBBB", md_combo_uid6, md_ger_uid, 2, 1, 0)).payload).u8()
    md_ps_on = medal_psionics()
    failures += not step(
        "cs_medal_psionics formation 2 follows worn items only (off without "
        "43006, back on after re-wearing it)",
        md_unwear == 0 and 2 not in md_ps_off[0]
        and any(cid == 2 for cid, _ in md_ps_off[1])
        and md_rewear == 0 and 2 in md_ps_on[0]
        and not any(cid == 2 for cid, _ in md_ps_on[1]),
        f"unwear={md_unwear} off={md_ps_off} rewear={md_rewear} on={md_ps_on}")

    # Blueprint mapping 44000 + (item_id - 43000) at the upper boundary 43030.
    md_get30 = Reader(md.call(0x4D5F, struct.pack(">I", 30)).payload)
    md_get30_pair = (md_get30.u8(), md_get30.u32())
    md_bp30_mail = mail_grant(md, MAIL_BOX, MAIL_TID, "medal bp 44030", 44030, 1)
    md_bp30_draw = mail_draw(md, md_bp30_mail)
    md_bp30_before = dict(bag_items(md)).get(44030, 0)
    md_uid30 = next(m for m in medal_infos() if m["item"] == 43030)["uid"]
    md_up30 = md.call(0x4D6C, struct.pack(">QB", md_uid30, 1))
    md_lvl30 = next(m for m in medal_infos() if m["uid"] == md_uid30)["lvl"]
    md_bp30_after = dict(bag_items(md)).get(44030, 0)
    md_break30 = md.call(0x4D6E, struct.pack(">Q", md_uid30))
    md_bp30_refund = dict(bag_items(md)).get(44030, 0)
    failures += not step(
        "medal 43030 maps to blueprint 44030 for cs_medal_up and "
        "cs_medal_break",
        md_get30_pair == (0, 30) and md_bp30_draw == 1 and md_bp30_before == 1
        and md_up30.cmd == 0x4D6D and md_up30.payload == b""
        and md_lvl30 == 2 and md_bp30_after == 0
        and md_break30.cmd == 0x4D6F and md_break30.payload == b""
        and md_bp30_refund == 1,
        f"get30={md_get30_pair} bp={md_bp30_before}/{md_bp30_after}/"
        f"{md_bp30_refund} up={md_up30.payload} lvl={md_lvl30}")
    md.close()

    # M46i 天赋树 protocol. A fresh role is below the level-30 panel gate, so
    # cs_talent_get_info returns the empty frontier and study/undo/cooldown
    # refuse; the type-7 cs_role_buy_energy path still buys a study time and
    # updates role_info field 44. The level-150 study/rank-up/SIGKILL path is
    # covered by tools/persistence_check.py phase 80.
    tal = login_extra(account + "_talent")

    def talent_info(cli: "Client") -> tuple[list[tuple[int, int]], int, int]:
        rr = Reader(cli.call(0x3909).payload)
        rows = [(rr.u32(), rr.u32()) for _ in range(rr.u16())]
        rest = rr.u16()
        unlock = rr.u32()
        assert rr.pos == len(rr.data)
        return rows, rest, unlock

    def talent_study(cli: "Client", talent_id: int):
        rr = Reader(cli.call(0x390C, struct.pack(">I", talent_id)).payload)
        out = (rr.u8(), rr.u32(), rr.u32(), rr.u32(), rr.u16())
        assert rr.pos == len(rr.data)
        return out

    tal_rows0, tal_rest0, tal_unlock0 = talent_info(tal)
    tal_study0 = talent_study(tal, 12000)
    tal_undo0 = Reader(tal.call(0x390E, struct.pack(">I", 12000)).payload).u8()
    tal_cd0 = Reader(tal.call(0x3910, struct.pack(">I", 12000)).payload).u8()
    tal_diamond0 = role_snapshot(tal)["gold"]
    mail_draw(tal, mail_grant(tal, MAIL_BOX, MAIL_TID, "talent buy", 20008, 100))
    tal_diamond1 = role_snapshot(tal)["gold"]
    tal_buy1_r = Reader(tal.call(0x2779, struct.pack(">B", 7)).payload)
    tal_buy1 = (tal_buy1_r.u8(), tal_buy1_r.u8(), tal_buy1_r.u16(),
                tal_buy1_r.u16())
    tal_buy1_done = tal_buy1_r.pos == len(tal_buy1_r.data)
    tal_buy2_r = Reader(tal.call(0x2779, struct.pack(">B", 7)).payload)
    tal_buy2 = (tal_buy2_r.u8(), tal_buy2_r.u8(), tal_buy2_r.u16(),
                tal_buy2_r.u16())
    tal_diamond2 = role_snapshot(tal)["gold"]
    tal_field44 = role_snapshot(tal)["talent_study_buy_times"]
    failures += not step(
        "M46i cs_talent_get_info empty at level 1, study/undo/cooldown refuse, "
        "and cs_role_buy_energy type 7 updates field 44",
        tal_rows0 == [] and tal_rest0 == 0 and tal_unlock0 == 30
        and tal_study0 == (2, 0, 0, 0, 10)
        and tal_undo0 == 2 and tal_cd0 == 2
        and tal_buy1_done and tal_buy1 == (1, 7, 0, 1)
        and tal_buy2 == (1, 7, 0, 2)
        and tal_diamond1 - tal_diamond2 == 100
        and tal_field44 == 2,
        f"info=({tal_rows0},{tal_rest0},{tal_unlock0}) study={tal_study0} "
        f"undo={tal_undo0} cd={tal_cd0} buy1={tal_buy1}/{tal_buy1_done} "
        f"buy2={tal_buy2} diamond={tal_diamond0}->{tal_diamond1}->"
        f"{tal_diamond2} field44={tal_field44}")
    tal.close()

    # M46i trainer specialization protocol (PM_TrainerData): sc_trSpecial_info
    # is {u16 specailID, u32 trainerID, u32 rewardInfoCount}; select/clear answer
    # one status byte (1 = applied) and only valid 1001..1004 ids are accepted.
    trs = login_extra(account + "_trspecial")

    def trs_info(cli: "Client") -> tuple[int, int, int]:
        rr = Reader(cli.call(0x3B61).payload)
        out = (rr.u16(), rr.u32(), rr.u32())
        assert rr.pos == len(rr.data)
        return out

    def trs_select(cli: "Client", spec: int) -> int:
        rr = Reader(cli.call(0x3B63, struct.pack(">H", spec)).payload)
        code = rr.u8()
        assert rr.pos == len(rr.data)
        return code

    def trs_clear(cli: "Client") -> int:
        rr = Reader(cli.call(0x3B65).payload)
        code = rr.u8()
        assert rr.pos == len(rr.data)
        return code

    def trs_select_starter(cli: "Client", type_id: int) -> int:
        rr = Reader(cli.call(0x27C6, struct.pack(">H", type_id)).payload)
        code = rr.u8()
        assert rr.pos == len(rr.data)
        return code

    def trs_starter_types(cli: "Client") -> list[int]:
        rr = Reader(cli.call(CMD_GER_INFO).payload)
        rr.u16(); rr.u16()
        types = [read_ger_record(rr)["type_id"] for _ in range(rr.u16())]
        assert rr.pos == len(rr.data)
        return types

    trs_starter0 = trs_starter_types(trs)
    trs_default_code = trs_select_starter(trs, 0)
    trs_starter_default = trs_starter_types(trs)
    trs_info0 = trs_info(trs)
    trs_bad = (trs_select(trs, 1000), trs_select(trs, 1005))
    trs_info_bad = trs_info(trs)
    trs_cycle = []
    trs_starter_cycle = []
    for spec in (1001, 1002, 1003, 1004):
        code = trs_select(trs, spec)
        trs_cycle.append((code, trs_info(trs)))
        trs_select_starter(trs, 0)
        trs_starter_cycle.append(trs_starter_types(trs))
    trs_explicit_code = trs_select_starter(trs, 5120)
    trs_starter_explicit = trs_starter_types(trs)
    trs_clear_code = trs_clear(trs)
    trs_info_cleared = trs_info(trs)
    failures += not step(
        "M46i trainer specialization info/select/clear: empty initial state, "
        "invalid ids refused, 1001..1004 round-trip and clear resets",
        trs_info0 == (0, 0, 0) and trs_bad == (0, 0)
        and trs_info_bad == (0, 0, 0)
        and trs_cycle == [(1, (1001, 0, 0)), (1, (1002, 0, 0)),
                          (1, (1003, 0, 0)), (1, (1004, 0, 0))]
        and trs_clear_code == 1 and trs_info_cleared == (0, 0, 0),
        f"info0={trs_info0} bad={trs_bad}/{trs_info_bad} "
        f"cycle={trs_cycle} clear={trs_clear_code}/{trs_info_cleared}")
    failures += not step(
        "M46i cs_role_select_ger default follows PM_LayerSelectMonster's "
        "specialization starter map while explicit type ids win",
        trs_starter0 == [5020] and trs_default_code == 1
        and trs_starter_default == [5020]
        and trs_starter_cycle == [[5100], [5120], [5020], [5130]]
        and trs_explicit_code == 1
        and trs_starter_explicit == [5120],
        f"starter0={trs_starter0} default={trs_default_code}/"
        f"{trs_starter_default} cycle={trs_starter_cycle} "
        f"explicit={trs_explicit_code}/{trs_starter_explicit}")
    trs.close()

    # M47 TeamShadow protocol on a fresh role: empty list, invalid slots and
    # non-mirage/unknown gers are refused with the documented status codes.
    # Full add/swap/unload + SIGKILL persistence lives in persistence_check
    # phase 84 (it needs a seeded xml/mirgeneral type 50000/50010 ger).
    shadow = login_extra(account + "_shadow")
    starter_r = Reader(shadow.call(0x28A1).payload)
    starter_r.u16(); starter_r.u16()
    shadow_starter_count = starter_r.u16()
    shadow_starter_uid = starter_r.u64()

    def shadow_list(cli: "Client") -> list[tuple[int, int, int]]:
        rr = Reader(cli.call(CMD_MIRAGE_GERLIST).payload)
        out = []
        for _ in range(rr.u16()):
            uid = rr.u64(); slot = rr.u8(); extra = rr.u16()
            assert extra == 0 and rr.pos == len(rr.data)
            out.append((uid, slot, extra))
        assert rr.pos == len(rr.data)
        return out

    def shadow_standup(cli: "Client", slot: int, uid: int):
        rr = Reader(cli.call(CMD_MIRAGE_STANDUP,
                             struct.pack(">BQ", slot, uid)).payload)
        status = rr.u8()
        out = (status,)
        if status == 0:
            out = (status, rr.u64(), rr.u8(), rr.u16())
        assert rr.pos == len(rr.data), f"standup leftover {rr.pos}/{len(rr.data)}"
        return out

    def shadow_unload(cli: "Client", slot: int):
        rr = Reader(cli.call(CMD_MIRAGE_UNLOAD, struct.pack(">B", slot)).payload)
        status = rr.u8()
        out = (status,)
        if status == 0:
            out = (status, rr.u8())
        assert rr.pos == len(rr.data)
        return out

    def shadow_move(cli: "Client", src: int, dst: int):
        rr = Reader(cli.call(CMD_MIRAGE_MOVE_POS,
                             struct.pack(">BB", src, dst)).payload)
        status = rr.u8()
        out = (status,)
        if status == 0:
            out = (status, rr.u8(), rr.u8())
        assert rr.pos == len(rr.data)
        return out

    sh_list0 = shadow_list(shadow)
    sh_bad_slots = (shadow_standup(shadow, 0, shadow_starter_uid),
                    shadow_standup(shadow, 8, shadow_starter_uid))
    sh_bad_ger = (shadow_standup(shadow, 1, 999999),
                  shadow_standup(shadow, 1, shadow_starter_uid))
    sh_unload_empty = (shadow_unload(shadow, 1),
                       shadow_unload(shadow, 0),
                       shadow_unload(shadow, 8))
    sh_move_empty = (shadow_move(shadow, 1, 2),
                     shadow_move(shadow, 0, 1))
    failures += not step(
        "M47 cs_mirage_gerlist/standup/unload/move_pos validate slots, "
        "ownership and mirage type on a fresh role",
        shadow_starter_count >= 1
        and sh_list0 == []
        and sh_bad_slots == ((1,), (1,))
        and sh_bad_ger == ((2,), (2,))
        and sh_unload_empty == ((2,), (1,), (1,))
        and sh_move_empty == ((2,), (1,)),
        f"list={sh_list0} slots={sh_bad_slots} ger={sh_bad_ger} "
        f"unload={sh_unload_empty} move={sh_move_empty}")
    shadow.close()

    # M48 trainer career/修为 and battle skill panel on a fresh role: both
    # info lists are empty, invalid career/skill types are refused, and the
    # career-1 requirements (level 80 / power / chapter / talent) are unmet.
    prof = login_extra(account + "_prof")

    def prof_info(cli: "Client") -> list[tuple[int, int]]:
        rr = Reader(cli.call(CMD_TRAINER_PROF_INFO).payload)
        out = [(rr.u8(), rr.u8()) for _ in range(rr.u16())]
        assert rr.pos == len(rr.data)
        return out

    def prof_uplevel(cli: "Client", career: int):
        rr = Reader(cli.call(CMD_TRAINER_PROF_UPLEVEL,
                             struct.pack(">B", career)).payload)
        status = rr.u8()
        out = (status,)
        if status == 1:
            out = (status, rr.u8(), rr.u8())
        assert rr.pos == len(rr.data)
        return out

    def battle_info(cli: "Client") -> list[tuple[int, int]]:
        rr = Reader(cli.call(CMD_TRAINER_BATTLE_INFO).payload)
        out = [(rr.u8(), rr.u16()) for _ in range(rr.u16())]
        assert rr.pos == len(rr.data)
        return out

    def battle_unlock(cli: "Client", skill: int):
        rr = Reader(cli.call(CMD_TRAINER_BATTLE_UNLOCK,
                             struct.pack(">B", skill)).payload)
        status = rr.u8()
        out = (status,)
        if status == 1:
            out = (status, rr.u8())
        assert rr.pos == len(rr.data)
        return out

    def battle_uplevel(cli: "Client", skill: int):
        rr = Reader(cli.call(CMD_TRAINER_BATTLE_UPLEVEL,
                             struct.pack(">B", skill)).payload)
        status = rr.u8()
        out = (status,)
        if status == 1:
            out = (status, rr.u8())
        assert rr.pos == len(rr.data)
        return out

    pf_info0 = prof_info(prof)
    bf_info0 = battle_info(prof)
    pf_bad = (prof_uplevel(prof, 0), prof_uplevel(prof, 3),
              prof_uplevel(prof, 255))
    pf_locked = (prof_uplevel(prof, 1), prof_uplevel(prof, 2))
    pf_after = prof_info(prof)
    bf_bad_unlock = (battle_unlock(prof, 0), battle_unlock(prof, 1),
                     battle_unlock(prof, 255))
    bf_bad_up = (battle_uplevel(prof, 0), battle_uplevel(prof, 1))
    bf_after = battle_info(prof)
    failures += not step(
        "M48 trainerprof/battle skill panels: empty on a fresh role, unknown "
        "types refused (2), unmet career conditions (4), skill unlock gated",
        pf_info0 == [] and bf_info0 == []
        and pf_bad == ((2,), (2,), (2,))
        and pf_locked == ((4,), (4,)) and pf_after == []
        and bf_bad_unlock == ((2,), (4,), (2,))
        and bf_bad_up == ((2,), (2,)) and bf_after == [],
        f"info0={pf_info0}/{bf_info0} bad={pf_bad} locked={pf_locked}/"
        f"{pf_after} unlock={bf_bad_unlock} up={bf_bad_up}/{bf_after}")
    prof.close()

    # M51 item/spirit sale (cs_item_sell 0x296F -> 0x2970, cs_ger_sell
    # 0x28AE -> 0x28AF): only xml/saleitem items and getSalePrice types 2..9
    # sell, the full selected stack/spirit is consumed, and 金币 lands with
    # 0x277D. The wire reply matches ItemManager::sc_item_sell's
    # {status, u16 rows, [u8 kind, u16 id, u32 count], u32 totalGold} and
    # TK_GerManager::sc_ger_sell's no-total variant.
    sale = login_extra(account + "_sale")

    def sale_grant_item(cli: "Client", item_id: int, item_count: int) -> None:
        mid = mail_grant(cli, MAIL_BOX, MAIL_TID, "sale item", item_id,
                         item_count)
        assert mail_draw(cli, mid) == 1, (item_id, item_count)

    def sale_grant_ger(cli: "Client", ger_id: int, ger_count: int) -> None:
        mid = mail_grant(cli, MAIL_BOX, MAIL_TID, "sale ger", 0, 0,
                         ger_id, ger_count)
        assert mail_draw(cli, mid) == 1, (ger_id, ger_count)

    def sale_gers(cli: "Client") -> list[dict]:
        rr = Reader(cli.call(CMD_GER_INFO).payload)
        rr.u16(); rr.u16()
        records = [read_ger_record(rr) for _ in range(rr.u16())]
        assert rr.pos == len(rr.data)
        return records

    def sale_bag(cli: "Client") -> dict[int, int]:
        return dict(bag_items(cli))

    def sale_item(cli: "Client", uids: list[int]):
        payload = struct.pack(">H", len(uids))
        payload += b"".join(struct.pack(">Q", uid) for uid in uids)
        rr = Reader(cli.call(0x296F, payload).payload)
        status = rr.u8()
        rows = []
        total = None
        if status == 1:
            rows = [(rr.u8(), rr.u16(), rr.u32())
                    for _ in range(rr.u16())]
            total = rr.u32()
        assert rr.pos == len(rr.data), (
            f"item sell reply left {len(rr.data) - rr.pos} bytes")
        return status, rows, total

    def sale_ger(cli: "Client", uids: list[int]):
        payload = struct.pack(">H", len(uids))
        payload += b"".join(struct.pack(">Q", uid) for uid in uids)
        rr = Reader(cli.call(0x28AE, payload).payload)
        status = rr.u8()
        rows = []
        if status == 1:
            rows = [(rr.u8(), rr.u16(), rr.u32())
                    for _ in range(rr.u16())]
        assert rr.pos == len(rr.data), (
            f"ger sell reply left {len(rr.data) - rr.pos} bytes")
        return status, rows

    qq_ball, trophy, unsellable_item = 33107, 33108, 10101
    sale_grant_item(sale, qq_ball, 3)
    sale_grant_item(sale, trophy, 2)
    sale_grant_item(sale, unsellable_item, 1)
    sale_grant_ger(sale, 2, 2)   # 初级能量块, getSalePrice 12001 -> 500
    sale_grant_ger(sale, 9, 1)   # 铀晶能量块, 12008 -> 500
    drain_pushes(sale)
    sale_bag0 = sale_bag(sale)
    sale_gers0 = sale_gers(sale)
    sale_snap0 = role_snapshot(sale)
    sale_type2_uids = [rec["ger_id"] for rec in sale_gers0
                       if rec["type_id"] == 2]
    sale_type9_uids = [rec["ger_id"] for rec in sale_gers0
                       if rec["type_id"] == 9]
    sale_starter_uid = next(rec["ger_id"] for rec in sale_gers0
                            if rec["type_id"] == 5020)
    sale_bad_item = (sale_item(sale, []),
                     sale_item(sale, [999999]),
                     sale_item(sale, [qq_ball, qq_ball]),
                     sale_item(sale, [unsellable_item]))
    sale_bad_ger = (sale_ger(sale, []),
                    sale_ger(sale, [999999]),
                    sale_ger(sale, [sale_type2_uids[0], sale_type2_uids[0]]),
                    sale_ger(sale, [sale_starter_uid]))
    failures += not step(
        "M51 sale validation: empty/unknown/duplicate uids answer 2, "
        "non-whitelisted items and unsellable spirit types answer 3",
        sale_bag0.get(qq_ball) == 3 and sale_bag0.get(trophy) == 2
        and sale_bag0.get(unsellable_item) == 1
        and len(sale_type2_uids) == 2 and len(sale_type9_uids) == 1
        and sale_bad_item == ((2, [], None), (2, [], None),
                              (2, [], None), (3, [], None))
        and sale_bad_ger == ((2, []), (2, []), (2, []), (3, []))
        and sale_bag(sale) == sale_bag0
        and [rec["ger_id"] for rec in sale_gers(sale)]
            == [rec["ger_id"] for rec in sale_gers0],
        f"bad_item={sale_bad_item} bad_ger={sale_bad_ger} "
        f"bag={sale_bag0}->{sale_bag(sale)}")

    drain_pushes(sale)
    item_status, item_rows, item_total = sale_item(sale, [qq_ball, trophy])
    item_push = currency_pushes(sale)
    item_ger_push = [p for p in sale.pushes if p.cmd == 0x28BE]
    sale.pushes.clear()
    sale_snap_item = role_snapshot(sale)
    sale_bag_item = sale_bag(sale)
    failures += not step(
        "M51 cs_item_sell consumes full stacks at Cost and pushes 金币: "
        "33107 x3 + 33108 x2 = 500, reply rows and total match",
        item_status == 1
        and item_rows == [(1, qq_ball, 3), (1, trophy, 2)]
        and item_total == 500
        and item_push[0] == sale_snap0["coin"] + 500
        and item_push[2] == sale_snap0["gold"]
        and sale_snap_item["coin"] == sale_snap0["coin"] + 500
        and item_ger_push == []
        and qq_ball not in sale_bag_item and trophy not in sale_bag_item
        and sale_bag_item.get(unsellable_item) == 1
        and len(sale_gers(sale)) == len(sale_gers0),
        f"status={item_status} rows={item_rows} total={item_total} "
        f"coin={sale_snap0['coin']}->{item_push[0]}/"
        f"{sale_snap_item['coin']} bag={sale_bag_item} "
        f"unexpected_ger_pushes={len(item_ger_push)}")

    drain_pushes(sale)
    ger_sale_uids = [sale_type2_uids[0], sale_type2_uids[1],
                     sale_type9_uids[0]]
    ger_status, ger_rows = sale_ger(sale, ger_sale_uids)
    ger_push = currency_pushes(sale)
    ger_del_frames = [p for p in sale.pushes if p.cmd == 0x28BE]
    ger_del_uids = []
    for frame in ger_del_frames:
        rr = Reader(frame.payload)
        assert rr.u16() == 1
        ger_del_uids.append(rr.u64())
        assert rr.pos == len(rr.data)
    sale.pushes.clear()
    sale_snap_ger = role_snapshot(sale)
    sale_gers_after = sale_gers(sale)
    failures += not step(
        "M51 cs_ger_sell sells getSalePrice types 2..9 for 500 each, "
        "groups reply rows by type, deletes the spirits and pushes 金币",
        ger_status == 1
        and ger_rows == [(2, 2, 2), (2, 9, 1)]
        and ger_push[0] == sale_snap_item["coin"] + 1500
        and ger_push[2] == sale_snap_item["gold"]
        and sale_snap_ger["coin"] == sale_snap_item["coin"] + 1500
        and sorted(ger_del_uids) == sorted(ger_sale_uids)
        and [rec["type_id"] for rec in sale_gers_after] == [5020]
        and sale_bag(sale) == sale_bag_item
        and sale_item(sale, [qq_ball]) == (2, [], None)
        and sale_ger(sale, [sale_type2_uids[0]]) == (2, []),
        f"status={ger_status} rows={ger_rows} "
        f"coin={sale_snap_item['coin']}->{ger_push[0]}/"
        f"{sale_snap_ger['coin']} del={ger_del_uids} "
        f"gers={[rec['type_id'] for rec in sale_gers_after]} "
        f"bag={sale_bag(sale)}")
    sale.close()

    # M53 HomeBoss active loop: info/self -> attack -> box reward -> buy times.
    # Wire order follows PM_HomeBossManager (0x3D56 two PM_HomeBossData rows,
    # 0x3D5A status + structDatas + row + reward flag, 0x3D5C counters+ladder,
    # 0x3D5E new buy count, 0x3D60 status plus pushes from claim).
    homeboss = login_extra(account + "_hb")

    def read_hb_row(rr: "Reader") -> dict:
        row = {
            "activ": rr.u32(), "frome": rr.u32(), "own": rr.u32(),
            "is_read": rr.u8(), "reward_state": rr.u8(),
            "reward": read_reward_blob(rr),
            "boss_type": rr.u8(), "dungeon": rr.u8(),
            "total_blood": rr.u64(), "now_blood": rr.u64(),
            "own_name": rr.string(),
        }
        return row

    def homeboss_self(cli: "Client"):
        reply = cli.call(CMD_HOMEBOSS_SELF)
        rr = Reader(reply.payload)
        fight, buy, maxt = rr.u8(), rr.u8(), rr.u16()
        costs = [rr.u16() for _ in range(maxt)]
        return reply.cmd, (fight, buy, maxt, costs), rr.pos == len(rr.data)

    def homeboss_info(cli: "Client", target: int):
        reply = cli.call(CMD_HOMEBOSS_INFO, struct.pack(">I", target))
        rr = Reader(reply.payload)
        rows = [read_hb_row(rr) for _ in range(2)]
        return reply.cmd, rows, rr.pos == len(rr.data)

    def homeboss_attack(cli: "Client", owner: int):
        reply = cli.call(CMD_HOMEBOSS_ATTACK, struct.pack(">IB", owner, 1))
        rr = Reader(reply.payload)
        out = {"cmd": reply.cmd, "status": rr.u8()}
        if out["status"] == 1:
            out["pad1"] = rr.u16()
            out["fight"] = read_fight_frame(rr)
            out["pad2"] = rr.u16()
            out["row"] = read_hb_row(rr)
            out["reward_flag"] = rr.u16()
            out["reward"] = read_reward_blob(rr) if out["reward_flag"] else None
        out["done"] = rr.pos == len(rr.data)
        return out

    def homeboss_buy(cli: "Client", count: int):
        reply = cli.call(CMD_HOMEBOSS_BUY_TIMES, struct.pack(">B", count))
        rr = Reader(reply.payload)
        status = rr.u8()
        new_buy = rr.u8() if status == 1 else None
        return reply.cmd, status, new_buy, rr.pos == len(rr.data)

    def homeboss_get_reward(cli: "Client") -> int:
        reply = cli.call(CMD_HOMEBOSS_GET_REWARD)
        assert reply.cmd == SC_HOMEBOSS_GET_REWARD, hex(reply.cmd)
        rr = Reader(reply.payload)
        status = rr.u8()
        assert rr.pos == len(rr.data)
        return status

    def homeboss_flush(cli: "Client") -> list:
        cli.call(CMD_VERSION)
        frames = list(cli.pushes)
        cli.pushes.clear()
        return frames

    def homeboss_expected_reward(stage: int) -> dict:
        return {"coin": 200 + 100 * stage, "role_exp": 0, "ger_exp": 0,
                "gold": 20 + 5 * stage, "reputation": 10 + 5 * stage,
                "items": [{"type_id": HOME_BOSS_REWARD_ITEM, "level": 0,
                           "rank": 0, "num": 2 + stage}],
                "gers": []}

    def hb_static(row: dict) -> dict:
        return {k: v for k, v in row.items() if k != "activ"}

    hb_self0_cmd, hb_self0, hb_self0_done = homeboss_self(homeboss)
    hb_info0_cmd, hb_info0_rows, hb_info0_done = homeboss_info(homeboss, 0)
    hb_info_own_cmd, hb_info_own_rows, hb_info_own_done = homeboss_info(
        homeboss, homeboss.role_uid)
    hb_row0, hb_row1 = hb_info0_rows
    hb_closed_ok = (
        hb_row1["activ"] == 0 and hb_row1["frome"] == 0 and hb_row1["own"] == 0
        and hb_row1["is_read"] == 0 and hb_row1["reward_state"] == 0
        and hb_row1["reward"]["coin"] == 0 and hb_row1["reward"]["gold"] == 0
        and hb_row1["reward"]["reputation"] == 0
        and hb_row1["reward"]["items"] == [] and hb_row1["reward"]["gers"] == []
        and hb_row1["boss_type"] == 2 and hb_row1["dungeon"] == 1
        and hb_row1["total_blood"] == 0 and hb_row1["now_blood"] == 0
        and hb_row1["own_name"] == "")
    hb_open_ok = (
        hb_row0["activ"] > 0 and hb_row0["frome"] == homeboss.role_uid
        and hb_row0["own"] == 0 and hb_row0["is_read"] == 0
        and hb_row0["reward_state"] == 0
        and hb_row0["reward"] == homeboss_expected_reward(0)
        and hb_row0["boss_type"] == 1 and hb_row0["dungeon"] == 1
        and hb_row0["total_blood"] > 0
        and hb_row0["now_blood"] == hb_row0["total_blood"]
        and hb_row0["own_name"] == account + "_hb")
    failures += not step(
        "M53 HomeBoss fresh self/info: 3 fights, 3 buy slots, live stage 0 boss",
        hb_self0_cmd == SC_HOMEBOSS_SELF
        and hb_self0 == (HOME_BOSS_FIGHTS, 0, HOME_BOSS_MAX_TIMES,
                         HOME_BOSS_BUY_COSTS) and hb_self0_done
        and hb_info0_cmd == SC_HOMEBOSS_INFO and hb_info0_done
        and hb_info_own_cmd == SC_HOMEBOSS_INFO and hb_info_own_done
        and hb_static(hb_row0) == hb_static(hb_info_own_rows[0])
        and hb_static(hb_row1) == hb_static(hb_info_own_rows[1])
        and hb_open_ok and hb_closed_ok,
        f"self={(hex(hb_self0_cmd), hb_self0, hb_self0_done)} "
        f"open={hb_open_ok} closed={hb_closed_ok} "
        f"rows={hb_info0_rows} own={hb_info_own_rows}")

    task_info(homeboss)
    hb_attack = homeboss_attack(homeboss, homeboss.role_uid)
    hb_task_rows = task_notify_rows(homeboss)
    homeboss.pushes.clear()
    hb_self1_cmd, hb_self1, hb_self1_done = homeboss_self(homeboss)
    hb_info1_cmd, hb_info1_rows, hb_info1_done = homeboss_info(homeboss, 0)
    hb_attack_ok = (
        hb_attack["cmd"] == SC_HOMEBOSS_ATTACK and hb_attack["status"] == 1
        and hb_attack["pad1"] == 0 and hb_attack["pad2"] == 0
        and hb_attack["done"] and len(hb_attack["fight"]["fighters"]) == 2
        and hb_attack["fight"]["win"] == 1
        and hb_attack["reward_flag"] == 0 and hb_attack["reward"] is None
        and hb_attack["row"]["reward_state"] == 1
        and hb_attack["row"]["is_read"] == 1
        and hb_attack["row"]["now_blood"] == 0
        and hb_attack["row"]["total_blood"] == hb_row0["total_blood"]
        and hb_attack["row"]["reward"] == homeboss_expected_reward(0)
        and hb_task_rows.get(40032) == (3, 1)
        and hb_self1 == (2, 0, HOME_BOSS_MAX_TIMES, HOME_BOSS_BUY_COSTS)
        and hb_info1_rows[0]["reward_state"] == 1
        and hb_info1_rows[0]["now_blood"] == 0
        and hb_info1_rows[0]["is_read"] == 1)
    failures += not step(
        "M53 cs_homeboss_attack wins, consumes one fight, sets reward_state "
        "and pushes task 601",
        hb_attack_ok,
        f"attack={hb_attack} task={hb_task_rows.get(40032)} "
        f"self1={hb_self1} info1={hb_info1_rows}")

    hb_snap_claim0 = role_snapshot(homeboss)
    hb_bag_claim0 = dict(bag_items(homeboss))
    homeboss_flush(homeboss)
    hb_claim1 = homeboss_get_reward(homeboss)
    hb_claim_frames = homeboss_flush(homeboss)
    hb_info_pushes = [f for f in hb_claim_frames if f.cmd == SC_HOMEBOSS_INFO]
    hb_coin_push = next(f for f in hb_claim_frames if f.cmd == 0x277D)
    hb_gold_push = next(f for f in hb_claim_frames if f.cmd == 0x277F)
    hb_coin_r = Reader(hb_coin_push.payload)
    hb_gold_r = Reader(hb_gold_push.payload)
    hb_coin_after, hb_badge_after = hb_coin_r.u64(), hb_coin_r.u64()
    hb_diamond_after = hb_gold_r.u32()
    hb_claim_info_rows = []
    if hb_info_pushes:
        hb_push_r = Reader(hb_info_pushes[-1].payload)
        hb_claim_info_rows = [read_hb_row(hb_push_r) for _ in range(2)]
    hb_bag_claim1 = dict(bag_items(homeboss))
    hb_claim2 = homeboss_get_reward(homeboss)
    hb_claim_ok = (
        hb_claim1 == 1
        and hb_coin_after == hb_snap_claim0["coin"] + 200
        and hb_badge_after == hb_snap_claim0["badge"] + 10
        and hb_diamond_after == hb_snap_claim0["gold"] + 20
        and hb_bag_claim1.get(HOME_BOSS_REWARD_ITEM, 0)
            == hb_bag_claim0.get(HOME_BOSS_REWARD_ITEM, 0) + 2
        and len(hb_info_pushes) == 1 and len(hb_claim_info_rows) == 2
        and hb_claim_info_rows[0]["boss_type"] == 1
        and hb_claim_info_rows[0]["dungeon"] == 2
        and hb_claim_info_rows[0]["reward_state"] == 0
        and hb_claim_info_rows[0]["is_read"] == 0
        and hb_claim_info_rows[0]["now_blood"] == hb_claim_info_rows[0]["total_blood"]
        and hb_claim_info_rows[0]["reward"] == homeboss_expected_reward(1)
        and hb_claim_info_rows[1]["activ"] == 0
        and hb_claim2 == 2)
    failures += not step(
        "M53 cs_homeboss_get_reward grants 200 gold/20 diamond/10 badge/item, "
        "advances to stage 1 and pushes refreshed 0x3D56",
        hb_claim_ok,
        f"status=({hb_claim1},{hb_claim2}) coin={hb_snap_claim0['coin']}->"
        f"{hb_coin_after} badge={hb_snap_claim0['badge']}->{hb_badge_after} "
        f"diamond={hb_snap_claim0['gold']}->{hb_diamond_after} "
        f"bag={hb_bag_claim0.get(HOME_BOSS_REWARD_ITEM, 0)}->"
        f"{hb_bag_claim1.get(HOME_BOSS_REWARD_ITEM, 0)} "
        f"pushes={[(hex(f.cmd)) for f in hb_claim_frames]} "
        f"info={hb_claim_info_rows}")

    mail_draw(homeboss, mail_grant(homeboss, MAIL_BOX, MAIL_TID, "hb diamond",
                                  20008, 200))
    homeboss_flush(homeboss)
    hb_snap_buy0 = role_snapshot(homeboss)
    hb_buy1_cmd, hb_buy1_status, hb_buy1_new, hb_buy1_done = homeboss_buy(homeboss, 1)
    hb_buy1_frames = homeboss_flush(homeboss)
    hb_buy1_coin = next(f for f in hb_buy1_frames if f.cmd == 0x277D)
    hb_buy1_gold = next(f for f in hb_buy1_frames if f.cmd == 0x277F)
    hb_buy1_coin_r = Reader(hb_buy1_coin.payload)
    hb_buy1_coin_r.u64()
    hb_buy1_coin_r.u64()
    hb_buy1_diamond = Reader(hb_buy1_gold.payload).u32()
    hb_self2_cmd, hb_self2, hb_self2_done = homeboss_self(homeboss)
    hb_buy1_ok = (
        hb_buy1_cmd == SC_HOMEBOSS_BUY_TIMES and hb_buy1_status == 1
        and hb_buy1_new == 1 and hb_buy1_done
        and hb_buy1_diamond == hb_snap_buy0["gold"] - 50
        and hb_self2 == (3, 1, HOME_BOSS_MAX_TIMES, HOME_BOSS_BUY_COSTS))
    hb_buy2_cmd, hb_buy2_status, hb_buy2_new, hb_buy2_done = homeboss_buy(homeboss, 1)
    hb_buy2_frames = homeboss_flush(homeboss)
    hb_buy2_gold = next(f for f in hb_buy2_frames if f.cmd == 0x277F)
    hb_buy2_diamond = Reader(hb_buy2_gold.payload).u32()
    hb_self3_cmd, hb_self3, hb_self3_done = homeboss_self(homeboss)
    hb_snap_buy_bad = role_snapshot(homeboss)
    hb_buy_bad_cmd, hb_buy_bad_status, hb_buy_bad_new, hb_buy_bad_done = (
        homeboss_buy(homeboss, 2))
    hb_buy_bad_frames = homeboss_flush(homeboss)
    hb_self_bad_cmd, hb_self_bad, hb_self_bad_done = homeboss_self(homeboss)
    hb_snap_buy_after = role_snapshot(homeboss)
    failures += not step(
        "M53 cs_homeboss_buy_times charges the 50/80 ladder, raises fights and "
        "refuses over maxTimes without charging",
        hb_buy1_ok and hb_buy2_status == 1 and hb_buy2_new == 2
        and hb_buy2_done and hb_buy2_diamond == hb_buy1_diamond - 80
        and hb_self3 == (4, 2, HOME_BOSS_MAX_TIMES, HOME_BOSS_BUY_COSTS)
        and hb_buy_bad_status == 2 and hb_buy_bad_new is None
        and hb_buy_bad_done
        and hb_self_bad == hb_self3
        and hb_snap_buy_after["gold"] == hb_snap_buy_bad["gold"],
        f"buy1={(hb_buy1_status, hb_buy1_new, hb_buy1_diamond, hb_self2)} "
        f"buy2={(hb_buy2_status, hb_buy2_new, hb_buy2_diamond, hb_self3)} "
        f"bad={(hb_buy_bad_status, hb_buy_bad_new, hb_buy_bad_frames, hb_self_bad)} "
        f"diamond={hb_snap_buy_bad['gold']}->{hb_snap_buy_after['gold']}")
    homeboss.close()

    # 28t''. M41 装备兑换 (cs_item_x_get 0x29A2 -> 0x29A3). PM_LayerExchangeEquipMain
    # has five tabs: key stones (target 7010..7080, packed cost (id<<32)|1,
    # 500 diamonds), Apollo/Genesis/Kryss suit exchange (4 rank-0 same-star
    # non-pink spirit gear, target 10719..10724 / 10725..10730 / 10750..10755)
    # and trainer exchange (4 Type 47..55 items + 100 tickets, target
    # 15813..15818 or 6061..6063). Fresh accounts keep the shared bag untouched.
    xg = login_extra(account + "xg")
    xg_setup = (
        (7010, 1, "xg key stone 7010"),
        (10701, 1, "xg apollo cost 1"),
        (10703, 1, "xg apollo cost 2"),
        (10704, 1, "xg apollo cost 3"),
        (10705, 1, "xg apollo cost 4"),
        (10702, 1, "xg genesis cost 1"),
        (10707, 1, "xg genesis cost 2"),
        (10708, 1, "xg genesis cost 3"),
        (10710, 1, "xg genesis cost 4"),
        (10711, 1, "xg kryss cost 1"),
        (10712, 1, "xg kryss cost 2"),
        (10713, 1, "xg kryss cost 3"),
        (10714, 1, "xg kryss cost 4"),
        (15801, 1, "xg trainer cost 1"),
        (15802, 1, "xg trainer cost 2"),
        (15803, 1, "xg trainer cost 3"),
        (15804, 1, "xg trainer cost 4"),
        (5005, 1, "xg rune wrong type"),
        (20008, 1000, "xg diamonds"))
    for xg_item, xg_count, xg_title in xg_setup:
        mail_draw(xg, mail_grant(xg, MAIL_BOX, MAIL_TID, xg_title,
                                 xg_item, xg_count))
    xg_bag0 = dict(bag_items(xg))
    xg_snap0 = role_snapshot(xg)
    xg_bad_target = item_x_get(xg, 9999, [])
    xg_missing = item_x_get(xg, 10719, [999998, 10701, 10703, 10704])
    xg_short = item_x_get(xg, 10719, [10701, 10703])
    xg_type = item_x_get(xg, 10719, [10701, 10703, 10704, 5005])
    xg_m5_type = item_x_get(xg, 7020, [(5005 << 32) | 1])
    xg_m8_ticket = item_x_get(xg, 15813, [15801, 15802, 15803, 15804])
    xg_m8_type = item_x_get(xg, 15813, [10701, 15801, 15802, 15803])
    xg_bag_ref = dict(bag_items(xg))
    xg_snap_ref = role_snapshot(xg)
    xg_tracked = (7010, 10701, 10703, 10704, 10705, 10702, 10707, 10708,
                  10710, 10711, 10712, 10713, 10714, 15801, 15802, 15803,
                  15804, 5005, 7020, 10719, 10725, 10750, 15813)
    failures += not step(
        "M41 cs_item_x_get refuses target 2, missing cost 3, wrong count/"
        "short tickets 4 and bad cost type 5 without mutating the bag",
        xg_bad_target == (2, True) and xg_missing == (3, True)
        and xg_short == (4, True) and xg_type == (5, True)
        and xg_m5_type == (5, True) and xg_m8_ticket == (4, True)
        and xg_m8_type == (5, True)
        and all(xg_bag_ref.get(k, 0) == xg_bag0.get(k, 0)
                for k in xg_tracked)
        and xg_snap_ref["gold"] == xg_snap0["gold"],
        f"refusal=({xg_bad_target},{xg_missing},{xg_short},{xg_type},"
        f"{xg_m5_type},{xg_m8_ticket},{xg_m8_type}) "
        f"bag={ {k: xg_bag_ref.get(k, 0) for k in xg_tracked} } "
        f"diamond={xg_snap0['gold']}->{xg_snap_ref['gold']}")

    xg_m5 = item_x_get(xg, 7020, [(7010 << 32) | 1])
    xg_m5_bag = dict(bag_items(xg))
    xg_m5_snap = role_snapshot(xg)
    xg_m6 = item_x_get(xg, 10719, [10701, 10703, 10704, 10705])
    xg_m7 = item_x_get(xg, 10725, [10702, 10707, 10708, 10710])
    xg_m9 = item_x_get(xg, 10750, [10711, 10712, 10713, 10714])
    xg_bag1 = dict(bag_items(xg))
    failures += not step(
        "M41 cs_item_x_get key stone 7020 costs 7010+500 diamonds; suit "
        "modes 6/7/9 consume four star-7 items for 10719/10725/10750",
        xg_m5 == (1, True) and xg_m6 == (1, True)
        and xg_m7 == (1, True) and xg_m9 == (1, True)
        and xg_m5_bag.get(7010, 0) == xg_bag0.get(7010, 0) - 1
        and xg_m5_bag.get(7020, 0) == xg_bag0.get(7020, 0) + 1
        and xg_m5_snap["gold"] == xg_snap0["gold"] - 500
        and xg_bag1.get(10719, 0) == xg_bag0.get(10719, 0) + 1
        and xg_bag1.get(10725, 0) == xg_bag0.get(10725, 0) + 1
        and xg_bag1.get(10750, 0) == xg_bag0.get(10750, 0) + 1
        and all(xg_bag1.get(k, 0) == 0 for k in (
            10701, 10703, 10704, 10705, 10702, 10707, 10708, 10710,
            10711, 10712, 10713, 10714)),
        f"status=({xg_m5},{xg_m6},{xg_m7},{xg_m9}) "
        f"m5bag={ {k: xg_m5_bag.get(k, 0) for k in (7010,7020)} } "
        f"diamond={xg_snap0['gold']}->{xg_m5_snap['gold']} "
        f"targets={ {k: xg_bag1.get(k, 0) for k in (10719,10725,10750)} } "
        f"costs={ {k: xg_bag1.get(k, 0) for k in (10701,10702,10711)} }")
    xg.close()

    xgi = login_extra(account + "xgi")
    mail_draw(xgi, mail_grant(xgi, MAIL_BOX, MAIL_TID, "xgi key stone",
                              7010, 1))
    xgi_bag0 = dict(bag_items(xgi))
    xgi_short = item_x_get(xgi, 7020, [(7010 << 32) | 1])
    xgi_bag1 = dict(bag_items(xgi))
    failures += not step(
        "M41 cs_item_x_get key stone exchange answers 4 when diamonds < 500",
        xgi_short == (4, True)
        and xgi_bag1.get(7010) == xgi_bag0.get(7010)
        and xgi_bag1.get(7020, 0) == xgi_bag0.get(7020, 0),
        f"status={xgi_short} bag0={xgi_bag0.get(7010)} "
        f"bag1={xgi_bag1.get(7010)}")
    xgi.close()

    # 28u''. M41 技能宝石合成 (cs_diamond_combine 0x5462 -> 0x5463).
    # xml/item/skillstone chains 3101 -> 3102 (coin 10000): three 3101 gems
    # combine into one 3102 and charge the target row's coin. Refusals 2/3/4/5
    # must leave bag and 金币 untouched; success pushes 0x277D + 0x2984.
    dc = login_extra(account + "dc")
    mail_draw(dc, mail_grant(dc, MAIL_BOX, MAIL_TID, "dc gem 3101 a", 3101, 2))
    dc_bag0 = dict(bag_items(dc))
    dc_snap0 = role_snapshot(dc)
    dc_unknown = diamond_combine(dc, 9999, 1)
    dc_final = diamond_combine(dc, 3701, 1)
    dc_zero = diamond_combine(dc, 3101, 0)
    dc_short = diamond_combine(dc, 3101, 1)
    dc_bag1 = dict(bag_items(dc))
    dc_snap1 = role_snapshot(dc)
    failures += not step(
        "M41 cs_diamond_combine refuses unknown/final gem 2, count 0 as 4 and "
        "short material as 3 without mutating bag or 金币",
        dc_unknown == (2, True) and dc_final == (2, True)
        and dc_zero == (4, True) and dc_short == (3, True)
        and dc_bag1.get(3101, 0) == dc_bag0.get(3101, 0) == 2
        and dc_bag1.get(3102, 0) == dc_bag0.get(3102, 0)
        and dc_bag1.get(3701, 0) == dc_bag0.get(3701, 0)
        and dc_snap1["coin"] == dc_snap0["coin"],
        f"status=({dc_unknown},{dc_final},{dc_zero},{dc_short}) "
        f"bag0={ {k: dc_bag0.get(k, 0) for k in (3101,3102,3701)} } "
        f"bag1={ {k: dc_bag1.get(k, 0) for k in (3101,3102,3701)} } "
        f"coin={dc_snap0['coin']}->{dc_snap1['coin']}")

    mail_draw(dc, mail_grant(dc, MAIL_BOX, MAIL_TID, "dc gem 3101 b", 3101, 1))
    mail_draw(dc, mail_grant(dc, MAIL_BOX, MAIL_TID, "dc gold", 20007, 25000))
    dc_bag2 = dict(bag_items(dc))
    dc_snap2 = role_snapshot(dc)
    dc_ok = diamond_combine(dc, 3101, 1)
    dc.call(CMD_VERSION)
    dc_frames = list(dc.pushes)
    dc.pushes.clear()
    dc_bag3 = dict(bag_items(dc))
    dc_snap3 = role_snapshot(dc)
    dc_frame_cmds = {f.cmd for f in dc_frames}
    failures += not step(
        "M41 cs_diamond_combine consumes 3x3101 + 10000 金币 for one 3102 and "
        "pushes currency and bag refresh",
        dc_ok == (1, True)
        and dc_snap2["coin"] == dc_snap0["coin"] + 25000
        and dc_bag3.get(3101, 0) == dc_bag2.get(3101, 0) - 3 == 0
        and dc_bag3.get(3102, 0) == dc_bag2.get(3102, 0) + 1
        and dc_snap3["coin"] == dc_snap2["coin"] - 10000
        and 0x277D in dc_frame_cmds and 0x2984 in dc_frame_cmds,
        f"status={dc_ok} coin={dc_snap0['coin']}->{dc_snap2['coin']}->"
        f"{dc_snap3['coin']} "
        f"bag2={ {k: dc_bag2.get(k, 0) for k in (3101,3102)} } "
        f"bag3={ {k: dc_bag3.get(k, 0) for k in (3101,3102)} } "
        f"frames={[hex(c) for c in sorted(dc_frame_cmds)]}")

    dc_coinshort = login_extra(account + "dci")
    mail_draw(dc_coinshort, mail_grant(
        dc_coinshort, MAIL_BOX, MAIL_TID, "dci gem", 3101, 3))
    dci_bag0 = dict(bag_items(dc_coinshort))
    dci_snap0 = role_snapshot(dc_coinshort)
    dci_res = diamond_combine(dc_coinshort, 3101, 1)
    dci_bag1 = dict(bag_items(dc_coinshort))
    dci_snap1 = role_snapshot(dc_coinshort)
    failures += not step(
        "M41 cs_diamond_combine answers 5 when 金币 < 10000 and keeps gems",
        dci_res == (5, True)
        and dci_bag1.get(3101, 0) == dci_bag0.get(3101, 0) == 3
        and dci_bag1.get(3102, 0) == dci_bag0.get(3102, 0)
        and dci_snap1["coin"] == dci_snap0["coin"],
        f"status={dci_res} bag0={dci_bag0.get(3101)} "
        f"bag1={dci_bag1.get(3101)} coin={dci_snap0['coin']}->"
        f"{dci_snap1['coin']}")
    dc_coinshort.close()

    mail_draw(dc, mail_grant(dc, MAIL_BOX, MAIL_TID, "dc gem 3101 c", 3101, 6))
    mail_draw(dc, mail_grant(dc, MAIL_BOX, MAIL_TID, "dc gold 2", 20007, 25000))
    dc_bag4 = dict(bag_items(dc))
    dc_snap4 = role_snapshot(dc)
    dc_multi = diamond_combine(dc, 3101, 2)
    dc_bag5 = dict(bag_items(dc))
    dc_snap5 = role_snapshot(dc)
    failures += not step(
        "M41 cs_diamond_combine count=2 consumes 6x3101 + 20000 金币 for 2x3102",
        dc_multi == (1, True)
        and dc_bag5.get(3101, 0) == dc_bag4.get(3101, 0) - 6 == 0
        and dc_bag5.get(3102, 0) == dc_bag4.get(3102, 0) + 2 == 3
        and dc_snap5["coin"] == dc_snap4["coin"] - 20000,
        f"status={dc_multi} "
        f"bag4={ {k: dc_bag4.get(k, 0) for k in (3101,3102)} } "
        f"bag5={ {k: dc_bag5.get(k, 0) for k in (3101,3102)} } "
        f"coin={dc_snap4['coin']}->{dc_snap5['coin']}")
    dc.close()

    # 28v. M41 技能宝石批量合成 (cs_diamond_batch_combine 0x5471 -> 0x5472).
    # onResetWnd selects every non-final gem stack in the Type/SType tab and
    # previews the root-up cascade; the server performs it up to available
    # 金币, answering 1 full, 8 partial, 2 no target, 3 insufficient gems,
    # 4 abnormal and 5 no gold, then pushes 0x277D + 0x2984 on 1/8.
    db = login_extra(account + "db")
    mail_draw(db, mail_grant(db, MAIL_BOX, MAIL_TID, "db gem 3101", 3101, 2))
    mail_draw(db, mail_grant(db, MAIL_BOX, MAIL_TID, "db gem 3103", 3103, 1))
    db_bag0 = dict(bag_items(db))
    db_snap0 = role_snapshot(db)
    db_empty = diamond_batch_combine(db, [])
    db_unknown = diamond_batch_combine(db, [9999])
    db_final = diamond_batch_combine(db, [3701])
    db_dup = diamond_batch_combine(db, [3101, 3101])
    db_mixed = diamond_batch_combine(db, [3101, 3103])
    db_short = diamond_batch_combine(db, [3101])
    db_unowned = diamond_batch_combine(db, [3105])
    db_bag1 = dict(bag_items(db))
    db_snap1 = role_snapshot(db)
    failures += not step(
        "M41 cs_diamond_batch_combine refuses empty/duplicate 4, unknown/final "
        "2, mixed chain 4 and short/unowned 3 without mutating",
        db_empty == (4, True) and db_unknown == (2, True)
        and db_final == (2, True) and db_dup == (4, True)
        and db_mixed == (4, True) and db_short == (3, True)
        and db_unowned == (3, True)
        and db_bag1.get(3101, 0) == db_bag0.get(3101, 0) == 2
        and db_bag1.get(3103, 0) == db_bag0.get(3103, 0) == 1
        and db_bag1.get(3102, 0) == db_bag0.get(3102, 0)
        and db_bag1.get(3201, 0) == db_bag0.get(3201, 0)
        and db_snap1["coin"] == db_snap0["coin"],
        f"status=({db_empty},{db_unknown},{db_final},{db_dup},{db_mixed},"
        f"{db_short},{db_unowned}) "
        f"bag0={ {k: db_bag0.get(k, 0) for k in (3101,3102,3103,3201)} } "
        f"bag1={ {k: db_bag1.get(k, 0) for k in (3101,3102,3103,3201)} } "
        f"coin={db_snap0['coin']}->{db_snap1['coin']}")
    db.close()

    dbc = login_extra(account + "dbc")
    mail_draw(dbc, mail_grant(dbc, MAIL_BOX, MAIL_TID, "dbc gem 3101", 3101, 3))
    mail_draw(dbc, mail_grant(dbc, MAIL_BOX, MAIL_TID, "dbc gem 3102", 3102, 2))
    mail_draw(dbc, mail_grant(dbc, MAIL_BOX, MAIL_TID, "dbc gold", 20007, 100000))
    dbc_bag0 = dict(bag_items(dbc))
    dbc_snap0 = role_snapshot(dbc)
    dbc_res = diamond_batch_combine(dbc, [3101, 3102])
    dbc.call(CMD_VERSION)
    dbc_frames = list(dbc.pushes)
    dbc.pushes.clear()
    dbc_bag1 = dict(bag_items(dbc))
    dbc_snap1 = role_snapshot(dbc)
    dbc_frame_cmds = {f.cmd for f in dbc_frames}
    failures += not step(
        "M41 cs_diamond_batch_combine cascades 3x3101+2x3102 -> 3201 for "
        "60000 金币 and pushes currency + bag refresh",
        dbc_res == (1, True)
        and dbc_bag1.get(3101, 0) == 0
        and dbc_bag1.get(3102, 0) == 0
        and dbc_bag1.get(3201, 0) == dbc_bag0.get(3201, 0) + 1
        and dbc_snap1["coin"] == dbc_snap0["coin"] - 60000
        and 0x277D in dbc_frame_cmds and 0x2984 in dbc_frame_cmds,
        f"status={dbc_res} "
        f"bag0={ {k: dbc_bag0.get(k, 0) for k in (3101,3102,3201)} } "
        f"bag1={ {k: dbc_bag1.get(k, 0) for k in (3101,3102,3201)} } "
        f"coin={dbc_snap0['coin']}->{dbc_snap1['coin']} "
        f"frames={[hex(c) for c in sorted(dbc_frame_cmds)]}")
    dbc.close()

    dbp = login_extra(account + "dbp")
    mail_draw(dbp, mail_grant(dbp, MAIL_BOX, MAIL_TID, "dbp gem 3101", 3101, 3))
    mail_draw(dbp, mail_grant(dbp, MAIL_BOX, MAIL_TID, "dbp gem 3102", 3102, 2))
    mail_draw(dbp, mail_grant(dbp, MAIL_BOX, MAIL_TID, "dbp gold", 20007, 15000))
    dbp_bag0 = dict(bag_items(dbp))
    dbp_snap0 = role_snapshot(dbp)
    dbp_res = diamond_batch_combine(dbp, [3101, 3102])
    dbp.call(CMD_VERSION)
    dbp_frames = list(dbp.pushes)
    dbp.pushes.clear()
    dbp_bag1 = dict(bag_items(dbp))
    dbp_snap1 = role_snapshot(dbp)
    dbp_frame_cmds = {f.cmd for f in dbp_frames}
    failures += not step(
        "M41 cs_diamond_batch_combine stops after the affordable root step, "
        "answers 8 partial and leaves 3x3102 + 5000 金币",
        dbp_res == (8, True)
        and dbp_bag1.get(3101, 0) == 0
        and dbp_bag1.get(3102, 0) == dbp_bag0.get(3102, 0) + 1 == 3
        and dbp_bag1.get(3201, 0) == dbp_bag0.get(3201, 0)
        and dbp_snap1["coin"] == dbp_snap0["coin"] - 10000
        and 0x277D in dbp_frame_cmds and 0x2984 in dbp_frame_cmds,
        f"status={dbp_res} "
        f"bag0={ {k: dbp_bag0.get(k, 0) for k in (3101,3102,3201)} } "
        f"bag1={ {k: dbp_bag1.get(k, 0) for k in (3101,3102,3201)} } "
        f"coin={dbp_snap0['coin']}->{dbp_snap1['coin']} "
        f"frames={[hex(c) for c in sorted(dbp_frame_cmds)]}")
    dbp.close()

    dbg = login_extra(account + "dbg")
    mail_draw(dbg, mail_grant(dbg, MAIL_BOX, MAIL_TID, "dbg gem 3101", 3101, 3))
    dbg_bag0 = dict(bag_items(dbg))
    dbg_snap0 = role_snapshot(dbg)
    dbg_res = diamond_batch_combine(dbg, [3101])
    dbg_bag1 = dict(bag_items(dbg))
    dbg_snap1 = role_snapshot(dbg)
    failures += not step(
        "M41 cs_diamond_batch_combine answers 5 when 金币 cannot afford the "
        "first 10000 combine and keeps 3x3101",
        dbg_res == (5, True)
        and dbg_bag1.get(3101, 0) == dbg_bag0.get(3101, 0) == 3
        and dbg_bag1.get(3102, 0) == dbg_bag0.get(3102, 0)
        and dbg_snap1["coin"] == dbg_snap0["coin"],
        f"status={dbg_res} bag0={dbg_bag0.get(3101)} "
        f"bag1={dbg_bag1.get(3101)} coin={dbg_snap0['coin']}->"
        f"{dbg_snap1['coin']}")
    dbg.close()

    # 28x. M41 飞机装备加载 (cs_plane_item_equip 0x5b09 -> 0x5b0a).
    # TK_SceneLoading::initDataOnFrame sends 0x5b09 right after cs_item_equip;
    # ItemManager::onServerMsgRecv parses 0x5b0a with sc_item_equip, so the
    # reply is u16 count + EquipRecord rows. The server reports only current
    # plane_equip rows (plane template + bag item must still exist), using the
    # plane slot as ItemData+0x48 pos and owner ger 0.
    pe = login_extra(account + "pe")
    pe_empty_reader = Reader(pe.call(CMD_PLANE_ITEM_EQUIP).payload)
    pe_empty = read_plane_item_equip(pe_empty_reader)
    pe_empty_tail = pe_empty_reader.pos == len(pe_empty_reader.data)
    mail_draw(pe, mail_grant(pe, MAIL_BOX, MAIL_TID, "pe plane A", PLANE_ITEM_A, 1))
    mail_draw(pe, mail_grant(pe, MAIL_BOX, MAIL_TID, "pe plane B", PLANE_ITEM_B, 1))
    pe_eq_a = Reader(pe.call(
        CMD_PLANE_EQUIP, struct.pack(">HHQH", 6, 2, PLANE_ITEM_A, 0)).payload).u8()
    pe_eq_b = Reader(pe.call(
        CMD_PLANE_EQUIP, struct.pack(">HHQH", 7, 4, PLANE_ITEM_B, 0)).payload).u8()
    pe_reader = Reader(pe.call(CMD_PLANE_ITEM_EQUIP).payload)
    pe_rows = read_plane_item_equip(pe_reader)
    pe_tail = pe_reader.pos == len(pe_reader.data)
    pe_after_first_down = Reader(pe.call(
        CMD_PLANE_DOWN_EQUIP, struct.pack(">HH", 6, 2)).payload).u8()
    pe_one_reader = Reader(pe.call(CMD_PLANE_ITEM_EQUIP).payload)
    pe_one = read_plane_item_equip(pe_one_reader)
    pe_one_tail = pe_one_reader.pos == len(pe_one_reader.data)
    pe_after_second_down = Reader(pe.call(
        CMD_PLANE_DOWN_EQUIP, struct.pack(">HH", 7, 4)).payload).u8()
    pe_zero_reader = Reader(pe.call(CMD_PLANE_ITEM_EQUIP).payload)
    pe_zero = read_plane_item_equip(pe_zero_reader)
    pe_zero_tail = pe_zero_reader.pos == len(pe_zero_reader.data)
    pe.close()
    failures += not step(
        "M41 cs_plane_item_equip 0x5b09 returns plane-equipped EquipRecord rows "
        "with slot pos and tracks equip/down state",
        pe_empty == [] and pe_empty_tail
        and pe_eq_a == PLANE_EQUIP_OK and pe_eq_b == PLANE_EQUIP_OK
        and len(pe_rows) == 2 and pe_tail
        and [(row["uid"], row["item_id"], row["ger_id"], row["pos"])
             for row in pe_rows]
        == [(PLANE_ITEM_A, PLANE_ITEM_A, 0, 2),
            (PLANE_ITEM_B, PLANE_ITEM_B, 0, 4)]
        and all(row["level"] == 1 and row["rank"] == 0
                and row["attrs"] == [] and row["mini_nature"] == 0
                and row["mini_level"] == 0 and row["mini_exp"] == 0
                for row in pe_rows)
        and pe_after_first_down == PLANE_EQUIP_OK
        and len(pe_one) == 1 and pe_one_tail
        and (pe_one[0]["uid"], pe_one[0]["item_id"], pe_one[0]["pos"])
        == (PLANE_ITEM_B, PLANE_ITEM_B, 4)
        and pe_after_second_down == PLANE_EQUIP_OK
        and pe_zero == [] and pe_zero_tail,
        f"empty={pe_empty}/{pe_empty_tail} eq=({pe_eq_a},{pe_eq_b}) "
        f"rows={[(r['uid'], r['item_id'], r['ger_id'], r['pos']) for r in pe_rows]}"
        f"/{pe_tail} one={[(r['uid'], r['item_id'], r['pos']) for r in pe_one]}"
        f"/{pe_one_tail} zero={pe_zero}/{pe_zero_tail}")

    # 28y. M41 专属装备 (PM_ExcluEquipManager):
    # 0x27a0 {empty} -> 0x27a1 {u8 flag}; 0x2985
    # {u64 itemUID,u32 costID,u16 count} -> 0x2986 {u8 status}. Each 34100
    # 能量源石 adds excluisve_item_exp (10), thresholds come from
    # xml/ger_exclusive/equip_exp. Success pre-pushes 0x2984 before 0x2986.
    ex = login_extra(account + "ex")
    ex_flag0 = exclue_equip_flag(ex)
    mail_draw(ex, mail_grant(ex, MAIL_BOX, MAIL_TID, "ex star4 item",
                             EXCLUE_EQUIP_STAR4_ITEM, 1))
    mail_draw(ex, mail_grant(ex, MAIL_BOX, MAIL_TID, "ex stone",
                             EXCLUE_EQUIP_COST_ITEM, 1))
    ex_bag0 = dict(bag_items(ex))
    ex_invalid_count = exclue_equip_levelup(
        ex, EXCLUE_EQUIP_STAR4_ITEM, EXCLUE_EQUIP_COST_ITEM, 0)
    ex_bad_cost = exclue_equip_levelup(
        ex, EXCLUE_EQUIP_STAR4_ITEM, 20007, 1)
    ex_bad_target = exclue_equip_levelup(ex, 9999, EXCLUE_EQUIP_COST_ITEM, 1)
    ex_short = exclue_equip_levelup(
        ex, EXCLUE_EQUIP_STAR4_ITEM, EXCLUE_EQUIP_COST_ITEM, 2)
    ex_bag1 = dict(bag_items(ex))
    ex_flag1 = exclue_equip_flag(ex)
    failures += not step(
        "M41 cs_exclue_equip_levelup refuses count 0/wrong cost 1, unknown "
        "target 2, short stone 3 and leaves flag 0 and bag untouched",
        ex_flag0 == (0, True) and ex_flag1 == (0, True)
        and ex_invalid_count == (EXCLUE_EQUIP_INVALID, True)
        and ex_bad_cost == (EXCLUE_EQUIP_INVALID, True)
        and ex_bad_target == (EXCLUE_EQUIP_NO_ITEM, True)
        and ex_short == (EXCLUE_EQUIP_NO_COST, True)
        and ex_bag1.get(EXCLUE_EQUIP_STAR4_ITEM)
        == ex_bag0.get(EXCLUE_EQUIP_STAR4_ITEM) == 1
        and ex_bag1.get(EXCLUE_EQUIP_COST_ITEM)
        == ex_bag0.get(EXCLUE_EQUIP_COST_ITEM) == 1,
        f"flag=({ex_flag0},{ex_flag1}) status=({ex_invalid_count},"
        f"{ex_bad_cost},{ex_bad_target},{ex_short}) "
        f"bag0={ {k: ex_bag0.get(k, 0) for k in (EXCLUE_EQUIP_STAR4_ITEM, EXCLUE_EQUIP_COST_ITEM)} } "
        f"bag1={ {k: ex_bag1.get(k, 0) for k in (EXCLUE_EQUIP_STAR4_ITEM, EXCLUE_EQUIP_COST_ITEM)} }")

    mail_draw(ex, mail_grant(ex, MAIL_BOX, MAIL_TID, "ex stones more",
                             EXCLUE_EQUIP_COST_ITEM, 3))
    ex.pushes.clear()
    ex_lv1 = exclue_equip_levelup(
        ex, EXCLUE_EQUIP_STAR4_ITEM, EXCLUE_EQUIP_COST_ITEM, 1)
    ex_frames = list(ex.pushes)
    ex.pushes.clear()
    ex_levels1 = bag_levels(ex)
    ex_exps1 = bag_item_exps(ex)
    ex_bag2 = dict(bag_items(ex))
    ex_flag2 = exclue_equip_flag(ex)
    ex_lv2 = exclue_equip_levelup(
        ex, EXCLUE_EQUIP_STAR4_ITEM, EXCLUE_EQUIP_COST_ITEM, 1)
    ex_levels2 = bag_levels(ex)
    ex_exps2 = bag_item_exps(ex)
    ex_bag3 = dict(bag_items(ex))
    failures += not step(
        "M41 cs_exclue_equip_levelup star4 stone1 -> level2/exp10, stone1 -> "
        "level3/exp20, consumes 34100, pre-pushes 0x2984 and flips flag to 1",
        ex_lv1 == (EXCLUE_EQUIP_OK, True)
        and ex_lv2 == (EXCLUE_EQUIP_OK, True)
        and 0x2984 in {f.cmd for f in ex_frames}
        and ex_flag2 == (1, True)
        and ex_levels1.get(EXCLUE_EQUIP_STAR4_ITEM) == 2
        and ex_exps1.get(EXCLUE_EQUIP_STAR4_ITEM) == 10
        and ex_bag2.get(EXCLUE_EQUIP_COST_ITEM) == 3
        and ex_levels2.get(EXCLUE_EQUIP_STAR4_ITEM) == 3
        and ex_exps2.get(EXCLUE_EQUIP_STAR4_ITEM) == 20
        and ex_bag3.get(EXCLUE_EQUIP_COST_ITEM) == 2,
        f"status=({ex_lv1},{ex_lv2}) frames={[hex(f.cmd) for f in ex_frames]} "
        f"flag={ex_flag2} lv1={ex_levels1.get(EXCLUE_EQUIP_STAR4_ITEM)}/"
        f"exp{ex_exps1.get(EXCLUE_EQUIP_STAR4_ITEM)} "
        f"lv2={ex_levels2.get(EXCLUE_EQUIP_STAR4_ITEM)}/"
        f"exp{ex_exps2.get(EXCLUE_EQUIP_STAR4_ITEM)} "
        f"stones={ex_bag2.get(EXCLUE_EQUIP_COST_ITEM)}/"
        f"{ex_bag3.get(EXCLUE_EQUIP_COST_ITEM)}")
    ex.close()

    ex7 = login_extra(account + "ex7")
    ex7_flag0 = exclue_equip_flag(ex7)
    mail_draw(ex7, mail_grant(ex7, MAIL_BOX, MAIL_TID, "ex7 star7 item",
                              EXCLUE_EQUIP_STAR7_ITEM, 1))
    mail_draw(ex7, mail_grant(ex7, MAIL_BOX, MAIL_TID, "ex7 stone",
                              EXCLUE_EQUIP_COST_ITEM, 1))
    ex7_lv = exclue_equip_levelup(
        ex7, EXCLUE_EQUIP_STAR7_ITEM, EXCLUE_EQUIP_COST_ITEM, 1)
    ex7_levels = bag_levels(ex7)
    ex7_exps = bag_item_exps(ex7)
    ex7_flag1 = exclue_equip_flag(ex7)
    failures += not step(
        "M41 cs_exclue_equip_levelup star7 uses the 109 acc-exp curve (one "
        "stone stays level 1 with exp 10) and flips the flag",
        ex7_flag0 == (0, True) and ex7_lv == (EXCLUE_EQUIP_OK, True)
        and ex7_levels.get(EXCLUE_EQUIP_STAR7_ITEM) == 1
        and ex7_exps.get(EXCLUE_EQUIP_STAR7_ITEM) == 10
        and ex7_flag1 == (1, True),
        f"flag=({ex7_flag0},{ex7_flag1}) status={ex7_lv} "
        f"level={ex7_levels.get(EXCLUE_EQUIP_STAR7_ITEM)} "
        f"exp={ex7_exps.get(EXCLUE_EQUIP_STAR7_ITEM)}")
    ex7.close()

    # 28z. M41 日常奖励面板 (TK_LayerDailyReward / PM_ChampionshipFunctionDialog):
    # 0x2af9 -> 0x2afa {u16 n, n x (u8 type, u8 value, u8 isGet)};
    # 0x2afd {u8 type} -> 0x2afe {u8 status} (+ type/value/isGet on status 1).
    da = login_extra(account + "da")
    da_snap0 = role_snapshot(da)
    da_list0, da_list0_tail = read_daily_reward_list(da)
    da_bad0 = daily_draw(da, 0)
    da_bad3 = daily_draw(da, 3)
    da_list1, da_list1_tail = read_daily_reward_list(da)
    da_title = daily_draw(da, DAILY_TYPE_TITLE)
    da_snap1 = role_snapshot(da)
    da_list2, da_list2_tail = read_daily_reward_list(da)
    da_title_again = daily_draw(da, DAILY_TYPE_TITLE)
    da_snap2 = role_snapshot(da)
    failures += not step(
        "M41 cs_daily_get_list lists title + day1 rewards, cs_daily_draw "
        "refuses invalid types, pays the title badge and refuses a second claim",
        da_list0 == [(DAILY_TYPE_TITLE, 0, 0), (DAILY_TYPE_DAILY, 1, 0)]
        and da_list0_tail
        and da_bad0 == (DAILY_DRAW_INVALID, None, True)
        and da_bad3 == (DAILY_DRAW_INVALID, None, True)
        and da_list1 == da_list0 and da_list1_tail
        and da_title == (DAILY_DRAW_OK, (DAILY_TYPE_TITLE, 0, 1), True)
        and da_snap1["badge"] == da_snap0["badge"] + DAILY_TITLE_BADGE
        and da_list2 == [(DAILY_TYPE_TITLE, 0, 1), (DAILY_TYPE_DAILY, 1, 0)]
        and da_list2_tail
        and da_title_again == (DAILY_DRAW_ALREADY, None, True)
        and da_snap2["badge"] == da_snap1["badge"],
        f"list0={da_list0}/{da_list0_tail} invalid=({da_bad0},{da_bad3}) "
        f"list1={da_list1}/{da_list1_tail} title={da_title} "
        f"badge={da_snap0['badge']}->{da_snap1['badge']}->{da_snap2['badge']} "
        f"list2={da_list2}/{da_list2_tail} again={da_title_again}")
    da_bag0 = dict(bag_items(da))
    da_day1 = daily_draw(da, DAILY_TYPE_DAILY)
    da_bag1 = dict(bag_items(da))
    da_snap3 = role_snapshot(da)
    da_list3, da_list3_tail = read_daily_reward_list(da)
    da_day1_again = daily_draw(da, DAILY_TYPE_DAILY)
    da_bag2 = dict(bag_items(da))
    da_snap4 = role_snapshot(da)
    failures += not step(
        "M41 cs_daily_draw type 2 pays reward_daily day 1 (20001/20002 x3 + "
        "1000 badge), updates the list to claimed and refuses a second draw",
        da_day1 == (DAILY_DRAW_OK, (DAILY_TYPE_DAILY, 1, 1), True)
        and da_bag1.get(20001, 0) == da_bag0.get(20001, 0) + DAILY_DAY1_COUNT
        and da_bag1.get(20002, 0) == da_bag0.get(20002, 0) + DAILY_DAY1_COUNT
        and da_snap3["badge"] == da_snap2["badge"] + DAILY_DAY1_BADGE
        and da_list3 == [(DAILY_TYPE_TITLE, 0, 1), (DAILY_TYPE_DAILY, 1, 1)]
        and da_list3_tail
        and da_day1_again == (DAILY_DRAW_ALREADY, None, True)
        and da_bag2.get(20001, 0) == da_bag1.get(20001, 0)
        and da_bag2.get(20002, 0) == da_bag1.get(20002, 0)
        and da_snap4["badge"] == da_snap3["badge"],
        f"day1={da_day1} bag0="
        f"{(da_bag0.get(20001), da_bag0.get(20002))} bag1="
        f"{(da_bag1.get(20001), da_bag1.get(20002))} bag2="
        f"{(da_bag2.get(20001), da_bag2.get(20002))} "
        f"badge={da_snap2['badge']}->{da_snap3['badge']}->{da_snap4['badge']} "
        f"list3={da_list3}/{da_list3_tail} again={da_day1_again}")
    da.close()

    # 28aa. M41 Z 纯晶 (PM_ZEquipManager / PM_LayerGerZEquipGrow /
    # PM_LayerGerZEquipRefine): 0x29c2/0x29c4 -> 0x29c3 candidate roll (1/10),
    # 0x29c5 -> 0x29c6 confirm/cancel and 0x29c0 -> 0x29c1 crystal star advance
    # (17401 x6 -> 17501 x1 + 10,000,000 金币).
    ze = login_extra(account + "ze")
    mail_draw(ze, mail_grant(ze, MAIL_BOX, MAIL_TID, "ze crystals",
                             Z_EQUIP_BASE_ITEM, 6))
    mail_draw(ze, mail_grant(ze, MAIL_BOX, MAIL_TID, "ze refine stones",
                             Z_EQUIP_REFINE_ITEM, 60))
    ze_attrs0 = bag_z_attrs(ze).get(Z_EQUIP_BASE_ITEM, [])
    ze_query0 = zequip_refine_attr(ze, Z_EQUIP_BASE_ITEM)
    ze_bad_target = zequip_refine_attr(ze, 9999)
    ze_bad_slot0 = zequip_refine(ze, Z_EQUIP_BASE_ITEM, 0, 1)
    ze_bad_slot5 = zequip_refine(ze, Z_EQUIP_BASE_ITEM, 5, 1)
    ze_bad_count = zequip_refine(ze, Z_EQUIP_BASE_ITEM, 1, 3)
    ze_bad_confirm = zequip_confirm_attr(ze, Z_EQUIP_BASE_ITEM, 1)
    ze_bag_bad = dict(bag_items(ze))
    failures += not step(
        "M41 cs_zequip_refine_attr/refine validate item, slot, count and "
        "pending state without spending 20134",
        len(ze_attrs0) == Z_EQUIP_ATTR_SLOTS
        and [row[0] for row in ze_attrs0] == [1, 2, 3, 4]
        and all(row[1] in Z_EQUIP_ATTR_TYPES and row[2] > 0
                for row in ze_attrs0)
        and ze_query0 == (Z_EQUIP_REFINE_OK, (Z_EQUIP_BASE_ITEM, [], 0), True)
        and ze_bad_target == (Z_EQUIP_REFINE_INVALID, None, True)
        and ze_bad_slot0 == (Z_EQUIP_REFINE_BAD_SLOT, None, True)
        and ze_bad_slot5 == (Z_EQUIP_REFINE_BAD_SLOT, None, True)
        and ze_bad_count == (Z_EQUIP_REFINE_BAD_SLOT, None, True)
        and ze_bad_confirm == (Z_EQUIP_CONFIRM_INVALID, True)
        and ze_bag_bad.get(Z_EQUIP_BASE_ITEM) == 6
        and ze_bag_bad.get(Z_EQUIP_REFINE_ITEM) == 60,
        f"attrs0={ze_attrs0} query0={ze_query0} bad=({ze_bad_target},"
        f"{ze_bad_slot0},{ze_bad_slot5},{ze_bad_count},{ze_bad_confirm}) "
        f"bag={ {k: ze_bag_bad.get(k) for k in (Z_EQUIP_BASE_ITEM, Z_EQUIP_REFINE_ITEM)} }")

    ze.pushes.clear()
    ze_ref1 = zequip_refine(ze, Z_EQUIP_BASE_ITEM, 1, 1)
    ze_ref1_frames = [f.cmd for f in ze.pushes]
    ze_bag1 = dict(bag_items(ze))
    ze_attrs_before = bag_z_attrs(ze).get(Z_EQUIP_BASE_ITEM, [])
    ze_pending1 = zequip_refine_attr(ze, Z_EQUIP_BASE_ITEM)
    ze_confirm_bad = zequip_confirm_attr(ze, Z_EQUIP_BASE_ITEM, 2)
    ze_conflict = zequip_refine(ze, Z_EQUIP_BASE_ITEM, 2, 1)
    ze_bag_conflict = dict(bag_items(ze))
    failures += not step(
        "M41 cs_zequip_refine count 1 rolls one candidate, costs 5 x 20134 "
        "and 0x29c2 replays it for the overlay",
        ze_ref1[0] == Z_EQUIP_REFINE_OK and ze_ref1[2]
        and ze_ref1[1] is not None
        and ze_ref1[1][0] == Z_EQUIP_BASE_ITEM
        and len(ze_ref1[1][1]) == 1 and ze_ref1[1][2] == 1
        and ze_ref1[1][1][0][0] == 1
        and ze_ref1[1][1][0][1] in Z_EQUIP_ATTR_TYPES
        and ze_ref1[1][1][0][2] > 0
        and 0x2976 in ze_ref1_frames
        and ze_bag1.get(Z_EQUIP_REFINE_ITEM) == 55
        and ze_attrs_before == ze_attrs0
        and ze_pending1 == ze_ref1
        and ze_confirm_bad == (Z_EQUIP_CONFIRM_INVALID, True)
        and ze_conflict == (Z_EQUIP_REFINE_BAD_SLOT, None, True)
        and ze_bag_conflict.get(Z_EQUIP_REFINE_ITEM) == 55,
        f"ref1={ze_ref1} frames={[hex(c) for c in ze_ref1_frames]} "
        f"stones={ze_bag1.get(Z_EQUIP_REFINE_ITEM)} "
        f"pending={ze_pending1} confirm_bad={ze_confirm_bad} "
        f"conflict={ze_conflict}")

    ze.pushes.clear()
    ze_confirm1 = zequip_confirm_attr(ze, Z_EQUIP_BASE_ITEM, 1)
    ze_confirm1_frames = [f.cmd for f in ze.pushes]
    ze_attrs1 = bag_z_attrs(ze).get(Z_EQUIP_BASE_ITEM, [])
    ze_query1 = zequip_refine_attr(ze, Z_EQUIP_BASE_ITEM)
    ze_ref1_candidate = ze_ref1[1][1][0] if ze_ref1[1] is not None else None
    failures += not step(
        "M41 cs_zequip_confirm_attr choice 1 applies the rolled candidate to "
        "slot 1, pre-pushes 0x2984 and clears the pending roll",
        ze_confirm1 == (Z_EQUIP_CONFIRM_OK, True)
        and 0x2984 in ze_confirm1_frames
        and len(ze_attrs1) == Z_EQUIP_ATTR_SLOTS
        and ze_ref1_candidate is not None
        and ze_attrs1[0] == ze_ref1_candidate
        and ze_attrs1[1:] == ze_attrs0[1:]
        and ze_query1 == (Z_EQUIP_REFINE_OK, (Z_EQUIP_BASE_ITEM, [], 0), True),
        f"confirm1={ze_confirm1} frames={[hex(c) for c in ze_confirm1_frames]} "
        f"attrs1={ze_attrs1} attrs0={ze_attrs0} query1={ze_query1}")

    ze.pushes.clear()
    ze_ref10 = zequip_refine(ze, Z_EQUIP_BASE_ITEM, 1, 10)
    ze_ref10_frames = [f.cmd for f in ze.pushes]
    ze_bag10 = dict(bag_items(ze))
    ze_pending10 = zequip_refine_attr(ze, Z_EQUIP_BASE_ITEM)
    ze_conflict10 = zequip_refine(ze, Z_EQUIP_BASE_ITEM, 2, 1)
    ze_bag_conflict10 = dict(bag_items(ze))
    failures += not step(
        "M41 cs_zequip_refine count 10 rolls ten candidates, costs 50 x 20134 "
        "and refuses a second roll until confirmed",
        ze_ref10[0] == Z_EQUIP_REFINE_OK and ze_ref10[2]
        and ze_ref10[1] is not None and len(ze_ref10[1][1]) == 10
        and [row[0] for row in ze_ref10[1][1]] == list(range(1, 11))
        and all(row[1] in Z_EQUIP_ATTR_TYPES and row[2] > 0
                for row in ze_ref10[1][1])
        and ze_ref10[1][2] == 1
        and 0x2976 in ze_ref10_frames
        and ze_bag10.get(Z_EQUIP_REFINE_ITEM) == 5
        and ze_pending10 == ze_ref10
        and ze_conflict10 == (Z_EQUIP_REFINE_BAD_SLOT, None, True)
        and ze_bag_conflict10.get(Z_EQUIP_REFINE_ITEM) == 5,
        f"ref10={ze_ref10} frames={[hex(c) for c in ze_ref10_frames]} "
        f"stones={ze_bag10.get(Z_EQUIP_REFINE_ITEM)} pending={ze_pending10} "
        f"conflict={ze_conflict10}")

    ze.pushes.clear()
    ze_confirm10 = zequip_confirm_attr(ze, Z_EQUIP_BASE_ITEM, 10)
    ze_confirm10_frames = [f.cmd for f in ze.pushes]
    ze_attrs10 = bag_z_attrs(ze).get(Z_EQUIP_BASE_ITEM, [])
    ze_ref10_candidate = ze_ref10[1][1][9] if ze_ref10[1] is not None else None
    ze_query10 = zequip_refine_attr(ze, Z_EQUIP_BASE_ITEM)
    ze_short = zequip_refine(ze, Z_EQUIP_BASE_ITEM, 2, 10)
    failures += not step(
        "M41 cs_zequip_confirm_attr choice 10 applies candidate 10 and a "
        "short 20134 stack answers refine status 3",
        ze_confirm10 == (Z_EQUIP_CONFIRM_OK, True)
        and 0x2984 in ze_confirm10_frames
        and ze_ref10_candidate is not None
        and len(ze_attrs10) == Z_EQUIP_ATTR_SLOTS
        and ze_ref10_candidate[0] == 10
        and ze_attrs10[0] == (1, ze_ref10_candidate[1],
                              ze_ref10_candidate[2])
        and ze_attrs10[1:] == ze_attrs1[1:]
        and ze_query10 == (Z_EQUIP_REFINE_OK, (Z_EQUIP_BASE_ITEM, [], 0), True)
        and ze_short == (Z_EQUIP_REFINE_NO_MATERIAL, None, True),
        f"confirm10={ze_confirm10} attrs10={ze_attrs10} "
        f"candidate={ze_ref10_candidate} query10={ze_query10} "
        f"short={ze_short}")

    ze_cancel_ref = zequip_refine(ze, Z_EQUIP_BASE_ITEM, 2, 1)
    ze_cancel = zequip_confirm_attr(ze, Z_EQUIP_BASE_ITEM, 0)
    ze_attrs_cancel = bag_z_attrs(ze).get(Z_EQUIP_BASE_ITEM, [])
    ze_query_cancel = zequip_refine_attr(ze, Z_EQUIP_BASE_ITEM)
    failures += not step(
        "M41 cs_zequip_confirm_attr choice 0 discards a pending roll and "
        "keeps the current attributes",
        ze_cancel_ref[0] == Z_EQUIP_REFINE_OK
        and ze_cancel == (Z_EQUIP_CONFIRM_OK, True)
        and ze_attrs_cancel == ze_attrs10
        and ze_query_cancel == (Z_EQUIP_REFINE_OK, (Z_EQUIP_BASE_ITEM, [], 0),
                                True),
        f"res={ze_cancel_ref} cancel={ze_cancel} "
        f"attrs={ze_attrs_cancel}/{ze_attrs10} query={ze_query_cancel}")

    ze_snap0 = role_snapshot(ze)
    ze_adv_bad = zequip_advance(ze, 9999, [9999] * 5)
    ze_adv_wrong = zequip_advance(
        ze, Z_EQUIP_BASE_ITEM,
        [Z_EQUIP_BASE_ITEM] * 4 + [Z_EQUIP_REFINE_ITEM])
    ze_adv_short = zequip_advance(ze, Z_EQUIP_BASE_ITEM, [Z_EQUIP_BASE_ITEM] * 4)
    ze_adv_no_gold = zequip_advance(
        ze, Z_EQUIP_BASE_ITEM, [Z_EQUIP_BASE_ITEM] * 5)
    ze_bag_adv_bad = dict(bag_items(ze))
    failures += not step(
        "M41 cs_zequip_advance refuses unknown target 1, wrong/short cost 2 "
        "and missing 10,000,000 coin 3 without consuming crystals",
        ze_adv_bad == (Z_EQUIP_ADVANCE_INVALID, True)
        and ze_adv_wrong == (Z_EQUIP_ADVANCE_NO_MATERIAL, True)
        and ze_adv_short == (Z_EQUIP_ADVANCE_NO_MATERIAL, True)
        and ze_adv_no_gold == (Z_EQUIP_ADVANCE_NO_GOLD, True)
        and ze_bag_adv_bad.get(Z_EQUIP_BASE_ITEM) == 6
        and ze_bag_adv_bad.get(Z_EQUIP_AIM_ITEM, 0) == 0
        and ze_bag_adv_bad.get(Z_EQUIP_REFINE_ITEM, 0) == 0
        and ze_snap0["coin"] < Z_EQUIP_ADVANCE_GOLD,
        f"adv=({ze_adv_bad},{ze_adv_wrong},{ze_adv_short},{ze_adv_no_gold}) "
        f"bag={ {k: ze_bag_adv_bad.get(k, 0) for k in (Z_EQUIP_BASE_ITEM, Z_EQUIP_AIM_ITEM, Z_EQUIP_REFINE_ITEM)} } "
        f"coin={ze_snap0['coin']}")

    mail_draw(ze, mail_grant(ze, MAIL_BOX, MAIL_TID, "ze gold",
                             20007, Z_EQUIP_ADVANCE_GOLD))
    ze_snap_gold = role_snapshot(ze)
    ze.pushes.clear()
    ze_adv_ok = zequip_advance(ze, Z_EQUIP_BASE_ITEM,
                               [Z_EQUIP_BASE_ITEM] * 5)
    ze_adv_frames = [f.cmd for f in ze.pushes]
    ze_bag_after = dict(bag_items(ze))
    ze_snap_after = role_snapshot(ze)
    ze_attrs_aim = bag_z_attrs(ze).get(Z_EQUIP_AIM_ITEM, [])
    ze_query_aim = zequip_refine_attr(ze, Z_EQUIP_AIM_ITEM)
    failures += not step(
        "M41 cs_zequip_advance consumes 1 target + 5 copies of 17401 and "
        "10,000,000 coin, grants 17501 with 4 attrs and pre-pushes 0x2984",
        ze_adv_ok == (Z_EQUIP_ADVANCE_OK, True)
        and 0x2984 in ze_adv_frames
        and ze_bag_after.get(Z_EQUIP_BASE_ITEM, 0) == 0
        and ze_bag_after.get(Z_EQUIP_AIM_ITEM) == 1
        and ze_snap_after["coin"]
        == ze_snap_gold["coin"] - Z_EQUIP_ADVANCE_GOLD
        and len(ze_attrs_aim) == Z_EQUIP_ATTR_SLOTS
        and [row[0] for row in ze_attrs_aim] == [1, 2, 3, 4]
        and ze_attrs_aim[0] == ze_attrs_cancel[0]
        and all(row[1] in Z_EQUIP_ATTR_TYPES and row[2] > 0
                for row in ze_attrs_aim)
        and ze_query_aim == (Z_EQUIP_REFINE_OK, (Z_EQUIP_AIM_ITEM, [], 0),
                             True),
        f"adv={ze_adv_ok} frames={[hex(c) for c in ze_adv_frames]} "
        f"bag={(ze_bag_after.get(Z_EQUIP_BASE_ITEM, 0), ze_bag_after.get(Z_EQUIP_AIM_ITEM))} "
        f"coin={ze_snap_gold['coin']}->{ze_snap_after['coin']} "
        f"attrs={ze_attrs_aim}/{ze_attrs_cancel} query={ze_query_aim}")
    ze.close()

    # 30. M41 阵型装备洗炼 (PM_FormationEquipManager 0x46b7/0x46b9/0x46ba).
    fe = login_extra(account + "fe")
    mail_draw(fe, mail_grant(fe, MAIL_BOX, MAIL_TID, "fe gem",
                             FORMATION_EQUIP_ITEM_A, 1))
    mail_draw(fe, mail_grant(fe, MAIL_BOX, MAIL_TID, "fe refine stones",
                             FORMATION_EQUIP_REFINE_ITEM, 60))
    fe_attrs0 = bag_z_attrs(fe).get(FORMATION_EQUIP_ITEM_A, [])
    fe_query0 = formationequip_refine_attr(fe, FORMATION_EQUIP_ITEM_A)
    fe_bad_target = formationequip_refine_attr(fe, 9999)
    fe_bad_slot0 = formationequip_refine(fe, FORMATION_EQUIP_ITEM_A, 0, 1)
    fe_bad_slot3 = formationequip_refine(fe, FORMATION_EQUIP_ITEM_A, 3, 1)
    fe_bad_count = formationequip_refine(fe, FORMATION_EQUIP_ITEM_A, 1, 3)
    fe_bad_confirm = formationequip_confirm_attr(
        fe, FORMATION_EQUIP_ITEM_A, 1)
    fe_bag_bad = dict(bag_items(fe))
    failures += not step(
        "M41 cs_formationequip_refine_attr/refine validate item, slot, count "
        "and pending state without spending 20325",
        len(fe_attrs0) == FORMATION_EQUIP_ATTR_SLOTS
        and [row[0] for row in fe_attrs0] == [1, 2]
        and fe_attrs0[0][1] in FORMATION_EQUIP_SLOT1_TYPES
        and fe_attrs0[1][1] in FORMATION_EQUIP_SLOT2_TYPES
        and all(row[2] > 0 for row in fe_attrs0)
        and fe_query0 == (FORMATION_EQUIP_OK,
                          (FORMATION_EQUIP_ITEM_A, [], 0), True)
        and fe_bad_target == (FORMATION_EQUIP_INVALID, None, True)
        and fe_bad_slot0 == (FORMATION_EQUIP_BAD_SLOT, None, True)
        and fe_bad_slot3 == (FORMATION_EQUIP_BAD_SLOT, None, True)
        and fe_bad_count == (FORMATION_EQUIP_BAD_SLOT, None, True)
        and fe_bad_confirm == (FORMATION_EQUIP_CONFIRM_INVALID, True)
        and fe_bag_bad.get(FORMATION_EQUIP_ITEM_A) == 1
        and fe_bag_bad.get(FORMATION_EQUIP_REFINE_ITEM) == 60,
        f"attrs0={fe_attrs0} query0={fe_query0} bad=({fe_bad_target},"
        f"{fe_bad_slot0},{fe_bad_slot3},{fe_bad_count},{fe_bad_confirm}) "
        f"bag={ {k: fe_bag_bad.get(k) for k in (FORMATION_EQUIP_ITEM_A, FORMATION_EQUIP_REFINE_ITEM)} }")

    fe.pushes.clear()
    fe_ref1 = formationequip_refine(fe, FORMATION_EQUIP_ITEM_A, 2, 1)
    fe_ref1_frames = [f.cmd for f in fe.pushes]
    fe_bag1 = dict(bag_items(fe))
    fe_attrs_before = bag_z_attrs(fe).get(FORMATION_EQUIP_ITEM_A, [])
    fe_pending1 = formationequip_refine_attr(fe, FORMATION_EQUIP_ITEM_A)
    fe_confirm_bad = formationequip_confirm_attr(
        fe, FORMATION_EQUIP_ITEM_A, 2)
    fe_conflict = formationequip_refine(fe, FORMATION_EQUIP_ITEM_A, 1, 1)
    fe_bag_conflict = dict(bag_items(fe))
    failures += not step(
        "M41 cs_formationequip_refine count 1 rolls one candidate for slot 2, "
        "costs 5 x 20325 and 0x46b7 replays it",
        fe_ref1[0] == FORMATION_EQUIP_OK and fe_ref1[2]
        and fe_ref1[1] is not None
        and fe_ref1[1][0] == FORMATION_EQUIP_ITEM_A
        and len(fe_ref1[1][1]) == 1 and fe_ref1[1][2] == 2
        and fe_ref1[1][1][0][0] == 1
        and fe_ref1[1][1][0][1] in FORMATION_EQUIP_SLOT2_TYPES
        and fe_ref1[1][1][0][2] > 0
        and 0x2976 in fe_ref1_frames
        and fe_bag1.get(FORMATION_EQUIP_REFINE_ITEM) == 55
        and fe_attrs_before == fe_attrs0
        and fe_pending1 == fe_ref1
        and fe_confirm_bad == (FORMATION_EQUIP_CONFIRM_INVALID, True)
        and fe_conflict == (FORMATION_EQUIP_BAD_SLOT, None, True)
        and fe_bag_conflict.get(FORMATION_EQUIP_REFINE_ITEM) == 55,
        f"ref1={fe_ref1} frames={[hex(c) for c in fe_ref1_frames]} "
        f"stones={fe_bag1.get(FORMATION_EQUIP_REFINE_ITEM)} "
        f"pending={fe_pending1} confirm_bad={fe_confirm_bad} "
        f"conflict={fe_conflict}")

    fe.pushes.clear()
    fe_confirm1 = formationequip_confirm_attr(fe, FORMATION_EQUIP_ITEM_A, 1)
    fe_confirm1_frames = [f.cmd for f in fe.pushes]
    fe_attrs1 = bag_z_attrs(fe).get(FORMATION_EQUIP_ITEM_A, [])
    fe_query1 = formationequip_refine_attr(fe, FORMATION_EQUIP_ITEM_A)
    fe_ref1_candidate = fe_ref1[1][1][0] if fe_ref1[1] is not None else None
    failures += not step(
        "M41 cs_formationequip_confirm_attr choice 1 writes candidate 1 into "
        "slot 2, pre-pushes 0x2984 and clears pending",
        fe_confirm1 == (FORMATION_EQUIP_CONFIRM_OK, True)
        and 0x2984 in fe_confirm1_frames
        and len(fe_attrs1) == FORMATION_EQUIP_ATTR_SLOTS
        and fe_ref1_candidate is not None
        and fe_attrs1[0] == fe_attrs0[0]
        and fe_attrs1[1] == (2, fe_ref1_candidate[1], fe_ref1_candidate[2])
        and fe_query1 == (FORMATION_EQUIP_OK,
                          (FORMATION_EQUIP_ITEM_A, [], 0), True),
        f"confirm1={fe_confirm1} frames={[hex(c) for c in fe_confirm1_frames]} "
        f"attrs1={fe_attrs1} attrs0={fe_attrs0} query1={fe_query1}")

    fe.pushes.clear()
    fe_ref10 = formationequip_refine(fe, FORMATION_EQUIP_ITEM_A, 2, 10)
    fe_ref10_frames = [f.cmd for f in fe.pushes]
    fe_bag10 = dict(bag_items(fe))
    fe_pending10 = formationequip_refine_attr(fe, FORMATION_EQUIP_ITEM_A)
    fe_conflict10 = formationequip_refine(fe, FORMATION_EQUIP_ITEM_A, 1, 1)
    fe_bag_conflict10 = dict(bag_items(fe))
    failures += not step(
        "M41 cs_formationequip_refine count 10 rolls ten candidates, costs "
        "50 x 20325 and refuses a second roll until confirmed",
        fe_ref10[0] == FORMATION_EQUIP_OK and fe_ref10[2]
        and fe_ref10[1] is not None and len(fe_ref10[1][1]) == 10
        and [row[0] for row in fe_ref10[1][1]] == list(range(1, 11))
        and all(row[1] in FORMATION_EQUIP_SLOT2_TYPES and row[2] > 0
                for row in fe_ref10[1][1])
        and fe_ref10[1][2] == 2
        and 0x2976 in fe_ref10_frames
        and fe_bag10.get(FORMATION_EQUIP_REFINE_ITEM) == 5
        and fe_pending10 == fe_ref10
        and fe_conflict10 == (FORMATION_EQUIP_BAD_SLOT, None, True)
        and fe_bag_conflict10.get(FORMATION_EQUIP_REFINE_ITEM) == 5,
        f"ref10={fe_ref10} frames={[hex(c) for c in fe_ref10_frames]} "
        f"stones={fe_bag10.get(FORMATION_EQUIP_REFINE_ITEM)} "
        f"pending={fe_pending10} conflict={fe_conflict10}")

    fe.pushes.clear()
    fe_confirm10 = formationequip_confirm_attr(fe, FORMATION_EQUIP_ITEM_A, 10)
    fe_confirm10_frames = [f.cmd for f in fe.pushes]
    fe_attrs10 = bag_z_attrs(fe).get(FORMATION_EQUIP_ITEM_A, [])
    fe_ref10_candidate = (fe_ref10[1][1][9]
                          if fe_ref10[1] is not None else None)
    fe_query10 = formationequip_refine_attr(fe, FORMATION_EQUIP_ITEM_A)
    fe_short = formationequip_refine(fe, FORMATION_EQUIP_ITEM_A, 2, 10)
    failures += not step(
        "M41 cs_formationequip_confirm_attr choice 10 writes candidate 10 to "
        "slot 2 and a short 20325 stack answers refine status 4",
        fe_confirm10 == (FORMATION_EQUIP_CONFIRM_OK, True)
        and 0x2984 in fe_confirm10_frames
        and fe_ref10_candidate is not None
        and fe_attrs10[0] == fe_attrs1[0]
        and fe_attrs10[1] == (2, fe_ref10_candidate[1],
                              fe_ref10_candidate[2])
        and fe_query10 == (FORMATION_EQUIP_OK,
                           (FORMATION_EQUIP_ITEM_A, [], 0), True)
        and fe_short == (FORMATION_EQUIP_NO_MATERIAL, None, True),
        f"confirm10={fe_confirm10} attrs10={fe_attrs10} "
        f"candidate={fe_ref10_candidate} query10={fe_query10} "
        f"short={fe_short}")

    fe_cancel_ref = formationequip_refine(fe, FORMATION_EQUIP_ITEM_A, 2, 1)
    fe_cancel = formationequip_confirm_attr(fe, FORMATION_EQUIP_ITEM_A, 0)
    fe_attrs_cancel = bag_z_attrs(fe).get(FORMATION_EQUIP_ITEM_A, [])
    fe_query_cancel = formationequip_refine_attr(
        fe, FORMATION_EQUIP_ITEM_A)
    failures += not step(
        "M41 cs_formationequip_confirm_attr choice 0 discards a pending roll "
        "and keeps the current attributes",
        fe_cancel_ref[0] == FORMATION_EQUIP_OK
        and fe_cancel == (FORMATION_EQUIP_CONFIRM_OK, True)
        and fe_attrs_cancel == fe_attrs10
        and fe_query_cancel == (FORMATION_EQUIP_OK,
                                (FORMATION_EQUIP_ITEM_A, [], 0), True),
        f"res={fe_cancel_ref} cancel={fe_cancel} "
        f"attrs={fe_attrs_cancel}/{fe_attrs10} query={fe_query_cancel}")
    fe.close()

    # 31. M41 切片 28: Alpha 精灵编队/属性 (PM_AlphaGerManager
    # 0x48a9 bagList -> 0x48ab, 0x48ad attr -> 0x48ae, 0x48b1 up_fight -> 0x48b2,
    # 0x48b3 down_fight -> 0x48b4).
    ag = login_extra(account + "ag")
    ag_records0 = all_ger_records(ag)
    ag_starter_uid = ag_records0[0]["ger_id"]
    ag_bag0, ag_bag0_done = alpha_ger_bag_list(ag)
    ag_draw = mail_draw(ag, mail_grant(ag, MAIL_BOX, MAIL_TID, "alpha ger",
                                       0, 0, ALPHA_GER_TYPE, 1))
    ag_records = all_ger_records(ag)
    ag_alpha = next(g for g in ag_records if g["type_id"] == ALPHA_GER_TYPE)
    ag_uid = ag_alpha["ger_id"]
    ag_bag, ag_bag_done = alpha_ger_bag_list(ag)
    ag_row = ag_bag[0] if ag_bag else {}
    ag_bag_ok = (
        ag_draw == 1 and ag_bag0 == [] and ag_bag0_done
        and ag_alpha["star"] == 8 and ag_alpha["level"] == 1
        and ag_alpha["exp"] == 0
        and ag_bag_done and len(ag_bag) == 1
        and ag_row.get("ger_id") == ag_uid
        and ag_row.get("type_id") == ALPHA_GER_TYPE
        and ag_row.get("quality") == 8 and ag_row.get("level") == 1
        and ag_row.get("exp") == 0 and ag_row.get("skin_id") == 0
        and ag_row.get("break_level") == 0
        and ag_row.get("extra_attrs") == []
        and ag_row.get("enormous_exp") == 0
        and ag_row.get("enormous_level") == 0
        and ag_row.get("enormous_skin") == 0
        and ag_row.get("online_attrs")
        == [(ALPHA_GER_ATTR_ATTACK, ag_alpha["attack"]),
            (ALPHA_GER_ATTR_HP, ag_alpha["hp"])]
        and ag_row.get("fight_power")
        == ag_alpha["attack"] * 2 + ag_alpha["hp"])
    failures += not step(
        "M41 cs_alphaGer_bagList 0x48a9->0x48ab filters the normal starter, "
        "lists 38010 and emits copyAlphaData fields plus 101/102 attrs",
        ag_bag_ok,
        f"draw={ag_draw} bag0={ag_bag0} alpha={ag_alpha} row={ag_row}")

    ag_attr = alpha_ger_attr(ag, ag_uid, 1)
    ag_attr2 = alpha_ger_attr(ag, ag_uid, 2)
    ag_attr_bad = alpha_ger_attr(ag, 9999, 1)
    ag_attr_rows = [(ALPHA_GER_ATTR_ATTACK, ag_alpha["attack"]),
                    (ALPHA_GER_ATTR_HP, ag_alpha["hp"])]
    failures += not step(
        "M41 cs_alphaGer_attr 0x48ad->0x48ae returns 101/102 for mode 1 and 2 "
        "and an empty row list for an unknown uid",
        ag_attr == (ag_uid, 1, ag_attr_rows, True)
        and ag_attr2 == (ag_uid, 2, ag_attr_rows, True)
        and ag_attr_bad == (9999, 1, [], True),
        f"attr={ag_attr} attr2={ag_attr2} bad={ag_attr_bad}")

    ag_rows0, ag_rows0_done = ger_pos_entries(ag)
    ag_bad_uid = alpha_ger_up_fight(ag, 9999, 2, 1)
    ag_up_non_alpha = alpha_ger_up_fight(ag, ag_starter_uid, 2, 1)
    ag_up_locked = alpha_ger_up_fight(ag, ag_uid, 3, 1)
    ag_up_mode2 = alpha_ger_up_fight(ag, ag_uid, 2, 2)
    ag_down_non_alpha = alpha_ger_down_fight(ag, ag_starter_uid, 1)
    ag_down_idle = alpha_ger_down_fight(ag, ag_uid, 1)
    ag_rows_bad, ag_rows_bad_done = ger_pos_entries(ag)
    failures += not step(
        "M41 alphaGer up/down_fight reject unknown/non-alpha/mode2/locked "
        "slot/not-fielded with full echo and keep the formation",
        ag_rows0_done and len(ag_rows0) == 1
        and ag_rows0[0]["uid"] == ag_starter_uid
        and ag_rows0[0]["pos"] == 1
        and ag_bad_uid == (1, 9999, 2, 1, True)
        and ag_up_non_alpha == (1, ag_starter_uid, 2, 1, True)
        and ag_up_locked == (2, ag_uid, 3, 1, True)
        and ag_up_mode2 == (1, ag_uid, 2, 2, True)
        and ag_down_non_alpha == (1, ag_starter_uid, 1, True)
        and ag_down_idle == (2, ag_uid, 1, True)
        and ag_rows_bad_done
        and [(r["uid"], r["pos"]) for r in ag_rows_bad]
        == [(ag_starter_uid, 1)],
        f"rows0={ag_rows0} bad_uid={ag_bad_uid} non_alpha={ag_up_non_alpha} "
        f"locked={ag_up_locked} mode2={ag_up_mode2} "
        f"down_non_alpha={ag_down_non_alpha} down_idle={ag_down_idle} "
        f"rows_bad={ag_rows_bad}")

    ag_up2 = alpha_ger_up_fight(ag, ag_uid, 2, 1)
    ag_rows1, ag_rows1_done = ger_pos_entries(ag)
    ag_move1 = alpha_ger_up_fight(ag, ag_uid, 1, 1)
    ag_rows2, ag_rows2_done = ger_pos_entries(ag)
    ag_down = alpha_ger_down_fight(ag, ag_uid, 1)
    ag_rows3, ag_rows3_done = ger_pos_entries(ag)
    ag_down_again = alpha_ger_down_fight(ag, ag_uid, 1)
    failures += not step(
        "M41 alphaGer up_fight fields 38010 at slot 2, moving it to slot 1 "
        "replaces the starter, and down_fight clears the slot",
        ag_up2 == (0, ag_uid, 2, 1, True) and ag_rows1_done
        and {r["uid"]: r["pos"] for r in ag_rows1}
        == {ag_starter_uid: 1, ag_uid: 2}
        and ag_move1 == (0, ag_uid, 1, 1, True) and ag_rows2_done
        and [(r["uid"], r["pos"]) for r in ag_rows2] == [(ag_uid, 1)]
        and ag_down == (0, ag_uid, 1, True) and ag_rows3_done
        and ag_rows3 == []
        and ag_down_again == (2, ag_uid, 1, True),
        f"up2={ag_up2} rows1={ag_rows1} move1={ag_move1} rows2={ag_rows2} "
        f"down={ag_down} rows3={ag_rows3} again={ag_down_again}")
    ag.close()

    # 32. M41 切片 30: Alpha 巨化经验 (PM_AlphaGerManager
    # 0x48c7 cs_alphaGer_up_enormous_exp -> 0x48c8, pre-push 0x48b0).
    ax = login_extra(account + "agx")
    ax_records = all_ger_records(ax)
    ax_starter_uid = ax_records[0]["ger_id"]
    ax_draw = mail_draw(ax, mail_grant(ax, MAIL_BOX, MAIL_TID,
                                       "agx alpha ger", 0, 0,
                                       ALPHA_GER_TYPE, 1))
    ax_alpha = next(g for g in all_ger_records(ax)
                    if g["type_id"] == ALPHA_GER_TYPE)
    ax_uid = ax_alpha["ger_id"]
    ax_m1 = mail_draw(ax, mail_grant(
        ax, MAIL_BOX, MAIL_TID, "agx low material",
        ALPHA_GER_ENORMOUS_MATERIAL_500, 3))
    ax_bag_before = dict(bag_items(ax))
    ax_unknown = alpha_ger_up_enormous_exp(ax, 9999,
                                           ALPHA_GER_ENORMOUS_MATERIAL_500, 1)
    ax_non_alpha = alpha_ger_up_enormous_exp(
        ax, ax_starter_uid, ALPHA_GER_ENORMOUS_MATERIAL_500, 1)
    ax_nocfg = alpha_ger_up_enormous_exp(ax, ax_uid, 9999, 1)
    ax_wrong = alpha_ger_up_enormous_exp(
        ax, ax_uid, ALPHA_GER_ENORMOUS_WRONG_MATERIAL, 1)
    ax_short = alpha_ger_up_enormous_exp(
        ax, ax_uid, ALPHA_GER_ENORMOUS_MATERIAL_500, 99)
    ax_zero = alpha_ger_up_enormous_exp(
        ax, ax_uid, ALPHA_GER_ENORMOUS_MATERIAL_500, 0)
    ax_bag_rej = dict(bag_items(ax))
    ax_bag0, ax_bag0_done = alpha_ger_bag_list(ax)
    ax_row0 = ax_bag0[0] if ax_bag0 else {}
    failures += not step(
        "M41 cs_alphaGer_up_enormous_exp 0x48c7 refuses unknown/non-alpha/"
        "unknown-material/mismatched/zero/short with 1/1/2/4/5/5 and no "
        "0x48b0 or inventory change",
        ax_draw == 1 and ax_m1 == 1
        and ax_unknown == (9999, 1, None, True)
        and ax_non_alpha == (ax_starter_uid, 1, None, True)
        and ax_nocfg == (ax_uid, 2, None, True)
        and ax_wrong == (ax_uid, 4, None, True)
        and ax_short == (ax_uid, 5, None, True)
        and ax_zero == (ax_uid, 5, None, True)
        and ax_bag_before.get(ALPHA_GER_ENORMOUS_MATERIAL_500) == 3
        and ax_bag_rej == ax_bag_before
        and ax_bag0_done and len(ax_bag0) == 1
        and ax_row0.get("ger_id") == ax_uid
        and ax_row0.get("enormous_exp") == 0
        and ax_row0.get("enormous_level") == 0,
        f"draw={ax_draw} m1={ax_m1} unknown={ax_unknown} "
        f"non_alpha={ax_non_alpha} nocfg={ax_nocfg} wrong={ax_wrong} "
        f"short={ax_short} zero={ax_zero} bag={ax_bag_rej} row0={ax_row0}")

    ax_s1 = alpha_ger_up_enormous_exp(
        ax, ax_uid, ALPHA_GER_ENORMOUS_MATERIAL_500, 2)
    ax_s1_frames = [f.cmd for f in ax.pushes]
    ax_bag1 = dict(bag_items(ax))
    ax_bag_list1, ax_bag_list1_done = alpha_ger_bag_list(ax)
    ax_row1 = ax_bag_list1[0] if ax_bag_list1 else {}
    ax_attr1 = alpha_ger_attr(ax, ax_uid, 1)
    ax_attr_rows = [(ALPHA_GER_ATTR_ATTACK, ax_alpha["attack"]),
                    (ALPHA_GER_ATTR_HP, ax_alpha["hp"])]
    ax_upd1 = ax_s1[2] or {}
    failures += not step(
        "M41 cs_alphaGer_up_enormous_exp consumes 2x33115 for 1000 exp, "
        "pre-pushes 0x48b0 with level 2 and updates both bag and snapshot",
        ax_s1[0] == ax_uid and ax_s1[1] == 0 and ax_s1[3]
        and ax_upd1.get("ger_id") == ax_uid
        and ax_upd1.get("enormous_exp") == 1000
        and ax_upd1.get("enormous_level") == 2
        and ax_upd1.get("enormous_skin") == 0
        and SC_ALPHA_GER_UPDATE in ax_s1_frames
        and 0x2976 in ax_s1_frames
        and ax_bag1.get(ALPHA_GER_ENORMOUS_MATERIAL_500) == 1
        and ax_bag_list1_done and len(ax_bag_list1) == 1
        and ax_row1.get("enormous_exp") == 1000
        and ax_row1.get("enormous_level") == 2
        and ax_row1.get("online_attrs") == ax_attr_rows
        and ax_attr1 == (ax_uid, 1, ax_attr_rows, True),
        f"res={ax_s1} frames={[hex(c) for c in ax_s1_frames]} upd={ax_upd1} "
        f"bag={ax_bag1} row={ax_row1} attr={ax_attr1}")

    ax_s2 = alpha_ger_up_enormous_exp(
        ax, ax_uid, ALPHA_GER_ENORMOUS_MATERIAL_500, 1)
    ax_s2_frames = [f.cmd for f in ax.pushes]
    ax_bag2 = dict(bag_items(ax))
    ax_bag_list2, ax_bag_list2_done = alpha_ger_bag_list(ax)
    ax_row2 = ax_bag_list2[0] if ax_bag_list2 else {}
    ax_m2 = mail_draw(ax, mail_grant(
        ax, MAIL_BOX, MAIL_TID, "agx high material",
        ALPHA_GER_ENORMOUS_MATERIAL_10000, 2024))
    ax_s3 = alpha_ger_up_enormous_exp(
        ax, ax_uid, ALPHA_GER_ENORMOUS_MATERIAL_10000, 2024)
    ax_s3_frames = [f.cmd for f in ax.pushes]
    ax_bag3 = dict(bag_items(ax))
    ax_bag_list3, ax_bag_list3_done = alpha_ger_bag_list(ax)
    ax_row3 = ax_bag_list3[0] if ax_bag_list3 else {}
    ax_max = alpha_ger_up_enormous_exp(
        ax, ax_uid, ALPHA_GER_ENORMOUS_MATERIAL_10000, 1)
    ax_upd2 = ax_s2[2] or {}
    ax_upd3 = ax_s3[2] or {}
    failures += not step(
        "M41 enormous exp consumes the last 33115 to 1500/level 2 with "
        "0x297b removal, then caps 2024x33117 at exp 20232050/level 150 and "
        "refuses further upgrades with status 3",
        ax_s2[0] == ax_uid and ax_s2[1] == 0 and ax_s2[3]
        and ax_upd2.get("enormous_exp") == 1500
        and ax_upd2.get("enormous_level") == 2
        and SC_ALPHA_GER_UPDATE in ax_s2_frames
        and 0x297B in ax_s2_frames
        and ALPHA_GER_ENORMOUS_MATERIAL_500 not in ax_bag2
        and ax_bag_list2_done and len(ax_bag_list2) == 1
        and ax_row2.get("enormous_exp") == 1500
        and ax_row2.get("enormous_level") == 2
        and ax_m2 == 1
        and ax_s3[0] == ax_uid and ax_s3[1] == 0 and ax_s3[3]
        and ax_upd3.get("enormous_exp") == ALPHA_GER_ENORMOUS_MAX_EXP
        and ax_upd3.get("enormous_level") == ALPHA_GER_ENORMOUS_MAX_LEVEL
        and SC_ALPHA_GER_UPDATE in ax_s3_frames
        and 0x297B in ax_s3_frames
        and ALPHA_GER_ENORMOUS_MATERIAL_10000 not in ax_bag3
        and ax_bag_list3_done and len(ax_bag_list3) == 1
        and ax_row3.get("enormous_exp") == ALPHA_GER_ENORMOUS_MAX_EXP
        and ax_row3.get("enormous_level") == ALPHA_GER_ENORMOUS_MAX_LEVEL
        and ax_max == (ax_uid, 3, None, True),
        f"s2={ax_s2} upd2={ax_upd2} frames2={[hex(c) for c in ax_s2_frames]} "
        f"bag2={ax_bag2} row2={ax_row2} m2={ax_m2} s3={ax_s3} upd3={ax_upd3} "
        f"frames3={[hex(c) for c in ax_s3_frames]} bag3={ax_bag3} "
        f"row3={ax_row3} max={ax_max}")
    ax.close()

    # 32. M41 切片 31: Alpha 神装背包列表 (PM_AlphaGerManager
    # cs_alphaEquip_bagList 0x490d -> 0x4910, ItemManager full parser).
    ae = login_extra(account + "ae")
    ae_rows0, ae_rows0_done = alpha_equip_bag_list(ae)
    ae_draw_sword = mail_draw(ae, mail_grant(
        ae, MAIL_BOX, MAIL_TID, "alpha sword", ALPHA_EQUIP_SWORD, 1))
    ae_draw_shield = mail_draw(ae, mail_grant(
        ae, MAIL_BOX, MAIL_TID, "alpha shield", ALPHA_EQUIP_SHIELD, 1))
    ae_draw_chip = mail_draw(ae, mail_grant(
        ae, MAIL_BOX, MAIL_TID, "alpha chip", ALPHA_EQUIP_CHIP, 1))
    ae_rows, ae_rows_done = alpha_equip_bag_list(ae)
    ae_by_id = {row["item_id"]: row for row in ae_rows}
    ae_sword = ae_by_id.get(ALPHA_EQUIP_SWORD, {})
    ae_shield = ae_by_id.get(ALPHA_EQUIP_SHIELD, {})
    ae_chip = ae_by_id.get(ALPHA_EQUIP_CHIP, {})
    ae_zero_tail = all(
        row.get("ger_id") == 0 and row.get("pos") == 0
        and row.get("world_ger_id") == 0 and row.get("world_pos") == 0
        and row.get("diamonds") == [] and row.get("alpha_rank") == 0
        and row.get("alpha_rank_attrs") == []
        and row.get("alpha_soul_id") == 0 and row.get("soul_attrs") == []
        and row.get("mini_nature") == 0 and row.get("mini_level") == 0
        and row.get("mini_exp") == 0
        for row in (ae_sword, ae_shield, ae_chip))
    failures += not step(
        "M41 cs_alphaEquip_bagList 0x490d answers 0x4910 with only Type "
        "125..136 items, sword/shield item-template attributes and empty "
        "diamond/alpha-rank/soul tails",
        ae_rows0 == [] and ae_rows0_done
        and ae_draw_sword == 1 and ae_draw_shield == 1 and ae_draw_chip == 1
        and ae_rows_done and len(ae_rows) == 3
        and set(ae_by_id) == {ALPHA_EQUIP_SWORD, ALPHA_EQUIP_SHIELD,
                              ALPHA_EQUIP_CHIP}
        and ae_sword.get("item_uid") == ALPHA_EQUIP_SWORD
        and ae_sword.get("level") == 1 and ae_sword.get("exp") == 0
        and ae_sword.get("rank") == 0
        and ae_sword.get("attrs") == ALPHA_EQUIP_SWORD_ATTRS
        and ae_shield.get("item_uid") == ALPHA_EQUIP_SHIELD
        and ae_shield.get("attrs") == ALPHA_EQUIP_SHIELD_ATTRS
        and ae_chip.get("item_uid") == ALPHA_EQUIP_CHIP
        and ae_chip.get("attrs") == []
        and ae_zero_tail,
        f"rows0={ae_rows0}/{ae_rows0_done} draws="
        f"({ae_draw_sword},{ae_draw_shield},{ae_draw_chip}) "
        f"rows={ae_rows}/{ae_rows_done} zero_tail={ae_zero_tail}")
    ae.close()

    # 33. M41 切片 32: Alpha 神装镶嵌改造芯片 (cs_alphaEquip_inlay_diamond
    # 0x4913 -> 0x4914). Slot is one of 0x2d..0x2f and xml/diamond_choose maps
    # Type 125..130 to exactly one Type 131..136 chip family.
    ae32 = login_extra(account + "ae32")
    ae32_rows0, ae32_rows0_done = alpha_equip_bag_list(ae32)
    ae32_draws = [
        mail_draw(ae32, mail_grant(
            ae32, MAIL_BOX, MAIL_TID, "ae32 sword",
            ALPHA_EQUIP_SWORD, 1)),
        mail_draw(ae32, mail_grant(
            ae32, MAIL_BOX, MAIL_TID, "ae32 shield",
            ALPHA_EQUIP_SHIELD, 1)),
        mail_draw(ae32, mail_grant(
            ae32, MAIL_BOX, MAIL_TID, "ae32 chip a",
            ALPHA_EQUIP_CHIP, 1)),
        mail_draw(ae32, mail_grant(
            ae32, MAIL_BOX, MAIL_TID, "ae32 chip b",
            ALPHA_EQUIP_SWORD_CHIP, 1)),
        mail_draw(ae32, mail_grant(
            ae32, MAIL_BOX, MAIL_TID, "ae32 chip c",
            ALPHA_EQUIP_SHIELD_CHIP, 1)),
    ]
    ae32_bad_equip = alpha_equip_inlay_diamond(
        ae32, ALPHA_EQUIP_CHIP, 0x2D, ALPHA_EQUIP_SWORD)
    ae32_bad_slot = alpha_equip_inlay_diamond(
        ae32, ALPHA_EQUIP_SWORD, 0x30, ALPHA_EQUIP_CHIP)
    ae32_bad_missing_equip = alpha_equip_inlay_diamond(
        ae32, 9999, 0x2D, ALPHA_EQUIP_CHIP)
    ae32_bad_missing_diamond = alpha_equip_inlay_diamond(
        ae32, ALPHA_EQUIP_SHIELD, 0x2D, 9999)
    ae32_bad_type_sword = alpha_equip_inlay_diamond(
        ae32, ALPHA_EQUIP_SWORD, 0x2D, ALPHA_EQUIP_SHIELD_CHIP)
    ae32_bad_type_shield = alpha_equip_inlay_diamond(
        ae32, ALPHA_EQUIP_SHIELD, 0x2D, ALPHA_EQUIP_CHIP)
    ae32_rows_after_refusals, ae32_rows_after_refusals_done = (
        alpha_equip_bag_list(ae32))
    ae32_inlay_a = alpha_equip_inlay_diamond(
        ae32, ALPHA_EQUIP_SWORD, 0x2D, ALPHA_EQUIP_CHIP)
    ae32_rows_a, ae32_rows_a_done = alpha_equip_bag_list(ae32)
    ae32_replace = alpha_equip_inlay_diamond(
        ae32, ALPHA_EQUIP_SWORD, 0x2D, ALPHA_EQUIP_SWORD_CHIP)
    ae32_rows_replace, ae32_rows_replace_done = alpha_equip_bag_list(ae32)
    ae32_move = alpha_equip_inlay_diamond(
        ae32, ALPHA_EQUIP_SWORD, 0x2E, ALPHA_EQUIP_SWORD_CHIP)
    ae32_rows_move, ae32_rows_move_done = alpha_equip_bag_list(ae32)
    ae32_shield_inlay = alpha_equip_inlay_diamond(
        ae32, ALPHA_EQUIP_SHIELD, 0x2F, ALPHA_EQUIP_SHIELD_CHIP)
    ae32_rows_final, ae32_rows_final_done = alpha_equip_bag_list(ae32)
    ae32_by_final = {row["item_id"]: row for row in ae32_rows_final}
    ae32_owner_info = Reader(ae32.call(CMD_GER_INFO).payload)
    ae32_owner_info.u16(); ae32_owner_info.u16(); ae32_owner_info.u16()
    ae32_owner_ger = read_ger_record(ae32_owner_info)["ger_id"]
    ae32_equip_status, _, _, _, ae32_equip_ok = item_up_equip(
        ae32, ae32_owner_ger, 0x27, ALPHA_EQUIP_SWORD)
    ae32_rows_equipped, ae32_rows_equipped_done = alpha_equip_bag_list(ae32)
    ae32_by_equipped = {row["item_id"]: row for row in ae32_rows_equipped}
    failures += not step(
        "M41 cs_alphaEquip_inlay_diamond 0x4913 validates gear/slot/chip "
        "type, stores one chip per socket, replaces and moves chips with the "
        "old owner echoed, and diamonds inherit the equipped gear ger/pos",
        ae32_rows0 == [] and ae32_rows0_done and ae32_draws == [1, 1, 1, 1, 1]
        and ae32_bad_equip == (ALPHA_EQUIP_INLAY_INVALID, ALPHA_EQUIP_CHIP,
                               0x2D, ALPHA_EQUIP_SWORD, 0, 0, True)
        and ae32_bad_slot == (ALPHA_EQUIP_INLAY_INVALID, ALPHA_EQUIP_SWORD,
                              0x30, ALPHA_EQUIP_CHIP, 0, 0, True)
        and ae32_bad_missing_equip == (
            ALPHA_EQUIP_INLAY_INVALID, 9999, 0x2D, ALPHA_EQUIP_CHIP,
            0, 0, True)
        and ae32_bad_missing_diamond == (
            ALPHA_EQUIP_INLAY_BAD_DIAMOND, ALPHA_EQUIP_SHIELD, 0x2D,
            9999, 0, 0, True)
        and ae32_bad_type_sword == (
            ALPHA_EQUIP_INLAY_BAD_DIAMOND, ALPHA_EQUIP_SWORD, 0x2D,
            ALPHA_EQUIP_SHIELD_CHIP, 0, 0, True)
        and ae32_bad_type_shield == (
            ALPHA_EQUIP_INLAY_BAD_DIAMOND, ALPHA_EQUIP_SHIELD, 0x2D,
            ALPHA_EQUIP_CHIP, 0, 0, True)
        and ae32_rows_after_refusals_done
        and all(row.get("diamonds") == []
                for row in ae32_rows_after_refusals)
        and ae32_inlay_a == (ALPHA_EQUIP_INLAY_OK, ALPHA_EQUIP_SWORD,
                             0x2D, ALPHA_EQUIP_CHIP, 0, 0, True)
        and ae32_rows_a_done
        and {r["item_id"]: r["diamonds"]
             for r in ae32_rows_a}.get(ALPHA_EQUIP_SWORD)
        == [(0x2D, ALPHA_EQUIP_CHIP)]
        and ae32_replace == (ALPHA_EQUIP_INLAY_OK, ALPHA_EQUIP_SWORD,
                             0x2D, ALPHA_EQUIP_SWORD_CHIP,
                             ALPHA_EQUIP_CHIP, 0, True)
        and ae32_rows_replace_done
        and {r["item_id"]: r["diamonds"]
             for r in ae32_rows_replace}.get(ALPHA_EQUIP_SWORD)
        == [(0x2D, ALPHA_EQUIP_SWORD_CHIP)]
        and ae32_move == (ALPHA_EQUIP_INLAY_OK, ALPHA_EQUIP_SWORD,
                          0x2E, ALPHA_EQUIP_SWORD_CHIP,
                          0, ALPHA_EQUIP_SWORD, True)
        and ae32_rows_move_done
        and {r["item_id"]: r["diamonds"]
             for r in ae32_rows_move}.get(ALPHA_EQUIP_SWORD)
        == [(0x2E, ALPHA_EQUIP_SWORD_CHIP)]
        and ae32_shield_inlay == (
            ALPHA_EQUIP_INLAY_OK, ALPHA_EQUIP_SHIELD, 0x2F,
            ALPHA_EQUIP_SHIELD_CHIP, 0, 0, True)
        and ae32_rows_final_done
        and ae32_by_final.get(ALPHA_EQUIP_SWORD, {}).get("diamonds")
        == [(0x2E, ALPHA_EQUIP_SWORD_CHIP)]
        and ae32_by_final.get(ALPHA_EQUIP_SHIELD, {}).get("diamonds")
        == [(0x2F, ALPHA_EQUIP_SHIELD_CHIP)]
        and ae32_by_final.get(ALPHA_EQUIP_CHIP, {}).get("diamonds") == []
        and ae32_by_final.get(ALPHA_EQUIP_CHIP, {}).get("ger_id") == 0
        and ae32_equip_ok and ae32_equip_status == 1
        and ae32_rows_equipped_done
        and ae32_by_equipped.get(ALPHA_EQUIP_SWORD, {}).get("ger_id")
        == ae32_owner_ger
        and ae32_by_equipped.get(ALPHA_EQUIP_SWORD, {}).get("pos") == 0x27
        and ae32_by_equipped.get(ALPHA_EQUIP_SWORD_CHIP, {}).get("ger_id")
        == ae32_owner_ger
        and ae32_by_equipped.get(ALPHA_EQUIP_SWORD_CHIP, {}).get("pos")
        == 0x27
        and ae32_by_equipped.get(ALPHA_EQUIP_SHIELD_CHIP, {}).get("ger_id")
        == 0,
        f"draws={ae32_draws} rows0={ae32_rows0}/{ae32_rows0_done} "
        f"bad=({ae32_bad_equip},{ae32_bad_slot},"
        f"{ae32_bad_missing_equip},{ae32_bad_missing_diamond},"
        f"{ae32_bad_type_sword},{ae32_bad_type_shield}) "
        f"refused={ae32_rows_after_refusals}/{ae32_rows_after_refusals_done} "
        f"inlays=({ae32_inlay_a},{ae32_replace},{ae32_move},"
        f"{ae32_shield_inlay}) rows_a={ae32_rows_a}/{ae32_rows_a_done} "
        f"rows_replace={ae32_rows_replace}/{ae32_rows_replace_done} "
        f"rows_move={ae32_rows_move}/{ae32_rows_move_done} "
        f"rows_final={ae32_rows_final}/{ae32_rows_final_done} "
        f"equip=({ae32_equip_status},{ae32_equip_ok}) "
        f"rows_equipped={ae32_rows_equipped}/{ae32_rows_equipped_done}")
    ae32.close()

    # 34. M41 切片 33: Alpha 神装上装 (cs_alphaEquip_up_equip 0x4915 -> 0x4916).
    # The client accepts Type 125..130 (gear slots 0x27..0x2c), Type 139
    # AncientMyth (0x30..0x32) and Type 142 EX mini-equip (0x36..0x41) on an
    # 8-star template spirit; mode 2 (largefight) is not modeled yet.
    ae33 = login_extra(account + "ae33")
    ae33_records0 = all_ger_records(ae33)
    ae33_starter_uid = ae33_records0[0]["ger_id"] if ae33_records0 else 0
    ae33_starter_star = (ae33_records0[0]["star"]
                         if ae33_records0 else 0)
    ae33_rows0, ae33_rows0_done = alpha_equip_bag_list(ae33)
    ae33_draw_ger = mail_draw(ae33, mail_grant(
        ae33, MAIL_BOX, MAIL_TID, "ae33 alpha ger", 0, 0,
        ALPHA_GER_TYPE, 1))
    ae33_records = all_ger_records(ae33)
    ae33_alpha = next((g for g in ae33_records
                       if g["type_id"] == ALPHA_GER_TYPE), None)
    ae33_uid = ae33_alpha["ger_id"] if ae33_alpha else 0
    ae33_draws = [
        mail_draw(ae33, mail_grant(
            ae33, MAIL_BOX, MAIL_TID, "ae33 sword",
            ALPHA_EQUIP_SWORD, 1)),
        mail_draw(ae33, mail_grant(
            ae33, MAIL_BOX, MAIL_TID, "ae33 shield",
            ALPHA_EQUIP_SHIELD, 1)),
        mail_draw(ae33, mail_grant(
            ae33, MAIL_BOX, MAIL_TID, "ae33 sword2",
            ALPHA_EQUIP_SWORD_2, 1)),
        mail_draw(ae33, mail_grant(
            ae33, MAIL_BOX, MAIL_TID, "ae33 totem",
            ALPHA_EQUIP_TOTEM, 1)),
        mail_draw(ae33, mail_grant(
            ae33, MAIL_BOX, MAIL_TID, "ae33 mini",
            ALPHA_EQUIP_MINI, 1)),
        mail_draw(ae33, mail_grant(
            ae33, MAIL_BOX, MAIL_TID, "ae33 chip",
            ALPHA_EQUIP_CHIP, 1)),
    ]
    ae33_equips0 = item_equips(ae33)
    ae33_base_map = {row["uid"]: (row["ger_id"], row["pos"])
                     for row in ae33_equips0}
    ae33_bad_ger = alpha_equip_up_equip(
        ae33, 9999, 0x27, ALPHA_EQUIP_SWORD, 1)
    ae33_bad_mode0 = alpha_equip_up_equip(
        ae33, ae33_uid, 0x27, ALPHA_EQUIP_SWORD, 0)
    ae33_bad_item = alpha_equip_up_equip(
        ae33, ae33_uid, 0x27, 9999, 1)
    ae33_bad_type = alpha_equip_up_equip(
        ae33, ae33_uid, 0x27, ALPHA_EQUIP_CHIP, 1)
    ae33_bad_slot_gear = alpha_equip_up_equip(
        ae33, ae33_uid, 0x28, ALPHA_EQUIP_SWORD, 1)
    ae33_bad_slot_totem = alpha_equip_up_equip(
        ae33, ae33_uid, 0x33, ALPHA_EQUIP_TOTEM, 1)
    ae33_bad_slot_mini = alpha_equip_up_equip(
        ae33, ae33_uid, 0x42, ALPHA_EQUIP_MINI, 1)
    ae33_bad_star = alpha_equip_up_equip(
        ae33, ae33_starter_uid, 0x27, ALPHA_EQUIP_SWORD, 1)
    ae33_mode2 = alpha_equip_up_equip(
        ae33, ae33_uid, 0x27, ALPHA_EQUIP_SWORD, 2)
    ae33_equips_refused = item_equips(ae33)
    ae33_rows_refused, ae33_rows_refused_done = alpha_equip_bag_list(ae33)
    ae33_sword = alpha_equip_up_equip(
        ae33, ae33_uid, 0x27, ALPHA_EQUIP_SWORD, 1)
    ae33_shield = alpha_equip_up_equip(
        ae33, ae33_uid, 0x28, ALPHA_EQUIP_SHIELD, 1)
    ae33_totem = alpha_equip_up_equip(
        ae33, ae33_uid, 0x30, ALPHA_EQUIP_TOTEM, 1)
    ae33_totem_move = alpha_equip_up_equip(
        ae33, ae33_uid, 0x31, ALPHA_EQUIP_TOTEM, 1)
    ae33_mini = alpha_equip_up_equip(
        ae33, ae33_uid, 0x41, ALPHA_EQUIP_MINI, 1)
    ae33_replace = alpha_equip_up_equip(
        ae33, ae33_uid, 0x27, ALPHA_EQUIP_SWORD_2, 1)
    ae33_equips_final = item_equips(ae33)
    ae33_rows_final, ae33_rows_final_done = alpha_equip_bag_list(ae33)
    ae33_by_final = {row["item_id"]: row for row in ae33_rows_final}
    ae33_final_map = {row["uid"]: (row["ger_id"], row["pos"])
                      for row in ae33_equips_final}
    ae33_test_ids = {ALPHA_EQUIP_SWORD, ALPHA_EQUIP_SHIELD,
                     ALPHA_EQUIP_SWORD_2, ALPHA_EQUIP_TOTEM,
                     ALPHA_EQUIP_MINI}
    ae33_final_test_map = {
        uid: slot for uid, slot in ae33_final_map.items()
        if uid in ae33_test_ids}
    failures += not step(
        "M41 cs_alphaEquip_up_equip 0x4915 validates spirit/item/type/slot "
        "and mode, equips gear 0x27..0x2c, AncientMyth totems 0x30..0x32 and "
        "EX mini equips 0x36..0x41 on the 8-star spirit, moves and replaces "
        "slots, and answers 0x4916 with all five fields",
        ae33_draw_ger == 1 and ae33_alpha is not None
        and ae33_alpha["star"] == 8 and ae33_uid != 0
        and ae33_starter_star < 8 and ae33_draws == [1, 1, 1, 1, 1, 1]
        and ae33_rows0 == [] and ae33_rows0_done
        and ae33_bad_ger == (ALPHA_EQUIP_UP_INVALID, 9999, 0x27,
                             ALPHA_EQUIP_SWORD, 1, True)
        and ae33_bad_mode0 == (ALPHA_EQUIP_UP_INVALID, ae33_uid, 0x27,
                               ALPHA_EQUIP_SWORD, 0, True)
        and ae33_bad_item == (ALPHA_EQUIP_UP_NO_ITEM, ae33_uid, 0x27,
                              9999, 1, True)
        and ae33_bad_type == (ALPHA_EQUIP_UP_BAD_TYPE, ae33_uid, 0x27,
                              ALPHA_EQUIP_CHIP, 1, True)
        and ae33_bad_slot_gear == (ALPHA_EQUIP_UP_BAD_SLOT, ae33_uid, 0x28,
                                   ALPHA_EQUIP_SWORD, 1, True)
        and ae33_bad_slot_totem == (
            ALPHA_EQUIP_UP_BAD_SLOT, ae33_uid, 0x33,
            ALPHA_EQUIP_TOTEM, 1, True)
        and ae33_bad_slot_mini == (
            ALPHA_EQUIP_UP_BAD_SLOT, ae33_uid, 0x42,
            ALPHA_EQUIP_MINI, 1, True)
        and ae33_bad_star == (
            ALPHA_EQUIP_UP_BAD_SLOT, ae33_starter_uid, 0x27,
            ALPHA_EQUIP_SWORD, 1, True)
        and ae33_mode2 == (ALPHA_EQUIP_UP_FAILED, ae33_uid, 0x27,
                           ALPHA_EQUIP_SWORD, 2, True)
        and ae33_equips_refused == ae33_equips0
        and ae33_rows_refused_done
        and all(row.get("ger_id") == 0 and row.get("pos") == 0
                for row in ae33_rows_refused)
        and ae33_sword == (ALPHA_EQUIP_UP_OK, ae33_uid, 0x27,
                           ALPHA_EQUIP_SWORD, 1, True)
        and ae33_shield == (ALPHA_EQUIP_UP_OK, ae33_uid, 0x28,
                            ALPHA_EQUIP_SHIELD, 1, True)
        and ae33_totem == (ALPHA_EQUIP_UP_OK, ae33_uid, 0x30,
                           ALPHA_EQUIP_TOTEM, 1, True)
        and ae33_totem_move == (ALPHA_EQUIP_UP_OK, ae33_uid, 0x31,
                                ALPHA_EQUIP_TOTEM, 1, True)
        and ae33_mini == (ALPHA_EQUIP_UP_OK, ae33_uid, 0x41,
                          ALPHA_EQUIP_MINI, 1, True)
        and ae33_replace == (ALPHA_EQUIP_UP_OK, ae33_uid, 0x27,
                             ALPHA_EQUIP_SWORD_2, 1, True)
        and all(ae33_final_map.get(uid) == slot
                for uid, slot in ae33_base_map.items())
        and ae33_final_test_map == {
            ALPHA_EQUIP_SHIELD: (ae33_uid, 0x28),
            ALPHA_EQUIP_SWORD_2: (ae33_uid, 0x27),
            ALPHA_EQUIP_TOTEM: (ae33_uid, 0x31),
            ALPHA_EQUIP_MINI: (ae33_uid, 0x41)}
        and ae33_rows_final_done
        and ae33_by_final.get(ALPHA_EQUIP_SWORD, {}).get("ger_id") == 0
        and ae33_by_final.get(ALPHA_EQUIP_SWORD, {}).get("pos") == 0
        and ae33_by_final.get(ALPHA_EQUIP_SWORD_2, {}).get("ger_id")
        == ae33_uid
        and ae33_by_final.get(ALPHA_EQUIP_SWORD_2, {}).get("pos") == 0x27
        and ae33_by_final.get(ALPHA_EQUIP_SHIELD, {}).get("ger_id")
        == ae33_uid
        and ae33_by_final.get(ALPHA_EQUIP_SHIELD, {}).get("pos") == 0x28
        and ae33_by_final.get(ALPHA_EQUIP_CHIP, {}).get("ger_id") == 0,
        f"ger=({ae33_draw_ger},{ae33_alpha},{ae33_starter_star}) "
        f"draws={ae33_draws} bad=({ae33_bad_ger},{ae33_bad_mode0},"
        f"{ae33_bad_item},{ae33_bad_type},{ae33_bad_slot_gear},"
        f"{ae33_bad_slot_totem},{ae33_bad_slot_mini},{ae33_bad_star},"
        f"{ae33_mode2}) refused_equips={ae33_equips_refused} "
        f"refused_rows={ae33_rows_refused} base={ae33_base_map} "
        f"ok=({ae33_sword},{ae33_shield},{ae33_totem},{ae33_totem_move},"
        f"{ae33_mini},{ae33_replace}) final={ae33_final_map} "
        f"test_final={ae33_final_test_map} "
        f"rows={ae33_rows_final}/{ae33_rows_final_done}")
    ae33.close()

    # 35. M41 切片 34: Alpha 神装芯片强化消耗 (cs_alphaEquip_diamond_reinforce_cost
    # 0x4917 -> 0x491a, no request body). The server pushes the material item id
    # (21225 集成芯片), then xml/item/diamond_quality star groups 2/3/4/5/7 with
    # levels 1..9 and deterministic quality_id * 10 * level costs.
    ae34 = login_extra(account + "ae34")
    ae34_rows0, ae34_rows0_done = alpha_equip_bag_list(ae34)
    ae34_cost1 = alpha_equip_diamond_reinforce_cost(ae34)
    ae34_cost2 = alpha_equip_diamond_reinforce_cost(ae34)
    ae34_rows1, ae34_rows1_done = alpha_equip_bag_list(ae34)
    ae34_expected_groups = [
        (star, [(level, quality * 10 * level)
                for level in range(1, 10)])
        for quality, star in enumerate(
            ALPHA_EQUIP_DIAMOND_QUALITY_STARS, start=1)
    ]
    failures += not step(
        "M41 cs_alphaEquip_diamond_reinforce_cost 0x4917 answers 0x491a with "
        "material 21225, all five diamond_quality star groups and levels 1..9 "
        "costs, is repeatable and leaves the alpha bag unchanged",
        ae34_rows0 == [] and ae34_rows0_done
        and ae34_cost1 == (ALPHA_EQUIP_DIAMOND_REINFORCE_MATERIAL,
                           ae34_expected_groups, True)
        and ae34_cost2 == ae34_cost1
        and ae34_rows1 == [] and ae34_rows1_done,
        f"rows0={ae34_rows0}/{ae34_rows0_done} cost1={ae34_cost1} "
        f"cost2={ae34_cost2} rows1={ae34_rows1}/{ae34_rows1_done}")
    ae34.close()

    # 35. M41 切片 35: Alpha 神装芯片强化 (cs_alphaEquip_reinforce_diamond
    # 0x491b -> 0x491c). Failure replies carry only {u8 status, u64 diamondUID};
    # success also carries {u16 level, old attr rows, new attr rows}, consumes
    # 21225 by quality_id * 10 * level and pre-pushes the material count/delete.
    ae35 = login_extra(account + "ae35")
    ae35_rows0, ae35_rows0_done = alpha_equip_bag_list(ae35)
    ae35_draws = [
        mail_draw(ae35, mail_grant(ae35, MAIL_BOX, MAIL_TID, "ae35 chip",
                                   ALPHA_EQUIP_CHIP, 1)),
        mail_draw(ae35, mail_grant(ae35, MAIL_BOX, MAIL_TID, "ae35 sword",
                                   ALPHA_EQUIP_SWORD, 1)),
    ]
    drain_pushes(ae35)
    ae35_bad_uid = alpha_equip_reinforce_diamond(ae35, 9999)
    ae35_bad_uid_upd, ae35_bad_uid_del = (
        item_counts(ae35), item_deletes(ae35))
    drain_pushes(ae35)
    ae35_bad_sword = alpha_equip_reinforce_diamond(
        ae35, ALPHA_EQUIP_SWORD)
    drain_pushes(ae35)
    ae35_no_material = alpha_equip_reinforce_diamond(
        ae35, ALPHA_EQUIP_CHIP)
    ae35_no_material_upd, ae35_no_material_del = (
        item_counts(ae35), item_deletes(ae35))
    ae35_draws.append(mail_draw(
        ae35, mail_grant(ae35, MAIL_BOX, MAIL_TID, "ae35 mat30",
                         ALPHA_EQUIP_DIAMOND_REINFORCE_MATERIAL, 30)))
    drain_pushes(ae35)
    ae35_step1 = alpha_equip_reinforce_diamond(ae35, ALPHA_EQUIP_CHIP)
    ae35_step1_upd, ae35_step1_del = item_counts(ae35), item_deletes(ae35)
    drain_pushes(ae35)
    ae35_step2 = alpha_equip_reinforce_diamond(ae35, ALPHA_EQUIP_CHIP)
    ae35_step2_upd, ae35_step2_del = item_counts(ae35), item_deletes(ae35)
    drain_pushes(ae35)
    ae35_step3 = alpha_equip_reinforce_diamond(ae35, ALPHA_EQUIP_CHIP)
    ae35_step3_upd, ae35_step3_del = item_counts(ae35), item_deletes(ae35)
    ae35_draws.append(mail_draw(
        ae35, mail_grant(ae35, MAIL_BOX, MAIL_TID, "ae35 mat420",
                         ALPHA_EQUIP_DIAMOND_REINFORCE_MATERIAL, 420)))
    ae35_tail, ae35_tail_upd, ae35_tail_del = [], [], []
    for _ in range(7):
        drain_pushes(ae35)
        ae35_tail.append(alpha_equip_reinforce_diamond(
            ae35, ALPHA_EQUIP_CHIP))
        ae35_tail_upd.append(item_counts(ae35))
        ae35_tail_del.append(item_deletes(ae35))
    drain_pushes(ae35)
    ae35_cap = alpha_equip_reinforce_diamond(ae35, ALPHA_EQUIP_CHIP)
    ae35_cap_upd, ae35_cap_del = item_counts(ae35), item_deletes(ae35)
    ae35_draws.append(mail_draw(
        ae35, mail_grant(ae35, MAIL_BOX, MAIL_TID, "ae35 star3 chip",
                         ALPHA_EQUIP_SWORD_CHIP, 1)))
    ae35_draws.append(mail_draw(
        ae35, mail_grant(ae35, MAIL_BOX, MAIL_TID, "ae35 mat20",
                         ALPHA_EQUIP_DIAMOND_REINFORCE_MATERIAL, 20)))
    drain_pushes(ae35)
    ae35_star3 = alpha_equip_reinforce_diamond(
        ae35, ALPHA_EQUIP_SWORD_CHIP)
    ae35_star3_upd, ae35_star3_del = item_counts(ae35), item_deletes(ae35)
    ae35_rows_final, ae35_rows_final_done = alpha_equip_bag_list(ae35)
    ae35_by_final = {row["item_id"]: row for row in ae35_rows_final}
    ae35_tail_remaining = [390, 350, 300, 240, 170, 90]
    failures += not step(
        "M41 cs_alphaEquip_reinforce_diamond 0x491b validates uid/type and "
        "material, advances ItemLevel 1->10 with quality_id*10*level 21225 "
        "cost (quality 1 and 2), stops at level 10 and pre-pushes material "
        "0x2976/0x297b frames",
        ae35_rows0 == [] and ae35_rows0_done
        and ae35_draws == [1, 1, 1, 1, 1, 1]
        and ae35_bad_uid == (ALPHA_EQUIP_REINFORCE_INVALID, 9999, None,
                             [], [], True)
        and ae35_bad_uid_upd == {} and ae35_bad_uid_del == []
        and ae35_bad_sword == (ALPHA_EQUIP_REINFORCE_INVALID,
                               ALPHA_EQUIP_SWORD, None, [], [], True)
        and ae35_no_material == (ALPHA_EQUIP_REINFORCE_NO_MATERIAL,
                                 ALPHA_EQUIP_CHIP, None, [], [], True)
        and ae35_no_material_upd == {} and ae35_no_material_del == []
        and ae35_step1 == (ALPHA_EQUIP_REINFORCE_OK, ALPHA_EQUIP_CHIP, 2,
                           [], [], True)
        and ae35_step1_upd == {
            ALPHA_EQUIP_DIAMOND_REINFORCE_MATERIAL: (0x2976, 20)}
        and ae35_step1_del == []
        and ae35_step2 == (ALPHA_EQUIP_REINFORCE_OK, ALPHA_EQUIP_CHIP, 3,
                           [], [], True)
        and ae35_step2_upd == {}
        and ae35_step2_del == [ALPHA_EQUIP_DIAMOND_REINFORCE_MATERIAL]
        and ae35_step3 == (ALPHA_EQUIP_REINFORCE_NO_MATERIAL,
                           ALPHA_EQUIP_CHIP, None, [], [], True)
        and ae35_step3_upd == {} and ae35_step3_del == []
        and [r[:3] for r in ae35_tail] == [
            (ALPHA_EQUIP_REINFORCE_OK, ALPHA_EQUIP_CHIP, level)
            for level in range(4, 11)]
        and all(r[3] == [] and r[4] == [] and r[5]
                for r in ae35_tail)
        and ae35_tail_upd == [
            {ALPHA_EQUIP_DIAMOND_REINFORCE_MATERIAL: (0x2976, remaining)}
            for remaining in ae35_tail_remaining] + [{}]
        and ae35_tail_del == [[]] * 6 + [
            [ALPHA_EQUIP_DIAMOND_REINFORCE_MATERIAL]]
        and ae35_cap == (ALPHA_EQUIP_REINFORCE_LEVEL_CAP,
                         ALPHA_EQUIP_CHIP, None, [], [], True)
        and ae35_cap_upd == {} and ae35_cap_del == []
        and ae35_star3 == (ALPHA_EQUIP_REINFORCE_OK,
                           ALPHA_EQUIP_SWORD_CHIP, 2, [], [], True)
        and ae35_star3_upd == {}
        and ae35_star3_del == [ALPHA_EQUIP_DIAMOND_REINFORCE_MATERIAL]
        and ae35_rows_final_done
        and set(ae35_by_final) == {
            ALPHA_EQUIP_CHIP, ALPHA_EQUIP_SWORD, ALPHA_EQUIP_SWORD_CHIP}
        and ae35_by_final.get(ALPHA_EQUIP_CHIP, {}).get("level") == 10
        and ae35_by_final.get(ALPHA_EQUIP_SWORD, {}).get("level") == 1
        and ae35_by_final.get(ALPHA_EQUIP_SWORD_CHIP, {}).get(
            "level") == 2
        and ae35_by_final.get(ALPHA_EQUIP_SWORD, {}).get("attrs")
        == ALPHA_EQUIP_SWORD_ATTRS,
        f"rows0={ae35_rows0}/{ae35_rows0_done} draws={ae35_draws} "
        f"bad=({ae35_bad_uid},{ae35_bad_sword},{ae35_no_material}) "
        f"steps=({ae35_step1},{ae35_step2},{ae35_step3}) "
        f"step_upd=({ae35_step1_upd},{ae35_step2_upd},"
        f"{ae35_step3_upd}) step_del=({ae35_step1_del},{ae35_step2_del},"
        f"{ae35_step3_del}) tail={ae35_tail} tail_upd={ae35_tail_upd} "
        f"tail_del={ae35_tail_del} cap={ae35_cap}/{ae35_cap_upd}/"
        f"{ae35_cap_del} star3={ae35_star3}/{ae35_star3_upd}/"
        f"{ae35_star3_del} final={ae35_rows_final}/"
        f"{ae35_rows_final_done}")
    ae35.close()

    # 36. M41 切片 36: Alpha 神装精炼阶位 (cs_alphaEquip_alphaRank
    # 0x491e -> 0x491f and cs_alphaEquip_alphaRankUp 0x4920 -> 0x4921).
    # Rank attrs are deterministic floor(template * rank / 10); material 32185
    # costs 10 * (next rank) and scrolls 41050..41059 add per-10000 rate.
    ae36 = login_extra(account + "ae36")
    ae36_uid = role_snapshot(ae36)["uid"]
    ae36_rows0, ae36_rows0_done = alpha_equip_bag_list(ae36)
    ae36_draws = [
        mail_draw(ae36, mail_grant(ae36, MAIL_BOX, MAIL_TID, "ae36 sword",
                                   ALPHA_EQUIP_SWORD, 1)),
        mail_draw(ae36, mail_grant(ae36, MAIL_BOX, MAIL_TID, "ae36 shield",
                                   ALPHA_EQUIP_SHIELD, 1)),
        mail_draw(ae36, mail_grant(ae36, MAIL_BOX, MAIL_TID, "ae36 chip",
                                   ALPHA_EQUIP_CHIP, 1)),
        mail_draw(ae36, mail_grant(ae36, MAIL_BOX, MAIL_TID, "ae36 scroll",
                                   ALPHA_EQUIP_ALPHA_RANK_SCROLL, 2)),
    ]
    drain_pushes(ae36)
    ae36_query0 = alpha_equip_alpha_rank(ae36, ALPHA_EQUIP_SWORD)
    ae36_query_bad = alpha_equip_alpha_rank(ae36, 9999)
    ae36_query_chip = alpha_equip_alpha_rank(ae36, ALPHA_EQUIP_CHIP)
    drain_pushes(ae36)
    ae36_no_material = alpha_equip_alpha_rank_up(
        ae36, ALPHA_EQUIP_SWORD, [])
    ae36_bad_uid = alpha_equip_alpha_rank_up(ae36, 9999, [])
    ae36_bad_chip = alpha_equip_alpha_rank_up(ae36, ALPHA_EQUIP_CHIP, [])
    drain_pushes(ae36)
    ae36_draws.append(mail_draw(
        ae36, mail_grant(ae36, MAIL_BOX, MAIL_TID, "ae36 mat1000",
                         ALPHA_EQUIP_ALPHA_RANK_MATERIAL, 1000)))
    drain_pushes(ae36)
    ae36_invalid_selects = []
    for selections in (
            [(12345, 1)], [(ALPHA_EQUIP_ALPHA_RANK_SCROLL, 0)],
            [(ALPHA_EQUIP_ALPHA_RANK_SCROLL, 5)],
            [(ALPHA_EQUIP_ALPHA_RANK_SCROLL, 1)],
            [(ALPHA_EQUIP_ALPHA_RANK_SCROLL, 1)] * 5):
        ae36_invalid_selects.append(alpha_equip_alpha_rank_up(
            ae36, ALPHA_EQUIP_SWORD, selections))
        drain_pushes(ae36)
    ae36_r1 = alpha_equip_alpha_rank_up(ae36, ALPHA_EQUIP_SWORD, [])
    ae36_r1_upd = item_counts(ae36)
    ae36_r1_del = item_deletes(ae36)
    drain_pushes(ae36)
    ae36_r2 = alpha_equip_alpha_rank_up(ae36, ALPHA_EQUIP_SWORD, [])
    ae36_r2_upd = item_counts(ae36)
    ae36_r2_del = item_deletes(ae36)
    drain_pushes(ae36)
    ae36_dfail = next(d for d in range(1, 10000)
                      if alpha_equip_rank_roll(ae36_uid, ALPHA_EQUIP_SWORD,
                                               2, 970 + d) >= 9900)
    ae36_draws.append(mail_draw(
        ae36, mail_grant(ae36, MAIL_BOX, MAIL_TID, "ae36 dfail",
                         ALPHA_EQUIP_ALPHA_RANK_MATERIAL, ae36_dfail)))
    drain_pushes(ae36)
    ae36_before_fail = 970 + ae36_dfail
    ae36_rfail = alpha_equip_alpha_rank_up(ae36, ALPHA_EQUIP_SWORD, [])
    ae36_rfail_upd = item_counts(ae36)
    ae36_rfail_del = item_deletes(ae36)
    drain_pushes(ae36)
    ae36_after_fail = ae36_before_fail - 30
    ae36_dok = next(d for d in range(0, 10000)
                    if alpha_equip_rank_roll(ae36_uid, ALPHA_EQUIP_SWORD,
                                             2, ae36_after_fail + d) < 9900)
    if ae36_dok:
        ae36_draws.append(mail_draw(
            ae36, mail_grant(ae36, MAIL_BOX, MAIL_TID, "ae36 dok",
                             ALPHA_EQUIP_ALPHA_RANK_MATERIAL, ae36_dok)))
        drain_pushes(ae36)
    ae36_before_r3 = ae36_after_fail + ae36_dok
    ae36_r3 = alpha_equip_alpha_rank_up(ae36, ALPHA_EQUIP_SWORD, [])
    ae36_r3_upd = item_counts(ae36)
    ae36_r3_del = item_deletes(ae36)
    drain_pushes(ae36)
    ae36_after_r3 = ae36_before_r3 - 30
    ae36_dscroll = next(d for d in range(0, 10000)
                        if alpha_equip_rank_roll(ae36_uid, ALPHA_EQUIP_SWORD,
                                                 3, ae36_after_r3 + d) < 9900)
    if ae36_dscroll:
        ae36_draws.append(mail_draw(
            ae36, mail_grant(ae36, MAIL_BOX, MAIL_TID, "ae36 dscroll",
                             ALPHA_EQUIP_ALPHA_RANK_MATERIAL, ae36_dscroll)))
        drain_pushes(ae36)
    ae36_before_r4 = ae36_after_r3 + ae36_dscroll
    ae36_r4 = alpha_equip_alpha_rank_up(
        ae36, ALPHA_EQUIP_SWORD, [(ALPHA_EQUIP_ALPHA_RANK_SCROLL, 1)])
    ae36_r4_upd = item_counts(ae36)
    ae36_r4_del = item_deletes(ae36)
    drain_pushes(ae36)
    ae36_scroll_short = alpha_equip_alpha_rank_up(
        ae36, ALPHA_EQUIP_SWORD, [(ALPHA_EQUIP_ALPHA_RANK_SCROLL, 4)])
    ae36_scroll_short_upd = item_counts(ae36)
    ae36_scroll_short_del = item_deletes(ae36)
    drain_pushes(ae36)
    ae36_shield = alpha_equip_alpha_rank_up(ae36, ALPHA_EQUIP_SHIELD, [])
    ae36_shield_upd = item_counts(ae36)
    ae36_shield_del = item_deletes(ae36)
    drain_pushes(ae36)
    ae36_query_final = alpha_equip_alpha_rank(ae36, ALPHA_EQUIP_SWORD)
    ae36_rows_final, ae36_rows_final_done = alpha_equip_bag_list(ae36)
    ae36_by_final = {row["item_id"]: row for row in ae36_rows_final}
    ae36_mat_final = (ae36_before_r4 - 40 - 10)
    failures += not step(
        "M41 cs_alphaEquip_alphaRank 0x491e/0x491f and "
        "cs_alphaEquip_alphaRankUp 0x4920/0x4921 expose next-rank attrs, "
        "material 32185 and 10*(rank+1) cost, reject bad selections, roll "
        "per-10000 rate (failure consumes and keeps rank), raise sword to "
        "rank 4 consuming scroll 41050, reject short scroll count and raise "
        "shield to rank 1",
        ae36_rows0 == [] and ae36_rows0_done
        and ae36_draws[0:4] == [1, 1, 1, 1]
        and ae36_query0 == (
            ALPHA_EQUIP_SWORD,
            [(101, 75), (103, 2)],
            ALPHA_EQUIP_ALPHA_RANK_MATERIAL, 10, True)
        and ae36_query_bad == (
            9999, [], ALPHA_EQUIP_ALPHA_RANK_MATERIAL, 0, True)
        and ae36_query_chip == (
            ALPHA_EQUIP_CHIP, [], ALPHA_EQUIP_ALPHA_RANK_MATERIAL, 0, True)
        and ae36_no_material == (
            ALPHA_EQUIP_ALPHA_RANK_UP_NO_MATERIAL, ALPHA_EQUIP_SWORD,
            None, [], True)
        and ae36_bad_uid == (
            ALPHA_EQUIP_ALPHA_RANK_UP_INVALID, 9999, None, [], True)
        and ae36_bad_chip == (
            ALPHA_EQUIP_ALPHA_RANK_UP_INVALID, ALPHA_EQUIP_CHIP,
            None, [], True)
        and ae36_invalid_selects == [
            (ALPHA_EQUIP_ALPHA_RANK_UP_INVALID, ALPHA_EQUIP_SWORD,
             None, [], True)] * 5
        and ae36_r1 == (
            ALPHA_EQUIP_ALPHA_RANK_UP_OK, ALPHA_EQUIP_SWORD, 1,
            [(101, 75), (103, 2)], True)
        and ae36_r1_upd == {
            ALPHA_EQUIP_ALPHA_RANK_MATERIAL: (0x2976, 990)}
        and ae36_r1_del == []
        and ae36_r2 == (
            ALPHA_EQUIP_ALPHA_RANK_UP_OK, ALPHA_EQUIP_SWORD, 2,
            [(101, 150), (103, 5)], True)
        and ae36_r2_upd == {
            ALPHA_EQUIP_ALPHA_RANK_MATERIAL: (0x2976, 970)}
        and ae36_r2_del == []
        and ae36_rfail == (
            ALPHA_EQUIP_ALPHA_RANK_UP_FAILED, ALPHA_EQUIP_SWORD,
            None, [], True)
        and ae36_rfail_upd == {
            ALPHA_EQUIP_ALPHA_RANK_MATERIAL:
                (0x2976, ae36_after_fail)}
        and ae36_rfail_del == []
        and ae36_r3 == (
            ALPHA_EQUIP_ALPHA_RANK_UP_OK, ALPHA_EQUIP_SWORD, 3,
            [(101, 225), (103, 7)], True)
        and ae36_r3_upd == {
            ALPHA_EQUIP_ALPHA_RANK_MATERIAL:
                (0x2976, ae36_after_r3)}
        and ae36_r3_del == []
        and ae36_r4 == (
            ALPHA_EQUIP_ALPHA_RANK_UP_OK, ALPHA_EQUIP_SWORD, 4,
            [(101, 300), (103, 10)], True)
        and ae36_r4_upd == {
            ALPHA_EQUIP_ALPHA_RANK_MATERIAL:
                (0x2976, ae36_before_r4 - 40),
            ALPHA_EQUIP_ALPHA_RANK_SCROLL: (0x2976, 1)}
        and ae36_r4_del == []
        and ae36_scroll_short == (
            ALPHA_EQUIP_ALPHA_RANK_UP_NO_MATERIAL, ALPHA_EQUIP_SWORD,
            None, [], True)
        and ae36_scroll_short_upd == {}
        and ae36_scroll_short_del == []
        and ae36_shield == (
            ALPHA_EQUIP_ALPHA_RANK_UP_OK, ALPHA_EQUIP_SHIELD, 1,
            [(102, 750), (104, 3)], True)
        and ae36_shield_upd == {
            ALPHA_EQUIP_ALPHA_RANK_MATERIAL:
                (0x2976, ae36_before_r4 - 40 - 10)}
        and ae36_shield_del == []
        and ae36_query_final == (
            ALPHA_EQUIP_SWORD, [(101, 375), (103, 12)],
            ALPHA_EQUIP_ALPHA_RANK_MATERIAL, 50, True)
        and ae36_mat_final == ae36_before_r4 - 50
        and ae36_rows_final_done
        and ae36_by_final.get(ALPHA_EQUIP_SWORD, {}).get("alpha_rank") == 4
        and ae36_by_final.get(ALPHA_EQUIP_SWORD, {}).get(
            "alpha_rank_attrs") == [(101, 300), (103, 10)]
        and ae36_by_final.get(ALPHA_EQUIP_SHIELD, {}).get(
            "alpha_rank") == 1
        and ae36_by_final.get(ALPHA_EQUIP_SHIELD, {}).get(
            "alpha_rank_attrs") == [(102, 750), (104, 3)]
        and ae36_by_final.get(ALPHA_EQUIP_CHIP, {}).get(
            "alpha_rank") == 0
        and ae36_by_final.get(ALPHA_EQUIP_CHIP, {}).get(
            "alpha_rank_attrs") == [],
        f"rows0={ae36_rows0}/{ae36_rows0_done} draws={ae36_draws} "
        f"query0={ae36_query0} bad=({ae36_query_bad},{ae36_query_chip}) "
        f"rejects=({ae36_no_material},{ae36_bad_uid},{ae36_bad_chip}) "
        f"invalid={ae36_invalid_selects} r1={ae36_r1}/{ae36_r1_upd}/"
        f"{ae36_r1_del} r2={ae36_r2}/{ae36_r2_upd}/{ae36_r2_del} "
        f"dfail={ae36_dfail} rfail={ae36_rfail}/{ae36_rfail_upd}/"
        f"{ae36_rfail_del} dok={ae36_dok} r3={ae36_r3}/{ae36_r3_upd}/"
        f"{ae36_r3_del} dscroll={ae36_dscroll} "
        f"r4={ae36_r4}/{ae36_r4_upd}/{ae36_r4_del} "
        f"scroll_short={ae36_scroll_short}/{ae36_scroll_short_upd}/"
        f"{ae36_scroll_short_del} shield={ae36_shield}/"
        f"{ae36_shield_upd}/{ae36_shield_del} "
        f"query_final={ae36_query_final} final={ae36_rows_final}/"
        f"{ae36_rows_final_done}")
    ae36.close()

    # 37. M41 切片 37: Alpha 神装卸下 (cs_alphaEquip_down_equip_pos
    # 0x4922 -> 0x4923). Request {u64 gerUID, u8 pos, u8 mode}; only status 0
    # echoes {gerUID, itemUID, pos, mode}. The client routes any 8-star
    # spirit's equipment here, so the handler clears the matching item_equip
    # record. mode 2 belongs to the unmodeled world-rank team and is refused.
    ae37 = login_extra(account + "ae37")
    ae37_records0 = all_ger_records(ae37)
    ae37_starter_uid = ae37_records0[0]["ger_id"] if ae37_records0 else 0
    ae37_starter_star = (ae37_records0[0]["star"]
                         if ae37_records0 else 0)
    ae37_rows0, ae37_rows0_done = alpha_equip_bag_list(ae37)
    ae37_equips0 = item_equips(ae37)
    ae37_base_map = {row["uid"]: (row["ger_id"], row["pos"])
                     for row in ae37_equips0}
    ae37_draw_ger = mail_draw(ae37, mail_grant(
        ae37, MAIL_BOX, MAIL_TID, "ae37 alpha ger", 0, 0,
        ALPHA_GER_TYPE, 1))
    ae37_records = all_ger_records(ae37)
    ae37_alpha = next((g for g in ae37_records
                       if g["type_id"] == ALPHA_GER_TYPE), None)
    ae37_uid = ae37_alpha["ger_id"] if ae37_alpha else 0
    ae37_draws = [
        mail_draw(ae37, mail_grant(
            ae37, MAIL_BOX, MAIL_TID, "ae37 sword",
            ALPHA_EQUIP_SWORD, 1)),
        mail_draw(ae37, mail_grant(
            ae37, MAIL_BOX, MAIL_TID, "ae37 shield",
            ALPHA_EQUIP_SHIELD, 1)),
        mail_draw(ae37, mail_grant(
            ae37, MAIL_BOX, MAIL_TID, "ae37 totem",
            ALPHA_EQUIP_TOTEM, 1)),
        mail_draw(ae37, mail_grant(
            ae37, MAIL_BOX, MAIL_TID, "ae37 mini",
            ALPHA_EQUIP_MINI, 1)),
        mail_draw(ae37, mail_grant(
            ae37, MAIL_BOX, MAIL_TID, "ae37 chip",
            ALPHA_EQUIP_CHIP, 1)),
    ]
    drain_pushes(ae37)
    ae37_bad_ger = alpha_equip_down_equip(ae37, 9999, 0x27, 1)
    ae37_bad_star = alpha_equip_down_equip(
        ae37, ae37_starter_uid, 0x27, 1)
    ae37_bad_mode = alpha_equip_down_equip(ae37, ae37_uid, 0x27, 0)
    ae37_no_item = alpha_equip_down_equip(ae37, ae37_uid, 0x27, 1)
    ae37_equips_refused = item_equips(ae37)
    ae37_up_sword = alpha_equip_up_equip(
        ae37, ae37_uid, 0x27, ALPHA_EQUIP_SWORD, 1)
    ae37_up_shield = alpha_equip_up_equip(
        ae37, ae37_uid, 0x28, ALPHA_EQUIP_SHIELD, 1)
    ae37_up_totem = alpha_equip_up_equip(
        ae37, ae37_uid, 0x30, ALPHA_EQUIP_TOTEM, 1)
    ae37_up_totem_move = alpha_equip_up_equip(
        ae37, ae37_uid, 0x31, ALPHA_EQUIP_TOTEM, 1)
    ae37_up_mini = alpha_equip_up_equip(
        ae37, ae37_uid, 0x41, ALPHA_EQUIP_MINI, 1)
    ae37_equips_eq = item_equips(ae37)
    ae37_eq_map = {row["uid"]: (row["ger_id"], row["pos"])
                   for row in ae37_equips_eq}
    ae37_rows_eq, ae37_rows_eq_done = alpha_equip_bag_list(ae37)
    ae37_by_eq = {row["item_id"]: row for row in ae37_rows_eq}
    ae37_no_slot = alpha_equip_down_equip(ae37, ae37_uid, 0x29, 1)
    ae37_down_sword = alpha_equip_down_equip(ae37, ae37_uid, 0x27, 1)
    ae37_equips_after_sword = item_equips(ae37)
    ae37_after_sword_map = {
        row["uid"]: (row["ger_id"], row["pos"])
        for row in ae37_equips_after_sword}
    ae37_again_sword = alpha_equip_down_equip(ae37, ae37_uid, 0x27, 1)
    ae37_mode2 = alpha_equip_down_equip(ae37, ae37_uid, 0x28, 2)
    ae37_equips_mode2 = item_equips(ae37)
    ae37_down_shield = alpha_equip_down_equip(ae37, ae37_uid, 0x28, 1)
    ae37_down_totem = alpha_equip_down_equip(ae37, ae37_uid, 0x31, 1)
    ae37_down_mini = alpha_equip_down_equip(ae37, ae37_uid, 0x41, 1)
    ae37_equips_final = item_equips(ae37)
    ae37_final_map = {row["uid"]: (row["ger_id"], row["pos"])
                      for row in ae37_equips_final}
    ae37_rows_final, ae37_rows_final_done = alpha_equip_bag_list(ae37)
    ae37_by_final = {row["item_id"]: row for row in ae37_rows_final}
    failures += not step(
        "M41 cs_alphaEquip_down_equip_pos 0x4922/0x4923 rejects unknown or "
        "non-8-star spirits, mode 0/2 and missing slots without touching "
        "item_equip, clears sword/shield/totem/mini from the 8-star spirit "
        "one by one with the echoed itemUID and leaves 0x4910 showing ger_id "
        "0/pos 0",
        ae37_rows0 == [] and ae37_rows0_done
        and ae37_draw_ger == 1 and ae37_alpha is not None
        and ae37_alpha["star"] == 8 and ae37_uid != 0
        and ae37_starter_star < 8 and ae37_draws == [1, 1, 1, 1, 1]
        and ae37_bad_ger == (ALPHA_EQUIP_DOWN_INVALID, None, None,
                             None, None, True)
        and ae37_bad_star == (ALPHA_EQUIP_DOWN_INVALID, None, None,
                              None, None, True)
        and ae37_bad_mode == (ALPHA_EQUIP_DOWN_FAILED, None, None,
                              None, None, True)
        and ae37_no_item == (ALPHA_EQUIP_DOWN_NO_ITEM, None, None,
                             None, None, True)
        and {row["uid"]: (row["ger_id"], row["pos"])
             for row in ae37_equips_refused} == ae37_base_map
        and ae37_up_sword == (ALPHA_EQUIP_UP_OK, ae37_uid, 0x27,
                              ALPHA_EQUIP_SWORD, 1, True)
        and ae37_up_shield == (ALPHA_EQUIP_UP_OK, ae37_uid, 0x28,
                               ALPHA_EQUIP_SHIELD, 1, True)
        and ae37_up_totem == (ALPHA_EQUIP_UP_OK, ae37_uid, 0x30,
                              ALPHA_EQUIP_TOTEM, 1, True)
        and ae37_up_totem_move == (ALPHA_EQUIP_UP_OK, ae37_uid, 0x31,
                                   ALPHA_EQUIP_TOTEM, 1, True)
        and ae37_up_mini == (ALPHA_EQUIP_UP_OK, ae37_uid, 0x41,
                             ALPHA_EQUIP_MINI, 1, True)
        and ae37_eq_map.get(ALPHA_EQUIP_SWORD) == (ae37_uid, 0x27)
        and ae37_eq_map.get(ALPHA_EQUIP_SHIELD) == (ae37_uid, 0x28)
        and ae37_eq_map.get(ALPHA_EQUIP_TOTEM) == (ae37_uid, 0x31)
        and ae37_eq_map.get(ALPHA_EQUIP_MINI) == (ae37_uid, 0x41)
        and ae37_rows_eq_done
        and ae37_by_eq.get(ALPHA_EQUIP_SWORD, {}).get("ger_id") == ae37_uid
        and ae37_by_eq.get(ALPHA_EQUIP_SWORD, {}).get("pos") == 0x27
        and ae37_by_eq.get(ALPHA_EQUIP_CHIP, {}).get("ger_id") == 0
        and ae37_no_slot == (ALPHA_EQUIP_DOWN_NO_ITEM, None, None,
                             None, None, True)
        and ae37_down_sword == (ALPHA_EQUIP_DOWN_OK, ae37_uid,
                                ALPHA_EQUIP_SWORD, 0x27, 1, True)
        and ALPHA_EQUIP_SWORD not in ae37_after_sword_map
        and ae37_after_sword_map.get(ALPHA_EQUIP_SHIELD)
        == (ae37_uid, 0x28)
        and ae37_after_sword_map.get(ALPHA_EQUIP_TOTEM)
        == (ae37_uid, 0x31)
        and ae37_after_sword_map.get(ALPHA_EQUIP_MINI)
        == (ae37_uid, 0x41)
        and all(ae37_after_sword_map.get(uid) == slot
                for uid, slot in ae37_base_map.items())
        and ae37_again_sword == (ALPHA_EQUIP_DOWN_NO_ITEM, None, None,
                                 None, None, True)
        and ae37_mode2 == (ALPHA_EQUIP_DOWN_FAILED, None, None,
                           None, None, True)
        and {row["uid"]: (row["ger_id"], row["pos"])
             for row in ae37_equips_mode2} == ae37_after_sword_map
        and ae37_down_shield == (ALPHA_EQUIP_DOWN_OK, ae37_uid,
                                 ALPHA_EQUIP_SHIELD, 0x28, 1, True)
        and ae37_down_totem == (ALPHA_EQUIP_DOWN_OK, ae37_uid,
                                ALPHA_EQUIP_TOTEM, 0x31, 1, True)
        and ae37_down_mini == (ALPHA_EQUIP_DOWN_OK, ae37_uid,
                               ALPHA_EQUIP_MINI, 0x41, 1, True)
        and ae37_final_map == ae37_base_map
        and ae37_rows_final_done
        and all(ae37_by_final.get(item_id, {}).get("ger_id") == 0
                for item_id in (ALPHA_EQUIP_SWORD, ALPHA_EQUIP_SHIELD,
                                ALPHA_EQUIP_CHIP))
        and all(ae37_by_final.get(item_id, {}).get("pos") == 0
                for item_id in (ALPHA_EQUIP_SWORD, ALPHA_EQUIP_SHIELD,
                                ALPHA_EQUIP_CHIP))
        and ae37_by_final.get(ALPHA_EQUIP_SWORD, {}).get("attrs")
        == ALPHA_EQUIP_SWORD_ATTRS,
        f"ger=({ae37_draw_ger},{ae37_alpha},{ae37_starter_star}) "
        f"draws={ae37_draws} bad=({ae37_bad_ger},{ae37_bad_star},"
        f"{ae37_bad_mode},{ae37_no_item}) "
        f"refused={ae37_equips_refused} up=({ae37_up_sword},"
        f"{ae37_up_shield},{ae37_up_totem},{ae37_up_totem_move},"
        f"{ae37_up_mini}) eq_map={ae37_eq_map} "
        f"rows_eq={ae37_rows_eq}/{ae37_rows_eq_done} "
        f"no_slot={ae37_no_slot} down={ae37_down_sword} "
        f"after_sword={ae37_after_sword_map} "
        f"again={ae37_again_sword} mode2={ae37_mode2} "
        f"downs=({ae37_down_shield},{ae37_down_totem},{ae37_down_mini}) "
        f"final={ae37_equips_final} rows_final={ae37_rows_final}/"
        f"{ae37_rows_final_done}")
    ae37.close()

    # 38. M41 切片 38: Alpha 神装洗灵 (cs_alphaEquip_spirit 0x4925 -> 0x4926).
    # Request {u64 equipUID, u16 materialItemID}; sc reads only status unless
    # status 1, then {u64 equipUID, u16 soulID, u16 attrCount, attrs}. One
    # Type 140 material 42001..42012 is consumed and picks a soul from
    # alphaequip_soul_information by its quality/family through the shared
    # CombineNextSeed roll.
    ae38 = login_extra(account + "ae38")
    ae38_role = role_snapshot(ae38)["uid"]
    ae38_rows0, ae38_rows0_done = alpha_equip_bag_list(ae38)
    ae38_draws = [
        mail_draw(ae38, mail_grant(
            ae38, MAIL_BOX, MAIL_TID, "ae38 sword",
            ALPHA_EQUIP_SWORD, 1)),
        mail_draw(ae38, mail_grant(
            ae38, MAIL_BOX, MAIL_TID, "ae38 shield",
            ALPHA_EQUIP_SHIELD, 1)),
        mail_draw(ae38, mail_grant(
            ae38, MAIL_BOX, MAIL_TID, "ae38 chip",
            ALPHA_EQUIP_CHIP, 1)),
    ]
    drain_pushes(ae38)
    ae38_bad_item = alpha_equip_spirit(ae38, 9999, 42001)
    ae38_bad_equip = alpha_equip_spirit(ae38, 42001, 42001)
    ae38_bad_chip = alpha_equip_spirit(ae38, ALPHA_EQUIP_CHIP, 42001)
    ae38_bad_material_id = alpha_equip_spirit(
        ae38, ALPHA_EQUIP_SWORD, ALPHA_SOUL_MATERIAL_MAX + 1)
    ae38_bad_material_type = alpha_equip_spirit(
        ae38, ALPHA_EQUIP_SWORD, ALPHA_EQUIP_SHIELD)
    ae38_no_material = alpha_equip_spirit(
        ae38, ALPHA_EQUIP_SWORD, 42001)
    ae38_rows_refused, ae38_rows_refused_done = alpha_equip_bag_list(ae38)
    ae38_by_refused = {row["item_id"]: row for row in ae38_rows_refused}
    ae38_materials = [(42001, 4), (42002, 2), (42003, 1),
                      (42004, 1), (42005, 1), (42012, 1)]
    ae38_mat_draws = [
        mail_draw(ae38, mail_grant(
            ae38, MAIL_BOX, MAIL_TID, f"ae38 mat {mid}", mid, count))
        for mid, count in ae38_materials]
    drain_pushes(ae38)

    ae38_c1 = alpha_soul_candidates(42001)
    ae38_r1 = alpha_equip_spirit(ae38, ALPHA_EQUIP_SWORD, 42001)
    ae38_r1_upd = item_counts(ae38)
    ae38_r1_del = item_deletes(ae38)
    drain_pushes(ae38)
    ae38_s1 = ae38_c1[alpha_equip_spirit_roll(
        ae38_role, ALPHA_EQUIP_SWORD, 0, 4) % len(ae38_c1)]

    ae38_c2 = alpha_soul_candidates(42002)
    ae38_r2 = alpha_equip_spirit(ae38, ALPHA_EQUIP_SHIELD, 42002)
    ae38_r2_upd = item_counts(ae38)
    ae38_r2_del = item_deletes(ae38)
    drain_pushes(ae38)
    ae38_s2 = ae38_c2[alpha_equip_spirit_roll(
        ae38_role, ALPHA_EQUIP_SHIELD, 0, 2) % len(ae38_c2)]

    ae38_c3 = alpha_soul_candidates(42003)
    ae38_r3 = alpha_equip_spirit(ae38, ALPHA_EQUIP_SWORD, 42003)
    ae38_r3_upd = item_counts(ae38)
    ae38_r3_del = item_deletes(ae38)
    drain_pushes(ae38)
    ae38_s3 = ae38_c3[alpha_equip_spirit_roll(
        ae38_role, ALPHA_EQUIP_SWORD, ae38_s1, 1) % len(ae38_c3)]

    ae38_c4 = alpha_soul_candidates(42004)
    ae38_r4 = alpha_equip_spirit(ae38, ALPHA_EQUIP_SHIELD, 42004)
    ae38_r4_upd = item_counts(ae38)
    ae38_r4_del = item_deletes(ae38)
    drain_pushes(ae38)
    ae38_s4 = ae38_c4[alpha_equip_spirit_roll(
        ae38_role, ALPHA_EQUIP_SHIELD, ae38_s2, 1) % len(ae38_c4)]

    ae38_c5 = alpha_soul_candidates(42005)
    ae38_r5 = alpha_equip_spirit(ae38, ALPHA_EQUIP_SWORD, 42005)
    ae38_r5_upd = item_counts(ae38)
    ae38_r5_del = item_deletes(ae38)
    drain_pushes(ae38)
    ae38_s5 = ae38_c5[alpha_equip_spirit_roll(
        ae38_role, ALPHA_EQUIP_SWORD, ae38_s3, 1) % len(ae38_c5)]

    ae38_c6 = alpha_soul_candidates(42012)
    ae38_r6 = alpha_equip_spirit(ae38, ALPHA_EQUIP_SHIELD, 42012)
    ae38_r6_upd = item_counts(ae38)
    ae38_r6_del = item_deletes(ae38)
    drain_pushes(ae38)
    ae38_s6 = ae38_c6[alpha_equip_spirit_roll(
        ae38_role, ALPHA_EQUIP_SHIELD, ae38_s4, 1) % len(ae38_c6)]

    ae38_rows_final, ae38_rows_final_done = alpha_equip_bag_list(ae38)
    ae38_by_final = {row["item_id"]: row for row in ae38_rows_final}
    ae38_bag_final = dict(bag_items(ae38))
    failures += not step(
        "M41 cs_alphaEquip_spirit 0x4925/0x4926 rejects bad equipment/"
        "material and missing stacks without state change, consumes "
        "42001..42012 once per roll, picks quality/family souls with derived "
        "107/108/113/115/116 attr rows, and 0x4910 echoes soul plus attrs",
        ae38_rows0 == [] and ae38_rows0_done
        and ae38_draws == [1, 1, 1]
        and ae38_bad_item == (
            ALPHA_EQUIP_SPIRIT_INVALID, None, None, [], True)
        and ae38_bad_equip == (
            ALPHA_EQUIP_SPIRIT_INVALID, None, None, [], True)
        and ae38_bad_chip == (
            ALPHA_EQUIP_SPIRIT_INVALID, None, None, [], True)
        and ae38_bad_material_id == (
            ALPHA_EQUIP_SPIRIT_INVALID, None, None, [], True)
        and ae38_bad_material_type == (
            ALPHA_EQUIP_SPIRIT_INVALID, None, None, [], True)
        and ae38_no_material == (
            ALPHA_EQUIP_SPIRIT_NO_MATERIAL, None, None, [], True)
        and ae38_rows_refused_done
        and len(ae38_rows_refused) == 3
        and all(row["alpha_soul_id"] == 0
                and row["soul_attrs"] == []
                for row in ae38_rows_refused)
        and ae38_by_refused.get(ALPHA_EQUIP_SWORD, {}).get("attrs")
        == ALPHA_EQUIP_SWORD_ATTRS
        and ae38_by_refused.get(ALPHA_EQUIP_SHIELD, {}).get("attrs")
        == ALPHA_EQUIP_SHIELD_ATTRS
        and ae38_mat_draws == [1] * len(ae38_materials)
        and ae38_r1 == (
            ALPHA_EQUIP_SPIRIT_OK, ALPHA_EQUIP_SWORD, ae38_s1,
            alpha_soul_expected_attrs(ae38_s1), True)
        and ae38_r1_upd == {42001: (0x2976, 3)}
        and ae38_r1_del == []
        and ae38_r2 == (
            ALPHA_EQUIP_SPIRIT_OK, ALPHA_EQUIP_SHIELD, ae38_s2,
            alpha_soul_expected_attrs(ae38_s2), True)
        and ae38_r2_upd == {42002: (0x2976, 1)}
        and ae38_r2_del == []
        and ae38_r3 == (
            ALPHA_EQUIP_SPIRIT_OK, ALPHA_EQUIP_SWORD, ae38_s3,
            alpha_soul_expected_attrs(ae38_s3), True)
        and ae38_r3_upd == {} and ae38_r3_del == [42003]
        and ae38_r4 == (
            ALPHA_EQUIP_SPIRIT_OK, ALPHA_EQUIP_SHIELD, ae38_s4,
            alpha_soul_expected_attrs(ae38_s4), True)
        and ae38_r4_upd == {} and ae38_r4_del == [42004]
        and ae38_r5 == (
            ALPHA_EQUIP_SPIRIT_OK, ALPHA_EQUIP_SWORD, ae38_s5,
            alpha_soul_expected_attrs(ae38_s5), True)
        and ae38_r5_upd == {} and ae38_r5_del == [42005]
        and ae38_r6 == (
            ALPHA_EQUIP_SPIRIT_OK, ALPHA_EQUIP_SHIELD, ae38_s6,
            alpha_soul_expected_attrs(ae38_s6), True)
        and ae38_r6_upd == {} and ae38_r6_del == [42012]
        and ae38_rows_final_done
        and ae38_by_final.get(ALPHA_EQUIP_SWORD, {}).get(
            "alpha_soul_id") == ae38_s5
        and ae38_by_final.get(ALPHA_EQUIP_SWORD, {}).get(
            "soul_attrs") == alpha_soul_expected_attrs(ae38_s5)
        and ae38_by_final.get(ALPHA_EQUIP_SHIELD, {}).get(
            "alpha_soul_id") == ae38_s6
        and ae38_by_final.get(ALPHA_EQUIP_SHIELD, {}).get(
            "soul_attrs") == alpha_soul_expected_attrs(ae38_s6)
        and ae38_by_final.get(ALPHA_EQUIP_CHIP, {}).get(
            "alpha_soul_id") == 0
        and ae38_by_final.get(ALPHA_EQUIP_CHIP, {}).get(
            "soul_attrs") == []
        and ae38_by_final.get(ALPHA_EQUIP_SWORD, {}).get("attrs")
        == ALPHA_EQUIP_SWORD_ATTRS
        and ae38_by_final.get(ALPHA_EQUIP_SHIELD, {}).get("attrs")
        == ALPHA_EQUIP_SHIELD_ATTRS
        and ae38_bag_final.get(42001, 0) == 3
        and ae38_bag_final.get(42002, 0) == 1
        and all(ae38_bag_final.get(mid, 0) == 0
                for mid in (42003, 42004, 42005, 42012)),
        f"rows0={ae38_rows0}/{ae38_rows0_done} draws={ae38_draws} "
        f"reject=({ae38_bad_item},{ae38_bad_equip},{ae38_bad_chip},"
        f"{ae38_bad_material_id},{ae38_bad_material_type},"
        f"{ae38_no_material}) refused={ae38_rows_refused}/"
        f"{ae38_rows_refused_done} mat_draws={ae38_mat_draws} "
        f"souls=({ae38_s1},{ae38_s2},{ae38_s3},{ae38_s4},{ae38_s5},"
        f"{ae38_s6}) r1={ae38_r1}/{ae38_r1_upd}/{ae38_r1_del} "
        f"r2={ae38_r2}/{ae38_r2_upd}/{ae38_r2_del} "
        f"r3={ae38_r3}/{ae38_r3_upd}/{ae38_r3_del} "
        f"r4={ae38_r4}/{ae38_r4_upd}/{ae38_r4_del} "
        f"r5={ae38_r5}/{ae38_r5_upd}/{ae38_r5_del} "
        f"r6={ae38_r6}/{ae38_r6_upd}/{ae38_r6_del} "
        f"final={ae38_rows_final}/{ae38_rows_final_done} "
        f"bag={ {mid: ae38_bag_final.get(mid, 0) for mid, _ in ae38_materials} }")
    ae38.close()

    viewer.close()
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
