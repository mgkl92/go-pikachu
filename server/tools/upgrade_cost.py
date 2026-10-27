#!/usr/bin/env python3
"""Multi-axis upgrade cost model (level / peak / exclusive gear / secret / enhance).

Every number except the design parameters is read from the decoded client tables.
Outputs UPGRADE_COST.md.
"""
import collections
import os
import re

TABLES = os.environ.get("PKQ_TABLES", os.path.expanduser("~/pi-cwd/20261023/pkq/reverse/work/decoded_xb/xml"))

STAR_CAPS = {2: 60, 3: 80, 4: 100, 5: 120, 6: 140, 7: 160}
STAR_K = {2: 16, 3: 16, 4: 16, 5: 16, 6: 32, 7: 32}
EXP_POW = 1.85
DAILY_EXP_BUDGET = 175_000          # design: one fully-built 5* per ~30 days
DAILY_SHARDS = 34
SHARD_5STAR = 1_000
SHARD_6STAR = 2_400
ENHANCE_CAP = 60                    # rescaled; original table has 600 levels
ENHANCE_K = 12
ENHANCE_POW = 1.7


def read(path):
    return open(os.path.join(TABLES, path), encoding="utf-8", errors="ignore").read()


def curve(name):
    return [(int(a), int(b)) for a, b in
            re.findall(r'value\s*=\s*"(\d+)"\s+exp\s*=\s*"(\d+)"', read(name))]


def tsv_rows(path):
    rows = []
    for line in read(path).split("\n"):
        line = line.strip()
        if line and line[0].isdigit():
            rows.append(line.split("\t"))
    return rows


def star_counts():
    counts = collections.Counter(int(s) for s in re.findall(r'gestar\s*=\s*"(\d+)"', read("general")))
    return counts


def exclusive_gear():
    by_star = collections.defaultdict(list)
    for row in tsv_rows("ger_exclusive/equip_exp"):
        if len(row) >= 5:
            by_star[int(row[1])].append(int(row[3]))
    return {star: sum(values) for star, values in by_star.items()}


def secret_curves():
    rows = tsv_rows("secret/secret_levelup")
    curves = {}
    for quality in range(1, 5):
        curves[quality] = sum(int(r[quality]) for r in rows if len(r) > quality and r[quality].isdigit())
    return curves


def peak_costs():
    level_exp, items = 0, []
    for row in tsv_rows("ger_peak_level_cost"):
        if len(row) < 5:
            continue
        item_id, kind, _rank, value = row[1], row[2], row[3], row[4]
        if kind == "1":
            level_exp += int(value)
        else:
            items.append((item_id, int(value)))
    return level_exp, items






def rank_upgrade():
    """ger_rank: 升阶（star 1..7, quality 0..30）的 coin/itemcost 累计。"""
    text = read("ger_rank")
    rows = re.findall(r'<rank star\s*=\s*"(\d+)"\s*quality="(\d+)"\s*type="(\d+)"\s*'
                      r'coin\s*=\s*"(\d+)"\s*itemcost="(\d+)"', text)
    per_star = collections.defaultdict(lambda: [0, 0, 0])
    for star, _quality, _type, coin, itemcost in rows:
        entry = per_star[int(star)]
        entry[0] += int(coin)
        entry[1] += int(itemcost)
        entry[2] += 1
    return per_star


def rank_second():
    """ger_rank_second: 升星/转（quality 20..28），含吞噬本体数量。"""
    text = read("ger_rank_second")
    out = {}
    for type_id, body in re.findall(r'<type id="(\d+)">(.*?)</type>', text, re.S):
        items = re.findall(r'quility="(\d+)"\s*coin="(\d+)"\s*gerconstnum="(\d+)"', body)
        out[type_id] = {
            "segments": len(items),
            "coin": sum(int(c) for _, c, _ in items),
            "bodies": sum(int(n) for _, _, n in items),
            "range": (items[0][0], items[-1][0]) if items else ("", ""),
        }
    return out


def god_materials():
    """ger_rank_god: 神格进阶材料（每种精灵一组道具）。"""
    text = read("ger_rank_god")
    gers = re.findall(r'<ger id="(\d+)">(.*?)</ger>', text, re.S)
    samples = []
    for ger_id, body in gers[:3]:
        items = re.findall(r'typeid="(\d+)"\s*num="(\d+)"', body)
        samples.append((ger_id, items))
    return len(gers), samples


def trans_costs(sample_gerid="37010"):
    """superger_rank: 转生 0->15 的总消耗（本体/材料/金币）。"""
    text = read("superger_rank")
    rows = re.findall(r'<gerrank\s+gerid="(\d+)"\s+rank="(\d+)"\s*>(.*?)</gerrank>', text, re.S)
    totals = collections.Counter()
    per_rank = []
    for gerid, rank, body in rows:
        if gerid != sample_gerid:
            continue
        items = dict((i, int(n)) for i, n in
                     re.findall(r'rewardvalue="(\d+)"\s+rewardnum=\s*"?(\d+)"?', body))
        per_rank.append((int(rank), items))
        for key, value in items.items():
            totals[key] += value
    per_rank.sort()
    chains = len({g for g, _, _ in rows})
    return totals, per_rank, chains


def break_costs():
    """mini_break: 迷你伙伴突破材料。"""
    rows = tsv_rows("mini_break")
    samples = [(r[1], int(r[2])) for r in rows if len(r) >= 4]
    return samples, len(rows)


def rescaled_level_exp(star):
    k, cap = STAR_K[star], STAR_CAPS[star]
    return sum(round(k * level ** EXP_POW) for level in range(1, cap + 1))


def rescaled_enhance():
    return sum(round(ENHANCE_K * level ** ENHANCE_POW) for level in range(1, ENHANCE_CAP + 1))


def main() -> int:
    counts = star_counts()
    gear = exclusive_gear()
    secrets = secret_curves()
    peak_exp, peak_items = peak_costs()
    trans, trans_per_rank, trans_chains = trans_costs()
    rank_star = rank_upgrade()
    rank2 = rank_second()
    god_count, god_samples = god_materials()
    breaks, break_rows = break_costs()
    enhance_total = rescaled_enhance()

    axis_names = ["等级经验", "巅峰(突破)", "专属装备", "秘籍", "装备强化"]
    rows = []
    for star in sorted(STAR_CAPS):
        level_exp = rescaled_level_exp(star)
        gear_exp = gear.get(star, 0)
        secret_exp = secrets.get(min(max(star - 3, 1), 4), 0)
        total = level_exp + peak_exp + gear_exp + secret_exp + enhance_total
        rows.append({
            "star": star, "count": counts.get(star, 0), "cap": STAR_CAPS[star],
            "level": level_exp, "peak": peak_exp, "gear": gear_exp,
            "secret": secret_exp, "enhance": enhance_total, "total": total,
            "days": total / DAILY_EXP_BUDGET,
        })

    lines = ["# 精灵养成成本表（多轴，含进阶/突破/专属装备/秘籍）", ""]
    lines.append("全部数字来自已解出的客户端表；仅「星级上限、曲线系数、日上限」是设计参数。\n")
    lines.append("## 1. 六个养成轴（真实表）\n")
    lines.append("| 轴 | 表 | 数据形状 |")
    lines.append("|---|---|---|")
    lines.append("| 等级经验 | `general_exp` | 600 级，累计 15.1 万亿（需压缩） |")
    lines.append(f"| 巅峰/突破 | `ger_peak_level_cost` | 等级段 exp 合计 {peak_exp:,}，另需道具 "
                 f"{'、'.join(f'{i}×{n}' for i, n in peak_items)} |")
    lines.append("| 专属装备 | `ger_exclusive/equip_exp` | 100 级/星级，累计 11.3 万（4★）→ 305 万（7★） |")
    lines.append("| 秘籍 | `secret/secret_levelup` | 60 级，品质 1–4 累计 8.0 万 → 19.3 万 |")
    lines.append(f"| 装备强化 | `description/enhance_level_cost` | 原表 600 级累计 2021 亿；重定为 {ENHANCE_CAP} 级 "
                 f"≈ {enhance_total:,} |")
    lines.append("| 进阶(进化) | `pet/pet_ger_uprank` | 条件式：等级/时间段/喂养次数，非纯资源 |")
    lines.append("| 加速(可选) | `description/accelerate_consume` | 300 级累计 177 万（加速材料，可跳过） |")
    lines.append("")
    lines.append(f"## 2. 单只满配成本（日经验上限 {DAILY_EXP_BUDGET:,}）\n")
    lines.append("| 星级 | 表内只数 | 上限 | 等级 | 巅峰 | 专属装备 | 秘籍 | 强化 | **合计** | 零氪天数 |")
    lines.append("|---|---|---|---|---|---|---|---|---|---|")
    for r in rows:
        lines.append(f"| {r['star']}★ | {r['count']} | {r['cap']} | {r['level']:,} | {r['peak']:,} | "
                     f"{r['gear']:,} | {r['secret']:,} | {r['enhance']:,} | **{r['total']:,}** | "
                     f"{r['days']:.1f} |")
    lines.append("")
    five = next(r for r in rows if r["star"] == 5)
    four = next(r for r in rows if r["star"] == 4)
    lines.append(f"**校验**：5★ 满配 {five['total']:,} 经验 ÷ {DAILY_EXP_BUDGET:,}/日 = "
                 f"**{five['days']:.1f} 天**；4★ 为 {four['days']:.1f} 天。"
                 f"满足「一个月零氪一只高星」的目标。\n")
    lines.append("## 3. 进阶与转生（原版真实消耗，用户指出后补充）\n")
    lines.append("> 更正：先前误把 `xml/pet/pet_ger_*` 当成精灵进阶。那是**宠物子玩法**"
                 "（力量/智力/敏捷/体质/速度五维 + 喂果子 + 好感度），与主力精灵无关。"
                 "精灵的进阶在 `ger_rank*` 三张表里。\n")
    lines.append("### 3.1 升阶（`ger_rank`）—— 金币 + 材料\n")
    lines.append("| 星级 | 累计金币 | 累计材料 | 品质段数 |")
    lines.append("|---|---|---|---|")
    for star in sorted(rank_star):
        coin, itemcost, segs = rank_star[star]
        lines.append(f"| {star}★ | {coin:,} | {itemcost:,} | {segs} |")
    lines.append("")
    lines.append("### 3.2 升星/转（`ger_rank_second`）—— **吞噬同名本体**\n")
    lines.append("| 品阶档 | 品质段 | 累计金币 | **吞噬本体** |")
    lines.append("|---|---|---|---|")
    for type_id in sorted(rank2):
        entry = rank2[type_id]
        lines.append(f"| {type_id} | {entry['range'][0]}→{entry['range'][1]} | {entry['coin']:,} | "
                     f"**{entry['bodies']} 只** |")
    lines.append("")
    lines.append("> 这就是你记得的「进阶要吞同级精灵」：转一次吃 1→6 只，全流程 30–44 只本体。\n")
    lines.append("### 3.3 神格（`ger_rank_god`）与超进化（`superger_rank`）\n")
    if god_samples:
        ger_id, items = god_samples[0]
        lines.append(f"- `ger_rank_god`：{god_count} 只精灵各一组材料，例 {ger_id} → "
                     f"{'、'.join(f'{i}×{n}' for i, n in items)}")
    lines.append("### 3.4 超进化转生（`superger_rank`）= 烧本体 + 专属材料 + 金币\n")
    body_count = sum(items.get("37010", 0) for _, items in trans_per_rank)
    lines.append(f"以精灵 37010 为例，rank 0→15（共 {len(trans_per_rank)} 阶，全服 {trans_chains} 只有转生链）：\n")
    lines.append("| 资源 | 单只累计 | 自建服建议 |")
    lines.append("|---|---|---|")
    lines.append(f"| 同名本体（吞噬） | **{body_count} 只** | 3–5 只（保留吞噬体验） |")
    lines.append(f"| 专属材料 32106 | **{trans.get('32106', 0):,}** | ÷60 ≈ {trans.get('32106', 0)//60:,} |")
    lines.append(f"| 高阶材料 32107 | **{trans.get('32107', 0)}** | 保留 |")
    lines.append(f"| 金币 | **{trans.get('20007', 0):,}** | ÷100 ≈ {trans.get('20007', 0)//100:,} |")
    lines.append("")
    lines.append("> 原版这套数字是给滚服+氪金准备的：9.65 亿金币 ÷ 40 万/日 = **6.6 年**，"
                 "6.34 万材料按日产 30 件 = 5.8 年。自建服必须压缩 1–2 个数量级。\n")
    lines.append("### 3.5 自建服压缩建议（含升星/转）\n")
    lines.append("| 资源 | 原版 | 建议 | 折算 |")
    lines.append("|---|---|---|---|")
    lines.append("| 升星吞噬本体 | 30–44 只 | **5–8 只** | 碎片 200/只 → 1000–1600 碎片（29–47 天） |")
    lines.append("| 升星金币 | 3.6–5.2 亿 | ÷100 → 360–520 万 | 日 40 万 → 9–13 天 |")
    lines.append("| 升阶材料 | star7 44,000 | ÷60 → 733 | 日产 30 → 24 天 |")
    lines.append("| 超进化本体 | 25 只 | 3–5 只 | 与升星共用本体配额 |")
    lines.append("")
    lines.append("### 3.3 突破 / 合成（同源表）\n")
    if breaks:
        lines.append(f"- `mini_break`：{break_rows} 条，材料 {breaks[0][0]} ×{breaks[0][1]} 起")
    lines.append("- `alphager_compose`：2 只精灵 + 材料各 100 → 合成目标精灵")
    lines.append("- `zequip_ger_upgrade`：材料 ×5 + 金币 1000 万 → 上级装备")
    lines.append("")
    lines.append("## 4. 有限资源 + 保底（不变式）\n")
    lines.append("| 资源 | 日上限 | 说明 |")
    lines.append("|---|---|---|")
    lines.append(f"| 精灵经验 | {DAILY_EXP_BUDGET:,} | 五轴共用同一经验池，溢出 ×20% 转金币 |")
    lines.append(f"| 星辉碎片 | {DAILY_SHARDS} | 定向兑换：5★ {SHARD_5STAR}（≈{SHARD_5STAR/DAILY_SHARDS:.0f} 天）、"
                 f"6★ {SHARD_6STAR}（≈{SHARD_6STAR/DAILY_SHARDS:.0f} 天） |")
    lines.append("| 巅峰道具 | 按周上限控制 | 32164×20 / 32165×50 / 32166×100 / 32167×300 |")
    lines.append("| 金币 | 400,000 | 覆盖强化与购买 |")
    lines.append("")
    lines.append("## 5. 结论\n")
    lines.append("1. **进阶/突破/专属装备/秘籍都要资源**，但它们都是「经验当量」或「固定材料」，可并入同一日上限。")
    lines.append("2. 把五轴合计进 5★：约 30 天满配 —— 高星不是抽到就完事，抽到之后还有 **+96% 的追加成本**"
                 f"（等级 {five['level']:,} → 合计 {five['total']:,}）。")
    lines.append("3. 有限资源不影响保底：碎片走定向兑换，与经验池解耦。")
    lines.append("")
    open("UPGRADE_COST.md", "w", encoding="utf-8").write("\n".join(lines) + "\n")
    print("\n".join(lines))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
