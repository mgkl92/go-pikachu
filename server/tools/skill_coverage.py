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


def auxiliary_config_summary(root: Path) -> list[tuple[str, str, int, str]]:
    xml = root / "reverse/work/decoded_xb/xml"
    items: list[tuple[str, str, int, str]] = []

    def add_tsv(rel: str, note: str) -> None:
        p = xml / rel
        if not p.exists():
            return
        lines = p.read_text(encoding="utf-8", errors="replace").splitlines()
        data_rows = max(0, len(lines) - 3)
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


def write_cpp(path: Path, records: list[SkillRecord]) -> None:
    """Emit the compact C++ metadata table consumed by pkq::SkillCatalog.

    The generated header is data-only: it carries the classification bitmasks
    and the first extracted numeric parameters. C++ never parses descriptions
    at runtime, and the generated file can be regenerated deterministically
    from the same `xml/skill/skill` row set.
    """
    family_names = list(FAMILY_LABELS.keys())
    tag_names = sorted({tag for r in records for tag in r.tags})
    stat_names = sorted({STAT_CPP_NAMES.get(stat, _cpp_pascal(stat))
                         for r in records for stat in r.params.get("stats", [])})
    timing_names = sorted({timing for r in records
                           for timing in r.params.get("timings", [])})
    condition_names = sorted({condition for r in records
                              for condition in r.params.get("conditions", [])})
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
    for r in records:
        sid = int(r.skill_id)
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
        ratio_bp = _bp(ratios[0]) if ratios else 0
        ratio2_bp = _bp(ratios[1]) if len(ratios) > 1 else 0
        percent_bp = _bp(percents[0]) if percents else 0
        percent2_bp = _bp(percents[1]) if len(percents) > 1 else 0
        chance_bp = _bp(chances[0]) if chances else 0
        flat_values = r.params.get("flat_values", [])
        flat_value = int(flat_values[0]) if flat_values else _stat_flat_value(r)
        energy_values = r.params.get("energy_values", [])
        energy_value = int(energy_values[0]) if energy_values else 0
        charge_values = r.params.get("charges", [])
        charge_count = int(charge_values[0]) if charge_values else 0
        reflect_bp = _reflect_bp(r)
        multiplier_bp = _multiplier_bp(r)
        duration = int(durations[0]) if durations else 0
        hit_times = int(times[0]) if times else 0
        charge_turns = int(r.params.get("charge_turns", 0))
        chakra_max = int(r.params.get("chakra_max", 0))
        chakra_cost_attack = int(r.params.get("chakra_cost_attack", 0))
        chakra_cost_damaged = int(r.params.get("chakra_cost_damaged", 0))
        target_shape = ("SkillTargetShape::kAoe"
                        if r.params.get("target_shape") == "aoe"
                        else "SkillTargetShape::kSingle")
        primary = f"SkillFamily::k{_cpp_pascal(r.primary_family)}"
        lines.append(
            f"  {{{sid}, {int(r.damage_type or 0)}, {primary}, {target_shape}, "
            f"{families_mask}u, {tags_mask}ULL, {stat_mask}ULL, "
            f"{ratio_bp}, {ratio2_bp}, {percent_bp}, {percent2_bp}, "
            f"{chance_bp}, {flat_value}, {energy_value}, {charge_count}, {reflect_bp}, {multiplier_bp}, "
            f"{timing_mask}u, {condition_mask}u, {duration}, {hit_times}, {charge_turns}, "
            f"{chakra_max}, {chakra_cost_attack}, {chakra_cost_damaged}}},"
        )
    lines.append("};")
    lines.append(f"inline constexpr size_t kGeneratedSkillEffectCount = "
                 f"{len(records)};")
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
        write_cpp(args.cpp, records)
        print(f"wrote C++ header: {args.cpp}")

    if args.self_check:
        errors = run_self_check(records)
        if errors:
            print("\nSELF-CHECK FAILED:")
            for err in errors:
                print(f"  - {err}")
            return 2
        print(f"\nSELF-CHECK PASSED: {len(REPRESENTATIVE_ASSERTIONS)} representatives, "
              f"{len(FAMILY_LABELS) - 1} families covered")

    return 2 if unknown else 0


if __name__ == "__main__":
    raise SystemExit(main())
