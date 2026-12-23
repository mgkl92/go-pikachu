#!/usr/bin/env python3
"""Classify every row of the client skill table into effect primitives.

The client's `xml/skill/skill` table carries only id/name/icon/damageType and
the localized skill description (TK_SkillManager::initSkillDataTable @0x01fb3470
in the readable dump).  Battle mechanics are server-authored; this tool
turns the description text into a stable, reviewable taxonomy so the M46 data
driven skill engine can be scoped against all 1,483 skill records.

Every row is either assigned to at least one known effect family or reported
in an explicit `unknown` pending list.  Nothing is silently dropped.
"""

from __future__ import annotations

import argparse
import json
import re
import sys
from collections import Counter
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

FAMILY_LABELS = {
    "damage_single": "单体伤害",
    "damage_aoe": "群攻/多目标伤害",
    "multi_hit": "多段伤害",
    "heal": "治疗/回复",
    "shield": "护盾/减伤/免伤",
    "stat_buff": "属性增益",
    "stat_debuff": "属性减益/易伤",
    "buff_debuff": "Buff/Debuff/持续伤害/标记",
    "control": "控制",
    "lifesteal": "吸血",
    "reflect": "反伤/反弹",
    "revive": "复活/涅槃",
    "energy": "怒气/能量/奥义/查克拉",
    "dispel": "驱散/净化",
    "passive": "被动",
    "aura": "光环/团队开场增益",
    "trigger": "触发",
    "conditional": "条件",
    "combo_chase": "连击/追击",
    "special": "特殊机制",
    "unknown": "未分类待查",
}

DAMAGE_TYPE_NAMES = {
    "0": "special_or_none",
    "1": "non_physical_1",
    "2": "non_physical_2",
    "3": "non_physical_3",
    "4": "non_physical_4",
    "5": "physical_5",
    "6": "physical_6",
    "7": "physical_7",
    "8": "physical_8",
}

# Representative skills used by --self-check.  Each family must stay covered.
REPRESENTATIVE_ASSERTIONS = [
    ("damage_single", "12011", {"damage_single", "damage"}),
    ("damage_aoe", "15041", {"damage_aoe", "damage"}),
    ("multi_hit", "37154", {"multi_hit"}),
    ("heal", "1025", {"heal"}),
    ("shield", "43028", {"shield"}),
    ("stat_buff", "1007", {"stat_buff"}),
    ("stat_debuff", "43003", {"stat_debuff"}),
    ("buff_debuff", "43027", {"buff_debuff"}),
    ("control", "27203", {"control"}),
    ("lifesteal", "17061", {"lifesteal"}),
    ("reflect", "27233", {"reflect"}),
    ("revive", "1025", {"revive"}),
    ("energy", "1003", {"energy"}),
    ("dispel", "43025", {"dispel"}),
    ("passive", "27133", {"passive"}),
    ("aura", "1007", {"aura"}),
    ("trigger", "43001", {"trigger"}),
    ("conditional", "43004", {"conditional"}),
    ("combo_chase", "43001", {"combo_chase"}),
    ("special", "37351", {"special"}),
]


@dataclass
class SkillRecord:
    skill_id: str
    name: str
    icon: str
    damage_type: str
    description: str
    primary_family: str = ""
    families: list[str] = field(default_factory=list)
    tags: list[str] = field(default_factory=list)
    params: dict[str, Any] = field(default_factory=dict)
    # Auxiliary sources keep their own metadata; these fields stay default for
    # the main `xml/skill/skill` rows.
    rank: int = 0
    value1: float = 0.0
    value2: float = 0.0
    talent_id: int = 0
    level: int = 0
    num1: int = 0
    update_need: int = 0
    combination_type: int = 0
    medal_skill_ids: list[str] = field(default_factory=list)
    row_id: int = 0


@dataclass
class MedalSkillRow:
    row_id: int
    action_id: int
    skill_id: str
    name: str
    damage_type: int
    description: str


def _add(families: list[str], tags: list[str], family: str, *new_tags: str) -> None:
    if family not in families:
        families.append(family)
    for tag in new_tags:
        if tag and tag not in tags:
            tags.append(tag)


def _target_info(text: str) -> tuple[str, list[str]]:
    """Return (shape, target_tags) from a normalized description."""
    tags: list[str] = []
    shape = "single"

    if re.search(r"全体|所有敌方|敌方所有|所有单位|敌方全体|我方全体|己方全体", text):
        shape = "aoe"
        tags.append("target_all")
    if re.search(r"前排", text):
        shape = "aoe"
        tags.append("target_front")
    if re.search(r"后排(?!单体)", text):
        shape = "aoe"
        tags.append("target_back")
    if re.search(r"相邻|邻接", text):
        shape = "aoe"
        tags.append("target_adjacent")
    for m in re.finditer(r"随机\s*(\d+)\s*(?:个|名|只|位)?\s*(?:目标|单位|敌人|敌方|精灵)?", text):
        count = int(m.group(1))
        tags.append(f"target_random_{count}")
        if count > 1:
            shape = "aoe"
        else:
            shape = "single"
    if re.search(r"生命值最低|血量最低|生命最低", text):
        tags.append("target_lowest_hp")
        if shape != "aoe":
            shape = "single"
    if "后排单体" in text:
        shape = "single"
        tags.append("target_back_single")
    if re.search(r"单体|单个目标|单个单位", text):
        tags.append("target_single")
        if shape != "aoe":
            shape = "single"
    if re.search(r"自身|自己", text):
        tags.append("target_self")
    if re.search(r"己方|我方|队友|友军|上阵", text):
        tags.append("target_ally")
    if re.search(r"敌方|敌人|对手", text):
        tags.append("target_enemy")
    return shape, tags


def classify(record: SkillRecord) -> None:
    raw = record.description.replace("\ufffd", "").strip()
    compact = (
        raw.replace("\\n", " ").replace("\\r", " ").replace("\r", " ").replace("\n", " ")
    )
    compact = re.sub(r"\s+", " ", compact).strip()
    dt = record.damage_type
    families: list[str] = []
    tags: list[str] = []

    # No-effect placeholders such as [无] / 无.
    if (
        not compact
        or compact in ("[无]", "【无】", "无", "无. ", "无。")
        or re.fullmatch(r"[\[【]?无[\]】]?(?:\\n|\s)*", compact) is not None
    ):
        _add(families, tags, "special", "no_effect")
        record.families = families
        record.tags = tags
        record.primary_family = "special"
        record.params = {"damage_type": DAMAGE_TYPE_NAMES.get(dt, dt), "target_shape": "none"}
        return

    # ---- damage detection -------------------------------------------------
    has_damage = bool(
        re.search(r"造成[^。；\n]{0,32}(?:伤害|点伤害|\d+(?:\.\d+)?%|\d+倍)", compact)
        or re.search(r"造成\s*[^。；\n]{0,12}伤害", compact)
        or re.search(r"造成[^。；\n]{0,12}点伤害", compact)
        or re.search(r"重创[^。；\n]{0,10}(?:敌人|敌方|目标)", compact)
    )
    target_shape, target_tags = _target_info(compact)
    tags.extend(target_tags)

    if has_damage:
        _add(families, tags, "damage")
        if target_shape == "aoe":
            _add(families, tags, "damage_aoe")
        else:
            _add(families, tags, "damage_single")

    # ---- damage type / physical vs magic --------------------------------
    if dt in ("1", "2", "3", "4"):
        tags.append("magic")
    elif dt in ("5", "6", "7", "8"):
        tags.append("physical")

    # ---- multi-hit --------------------------------------------------------
    if re.search(
        r"多段|连续攻击|连续普攻|\d+\s*段|各\s*\d+\s*次|攻击次数|"
        r"\d+\s*[-~～]\s*\d+\s*次|\d+\s*次连续|连续\s*\d+\s*次|"
        r"进行[^。；\n]{0,14}\d+\s*次|发动[^。；\n]{0,14}\d+\s*次|"
        r"连劈次数|连续发动|多段伤害|段数",
        compact,
    ):
        _add(families, tags, "multi_hit", "multi_hit")

    # ---- heal / heal reduction -------------------------------------------
    heal_reduction = bool(
        re.search(
            r"治疗效果(?:降低|减少|下降)|(?:降低|减少)[^。；\n]{0,8}治疗效果",
            compact,
        )
    )
    if heal_reduction:
        _add(families, tags, "stat_debuff", "stat_down")
        tags.append("heal_reduction")
    elif re.search(
        r"治疗|治愈|生命回复|"
        r"(?:回复|恢复|回复了)[^。；\n]{0,14}(?:生命|血量|HP|生命值)|"
        r"(?:生命|血量)[^。；\n]{0,6}(?:回复|恢复)",
        compact,
    ):
        _add(families, tags, "heal", "heal")

    # ---- shield / damage reduction / immunity ----------------------------
    if re.search(
        r"护盾|盾牌|抵挡|减伤|伤害减免|减少[^。；\n]{0,10}受到[^。；\n]{0,10}伤害|"
        r"降低[^。；\n]{0,10}受到[^。；\n]{0,10}伤害|免疫[^。；\n]{0,16}(?:伤害|攻击|普攻|必杀)|"
        r"免疫伤害|无敌|吸收[^。；\n]{0,12}伤害|抵御|免伤|不会受到[^。；\n]{0,24}(?:伤害|效果|攻击)|"
        r"不受[^。；\n]{0,24}(?:伤害|效果)|受到的伤害(?:减半|降低|减少)|伤害降低|伤害减半|"
        r"伤害免疫|伤害减少|受到的伤害减少",
        compact,
    ):
        _add(families, tags, "shield", "damage_mitigation")
    if re.search(r"受到伤害减伤", compact):
        tags.append("self_mitigation")
    if re.search(
        r"抵消本体伤害|抵消[^。；\n]{0,6}伤害|替身能承受|识破敌方攻击|"
        r"打断敌方攻击|看破敌方攻击|躲避攻击",
        compact,
    ):
        tags.append("damage_negate")
    if re.search(r"破坏1个龙之宝玉|拥有\d+个龙之宝玉", compact):
        tags.append("jade_shield")
    if re.search(r"打断敌方攻击|使得攻击方陷入幻术无法行动", compact):
        tags.append("negate_stun")
    if re.search(r"无视伤害|无敌\s*\d+\s*回合", compact):
        tags.append("invulnerable")

    # ---- stat buff / debuff ----------------------------------------------
    stats = (
        r"(?:神\.)?(?:攻击力?|生命值?|护甲|法抗|魔抗|双抗|速度|命中|闪避|暴击|韧性|"
        r"破甲|法穿|抗性|抗晕|眩晕抵抗|全属性|伤害系数|伤害值|伤害|减伤|治疗效果|"
        r"进阶等级|能量上限|初始能量)"
    )
    if re.search(
        stats + r"[^。；\n]{0,8}(?:增加|提高|提升|上升|翻倍|\+|\uff0b|\d+%)"
        r"|(?:增加|提高|提升|叠加)[^。；\n]{0,12}" + stats,
        compact,
    ):
        _add(families, tags, "stat_buff", "stat_up")
    if re.search(
        r"(?:降低|减少|削弱)[^。；\n]{0,14}(?:命中|抗性|防御|护甲|法抗|魔抗|速度|攻击|伤害|抗晕)|"
        r"(?:防御|护甲|法抗|魔抗|命中|抗性|速度)[^。；\n]{0,8}(?:降低|减少|削弱)|"
        r"削弱敌方|使其受到的伤害提高|受到的伤害提高|受到的伤害增加|"
        r"受到伤害提高|降低目标|降低敌方",
        compact,
    ):
        _add(families, tags, "stat_debuff", "stat_down")

    # ---- buff / debuff / dot / mark --------------------------------------
    status_match = re.search(
        r"中毒|剧毒|灼烧|割裂|易伤|脆弱|疲劳|暴怒|诱惑|狂热|鬼影|寒气|月光|标记|印记|"
        r"祝福|诅咒|减益|增益|buff|Buff|流血|燃烧|冻伤|沉默|嘲讽|凤炎|神日|凛冬|"
        r"链接|镜像|领域|天气|光环|沙尘|刮风|大沙暴|默契|潜能|层数|叠加|施加|"
        r"状态|封印|神\.狂热|封印|燃烧|中毒|神圣标记|龙之宝玉|星空宝玉|"
        r"复仇标记|时间符文|转写封印|月之守护|狐狸|生命链接|风暴|气场|氛围",
        compact,
    )
    if status_match:
        _add(families, tags, "buff_debuff", "status_effect")
        if re.search(r"中毒|剧毒|灼烧|割裂|流血|燃烧|冻伤|持续受到|每回合.*(?:损失|受到|伤害)", compact):
            tags.append("dot")

    # ---- control ----------------------------------------------------------
    if re.search(
        r"眩晕|冰冻|冰封|沉睡|催眠|封印|无法行动|无法使用技能|无法继续攻击|"
        r"无法出手|无法攻击|不能行动|禁止行动|麻痹|幻术|金缚幻术|沉默|迷惑|嘲讽|"
        r"恐惧|束缚|无法活动|时间轴内|放逐|吸入[^。；\n]{0,8}空间|暂停|冻结|"
        r"打断敌方攻击|打断[^。；\n]{0,8}攻击|击晕|控制效果|被控制",
        compact,
        re.IGNORECASE,
    ):
        _add(families, tags, "control", "crowd_control")
    if re.search(r"免疫[^。；\n]{0,10}控制|免疫控制|免控", compact):
        tags.append("control_immune")
    if re.search(r"无法使用技能|沉默", compact):
        tags.append("silence")

    # ---- lifesteal --------------------------------------------------------
    if "吸血" in compact:
        _add(families, tags, "lifesteal", "lifesteal")

    # ---- reflect ----------------------------------------------------------
    if re.search(
        r"反弹|反伤|返拳|镜面反射|把受到的[^。；\n]{0,24}伤害|返还[^。；\n]{0,12}施法者|"
        r"反射[^。；\n]{0,8}伤害",
        compact,
    ):
        _add(families, tags, "reflect", "reflect")
    if "reflect" in families and re.search(
        r"触发返拳和镜面反射时|反弹链接|链接伤害", compact
    ):
        tags.append("reflect_link")
    if re.search(r"成功闪避(?:攻击)?后[^。；\n]{0,8}(?:蓄能|蓄力|强化)", compact):
        tags.append("dodge_charge")
    if re.search(
        r"将[^。；\n]{0,20}(?:生命|生命值)\s*\+\s*奥义值的总和"
        r"变成和[^。；\n]{0,12}最低[^。；\n]{0,12}相同",
        compact,
    ):
        tags.append("resource_equalize")

    # ---- revive / anti-revive --------------------------------------------
    positive_revive = re.search(
        r"(?:死亡|阵亡|濒死|被击杀)[^。；\n]{0,14}(?:复活|重生|涅槃|秽土|重新变回)|"
        r"复活(?:一次|后|成|为|时)?|涅槃|秽土|重生|重新变回|回魂|"
        r"保留\s*1\s*点血量|强制保留\s*1\s*点血|变成破损躯体|恢复全部血量",
        compact,
    )
    if positive_revive and not re.search(r"无法复活|禁止复活|不能复活", compact):
        _add(families, tags, "revive", "revive")
    if re.search(r"无法复活|禁止复活|不能复活", compact):
        tags.append("anti_revive")

    # ---- energy / anger / ougi / chakra ----------------------------------
    if re.search(r"怒气|能量|能量值|能量上限|初始能量|奥义|奥义值|查克拉|回能", compact):
        _add(families, tags, "energy", "resource")
        if "怒气" in compact:
            tags.append("anger")
        if "奥义" in compact:
            tags.append("ougi")
        if "查克拉" in compact:
            tags.append("chakra")

    # ---- dispel / cleanse -------------------------------------------------
    if re.search(
        r"驱散|净化|移除[^。；\n]{0,14}(?:增益|减益|效果|buff|Buff|标记)|"
        r"清除[^。；\n]{0,14}(?:增益|减益|效果|状态|buff|Buff)|"
        r"解除[^。；\n]{0,14}(?:异常|负面|效果|状态|减益|增益)|强行移除|"
        r"偷取|破坏",
        compact,
    ):
        _add(families, tags, "dispel", "dispel")

    # ---- combo / chase / extra action ------------------------------------
    if re.search(
        r"追击|连击|连招|连续追击|连续发动|额外出手|额外[^。；\n]{0,8}攻击|"
        r"追加[^。；\n]{0,10}(?:攻击|伤害)|疯狂模式|连续普攻|连续攻击|"
        r"各\s*\d+\s*次|\d+\s*段|额外获得[^。；\n]{0,8}出手|再次发起|再次释放|"
        r"再攻击|连续\s*\d+\s*次|进行[^。；\n]{0,14}\d+\s*次|"
        r"攻击次数",
        compact,
    ):
        _add(families, tags, "combo_chase", "extra_action")

    # ---- aura / team-wide entry effects ----------------------------------
    aura_match = re.search(
        r"(?:增加|提高|提升|强化)全体|全体(?:精灵|上阵精灵|队友|友军|己方)|"
        r"(?:进入战斗|战斗开始|登场|开场)[^。；\n]{0,28}"
        r"(?:全体|己方|我方|上阵|所有队友|所有友军|随机\s*\d+\s*[^。；\n]{0,6}(?:己方|我方|队友|友军))|"
        r"光环|领域|所有(?:队友|友军|己方)|"
        r"(?:保护|祝福)[^。；\n]{0,10}(?:己方|我方|队友|友军)",
        compact,
    )
    if aura_match:
        _add(families, tags, "aura", "team_effect")

    # ---- trigger ----------------------------------------------------------
    if re.search(
        r"触发|几率|概率|有\s*\d+(?:\.\d+)?%|命中后|受到攻击|受到伤害|"
        r"攻击后|攻击时|出手后|出手前|死亡后|击杀|击败|每回合|每次|登场|开场|"
        r"回合开始|回合结束|释放必杀|必杀后|普攻|闪避成功|暴击|反击|追加|"
        r"再次|使用[^。；\n]{0,8}后|被攻击|受击|行动后",
        compact,
    ):
        _add(families, tags, "trigger", "triggered")

    # ---- conditional ------------------------------------------------------
    if re.search(
        r"若|如果|当[^。；\n]{0,24}(?:时|后|耗尽|死亡|存在|大于|小于|低于|达到|满)|"
        r"低于|高于|大于|小于|达到|叠满|消耗完|耗尽|未死亡|濒死|存在时|状态下|"
        r"天气下|条件下|大于等于|不超过|超过|生命值低于|血量[^。；\n]{0,6}低于|"
        r"暴击|闪避|击杀|击败|胜利|存在期间|满\s*\d*\s*层|"
        r"目标[^。；\n]{0,8}(?:死亡|存活)|存活数量|己方存活队友数量",
        compact,
    ):
        _add(families, tags, "conditional", "condition")

    # ---- passive ----------------------------------------------------------
    passive_modifier = bool(
        re.search(
            r"必杀(?:技能|技)?(?:的)?(?:伤害系数|伤害值|伤害|暴击|目标|系数)|"
            r"普攻[^。；\n]{0,8}(?:目标|系数|伤害|变为|替换)|"
            r"必杀[^。；\n]{0,8}(?:目标|系数|伤害|变为|替换)|"
            r"技能伤害系数|复制[^。；\n]{0,8}等级|进阶等级|效果翻倍|效果提升|"
            r"目标变为|目标\+|次数变为|范围变为|范围变成|概率提升|概率变|"
            r"伤害翻倍|不会受到|神宠以外|平衡|相等|"
            r"目标增加|上限|最多叠加|层数上限|"
            r"每回合[^。；\n]{0,16}(?:增加|提高|提升|叠加)|"
            r"进入战斗|战斗开始|登场|开场|"
            r"普攻|必杀|每回合|每次|受到攻击|受到伤害|死亡后|击杀|击败|"
            r"闪避|暴击|出手前|出手后|攻击后|攻击时|回合开始|回合结束|"
            r"进阶|替换|觉醒|形态|天气|领域|光环|祝福|诅咒|标记|印记|"
            r"叠加|层数|点数|冷却|免控|免疫",
            compact,
        )
    )
    if passive_modifier or re.match(
        r"^(?:增加|提高|提升|降低|减少|无视|召唤|制造|释放|开启|进入|获得|拥有|"
        r"强化|进阶|替换|改为|变成|复制|生命\+|攻击\+|护甲\+|法抗\+|破甲\+|法穿\+|"
        r"双抗\+|基础生命|基础攻击|初始能量|能量上限|战斗)",
        compact,
    ):
        _add(families, tags, "passive", "passive")

    # ---- charge (蓄力) ----------------------------------------------------
    if re.search(r"蓄力", compact):
        tags.append("charge")

    # ---- special unique mechanics ----------------------------------------
    special_keywords = re.search(
        r"秒杀|直接击杀|变身|变身成|形态|极巨化|决斗|查克拉|羁绊|契约|献祭|"
        r"诅咒|仆役|弹射|引爆|分身|召唤|转移|吸收|传导|分摊|继承|冷却|"
        r"回合额外|额外回合|目标变换|目标变为|次数变为|范围变为|效果翻倍|"
        r"复制|镜像|空间|时间|宝玉|太阳|月亮|阵法|领域|气场|标记|层数|"
        r"点数|永久|禁止|结算|记录|储存|累积|撕裂|割裂|链接|护盾|"
        r"移除|驱散|净化|复活|涅槃|锁链|封印|阵位|天气|风暴|沙尘|"
        r"献祭|同归于尽|替身|分身|闪避|识破|招架|洗牌|交换|偷取|"
        r"吞噬|融合|合体|觉醒|解放|惩戒|愤怒|疯狂|潜能|充能|能量点|"
        r"平衡|相等|最大值|范围变成|范围变为|目标从|生成|攻击对手|"
        r"神宠以外|技能效果|不会受到",
        compact,
    )
    if special_keywords:
        _add(families, tags, "special", "special_mechanic")

    # If no family matched, do not silently guess: mark unknown and report it.
    if not families:
        _add(families, tags, "unknown", "pending_review")
        record.families = families
        record.tags = tags
        record.primary_family = "unknown"
        record.params = extract_params(record, target_shape)
        return

    # ---- primary family ---------------------------------------------------
    # Active damage skills keep a damage primary; passive/triggered lines do not.
    passive_leader = bool(
        re.match(
            r"^(?:死亡后|死亡时|受到|每次|每回合|普攻|必杀|释放必杀|进入战斗|"
            r"战斗结束|战斗开始|登场|开场|击杀|击败|闪避|当|若|如果|自身|敌方|"
            r"我方|己方|使|为|给|在|每|拥有|获得|战斗|升级|进阶|替换|改为|"
            r"变成|开启|触发|使用[^。；\n]{0,8}后|攻击后|攻击时|出手前|出手后|"
            r"回合|被攻击|受击|行动后|锁定|所有|该|此|被)",
            compact,
        )
    )
    primary = ""
    if has_damage and not passive_leader:
        if "multi_hit" in families and re.search(
            r"^(?:对|向|以|召唤|释放|使用|造成|聚能|从|利用|挥舞|制造|控制空间|"
            r"向目标|发出|丢|喷|用可|将念力|扭动|海龙之力|极低温度|使用异次元力|"
            r"分别在|求道玉|无极汰那|凝聚|攻击|发动|向目标发动|挥动|挥|舞|发射|"
            r"投掷|冲刺|使用远古|召唤出|以龙之力|积聚|操纵|活血|破|斩|刺|踢|"
            r"吐|吼|冲击|撞击|爆|冲|抓|咬|拍|扫|射|投|砸|劈|切|裂|刹|裂空)",
            compact,
        ):
            primary = "multi_hit"
        elif "damage_aoe" in families:
            primary = "damage_aoe"
        else:
            primary = "damage_single"

    if not primary:
        priority = [
            "revive",
            "dispel",
            "reflect",
            "lifesteal",
            "heal",
            "shield",
            "control",
            "combo_chase",
            "energy",
            "stat_debuff",
            "aura",
            "stat_buff",
            "conditional",
            "trigger",
            "buff_debuff",
            "passive",
            "multi_hit",
            "damage_single",
            "damage_aoe",
            "special",
        ]
        # Passive skill-coefficient lines read more naturally as passive than
        # as a plain stat increase.
        if passive_modifier and "damage_single" not in families and "damage_aoe" not in families:
            for fam in ("conditional", "trigger", "buff_debuff", "aura", "stat_buff"):
                if fam in priority:
                    pass
        for fam in priority:
            if fam in families:
                primary = fam
                break
        pure_passive_modifier = passive_modifier and not re.search(
            r"几率|概率|触发|造成[^。；\n]{0,12}伤害|受到[^。；\n]{0,12}伤害",
            compact,
        )
        if pure_passive_modifier and primary in (
            "stat_buff",
            "trigger",
            "conditional",
            "buff_debuff",
        ):
            # e.g. "必杀技能的伤害系数提升到230%" / "必杀技能的暴击提高50%"
            if not re.search(r"^(?:对|向|以|召唤|释放|使用|造成|攻击|发动)", compact):
                primary = "passive"
        if primary is None:
            primary = "special"

    record.families = families
    record.tags = tags
    record.primary_family = primary
    record.params = extract_params(record, target_shape)


def extract_params(record: SkillRecord, target_shape: str) -> dict[str, Any]:
    raw = record.description.replace("\ufffd", "").strip()
    compact = re.sub(r"\s+", " ", raw)
    dt = record.damage_type
    damage_type = DAMAGE_TYPE_NAMES.get(dt, dt)

    ratios = [
        int(float(x)) if float(x).is_integer() else float(x)
        for x in re.findall(
            r"(?:造成|伤害系数(?:提高|提升)?到|伤害系数提升到|提高到|提升到|回复|生命值为|"
            r"抵挡|减少受到伤害的|降低|提高|增加)[^。；\n]{0,8}?(\d+(?:\.\d+)?)%",
            compact,
        )
    ]
    # Also collect all percentages as a generic parameter list; callers can
    # disambiguate ratio/chance by context.
    all_percent = [
        int(float(x)) if float(x).is_integer() else float(x)
        for x in re.findall(r"(\d+(?:\.\d+)?)%", compact)
    ]
    chances = []
    for m in re.finditer(
        r"(?:有\s*)?(\d+(?:\.\d+)?)%\s*(?:的)?(?:几率|概率)", compact
    ):
        v = float(m.group(1))
        chances.append(int(v) if v.is_integer() else v)
    durations = []
    for m in re.finditer(
        r"(?:持续|无敌)\s*(\d+(?:\.\d+)?)\s*回合", compact
    ):
        v = float(m.group(1))
        durations.append(int(v) if v.is_integer() else v)
    times = []
    for m in re.finditer(
        r"(\d+)\s*(?:次|段)(?:连续|攻击|伤害|普攻|必杀)?", compact
    ):
        try:
            times.append(int(m.group(1)))
        except ValueError:
            pass
    stats_set = set(
        re.findall(
            r"(?:神\.)?(?:攻击力?|生命值?|护甲|法抗|魔抗|双抗|速度|命中|闪避|暴击|"
            r"韧性|破甲|法穿|抗性|抗晕|眩晕抵抗|全属性|伤害系数|伤害值|"
            r"初始能量|能量上限|进阶等级)",
            compact,
        )
    )
    if "受到的伤害" not in compact and re.search(
        r"造成的伤害(?:增加|提高|提升)|(?:提升|提高|增加)[^。；，]{0,8}伤害",
        compact,
    ):
        stats_set.add("伤害值")
    stats = sorted(stats_set)
    timings = []
    for pattern, label in [
        (r"登场|开场|进入战斗|战斗开始", "on_enter"),
        (r"每回合开始|回合开始", "round_start"),
        (r"每回合结束|回合结束|回合末", "round_end"),
        (r"出手前", "before_action"),
        (r"出手后", "after_action"),
        (r"攻击后", "after_attack"),
        (r"攻击时", "on_attack"),
        (r"受到攻击|被攻击时|受击时", "on_attacked"),
        (
            r"受到(?:致命)?伤害(?:时|后)|受到伤害会(?!增加|提高|提升)|"
            r"每次受到伤害(?![减降])|触发返拳和镜面反射时",
            "on_damaged",
        ),
        (r"死亡后|死亡时", "on_death"),
        (r"必杀后|释放必杀后", "after_ultimate"),
        (r"释放必杀之前|释放必杀前|必杀前", "before_ultimate"),
        (r"闪避成功|成功闪避", "on_dodge"),
        (r"暴击(?:时|后|则|触发)|暴击必触发|若暴击", "on_crit"),
        (r"普攻", "normal_attack"),
        (r"必杀", "ultimate"),
    ]:
        if re.search(pattern, compact) and label not in timings:
            timings.append(label)

    conditions = []
    for pattern, label in [
        (r"生命值低于|血量[^。；\n]{0,6}低于", "low_hp_target"),
        (
            r"暴击(?:概率|率|伤害)?[^。；\n]{0,6}(?:提高|增加|提升)|"
            r"(?:提高|增加|提升)[^。；\n]{0,6}暴击|必定暴击|若暴击|"
            r"暴击时|暴击后|暴击则|暴击必触发",
            "crit",
        ),
        (r"闪避", "dodge"),
        (r"存活|未死亡", "alive"),
        (r"死亡|阵亡|击杀", "death"),
        (r"天气", "weather"),
        (r"形态|状态", "state"),
        (r"层数|叠满|叠加", "stack"),
        (r"回合", "round"),
    ]:
        if re.search(pattern, compact) and label not in conditions:
            conditions.append(label)

    flat_values: list[int] = []
    for m in re.finditer(
        r"(?:初始能量|能量上限|怒气|能量)\s*(?:\+|增加|提升|提高|回复)?\s*(\d+)",
        compact,
    ):
        try:
            flat_values.append(int(m.group(1)))
        except ValueError:
            pass

    charges: list[int] = []
    for m in re.finditer(r"拥有\s*(\d+)\s*个[^，。；\n]{0,6}宝玉", compact):
        charges.append(int(m.group(1)))
        break
    charge_turns = 0
    if "蓄力" in compact:
        m = re.search(r"蓄力\s*(\d+)\s*回合", compact)
        charge_turns = int(m.group(1)) if m else 1
    chakra_max = 0
    chakra_cost_attack = 0
    chakra_cost_damaged = 0
    if "查克拉" in compact:
        m = re.search(r"查克拉(?:提升|提高|增加)?到?\s*(\d+)\s*点", compact)
        chakra_max = int(m.group(1)) if m else 100
        m = re.search(
            r"每次(?:发动攻击|攻击|释放技能|消耗)[^。；\n]{0,6}?(\d+)\s*点?查克拉",
            compact,
        )
        if m:
            chakra_cost_attack = int(m.group(1))
        m = re.search(
            r"每次受到伤害[^。；\n]{0,8}?消耗\s*(\d+)\s*点?查克拉", compact
        )
        if m:
            chakra_cost_damaged = int(m.group(1))
    energy_values: list[int] = []
    for m in re.finditer(
        r"(降低|减少|扣除|消耗|恢复|回复|增加|提升)[^，。；\n]{0,30}?(\d+)\s*点?能量",
        compact,
    ):
        value = int(m.group(2))
        if m.group(1) in ("降低", "减少", "扣除", "消耗"):
            value = -value
        energy_values.append(value)
        break

    return {
        "damage_type": damage_type,
        "target_shape": target_shape,
        "ratios": ratios,
        "percentages": all_percent,
        "chances": chances,
        "durations": durations,
        "times": times,
        "flat_values": flat_values,
        "energy_values": energy_values,
        "charges": charges,
        "charge_turns": charge_turns,
        "chakra_max": chakra_max,
        "chakra_cost_attack": chakra_cost_attack,
        "chakra_cost_damaged": chakra_cost_damaged,
        "stats": stats,
        "timings": timings,
        "conditions": conditions,
    }


def read_skills(path: Path) -> tuple[list[SkillRecord], int, int]:
    raw = path.read_text(encoding="utf-8", errors="replace")
    lines = raw.splitlines()
    header = lines[0].split("\t") if lines else []
    if header[:5] != ["skillID", "skillName", "skillIcon", "damageType", "skillDescription"]:
        raise ValueError(f"unexpected skill table header in {path}: {header[:5]}")
    records: list[SkillRecord] = []
    for line in lines[3:]:
        if not line.strip():
            continue
        parts = line.split("\t")
        if len(parts) < 5:
            parts += [""] * (5 - len(parts))
        records.append(
            SkillRecord(
                skill_id=parts[0].strip(),
                name=parts[1].strip(),
                icon=parts[2].strip(),
                damage_type=parts[3].strip(),
                description=parts[4],
            )
        )
    return records, len(lines), len(lines) - 3


_XML_ATTR_RE = re.compile(r"(\w+)\s*=\s*\"([^\"]*)\"")
_PROP_TAG_RE = re.compile(r"\{[^}]*\}")
_PRINTF_FLOAT_RE = re.compile(r"%(\d*)\.?(\d*)f")


def _format_awake_description(description: str, value1: str, value2: str) -> str:
    """Strip prop color tags and substitute %f placeholders with value1/value2."""
    values = [float(value1 or 0), float(value2 or 0)]
    used = 0
    text = _PROP_TAG_RE.sub("", description)

    def repl(match: re.Match[str]) -> str:
        nonlocal used
        value = values[used] if used < len(values) else 0.0
        used += 1
        precision = match.group(2)
        if precision:
            return f"{value:.{int(precision)}f}"
        return f"{value:g}"

    text = _PRINTF_FLOAT_RE.sub(repl, text)
    return text.replace("血量", "生命")


def read_awake_skills(path: Path) -> list[SkillRecord]:
    text = path.read_text(encoding="utf-8", errors="replace")
    records: list[SkillRecord] = []
    for match in re.finditer(r"<skill\s+([^>]+?)/>", text):
        attrs = dict(_XML_ATTR_RE.findall(match.group(1)))
        desc = _format_awake_description(
            attrs.get("skillDescription", ""),
            attrs.get("value1", "0"),
            attrs.get("value2", "0"),
        )
        records.append(
            SkillRecord(
                skill_id=attrs.get("skillID", "").strip(),
                name=attrs.get("skillName", "").strip(),
                icon=attrs.get("skillIcon", "").strip(),
                damage_type="0",
                description=desc,
                rank=int(attrs.get("skillRank", "0") or 0),
                value1=float(attrs.get("value1", "0") or 0),
                value2=float(attrs.get("value2", "0") or 0),
            )
        )
    return records


def read_z_skills(path: Path) -> list[SkillRecord]:
    """Read the 96 flash/Z skill description rows (24 skill ids x levels 1..4).

    The table has no damageType column; it is keyed by (id, skill_id,
    skill_level).  Raw rows are preserved as-is, including the v9.7.1
    duplicate 27350 level-1 row 29 whose name belongs to 27360.
    """
    raw = path.read_text(encoding="utf-8", errors="replace")
    lines = raw.splitlines()
    header = lines[0].split("\t") if lines else []
    expected = ["id", "skill_id", "skill_level", "skill_name", "skill_des"]
    if [h.strip() for h in header[:5]] != expected:
        raise ValueError(f"unexpected zskill_des header in {path}: {header[:5]}")
    records: list[SkillRecord] = []
    for line in lines[3:]:
        if not line.strip():
            continue
        parts = line.split("\t")
        if len(parts) < 5:
            continue
        try:
            row_id = int(parts[0].strip())
            skill_id = int(parts[1].strip())
            level = int(parts[2].strip())
        except ValueError:
            continue
        if row_id <= 0 or skill_id <= 0 or level <= 0:
            continue
        records.append(
            SkillRecord(
                skill_id=str(skill_id),
                name=parts[3].strip(),
                icon="",
                damage_type="0",
                description=parts[4],
                rank=level,
                level=level,
                row_id=row_id,
            )
        )
    return records


def read_z_equips(path: Path) -> list[dict[str, int]]:
    """Read xml/zequip: 96 key-stone items mapping to the 24 Z skills."""
    raw = path.read_text(encoding="utf-8", errors="replace")
    lines = raw.splitlines()
    header = lines[0].split("\t") if lines else []
    expected = ["id", "energy", "power_level", "ger_id", "skill_id"]
    if [h.strip() for h in header[:5]] != expected:
        raise ValueError(f"unexpected zequip header in {path}: {header[:5]}")
    rows: list[dict[str, int]] = []
    for line in lines[3:]:
        if not line.strip():
            continue
        parts = line.split("\t")
        if len(parts) < 5:
            continue
        try:
            item_id, energy, power_level, ger_id, skill_id = (
                int(parts[i].strip()) for i in range(5)
            )
        except ValueError:
            continue
        if item_id <= 0 or skill_id <= 0:
            continue
        rows.append(
            {
                "item_id": item_id,
                "energy": energy,
                "power_level": power_level,
                "ger_id": ger_id,
                "skill_id": skill_id,
            }
        )
    return rows


def normalize_z_skill(record: SkillRecord) -> None:
    """Mark the four placeholder Z-skill descriptions that carry only XXXX."""
    text = re.sub(r"\s+", " ", record.description.replace("\ufffd", "")).strip()
    if "XXXX" not in text and "我很强很无敌很酷" not in text:
        return
    target_shape, target_tags = _target_info(text)
    record.primary_family = "special"
    record.families = ["special"]
    record.tags = sorted(set(target_tags + ["placeholder"]))
    record.params = {
        "damage_type": "special_or_none",
        "target_shape": target_shape,
        "ratios": [],
        "percentages": [],
        "chances": [],
        "durations": [],
        "times": [],
        "flat_values": [],
        "energy_values": [],
        "charges": [],
        "charge_turns": 0,
        "chakra_max": 0,
        "chakra_cost_attack": 0,
        "chakra_cost_damaged": 0,
        "stats": [],
        "timings": [],
        "conditions": [],
        "placeholder": True,
    }


def read_talents(path: Path) -> tuple[int, list[SkillRecord]]:
    """Return (talent_count, talent point rows) from xml/skill/roletalent."""
    text = path.read_text(encoding="utf-8", errors="replace")
    talent_count = 0
    records: list[SkillRecord] = []
    for block in re.finditer(r"<talent\s+([^>]*)>(.*?)</talent>", text, re.S):
        talent_count += 1
        attrs = dict(_XML_ATTR_RE.findall(block.group(1)))
        talent_id = int(attrs.get("talentid", "0") or 0)
        for point in re.finditer(r"<point\s+([^>]+?)/>", block.group(2)):
            pattrs = dict(_XML_ATTR_RE.findall(point.group(1)))
            records.append(
                SkillRecord(
                    skill_id=pattrs.get("pointid", "").strip(),
                    name=attrs.get("name", "").strip(),
                    icon=attrs.get("icon", "").strip(),
                    damage_type="0",
                    description=pattrs.get("des", ""),
                    rank=int(pattrs.get("rank", "0") or 0),
                    talent_id=talent_id,
                    level=int(pattrs.get("level1", "0") or 0),
                    num1=int(pattrs.get("num1", "0") or 0),
                    update_need=int(pattrs.get("updateneed", "0") or 0),
                )
            )
    return talent_count, records


def read_medal_skills(path: Path) -> list[MedalSkillRow]:
    raw = path.read_text(encoding="utf-8", errors="replace")
    lines = raw.splitlines()
    header = lines[0].split("\t") if lines else []
    expected = [
        "id",
        "action_id",
        "skill_id",
        "skill_name",
        "damage_type",
        "skill_description",
    ]
    if [h.strip() for h in header[:6]] != expected:
        raise ValueError(f"unexpected medal_skill header in {path}: {header[:6]}")
    rows: list[MedalSkillRow] = []
    for line in lines[3:]:
        if not line.strip():
            continue
        parts = line.split("\t")
        if len(parts) < 6:
            continue
        try:
            row_id = int(parts[0].strip())
            action_id = int(parts[1].strip())
            damage_type = int(parts[4].strip())
        except ValueError:
            continue
        skill_id = parts[2].strip()
        if row_id <= 0 or not skill_id.isdigit():
            continue
        rows.append(
            MedalSkillRow(
                row_id=row_id,
                action_id=action_id,
                skill_id=skill_id,
                name=parts[3].strip(),
                damage_type=damage_type,
                description=parts[5],
            )
        )
    return rows


def read_medal_combinations(path: Path) -> list[SkillRecord]:
    raw = path.read_text(encoding="utf-8", errors="replace")
    lines = raw.splitlines()
    header = lines[0].split("\t") if lines else []
    expected = [
        "id",
        "combination_type",
        "combination_name",
        "combination_compose_medal",
        "combination_des",
    ]
    if [h.strip() for h in header[:5]] != expected:
        raise ValueError(f"unexpected medal_combination header in {path}: {header[:5]}")
    records: list[SkillRecord] = []
    for line in lines[3:]:
        parts = line.split("\t")
        if len(parts) < 5:
            continue
        try:
            combo_id = int(parts[0].strip())
            combo_type = int(parts[1].strip())
        except ValueError:
            continue
        medal_ids = [x.strip() for x in parts[3].split(",") if x.strip().isdigit()]
        if combo_id <= 0:
            continue
        records.append(
            SkillRecord(
                skill_id=str(combo_id),
                name=parts[2].strip(),
                icon="",
                damage_type="0",
                description=parts[4].replace("\ufffd", "").strip(),
                combination_type=combo_type,
                medal_skill_ids=medal_ids,
            )
        )
    return records


def normalize_medal_combination(record: SkillRecord) -> None:
    """Correct classifier gaps for the seven formation descriptions."""
    text = re.sub(r"\s+", " ", record.description.replace("\ufffd", "")).strip()
    params = record.params
    flat_match = re.search(r"(?:提高|增加|提升)\s*(\d+(?:\.\d+)?)(?!\d)(?!\s*%)", text)
    if flat_match and not params.get("percentages"):
        params["flat_values"] = [int(round(float(flat_match.group(1))))]
    if "受到伤害减少" in text:
        pct = re.search(r"减少\s*(\d+(?:\.\d+)?)\s*%", text)
        record.primary_family = "shield"
        record.families = ["shield"]
        record.tags = []
        params["target_shape"] = "aoe"
        params["stats"] = []
        params["timings"] = []
        params["conditions"] = []
        params["percentages"] = [float(pct.group(1))] if pct else params.get("percentages", [])
    elif "造成伤害增加" in text:
        pct = re.search(r"增加\s*(\d+(?:\.\d+)?)\s*%", text)
        record.primary_family = "stat_buff"
        record.families = ["stat_buff"]
        record.tags = []
        params["target_shape"] = "aoe"
        params["stats"] = ["伤害值"]
        params["timings"] = []
        params["conditions"] = []
        params["percentages"] = [float(pct.group(1))] if pct else params.get("percentages", [])
    elif "发动" in text and "次攻击" in text:
        # "每回合发动2次攻击，持续3回合": the classifier picked up a false
        # attack-stat keyword from the word 攻击; keep only the timed combo buff.
        params["stats"] = []


def normalize_awake_skill(record: SkillRecord) -> None:
    """Fix the few awake descriptions whose trigger wording is easy to misread."""
    text = re.sub(r"\s+", " ", record.description.replace("\ufffd", "")).strip()
    timings = list(record.params.get("timings", []))
    if "普通技能伤害系数" in text and "normal_attack" not in timings:
        timings.append("normal_attack")
    if "必杀技能伤害系数" in text and "ultimate" not in timings:
        timings.append("ultimate")
    if "必杀有" in text and "额外触发1次普攻" in text:
        # 5501..5507: the trigger is after the ultimate; the extra 普攻 is the
        # effect, not a normal-attack trigger.
        timings = ["ultimate"]
    record.params["timings"] = timings


def normalize_talent(record: SkillRecord) -> None:
    """Fill flat_values for roletalent rows whose wording defeated _stat_flat_value.

    The generic extractor only accepts "N点<stat>" or "<stat>+N"; talent
    descriptions also use "<stat>永久增加N点", "永久增加奥义N点" and conditional
    clauses with a percentage threshold. Percentages and energy deltas stay in
    their own columns; only the flat point amount is recorded here.
    """
    text = re.sub(r"\s+", " ", record.description.replace("\ufffd", "")).strip()
    if not text or re.search(r"\d+\s*点?能量", text):
        return
    text = re.sub(r"\d+(?:\.\d+)?\s*%", "", text)
    match = re.search(
        r"(?:增加|提高|提升|强化)[^。；，\d]{0,16}?(\d+(?:\.\d+)?)\s*[万亿]?\s*点",
        text,
    )
    if not match:
        return
    value = float(match.group(1))
    record.params["flat_values"] = [int(round(value))]


def auxiliary_config_summary(root: Path) -> list[tuple[str, str, int, str]]:
    xml = root / "reverse/work/decoded_xb/xml"
    items: list[tuple[str, str, int, str]] = []

    def add_tsv(rel: str, note: str) -> None:
        p = xml / rel
        if not p.exists():
            return
        lines = p.read_text(encoding="utf-8", errors="replace").splitlines()
        # Ignore the trailing decoder artifact line that has no TSV columns.
        data_rows = sum(1 for line in lines[3:] if line.strip() and "\t" in line)
        header = lines[0].strip() if lines else ""
        items.append((rel, "TSV", data_rows, header + (f" ({note})" if note else "")))

    def add_xml(rel: str, tag: str, note: str) -> None:
        p = xml / rel
        if not p.exists():
            return
        text = p.read_text(encoding="utf-8", errors="replace")
        count = len(re.findall(rf"<{tag}\s+", text))
        items.append((rel, "XML", count, f"<{tag}> rows ({note})"))

    add_xml("skill/awakeSkill", "skill", "awaken passive skills")
    add_xml("skill/roletalent", "talent", "talent trees (point rows below)")
    add_tsv("zskill_des", "flash/Z skill descriptions")
    add_tsv("alphager_breakskill", "alpha break skills")
    add_tsv("alphager_enormous/enormous_skill", "enormous form skills")
    add_tsv("medal/medal_skill", "medal skills")
    add_tsv("medal/medal_combination", "medal formation effects")
    add_tsv("prayger/prayger_ger_skill", "blessing skills")
    add_tsv("campdefense/campdefense_skill", "camp defense skills")
    add_tsv("action/action_logic", "action -> PM_ActionLogic* mapping")
    add_tsv("action/effect_logic", "effect -> PM_EffectLogic* mapping")
    add_tsv("action/skill_effect", "skill visual effects")
    add_tsv("fight_buff_show", "buff display config keyed by actionId")
    add_xml("ger_fightNum_to_buff", "battle", "fight count -> power buff")
    add_xml("action/action", "action", "action animation/effect table")
    return items


def run_self_check(records: list[SkillRecord]) -> list[str]:
    errors: list[str] = []
    by_id = {r.skill_id: r for r in records}
    if len(records) != 1483:
        errors.append(f"expected 1483 data records, got {len(records)}")
    if len(by_id) != len(records):
        errors.append("duplicate skillID rows present")
    asserted_families = {family for family, _, _ in REPRESENTATIVE_ASSERTIONS}
    for family in FAMILY_LABELS:
        if family == "unknown":
            continue
        if family not in asserted_families:
            errors.append(f"family {family} has no executable representative assertion")
    for family, skill_id, expected in REPRESENTATIVE_ASSERTIONS:
        rec = by_id.get(skill_id)
        if rec is None:
            errors.append(f"{family}: representative skill {skill_id} missing")
            continue
        if family not in rec.families:
            errors.append(
                f"{family}: representative skill {skill_id} ({rec.name}) "
                f"families={rec.families} missing family"
            )
        missing = expected - set(rec.families) - {family}
        if missing:
            errors.append(
                f"{family}: representative skill {skill_id} ({rec.name}) "
                f"missing expected families {sorted(missing)}"
            )
    # Every family in the taxonomy must have at least one member and the
    # number of primary classifications must equal the number of records.
    counter = Counter(r.primary_family for r in records)
    for family in FAMILY_LABELS:
        if family == "unknown":
            continue
        if counter.get(family, 0) == 0:
            # not every family must be primary (e.g. multi_hit can be nested),
            # but it must occur in at least one row's families list
            if not any(family in r.families for r in records):
                errors.append(f"family {family} has no classified skill")
    if any(r.primary_family == "unknown" for r in records):
        unknown = [r.skill_id for r in records if r.primary_family == "unknown"]
        errors.append(f"unknown pending skills: {len(unknown)}: {unknown[:20]}")
    chakra_representatives = {
        "37213": (100, 15, 10),
        "37217": (100, 30, 20),
        "37220": (100, 50, 30),
        "37223": (100, 120, 80),
        "47215": (100, 0, 80),
    }
    for skill_id, expected in chakra_representatives.items():
        rec = by_id.get(skill_id)
        if rec is None:
            errors.append(f"chakra representative {skill_id} missing")
            continue
        got = (
            rec.params.get("chakra_max", 0),
            rec.params.get("chakra_cost_attack", 0),
            rec.params.get("chakra_cost_damaged", 0),
        )
        if got != expected:
            errors.append(
                f"chakra representative {skill_id} got {got} expected {expected}"
            )
    timing_representatives = {
        "27235": ("on_damaged", "reflect_link"),
        "17204": ("on_crit", None),
        "43029": ("on_dodge", "dodge_charge"),
        "37122": ("round_end", "resource_equalize"),
        "37202": ("normal_attack", "charge"),
    }
    for skill_id, (timing, tag) in timing_representatives.items():
        rec = by_id.get(skill_id)
        if rec is None:
            errors.append(f"timing representative {skill_id} missing")
            continue
        if timing not in rec.params.get("timings", []):
            errors.append(
                f"timing representative {skill_id} missing timing {timing}"
            )
        if tag is not None and tag not in rec.tags:
            errors.append(
                f"timing representative {skill_id} missing tag {tag}"
            )
    return errors


def run_aux_self_check(
    awake: list[SkillRecord],
    talent_count: int,
    talents: list[SkillRecord],
    medal_rows: list[MedalSkillRow],
    medal_combinations: list[SkillRecord],
    z_skills: list[SkillRecord],
    z_equips: list[dict[str, int]],
    main_records: list[SkillRecord],
) -> list[str]:
    errors: list[str] = []
    main_by_id = {r.skill_id: r for r in main_records}
    for rec in awake:
        normalize_awake_skill(rec)
    for rec in z_skills:
        normalize_z_skill(rec)

    if len(awake) != 191:
        errors.append(f"awakeSkill: expected 191 rows, got {len(awake)}")
    awake_by_id = {r.skill_id: r for r in awake}
    if len(awake_by_id) != len(awake):
        errors.append("awakeSkill: duplicate skillID rows present")
    if any(r.primary_family == "unknown" for r in awake):
        unknown = [r.skill_id for r in awake if r.primary_family == "unknown"]
        errors.append(f"awakeSkill: unknown pending rows: {unknown[:20]}")
    overlap = sorted(set(awake_by_id) & set(main_by_id), key=int)
    if len(overlap) != 6 or overlap != [str(i) for i in range(1101, 1107)]:
        errors.append(f"awakeSkill: expected 6 overlapping ids 1101..1106, got {overlap}")
    if "1101" in awake_by_id and "1101" in main_by_id:
        if awake_by_id["1101"].name == main_by_id["1101"].name:
            errors.append("awakeSkill: overlap check failed, names should differ")
    awake_representatives = {
        "1101": ("stat_buff", "攻击", 5000.0),
        "1201": ("stat_buff", "生命", 50000.0),
        "3101": ("aura", "攻击", 30.0),
        "4301": ("passive", None, 4.5),
        "5101": ("control", None, 2.0),
        "5622": ("heal", None, 2.0),
    }
    for skill_id, (family, stat, value1) in awake_representatives.items():
        rec = awake_by_id.get(skill_id)
        if rec is None:
            errors.append(f"awakeSkill representative {skill_id} missing")
            continue
        if rec.primary_family != family:
            errors.append(
                f"awakeSkill {skill_id}: expected primary {family}, got {rec.primary_family}"
            )
        if stat is not None and stat not in rec.params.get("stats", []):
            errors.append(f"awakeSkill {skill_id}: expected stat {stat}, got {rec.params.get('stats')}")
        if abs(rec.value1 - value1) > 1e-6:
            errors.append(f"awakeSkill {skill_id}: expected value1 {value1}, got {rec.value1}")
    if "3101" in awake_by_id:
        if 30 not in awake_by_id["3101"].params.get("percentages", []):
            errors.append("awakeSkill 3101: missing 30% percentage")
        if "on_enter" not in awake_by_id["3101"].params.get("timings", []):
            errors.append("awakeSkill 3101: missing on_enter timing")
    timing_expectations = {
        "4101": {"normal_attack"},
        "4201": {"ultimate"},
        "4301": {"normal_attack", "ultimate"},
        "5501": {"ultimate"},
    }
    for sid, expected in timing_expectations.items():
        rec = awake_by_id.get(sid)
        if rec is None:
            errors.append(f"awakeSkill timing representative {sid} missing")
            continue
        got = set(rec.params.get("timings", []))
        if got != expected:
            errors.append(
                f"awakeSkill {sid}: expected timings {sorted(expected)}, got {sorted(got)}"
            )
    if "5501" in awake_by_id and awake_by_id["5501"].params.get("timings") != ["ultimate"]:
        errors.append("awakeSkill 5501: extra-attack trigger must only be ultimate")

    if talent_count != 39:
        errors.append(f"roletalent: expected 39 talents, got {talent_count}")
    if len(talents) != 4920:
        errors.append(f"roletalent: expected 4920 point rows, got {len(talents)}")
    talent_by_id = {r.skill_id: r for r in talents}
    if len(talent_by_id) != len(talents):
        errors.append("roletalent: duplicate pointid rows present")
    if any(r.primary_family == "unknown" for r in talents):
        unknown = [r.skill_id for r in talents if r.primary_family == "unknown"]
        errors.append(f"roletalent: unknown pending rows: {unknown[:20]}")
    talent_representatives = {
        "11001": ("aura", "破甲"),
        "51001": ("aura", "攻击"),
        "81001": ("energy", None),
    }
    for point_id, (family, stat) in talent_representatives.items():
        rec = talent_by_id.get(point_id)
        if rec is None:
            errors.append(f"roletalent representative {point_id} missing")
            continue
        if rec.primary_family != family:
            errors.append(
                f"roletalent {point_id}: expected primary {family}, got {rec.primary_family}"
            )
        if stat is not None and stat not in rec.params.get("stats", []):
            errors.append(f"roletalent {point_id}: expected stat {stat}, got {rec.params.get('stats')}")
    if "51001" in talent_by_id and 1 not in talent_by_id["51001"].params.get("percentages", []):
        errors.append("roletalent 51001: missing 1% percentage")
    if "81001" in talent_by_id and -10 not in talent_by_id["81001"].params.get("energy_values", []):
        errors.append("roletalent 81001: missing -10 energy value")
    talent_flat_expectations = {
        "11001": 1,
        "12001": 100,
        "12201": 22200,
        "12250": 32000,
        "41001": 5000,
        "52001": 300,
        "71001": 2,
        "72001": 1,
        "92001": 600,
        "93001": 6000,
        "111001": 6,
        "121001": 20,
    }
    for point_id, expected in talent_flat_expectations.items():
        rec = talent_by_id.get(point_id)
        if rec is None:
            continue
        got = rec.params.get("flat_values", [])
        if got != [expected]:
            errors.append(f"roletalent {point_id}: expected flat {expected}, got {got}")
    for point_id in ("51001", "54001", "61001", "101001"):
        rec = talent_by_id.get(point_id)
        if rec is not None and rec.params.get("flat_values"):
            errors.append(
                f"roletalent {point_id}: expected no flat value, "
                f"got {rec.params.get('flat_values')}"
            )

    if len(medal_rows) != 30:
        errors.append(f"medal_skill: expected 30 rows, got {len(medal_rows)}")
    if len({r.row_id for r in medal_rows}) != len(medal_rows):
        errors.append("medal_skill: duplicate row ids present")
    if len({r.skill_id for r in medal_rows}) != len(medal_rows):
        errors.append("medal_skill: duplicate skill_id rows present")
    mismatch_damage_type = 0
    for row in medal_rows:
        rec = main_by_id.get(row.skill_id)
        if rec is None:
            errors.append(f"medal_skill {row.row_id}: skill_id {row.skill_id} missing from main table")
            continue
        if rec.name != row.name:
            errors.append(
                f"medal_skill {row.row_id}: name mismatch {row.name!r} != {rec.name!r}"
            )
        left_desc = rec.description.replace("\ufffd", "").strip()
        right_desc = row.description.replace("\ufffd", "").strip()
        if left_desc != right_desc:
            errors.append(f"medal_skill {row.row_id}: description mismatch for {row.skill_id}")
        if int(rec.damage_type or 0) != row.damage_type:
            mismatch_damage_type += 1
    if mismatch_damage_type != len(medal_rows):
        errors.append(
            f"medal_skill: expected all {len(medal_rows)} damage_type mismatches "
            f"against main table, got {mismatch_damage_type}"
        )

    if len(medal_combinations) != 7:
        errors.append(f"medal_combination: expected 7 rows, got {len(medal_combinations)}")
    combo_by_id = {r.skill_id: r for r in medal_combinations}
    if len(combo_by_id) != len(medal_combinations):
        errors.append("medal_combination: duplicate id rows present")
    if any(r.primary_family == "unknown" for r in medal_combinations):
        unknown = [r.skill_id for r in medal_combinations if r.primary_family == "unknown"]
        errors.append(f"medal_combination: unknown pending rows: {unknown}")
    combo_checks = {
        "1": ("stat_buff", ["破甲"], [500], []),
        "2": ("stat_buff", ["攻击力"], [1000], []),
        "3": ("stat_buff", ["护甲"], [1000], []),
        "4": ("shield", [], [], [10]),
        "5": ("stat_buff", ["伤害值"], [], [5]),
        "6": ("shield", ["生命"], [], [20]),
        "7": ("combo_chase", [], [], []),
    }
    for combo_id, (family, stats, flat, percents) in combo_checks.items():
        rec = combo_by_id.get(combo_id)
        if rec is None:
            errors.append(f"medal_combination {combo_id} missing")
            continue
        if rec.primary_family != family:
            errors.append(
                f"medal_combination {combo_id}: expected primary {family}, got {rec.primary_family}"
            )
        if stats and rec.params.get("stats", []) != stats:
            errors.append(
                f"medal_combination {combo_id}: expected stats {stats}, got {rec.params.get('stats')}"
            )
        if flat and rec.params.get("flat_values", []) != flat:
            errors.append(
                f"medal_combination {combo_id}: expected flat {flat}, got {rec.params.get('flat_values')}"
            )
        if percents and rec.params.get("percentages", []) != percents:
            errors.append(
                f"medal_combination {combo_id}: expected percentages {percents}, got {rec.params.get('percentages')}"
            )
        if rec.params.get("target_shape") != "aoe":
            errors.append(f"medal_combination {combo_id}: expected aoe target")
    if "6" in combo_by_id and "on_enter" not in combo_by_id["6"].params.get("timings", []):
        errors.append("medal_combination 6: missing on_enter timing")
    if "7" in combo_by_id:
        rec = combo_by_id["7"]
        if rec.params.get("times", []) != [2] or rec.params.get("durations", []) != [3]:
            errors.append(
                f"medal_combination 7: expected times [2] and duration [3], got "
                f"{rec.params.get('times')}/{rec.params.get('durations')}"
            )
        if "on_enter" not in rec.params.get("timings", []):
            errors.append("medal_combination 7: missing on_enter timing")
        if rec.medal_skill_ids != ["43012", "43016", "43019", "43020"]:
            errors.append(f"medal_combination 7: unexpected compose list {rec.medal_skill_ids}")

    if len(z_skills) != 96:
        errors.append(f"zskill_des: expected 96 rows, got {len(z_skills)}")
    if len({r.row_id for r in z_skills}) != len(z_skills):
        errors.append("zskill_des: duplicate row ids present")
    z_by_id = {r.skill_id for r in z_skills}
    if len(z_by_id) != 24:
        errors.append(f"zskill_des: expected 24 unique skill ids, got {len(z_by_id)}")
    overlap_main = sorted(z_by_id & set(main_by_id), key=int)
    if overlap_main:
        errors.append(f"zskill_des: ids unexpectedly present in main table: {overlap_main}")
    if any(r.primary_family == "unknown" for r in z_skills):
        unknown = [r.row_id for r in z_skills if r.primary_family == "unknown"]
        errors.append(f"zskill_des: unknown pending rows: {unknown[:20]}")
    placeholders = sorted(
        {r.skill_id for r in z_skills if "placeholder" in r.tags}, key=int
    )
    if placeholders != ["27260", "27270", "27350", "27360"]:
        errors.append(f"zskill_des: unexpected placeholder ids: {placeholders}")
    placeholder_rows = [r for r in z_skills if "placeholder" in r.tags]
    if len(placeholder_rows) != 16:
        errors.append(
            f"zskill_des: expected 16 placeholder rows, got {len(placeholder_rows)}"
        )
    if any(r.primary_family != "special" for r in placeholder_rows):
        errors.append("zskill_des: placeholder rows must classify as special")
    # v9.7.1 data audit: row 29 is a duplicate 27350 level-1 row whose name
    # belongs to 27360, leaving 27360 without a level-1 row.
    dup_27350_l1 = [
        r for r in z_skills if r.skill_id == "27350" and r.level == 1
    ]
    if sorted(r.row_id for r in dup_27350_l1) != [13, 29]:
        errors.append("zskill_des: expected duplicate 27350 level-1 rows 13 and 29")
    lvls_27360 = sorted(r.level for r in z_skills if r.skill_id == "27360")
    if lvls_27360 != [2, 3, 4]:
        errors.append(f"zskill_des: expected 27360 levels [2, 3, 4], got {lvls_27360}")
    z_checks = {
        1: ("27130", 1, "damage_aoe", 16000, 6),
        17: ("27250", 1, "damage_aoe", 0, 0),
        37: ("37010", 1, "damage_aoe", 7500, 13),
        65: ("37150", 1, "multi_hit", 10000, 1),
    }
    z_by_row = {r.row_id: r for r in z_skills}
    for row_id, (skill_id, level, family, ratio_bp, times) in z_checks.items():
        rec = z_by_row.get(row_id)
        if rec is None:
            errors.append(f"zskill_des row {row_id} missing")
            continue
        if rec.skill_id != skill_id or rec.level != level:
            errors.append(
                f"zskill_des row {row_id}: expected {skill_id} lv{level}, got {rec.skill_id} lv{rec.level}"
            )
        if rec.primary_family != family:
            errors.append(
                f"zskill_des row {row_id}: expected primary {family}, got {rec.primary_family}"
            )
        ratios = rec.params.get("ratios", [])
        got_ratio_bp = _bp(ratios[0]) if ratios else 0
        if got_ratio_bp != ratio_bp:
            errors.append(
                f"zskill_des row {row_id}: expected ratio_bp {ratio_bp}, got {got_ratio_bp}"
            )
        got_times = rec.params.get("times", [0])[0] if rec.params.get("times") else 0
        if got_times != times:
            errors.append(
                f"zskill_des row {row_id}: expected times {times}, got {got_times}"
            )
    if "29" in z_by_row and "placeholder" not in z_by_row[29].tags:
        errors.append("zskill_des row 29 must stay a placeholder row")
    if "17" in z_by_row and 135 not in z_by_row[17].params.get("percentages", []):
        errors.append("zskill_des row 17: missing 135% ougi percentage")

    if len(z_equips) != 96:
        errors.append(f"zequip: expected 96 rows, got {len(z_equips)}")
    if len({r["item_id"] for r in z_equips}) != len(z_equips):
        errors.append("zequip: duplicate item ids present")
    equip_skills = {str(r["skill_id"]) for r in z_equips}
    if equip_skills != z_by_id:
        errors.append("zequip: skill ids do not match the 24 zskill_des ids")
    equip_pairs = {(str(r["skill_id"]), r["power_level"]) for r in z_equips}
    expected_pairs = {(sid, lv) for sid in z_by_id for lv in range(1, 5)}
    if equip_pairs != expected_pairs:
        errors.append("zequip: expected all 24 skill ids x power levels 1..4")
    if any(r["ger_id"] != r["skill_id"] for r in z_equips):
        errors.append("zequip: ger_id must match skill_id on every row")
    if any(r["energy"] != r["power_level"] + 4 for r in z_equips):
        errors.append("zequip: expected energy = power_level + 4")
    if "16401" not in {str(r["item_id"]) for r in z_equips}:
        errors.append("zequip: missing 16401 item source row")
    return errors


def _stat_flat_value(record: SkillRecord) -> int:
    """Extract a flat stat bonus such as 2000万生命 / 全体护甲+50."""
    text = re.sub(r"\s+", " ", record.description.replace("\ufffd", "")).strip()
    stats_pat = r"(?:神\.)?(?:生命值?|攻击力?|护甲|法抗|魔抗|双抗|速度|命中|闪避|暴击|韧性|破甲|法穿|抗性)"
    m = re.search(
        r"(?:增加|提高|提升|\+)\s*(\d+(?:\.\d+)?)(?!\d)(?!\s*%)\s*(万|亿)?\s*(?:点)?\s*"
        + stats_pat,
        text,
    )
    if m:
        num = float(m.group(1))
        unit = m.group(2)
        mult = 100000000 if unit == "亿" else 10000 if unit == "万" else 1
        return int(round(num * mult))
    m = re.search(stats_pat + r"\s*\+\s*(\d+)(?!\d)(?!\s*%)", text)
    if m:
        return int(m.group(1))
    return 0


def _multiplier_bp(record: SkillRecord) -> int:
    """Extract a Chinese N-times multiplier (e.g. 3倍 = 30000 bps)."""
    text = re.sub(r"\s+", " ", record.description.replace("\ufffd", "")).strip()
    m = re.search(r"(\d+(?:\.\d+)?)\s*倍", text)
    if m:
        return int(round(float(m.group(1)) * 10000.0))
    if "翻倍" in text or "双倍" in text or "两倍" in text:
        return 20000
    return 0


def write_tsv(path: Path, records: list[SkillRecord]) -> None:
    columns = [
        "skillID",
        "skillName",
        "damageType",
        "primary_family",
        "families",
        "tags",
        "params_json",
        "skillDescription",
    ]
    with path.open("w", encoding="utf-8") as f:
        f.write("\t".join(columns) + "\n")
        for r in records:
            p = json.dumps(r.params, ensure_ascii=False, sort_keys=True)
            row = [
                r.skill_id,
                r.name,
                r.damage_type,
                r.primary_family,
                ",".join(r.families),
                ",".join(r.tags),
                p,
                r.description.replace("\n", "\\n").replace("\t", " "),
            ]
            f.write("\t".join(row) + "\n")


def _cpp_pascal(text: str) -> str:
    parts = [p for p in re.split(r"[^0-9A-Za-z]+", text) if p]
    return "".join(part[:1].upper() + part[1:] for part in parts) or "Unknown"


STAT_CPP_NAMES = {
    "攻击": "Attack",
    "攻击力": "Attack",
    "神.攻击": "DivineAttack",
    "生命": "Hp",
    "生命值": "Hp",
    "神.生命": "DivineHp",
    "护甲": "Armor",
    "神.护甲": "DivineArmor",
    "法抗": "MagicResist",
    "魔抗": "MagicResist",
    "神.法抗": "DivineMagicResist",
    "抗性": "Resist",
    "双抗": "DualResist",
    "韧性": "Tenacity",
    "速度": "Speed",
    "神.速度": "DivineSpeed",
    "命中": "Hit",
    "闪避": "Dodge",
    "暴击": "Crit",
    "破甲": "ArmorBreak",
    "神.破甲": "DivineArmorBreak",
    "法穿": "MagicPen",
    "神.法穿": "DivineMagicPen",
    "伤害系数": "DamageCoefficient",
    "伤害值": "DamageValue",
    "初始能量": "InitialEnergy",
    "能量上限": "EnergyMax",
    "进阶等级": "AdvanceLevel",
    "抗晕": "StunResist",
    "眩晕抵抗": "StunResist",
    "全属性": "AllStats",
}


def _bp(value: Any) -> int:
    try:
        return int(round(float(value) * 100.0))
    except (TypeError, ValueError):
        return 0


def _reflect_bp(record: SkillRecord) -> int:
    """Extract the reflected-damage share for reflect-family skills.

    Reflect descriptions use Chinese multipliers ("双倍"/"三倍"/"1/2") or a
    plain percentage ("反弹+21%"); record it separately so the generic ratio
    extractor does not have to guess.
    """
    if "reflect" not in record.families:
        return 0
    text = re.sub(r"\s+", " ", record.description.replace("\ufffd", "")).strip()
    if "四倍" in text or "4倍" in text:
        return 40000
    if "三倍" in text or "3倍" in text:
        return 30000
    if "双倍" in text or "两倍" in text or "2倍" in text:
        return 20000
    if "1/2" in text or "一半" in text:
        return 5000
    m = re.search(r"(\d+(?:\.\d+)?)%", text)
    if m:
        return _bp(m.group(1))
    return 0


def write_cpp(
    path: Path,
    records: list[SkillRecord],
    awake_skills: list[SkillRecord] | None = None,
    talent_points: list[SkillRecord] | None = None,
    medal_rows: list[MedalSkillRow] | None = None,
    medal_combinations: list[SkillRecord] | None = None,
    z_skills: list[SkillRecord] | None = None,
    z_equips: list[dict[str, int]] | None = None,
) -> None:
    """Emit the compact C++ metadata tables consumed by pkq::SkillCatalog.

    The generated header is data-only: main-table rows carry classification
    bitmasks and extracted numeric parameters; auxiliary awake/talent/medal/Z
    sources stay in separate tables because their ids overlap or need a source
    namespace. C++ never parses descriptions at runtime.
    """
    awake_skills = awake_skills or []
    talent_points = talent_points or []
    medal_rows = medal_rows or []
    medal_combinations = medal_combinations or []
    z_skills = z_skills or []
    z_equips = z_equips or []
    aux_records = awake_skills + talent_points + medal_combinations + z_skills

    def ordered_names(base_values, extra_values):
        names = sorted(set(base_values))
        seen = set(names)
        for value in sorted(set(extra_values)):
            if value not in seen:
                names.append(value)
                seen.add(value)
        return names

    family_names = list(FAMILY_LABELS.keys())
    # Keep existing main-table enum bit positions stable; append any new
    # auxiliary-only names at the end.
    tag_names = ordered_names(
        [tag for r in records for tag in r.tags],
        [tag for r in aux_records for tag in r.tags],
    )
    stat_names = ordered_names(
        [STAT_CPP_NAMES.get(stat, _cpp_pascal(stat))
         for r in records for stat in r.params.get("stats", [])],
        [STAT_CPP_NAMES.get(stat, _cpp_pascal(stat))
         for r in aux_records for stat in r.params.get("stats", [])],
    )
    timing_names = ordered_names(
        [timing for r in records for timing in r.params.get("timings", [])],
        [timing for r in aux_records for timing in r.params.get("timings", [])],
    )
    condition_names = ordered_names(
        [condition for r in records for condition in r.params.get("conditions", [])],
        [condition for r in aux_records for condition in r.params.get("conditions", [])],
    )
    lines: list[str] = []
    lines.append("// generated by tools/skill_coverage.py --cpp - do not edit")
    lines.append("#ifndef PKQ_SKILL_EFFECTS_GENERATED_HPP_")
    lines.append("#define PKQ_SKILL_EFFECTS_GENERATED_HPP_")
    lines.append("")
    lines.append("#include <cstddef>")
    lines.append("#include <cstdint>")
    lines.append("")
    lines.append("namespace pkq {")
    lines.append("")
    lines.append("// Primary effect family. Values match the generator's FAMILY_LABELS order.")
    lines.append("enum class SkillFamily : uint8_t {")
    for idx, family in enumerate(family_names):
        lines.append(f"  k{_cpp_pascal(family)} = {idx},")
    lines.append("};")
    lines.append("")
    lines.append("inline constexpr uint8_t kSkillFamilyCount = "
                 f"{len(family_names)};")
    lines.append("")
    lines.append("inline constexpr uint32_t kSkillFamilyMask_None = 0;")
    for idx, family in enumerate(family_names):
        lines.append(f"inline constexpr uint32_t kSkillFamilyMask_{_cpp_pascal(family)} = "
                     f"1u << {idx};")
    lines.append("")
    lines.append("inline constexpr uint64_t kSkillTagMask_None = 0;")
    for idx, tag in enumerate(tag_names):
        lines.append(f"inline constexpr uint64_t kSkillTagMask_{_cpp_pascal(tag)} = "
                     f"1ULL << {idx};")
    lines.append("")
    lines.append("inline constexpr uint64_t kSkillStatMask_None = 0;")
    for idx, stat in enumerate(stat_names):
        lines.append(f"inline constexpr uint64_t kSkillStatMask_{stat} = 1ULL << {idx};")
    lines.append("")
    lines.append("inline constexpr uint32_t kSkillTimingMask_None = 0;")
    for idx, timing in enumerate(timing_names):
        lines.append(f"inline constexpr uint32_t kSkillTimingMask_{_cpp_pascal(timing)} = "
                     f"1u << {idx};")
    lines.append("")
    lines.append("inline constexpr uint32_t kSkillConditionMask_None = 0;")
    for idx, condition in enumerate(condition_names):
        lines.append(f"inline constexpr uint32_t kSkillConditionMask_{_cpp_pascal(condition)} = "
                     f"1u << {idx};")
    lines.append("")
    lines.append("enum class SkillTargetShape : uint8_t { kSingle = 0, kAoe = 1 };")
    lines.append("")
    lines.append("struct GeneratedSkillEffect {")
    lines.append("  uint16_t id = 0;")
    lines.append("  uint8_t damage_type = 0;")
    lines.append("  SkillFamily primary_family = SkillFamily::kUnknown;")
    lines.append("  SkillTargetShape target_shape = SkillTargetShape::kSingle;")
    lines.append("  uint32_t family_mask = 0;")
    lines.append("  uint64_t tag_mask = 0;")
    lines.append("  uint64_t stat_mask = 0;")
    lines.append("  int32_t ratio_bp = 0;       // first ratio, 100% = 10000")
    lines.append("  int32_t ratio2_bp = 0;      // second ratio, if present")
    lines.append("  int32_t percent_bp = 0;     // first percentage, 100% = 10000")
    lines.append("  int32_t percent2_bp = 0;    // second percentage, if present")
    lines.append("  int32_t chance_bp = 0;      // first chance, 100% = 10000")
    lines.append("  int32_t flat_value = 0;     // first flat value (e.g. initial energy +100)")
    lines.append("  int32_t energy_value = 0;   // signed energy delta from N点能量, e.g. +25 / -50")
    lines.append("  int16_t charge_count = 0;   // shield/jade charge count when described")
    lines.append("  int32_t reflect_bp = 0;     // reflect share for reflect-family skills, 100% = 10000")
    lines.append("  int32_t multiplier_bp = 0;  // N-times damage multiplier, 100% = 10000")
    lines.append("  uint32_t timing_mask = 0;   // when the effect fires (after_ultimate, normal_attack, ...)")
    lines.append("  uint32_t condition_mask = 0; // trigger conditions (low_hp_target, crit, dodge, ...)")
    lines.append("  int16_t duration = 0;       // first duration in rounds")
    lines.append("  int16_t times = 0;          // first hit / trigger count")
    lines.append("  int16_t charge_turns = 0;   // charge turns before release (0 = not a charge skill)")
    lines.append("  int32_t chakra_max = 0;     // chakra resource cap (0 = no chakra pool)")
    lines.append("  int32_t chakra_cost_attack = 0;   // chakra spent per attack")
    lines.append("  int32_t chakra_cost_damaged = 0;  // chakra spent per incoming hit")
    lines.append("};")
    lines.append("")
    lines.append("inline constexpr GeneratedSkillEffect kGeneratedSkillEffects[] = {")
    stat_index = {name: idx for idx, name in enumerate(stat_names)}
    tag_index = {name: idx for idx, name in enumerate(tag_names)}
    family_index = {name: idx for idx, name in enumerate(family_names)}
    timing_index = {name: idx for idx, name in enumerate(timing_names)}
    condition_index = {name: idx for idx, name in enumerate(condition_names)}

    def packed_fields(r: SkillRecord) -> dict[str, Any]:
        families_mask = 0
        for fam in r.families:
            if fam in family_index:
                families_mask |= 1 << family_index[fam]
        tags_mask = 0
        for tag in r.tags:
            if tag in tag_index:
                tags_mask |= 1 << tag_index[tag]
        stat_mask = 0
        for raw_stat in r.params.get("stats", []):
            cpp_name = STAT_CPP_NAMES.get(raw_stat, _cpp_pascal(raw_stat))
            if cpp_name in stat_index:
                stat_mask |= 1 << stat_index[cpp_name]
        timing_mask = 0
        for timing in r.params.get("timings", []):
            if timing in timing_index:
                timing_mask |= 1 << timing_index[timing]
        condition_mask = 0
        for condition in r.params.get("conditions", []):
            if condition in condition_index:
                condition_mask |= 1 << condition_index[condition]
        ratios = r.params.get("ratios", [])
        percents = r.params.get("percentages", [])
        chances = r.params.get("chances", [])
        durations = r.params.get("durations", [])
        times = r.params.get("times", [])
        flat_values = r.params.get("flat_values", [])
        flat_value = int(flat_values[0]) if flat_values else _stat_flat_value(r)
        energy_values = r.params.get("energy_values", [])
        charge_values = r.params.get("charges", [])
        target_shape = ("SkillTargetShape::kAoe"
                        if r.params.get("target_shape") == "aoe"
                        else "SkillTargetShape::kSingle")
        return {
            "primary": f"SkillFamily::k{_cpp_pascal(r.primary_family)}",
            "target_shape": target_shape,
            "families_mask": families_mask,
            "tags_mask": tags_mask,
            "stat_mask": stat_mask,
            "ratio_bp": _bp(ratios[0]) if ratios else 0,
            "ratio2_bp": _bp(ratios[1]) if len(ratios) > 1 else 0,
            "percent_bp": _bp(percents[0]) if percents else 0,
            "percent2_bp": _bp(percents[1]) if len(percents) > 1 else 0,
            "chance_bp": _bp(chances[0]) if chances else 0,
            "flat_value": flat_value,
            "energy_value": int(energy_values[0]) if energy_values else 0,
            "charge_count": int(charge_values[0]) if charge_values else 0,
            "reflect_bp": _reflect_bp(r),
            "multiplier_bp": _multiplier_bp(r),
            "timing_mask": timing_mask,
            "condition_mask": condition_mask,
            "duration": int(durations[0]) if durations else 0,
            "times": int(times[0]) if times else 0,
            "charge_turns": int(r.params.get("charge_turns", 0)),
            "chakra_max": int(r.params.get("chakra_max", 0)),
            "chakra_cost_attack": int(r.params.get("chakra_cost_attack", 0)),
            "chakra_cost_damaged": int(r.params.get("chakra_cost_damaged", 0)),
        }

    def common_defaults(r: SkillRecord) -> dict[str, Any]:
        f = packed_fields(r)
        # Awake flat-stat rows state "attack increases 5000.00 points"; the
        # generic extractor only parses stat-after-number order, so use value1
        # for those stat rows when no percentage was present.
        if not r.params.get("percentages") and not r.params.get("flat_values"):
            if r.value1 and r.description and "点" in r.description:
                f["flat_value"] = int(round(r.value1))
        return f

    for r in records:
        f = packed_fields(r)
        sid = int(r.skill_id)
        lines.append(
            f"  {{{sid}, {int(r.damage_type or 0)}, {f['primary']}, {f['target_shape']}, "
            f"{f['families_mask']}u, {f['tags_mask']}ULL, {f['stat_mask']}ULL, "
            f"{f['ratio_bp']}, {f['ratio2_bp']}, {f['percent_bp']}, {f['percent2_bp']}, "
            f"{f['chance_bp']}, {f['flat_value']}, {f['energy_value']}, {f['charge_count']}, "
            f"{f['reflect_bp']}, {f['multiplier_bp']}, "
            f"{f['timing_mask']}u, {f['condition_mask']}u, {f['duration']}, {f['times']}, "
            f"{f['charge_turns']}, {f['chakra_max']}, {f['chakra_cost_attack']}, "
            f"{f['chakra_cost_damaged']}}},"
        )
    lines.append("};")
    lines.append(f"inline constexpr size_t kGeneratedSkillEffectCount = "
                 f"{len(records)};")
    lines.append("")

    lines.append("// Awake skills keep their own namespace: ids 1101..1106 collide with main rows.")
    lines.append("struct GeneratedAwakeSkillEffect {")
    lines.append("  uint16_t id = 0;")
    lines.append("  uint8_t rank = 0;")
    lines.append("  float value1 = 0.0f;")
    lines.append("  float value2 = 0.0f;")
    lines.append("  SkillFamily primary_family = SkillFamily::kUnknown;")
    lines.append("  SkillTargetShape target_shape = SkillTargetShape::kSingle;")
    lines.append("  uint32_t family_mask = 0;")
    lines.append("  uint64_t tag_mask = 0;")
    lines.append("  uint64_t stat_mask = 0;")
    lines.append("  int32_t ratio_bp = 0;")
    lines.append("  int32_t ratio2_bp = 0;")
    lines.append("  int32_t percent_bp = 0;")
    lines.append("  int32_t percent2_bp = 0;")
    lines.append("  int32_t chance_bp = 0;")
    lines.append("  int32_t flat_value = 0;")
    lines.append("  int32_t energy_value = 0;")
    lines.append("  int32_t reflect_bp = 0;")
    lines.append("  int32_t multiplier_bp = 0;")
    lines.append("  uint32_t timing_mask = 0;")
    lines.append("  uint32_t condition_mask = 0;")
    lines.append("  int16_t duration = 0;")
    lines.append("  int16_t times = 0;")
    lines.append("};")
    lines.append("")
    lines.append("inline constexpr GeneratedAwakeSkillEffect kGeneratedAwakeSkillEffects[] = {")
    for r in awake_skills:
        f = common_defaults(r)
        lines.append(
            f"  {{{int(r.skill_id)}, {r.rank}, {r.value1:.2f}f, {r.value2:.2f}f, "
            f"{f['primary']}, {f['target_shape']}, {f['families_mask']}u, "
            f"{f['tags_mask']}ULL, {f['stat_mask']}ULL, "
            f"{f['ratio_bp']}, {f['ratio2_bp']}, {f['percent_bp']}, {f['percent2_bp']}, "
            f"{f['chance_bp']}, {f['flat_value']}, {f['energy_value']}, "
            f"{f['reflect_bp']}, {f['multiplier_bp']}, "
            f"{f['timing_mask']}u, {f['condition_mask']}u, {f['duration']}, {f['times']}}},"
        )
    lines.append("};")
    lines.append(f"inline constexpr size_t kGeneratedAwakeSkillEffectCount = "
                 f"{len(awake_skills)};")
    lines.append("")

    lines.append("// Role talent tree point effects (pointid is outside the u16 skill id space).")
    lines.append("struct GeneratedTalentPointEffect {")
    lines.append("  uint32_t point_id = 0;")
    lines.append("  uint32_t talent_id = 0;")
    lines.append("  uint16_t level = 0;")
    lines.append("  uint8_t rank = 0;")
    lines.append("  int32_t num1 = 0;")
    lines.append("  uint32_t update_need = 0;")
    lines.append("  SkillFamily primary_family = SkillFamily::kUnknown;")
    lines.append("  SkillTargetShape target_shape = SkillTargetShape::kSingle;")
    lines.append("  uint32_t family_mask = 0;")
    lines.append("  uint64_t tag_mask = 0;")
    lines.append("  uint64_t stat_mask = 0;")
    lines.append("  int32_t ratio_bp = 0;")
    lines.append("  int32_t ratio2_bp = 0;")
    lines.append("  int32_t percent_bp = 0;")
    lines.append("  int32_t percent2_bp = 0;")
    lines.append("  int32_t chance_bp = 0;")
    lines.append("  int32_t flat_value = 0;")
    lines.append("  int32_t energy_value = 0;")
    lines.append("  int32_t reflect_bp = 0;")
    lines.append("  int32_t multiplier_bp = 0;")
    lines.append("  uint32_t timing_mask = 0;")
    lines.append("  uint32_t condition_mask = 0;")
    lines.append("  int16_t duration = 0;")
    lines.append("  int16_t times = 0;")
    lines.append("};")
    lines.append("")
    lines.append("inline constexpr GeneratedTalentPointEffect kGeneratedTalentPointEffects[] = {")
    for r in talent_points:
        f = common_defaults(r)
        lines.append(
            f"  {{{int(r.skill_id)}, {r.talent_id}, {r.level}, {r.rank}, {r.num1}, "
            f"{r.update_need}u, {f['primary']}, {f['target_shape']}, "
            f"{f['families_mask']}u, {f['tags_mask']}ULL, {f['stat_mask']}ULL, "
            f"{f['ratio_bp']}, {f['ratio2_bp']}, {f['percent_bp']}, {f['percent2_bp']}, "
            f"{f['chance_bp']}, {f['flat_value']}, {f['energy_value']}, "
            f"{f['reflect_bp']}, {f['multiplier_bp']}, "
            f"{f['timing_mask']}u, {f['condition_mask']}u, {f['duration']}, {f['times']}}},"
        )
    lines.append("};")
    lines.append(f"inline constexpr size_t kGeneratedTalentPointEffectCount = "
                 f"{len(talent_points)};")
    lines.append("")

    lines.append("// medal_skill rows link medal item row id -> existing main skill id.")
    lines.append("struct GeneratedMedalSkill {")
    lines.append("  uint16_t row_id = 0;")
    lines.append("  uint16_t skill_id = 0;")
    lines.append("};")
    lines.append("")
    lines.append("inline constexpr GeneratedMedalSkill kGeneratedMedalSkills[] = {")
    for row in medal_rows:
        lines.append(f"  {{{row.row_id}, {int(row.skill_id)}}},")
    lines.append("};")
    lines.append(f"inline constexpr size_t kGeneratedMedalSkillCount = "
                 f"{len(medal_rows)};")
    lines.append("")

    lines.append("// medal_combination formation effects (ids 1..7, separate from skill ids).")
    lines.append("struct GeneratedMedalCombinationEffect {")
    lines.append("  uint16_t id = 0;")
    lines.append("  uint8_t combination_type = 0;")
    lines.append("  SkillFamily primary_family = SkillFamily::kUnknown;")
    lines.append("  SkillTargetShape target_shape = SkillTargetShape::kSingle;")
    lines.append("  uint32_t family_mask = 0;")
    lines.append("  uint64_t tag_mask = 0;")
    lines.append("  uint64_t stat_mask = 0;")
    lines.append("  int32_t ratio_bp = 0;")
    lines.append("  int32_t ratio2_bp = 0;")
    lines.append("  int32_t percent_bp = 0;")
    lines.append("  int32_t percent2_bp = 0;")
    lines.append("  int32_t chance_bp = 0;")
    lines.append("  int32_t flat_value = 0;")
    lines.append("  int32_t energy_value = 0;")
    lines.append("  int32_t reflect_bp = 0;")
    lines.append("  int32_t multiplier_bp = 0;")
    lines.append("  uint32_t timing_mask = 0;")
    lines.append("  uint32_t condition_mask = 0;")
    lines.append("  int16_t duration = 0;")
    lines.append("  int16_t times = 0;")
    lines.append("};")
    lines.append("")
    lines.append("inline constexpr GeneratedMedalCombinationEffect kGeneratedMedalCombinationEffects[] = {")
    for r in medal_combinations:
        f = common_defaults(r)
        lines.append(
            f"  {{{int(r.skill_id)}, {r.combination_type}, {f['primary']}, "
            f"{f['target_shape']}, {f['families_mask']}u, {f['tags_mask']}ULL, "
            f"{f['stat_mask']}ULL, {f['ratio_bp']}, {f['ratio2_bp']}, "
            f"{f['percent_bp']}, {f['percent2_bp']}, {f['chance_bp']}, "
            f"{f['flat_value']}, {f['energy_value']}, {f['reflect_bp']}, "
            f"{f['multiplier_bp']}, {f['timing_mask']}u, {f['condition_mask']}u, "
            f"{f['duration']}, {f['times']}}},"
        )
    lines.append("};")
    lines.append(f"inline constexpr size_t kGeneratedMedalCombinationEffectCount = "
                 f"{len(medal_combinations)};")
    lines.append("")

    lines.append("// Z/flash skill rows keyed by (skill_id, level); ids 27xxx/37xxx")
    lines.append("// are absent from xml/skill/skill and live in their own namespace.")
    lines.append("struct GeneratedZSkillEffect {")
    lines.append("  uint16_t row_id = 0;")
    lines.append("  uint16_t skill_id = 0;")
    lines.append("  uint8_t level = 0;")
    lines.append("  SkillFamily primary_family = SkillFamily::kUnknown;")
    lines.append("  SkillTargetShape target_shape = SkillTargetShape::kSingle;")
    lines.append("  uint32_t family_mask = 0;")
    lines.append("  uint64_t tag_mask = 0;")
    lines.append("  uint64_t stat_mask = 0;")
    lines.append("  int32_t ratio_bp = 0;")
    lines.append("  int32_t ratio2_bp = 0;")
    lines.append("  int32_t percent_bp = 0;")
    lines.append("  int32_t percent2_bp = 0;")
    lines.append("  int32_t chance_bp = 0;")
    lines.append("  int32_t flat_value = 0;")
    lines.append("  int32_t energy_value = 0;")
    lines.append("  int32_t reflect_bp = 0;")
    lines.append("  int32_t multiplier_bp = 0;")
    lines.append("  uint32_t timing_mask = 0;")
    lines.append("  uint32_t condition_mask = 0;")
    lines.append("  int16_t duration = 0;")
    lines.append("  int16_t times = 0;")
    lines.append("};")
    lines.append("")
    lines.append("inline constexpr GeneratedZSkillEffect kGeneratedZSkillEffects[] = {")
    for r in z_skills:
        f = packed_fields(r)
        lines.append(
            f"  {{{r.row_id}, {int(r.skill_id)}, {r.level}, {f['primary']}, "
            f"{f['target_shape']}, {f['families_mask']}u, {f['tags_mask']}ULL, "
            f"{f['stat_mask']}ULL, {f['ratio_bp']}, {f['ratio2_bp']}, "
            f"{f['percent_bp']}, {f['percent2_bp']}, {f['chance_bp']}, "
            f"{f['flat_value']}, {f['energy_value']}, {f['reflect_bp']}, "
            f"{f['multiplier_bp']}, {f['timing_mask']}u, "
            f"{f['condition_mask']}u, {f['duration']}, {f['times']}}},"
        )
    lines.append("};")
    lines.append(f"inline constexpr size_t kGeneratedZSkillEffectCount = "
                 f"{len(z_skills)};")
    lines.append("")

    lines.append("// xml/zequip key-stone item -> Z skill and power level (96 rows).")
    lines.append("struct GeneratedZEquipItem {")
    lines.append("  uint32_t item_id = 0;")
    lines.append("  uint8_t energy = 0;")
    lines.append("  uint8_t power_level = 0;")
    lines.append("  uint16_t ger_id = 0;")
    lines.append("  uint16_t skill_id = 0;")
    lines.append("};")
    lines.append("")
    lines.append("inline constexpr GeneratedZEquipItem kGeneratedZEquipItems[] = {")
    for row in z_equips:
        lines.append(
            f"  {{{row['item_id']}, {row['energy']}, {row['power_level']}, "
            f"{row['ger_id']}, {row['skill_id']}}},"
        )
    lines.append("};")
    lines.append(f"inline constexpr size_t kGeneratedZEquipItemCount = "
                 f"{len(z_equips)};")
    lines.append("")
    lines.append("}  // namespace pkq")
    lines.append("")
    lines.append("#endif  // PKQ_SKILL_EFFECTS_GENERATED_HPP_")
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")


def write_json(path: Path, records: list[SkillRecord]) -> None:
    payload = [
        {
            "skillID": r.skill_id,
            "skillName": r.name,
            "damageType": r.damage_type,
            "primary_family": r.primary_family,
            "families": r.families,
            "tags": r.tags,
            "params": r.params,
            "description": r.description,
        }
        for r in records
    ]
    path.write_text(json.dumps(payload, ensure_ascii=False, indent=2), encoding="utf-8")


def main() -> int:
    repo_root = Path(__file__).resolve().parents[2]
    default_skill = repo_root / "reverse/work/decoded_xb/xml/skill/skill"
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--skill-file", type=Path, default=default_skill)
    parser.add_argument("--repo-root", type=Path, default=repo_root)
    parser.add_argument("--tsv", type=Path, help="write per-skill classification TSV")
    parser.add_argument("--json", type=Path, help="write per-skill classification JSON")
    parser.add_argument("--cpp", type=Path, help="write generated C++ skill effect header")
    parser.add_argument("--self-check", action="store_true", help="run representative assertions")
    parser.add_argument(
        "--no-aux",
        action="store_true",
        help="skip printing related effect/buff/action config summary",
    )
    args = parser.parse_args()

    if not args.skill_file.exists():
        print(f"error: skill table not found: {args.skill_file}", file=sys.stderr)
        return 1
    records, total_lines, data_lines = read_skills(args.skill_file)
    for rec in records:
        classify(rec)

    xml_root = args.repo_root / "reverse/work/decoded_xb/xml"
    aux_paths = {
        "awakeSkill": xml_root / "skill/awakeSkill",
        "roletalent": xml_root / "skill/roletalent",
        "medal_skill": xml_root / "medal/medal_skill",
        "medal_combination": xml_root / "medal/medal_combination",
        "zskill_des": xml_root / "zskill_des",
        "zequip": xml_root / "zequip",
    }
    missing_aux = [str(p) for p in aux_paths.values() if not p.exists()]
    if missing_aux and (args.cpp or args.self_check):
        print(f"error: auxiliary skill table(s) not found: {missing_aux}", file=sys.stderr)
        return 1
    awake_records: list[SkillRecord] = []
    talent_count = 0
    talent_records: list[SkillRecord] = []
    medal_rows: list[MedalSkillRow] = []
    medal_combinations: list[SkillRecord] = []
    z_skills: list[SkillRecord] = []
    z_equips: list[dict[str, int]] = []
    if not missing_aux:
        awake_records = read_awake_skills(aux_paths["awakeSkill"])
        talent_count, talent_records = read_talents(aux_paths["roletalent"])
        medal_rows = read_medal_skills(aux_paths["medal_skill"])
        medal_combinations = read_medal_combinations(aux_paths["medal_combination"])
        z_skills = read_z_skills(aux_paths["zskill_des"])
        z_equips = read_z_equips(aux_paths["zequip"])
        for rec in awake_records:
            classify(rec)
            normalize_awake_skill(rec)
        for rec in talent_records:
            classify(rec)
            normalize_talent(rec)
        for rec in medal_combinations:
            classify(rec)
            normalize_medal_combination(rec)
        for rec in z_skills:
            classify(rec)
            normalize_z_skill(rec)

    primary_counter = Counter(r.primary_family for r in records)
    family_counter = Counter(f for r in records for f in r.families)
    unknown = [r for r in records if r.primary_family == "unknown"]
    duplicates = [k for k, v in Counter(r.skill_id for r in records).items() if v > 1]

    print(f"skill_table: {args.skill_file}")
    print(f"source_lines: {total_lines} (3 header rows + {data_lines} data lines)")
    print(f"records: {len(records)} unique_ids={len(set(r.skill_id for r in records))}")
    if duplicates:
        print(f"duplicate_ids: {duplicates}")
    print()
    print("Primary family counts:")
    for family in FAMILY_LABELS:
        if primary_counter.get(family, 0):
            print(f"  {family:14s} {primary_counter[family]:4d}  {FAMILY_LABELS[family]}")
    print()
    print("Family membership (a skill can belong to multiple families):")
    for family in FAMILY_LABELS:
        if family_counter.get(family, 0):
            print(f"  {family:14s} {family_counter[family]:4d}  {FAMILY_LABELS[family]}")
    print()
    if unknown:
        print(f"UNKNOWN PENDING ({len(unknown)}) - must be triaged:")
        for r in unknown:
            print(f"  {r.skill_id}\t{r.name}\t{r.description}")
    else:
        print("UNKNOWN PENDING (0)")
    print(f"classification_coverage: {len(records) - len(unknown)}/{len(records)}")
    print(f"header/line reconciliation: {total_lines} source lines - 3 headers = {data_lines} data rows; "
          f"parsed {len(records)} records")

    if not args.no_aux:
        aux = auxiliary_config_summary(args.repo_root)
        if aux:
            print()
            print("Related effect/buff/action config tables:")
            for rel, kind, count, note in aux:
                print(f"  {rel:38s} {kind:3s} {count:5d}  {note}")

    if args.tsv:
        write_tsv(args.tsv, records)
        print(f"\nwrote TSV: {args.tsv}")
    if args.json:
        write_json(args.json, records)
        print(f"wrote JSON: {args.json}")
    if args.cpp:
        write_cpp(args.cpp, records, awake_records, talent_records, medal_rows,
                  medal_combinations, z_skills, z_equips)
        print(f"wrote C++ header: {args.cpp}")

    if args.self_check:
        errors = run_self_check(records)
        errors.extend(
            run_aux_self_check(
                awake_records, talent_count, talent_records, medal_rows,
                medal_combinations, z_skills, z_equips, records
            )
        )
        if errors:
            print("\nSELF-CHECK FAILED:")
            for err in errors:
                print(f"  - {err}")
            return 2
        print(f"\nSELF-CHECK PASSED: {len(REPRESENTATIVE_ASSERTIONS)} representatives, "
              f"{len(FAMILY_LABELS) - 1} families covered; "
              f"aux awake={len(awake_records)} talents={talent_count}/points={len(talent_records)} "
              f"medal={len(medal_rows)} combinations={len(medal_combinations)} "
              f"zskill={len(z_skills)} zequip={len(z_equips)}")

    return 2 if unknown else 0


if __name__ == "__main__":
    raise SystemExit(main())
