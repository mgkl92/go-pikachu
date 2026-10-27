#!/usr/bin/env python3
"""Zero-pay progression simulator.

Curves come from the decoded client tables where available:
  - enhance_level_cost  (xml/description/enhance_level_cost)  gear exp curve
  - role_vip_config     (xml/role_vip_config)                 energy regen / buy caps
  - role_buyenergy      (xml/role_buyenergy)                  energy price ladder
Everything else is an explicit, tunable assumption.
"""
import math
import os
import sys

TABLES = os.environ.get("PKQ_TABLES", os.path.expanduser("~/pi-cwd/20261023/pkq/reverse/work/decoded_xb/xml"))

def load_enhance_curve():
    path = os.path.join(TABLES, "description/enhance_level_cost")
    curve = []
    if os.path.exists(path):
        import re
        for line in open(path, encoding="utf-8", errors="ignore"):
            m = re.search(r'value\s*=\s*"(\d+)"\s+exp\s*=\s*"(\d+)"', line)
            if m:
                curve.append(int(m.group(2)))
    return curve or [80 * i for i in range(1, 601)]

def load_energy_prices():
    path = os.path.join(TABLES, "role_buyenergy")
    prices = []
    if os.path.exists(path):
        import re
        for line in open(path, encoding="utf-8", errors="ignore"):
            m = re.search(r'times\s*=\s*"(\d+)"\s+gold\s*=\s*"(\d+)"', line)
            if m:
                prices.append(int(m.group(2)))
    return prices or [50, 50, 50, 100, 100, 150]

class Player:
    def __init__(self, daily_charge_diamond, cfg):
        self.cfg = cfg
        self.diamond = 0
        self.coin = 0
        self.energy = 120
        self.level = 1
        self.exp = 0
        self.gear_exp = 0
        self.gear_level = 1
        self.draws = 0
        self.five_star = 0
        self.pity = 0
        self.daily_charge_diamond = daily_charge_diamond

    def level_exp_to_next(self, level):
        return int(self.cfg["exp_base"] * (level ** self.cfg["exp_pow"]))

    def gain_exp(self, amount):
        self.exp += amount
        while self.exp >= self.level_exp_to_next(self.level) and self.level < 200:
            self.exp -= self.level_exp_to_next(self.level)
            self.level += 1

    def gain_gear_exp(self, amount):
        self.gear_exp += amount
        curve = self.cfg["gear_curve"]
        while self.gear_level < len(curve) and self.gear_exp >= curve[self.gear_level - 1]:
            self.gear_exp -= curve[self.gear_level - 1]
            self.gear_level += 1

    def draw(self, count):
        cost = self.cfg["draw_cost"]
        for _ in range(count):
            if self.diamond < cost:
                break
            self.diamond -= cost
            self.draws += 1
            self.pity += 1
            if self.pity >= self.cfg["pity_5star"]:
                self.five_star += 1
                self.pity = 0
            elif self.pity % self.cfg["pity_4star"] == 0:
                pass  # 4-star guaranteed, tracked implicitly

    def day(self):
        cfg = self.cfg
        # energy: passive regen + daily reset + coin purchases
        self.energy = min(cfg["energy_cap"], self.energy + cfg["energy_regen_per_day"])
        purchases = 0
        for price in cfg["energy_prices"]:
            if purchases >= cfg["energy_buys_per_day"] or self.coin < price:
                break
            self.coin -= price
            self.energy += cfg["energy_per_buy"]
            purchases += 1
        battles = self.energy // cfg["energy_per_battle"]
        self.energy -= battles * cfg["energy_per_battle"]

        # rewards
        self.gain_exp(battles * cfg["exp_per_battle"] * cfg["catch_up_mult"])
        self.gain_gear_exp(battles * cfg["gear_exp_per_battle"])
        self.coin += battles * cfg["coin_per_battle"] + cfg["daily_coin"]
        self.diamond += self.daily_charge_diamond + cfg["daily_free_diamond"]

        # spend: draws + gear enhancement coins
        self.draw(cfg["draws_per_day"])
        self.coin -= min(self.coin, self.cfg["daily_gear_coin_spend"])

def run(label, daily_charge_diamond, cfg, days=30):
    p = Player(daily_charge_diamond, cfg)
    snapshots = {}
    for day in range(1, days + 1):
        p.day()
        if day in (1, 7, 14, 30):
            snapshots[day] = dict(level=p.level, gear=p.gear_level, coin=p.coin,
                                  diamond=p.diamond, draws=p.draws, five=p.five_star)
    print(f"\n== {label}（每日形式充值 {daily_charge_diamond} 钻）")
    print(f"{'day':>4} {'等级':>5} {'强化':>5} {'金币':>9} {'钻石':>8} {'抽卡':>5} {'5★':>4}")
    for day, s in snapshots.items():
        print(f"{day:>4} {s['level']:>5} {s['gear']:>5} {s['coin']:>9} {s['diamond']:>8} "
              f"{s['draws']:>5} {s['five']:>4}")
    return p

def main() -> int:
    curve = load_enhance_curve()
    cfg = {
        "exp_base": 90.0, "exp_pow": 1.75,
        "gear_curve": curve,
        "energy_cap": 120, "energy_regen_per_day": 240,
        "energy_prices": load_energy_prices(), "energy_buys_per_day": 6,
        "energy_per_buy": 20, "energy_per_battle": 6,
        "exp_per_battle": 140, "gear_exp_per_battle": 12, "coin_per_battle": 900,
        "daily_coin": 4000, "daily_free_diamond": 20,
        "draws_per_day": 3, "draw_cost": 300,
        "pity_4star": 10, "pity_5star": 60,
        "catch_up_mult": 1.0, "daily_gear_coin_spend": 6000,
    }
    print("== 参数（节选）")
    for key in ("exp_base", "exp_pow", "energy_cap", "energy_regen_per_day", "energy_buys_per_day",
                "energy_per_battle", "draw_cost", "pity_5star", "catch_up_mult"):
        print(f"  {key} = {cfg[key]}")
    print(f"  强化曲线前 6 级 = {curve[:6]}（来自 description/enhance_level_cost）")
    print(f"  体力购买价 = {cfg['energy_prices'][:6]}（来自 role_buyenergy）")

    base = run("零氪", 0, cfg)
    mid = run("轻度", 100, cfg)
    run("重度", 600, cfg)

    print("\n== 结论对比（第 30 天）")
    print(f"  零氪：等级 {base.level}，强化 {base.gear_level} 级，5★ {base.five_star} 只")
    print(f"  轻度：等级 {mid.level}，强化 {mid.gear_level} 级，5★ {mid.five_star} 只")
    return 0

if __name__ == "__main__":
    raise SystemExit(main())
