#!/usr/bin/env python3
"""Acceptance check for M7: world-boss state survives a restart.

What the check owns:
  1. start the server on a throwaway db, log a fresh account in, hit the boss once
     and claim the reward (gold grows by kNanmRewardGold);
  2. stop the server, start it again on the same db;
  3. log the same account back in and require:
       - gold is exactly what phase 1 left (the role row was saved),
       - the leaderboard still reports the same accumulated damage (0x3084),
       - 0x307D still lists the role (report is not empty),
       - a second claim answers status 1 with zero icons and no gold change
         (the claim flag is persisted instead of living in a process-local set),
       - the season end time did not move (it used to be rebuilt as now + an hour
         on every start);
  4. a second account fights last, then another restart: the report must still
     put that account on the 最后一击 row instead of falling back to the caller;
  5. a restart with PKQ_NANM_RESET=1 rolls the season: the board is empty and the
     next end time is a fresh hour,
  6. a v1 database (built here with the pre-migration DDL) upgrades in place:
     user_version climbs to the binary's version, the role row survives and a
     login still reads the stored gold,
  7. energy regenerates from role.energy_updated_at while the server is down:
     a three hour rewind pays 30 points (360s each) and a long rewind is capped.

Usage: python3 tools/persistence_check.py [--port 12387] [--db /tmp/pkq-persist.db]
"""
import argparse
import os
import signal
import sqlite3
import socket
import struct
import subprocess
import sys
import time

from vertical_slice import (Client, CMD_BATTLE_CHALLENGE, CMD_BATTLE_PROGRESS,
                            CMD_ITEM_BAG, CMD_LOGIN, CMD_NANM_FIGHT, CMD_NANM_GET_REWARD,
                            CMD_NANM_LAST_INFO, CMD_NANM_LAST_INFO_WIN, CMD_NANM_OPEN,
                            CMD_ITEM_USE, CMD_VERSION, EXP_POTION, Reader, battle_progress,
                            read_gold, role_snapshot, STAGE_ID)

REWARD = 5000
# Must track kSchemaVersion in src/repository.cpp: phase 6 asserts that a v1
# database ends up stamped with exactly this.
SCHEMA_VERSION = 4


def wait_for_port(port: int, timeout: float = 10.0) -> bool:
    deadline = time.time() + timeout
    while time.time() < deadline:
        try:
            with socket.create_connection(("127.0.0.1", port), timeout=0.5):
                return True
        except OSError:
            time.sleep(0.1)
    return False


class Server:
    def __init__(self, binary: str, port: int, db: str):
        self.binary = binary
        self.port = port
        self.db = db
        self.proc: subprocess.Popen | None = None

    def start(self, env: dict[str, str] | None = None) -> None:
        full_env = dict(os.environ)
        full_env.update(env or {})
        self.proc = subprocess.Popen(
            [self.binary, "--port", str(self.port), "--http-ports", str(self.port + 100),
             "--advertise-ip", "127.0.0.1", "--db", self.db],
            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, env=full_env)
        if not wait_for_port(self.port):
            raise RuntimeError(f"server did not listen on {self.port}")

    def kill(self) -> None:
        """SIGKILL: no shutdown hooks, no autosave, only what the handler wrote."""
        if self.proc is None:
            return
        self.proc.kill()
        self.proc.wait(timeout=10)
        self.proc = None

    def stop(self) -> None:
        if self.proc is None:
            return
        self.proc.send_signal(signal.SIGTERM)
        try:
            self.proc.wait(timeout=10)
        except subprocess.TimeoutExpired:
            self.proc.kill()
            self.proc.wait(timeout=10)
        self.proc = None


def login(port: int, account: str) -> Client:
    client = Client(port)
    client.call(CMD_VERSION)
    raw = account.encode()
    client.call(CMD_LOGIN, struct.pack(">H", len(raw)) + raw)
    return client


def damage_of(client: Client) -> int:
    client.pushes.clear()
    client.call(CMD_NANM_OPEN)
    client.call(CMD_BATTLE_PROGRESS)  # flush the pushes cs_nanm_open queued
    sync = next((p for p in client.pushes if p.cmd == 0x3084), None)
    return Reader(sync.payload).u64() if sync is not None else 0


def season_end(client: Client) -> int:
    """Read the season end time out of the sc_nanm_open (0x3072) reply."""
    reply = Reader(client.call(CMD_NANM_OPEN).payload)
    reply.u8()   # state
    reply.u32()  # boss ger type
    reply.u64()  # boss max hp
    reply.u16()  # boss level
    reply.u8(); reply.u16(); reply.u8()
    return reply.u32()


def bag_items(client: Client) -> list[tuple[int, int]]:
    r = Reader(client.call(CMD_ITEM_BAG).payload)
    r.u16(); r.u16()
    items = []
    for _ in range(r.u16()):
        r.u64()
        item_id = r.u16(); r.u16(); r.u8(); count = r.u32()
        r.u32(); r.u32(); r.u8(); r.u8(); r.u8(); r.u16()
        r.u16(); r.u16(); r.u16(); r.u16(); r.u64()
        items.append((item_id, count))
    return items


# The v1 layout: exactly what the server created before schema versioning
# existed (no energy_updated_at, no user_version stamp). Phase 6 builds a
# database in this shape and expects the binary to upgrade it in place.
LEGACY_SCHEMA = """
CREATE TABLE account(id INTEGER PRIMARY KEY AUTOINCREMENT, name TEXT NOT NULL UNIQUE,
  token TEXT NOT NULL, created_at INTEGER NOT NULL DEFAULT (strftime('%s','now')));
CREATE TABLE role(id INTEGER PRIMARY KEY AUTOINCREMENT, account_id INTEGER NOT NULL,
  name TEXT NOT NULL, level INTEGER NOT NULL DEFAULT 1, exp INTEGER NOT NULL DEFAULT 0,
  gold INTEGER NOT NULL DEFAULT 0, diamond INTEGER NOT NULL DEFAULT 0,
  energy INTEGER NOT NULL DEFAULT 120, highest_stage INTEGER NOT NULL DEFAULT 0);
CREATE TABLE ger(id INTEGER PRIMARY KEY AUTOINCREMENT, role_id INTEGER NOT NULL,
  type_id INTEGER NOT NULL, star INTEGER NOT NULL DEFAULT 0,
  level INTEGER NOT NULL DEFAULT 1, exp INTEGER NOT NULL DEFAULT 0);
CREATE TABLE item(id INTEGER PRIMARY KEY AUTOINCREMENT, role_id INTEGER NOT NULL,
  item_id INTEGER NOT NULL, count INTEGER NOT NULL DEFAULT 0, UNIQUE(role_id, item_id));
CREATE TABLE battle_log(id INTEGER PRIMARY KEY AUTOINCREMENT, role_id INTEGER NOT NULL,
  stage_id INTEGER NOT NULL, seed INTEGER NOT NULL, win INTEGER NOT NULL,
  created_at INTEGER NOT NULL DEFAULT (strftime('%s','now')));
CREATE TABLE world_boss(role_id INTEGER PRIMARY KEY, name TEXT NOT NULL,
  damage INTEGER NOT NULL DEFAULT 0, claimed INTEGER NOT NULL DEFAULT 0);
CREATE TABLE world_boss_season(id INTEGER PRIMARY KEY CHECK(id = 1),
  end_time INTEGER NOT NULL, last_hitter_role_id INTEGER NOT NULL DEFAULT 0);
"""


def report_rows(client: Client) -> list[tuple[str, int]]:
    last = client.call(CMD_NANM_LAST_INFO)
    if last.cmd != CMD_NANM_LAST_INFO_WIN:
        return []
    r = Reader(last.payload)
    r.u16(); r.u32(); r.u64()
    rows = [(r.string(), r.u64()) for _ in range(r.u16())]
    return rows


def stage_clear_row(db: str, account: str, stage_id: int) -> tuple[int, int] | None:
    """The persisted star rating, read straight out of the database."""
    con = sqlite3.connect(db)
    try:
        return con.execute(
            "SELECT s.stars, s.best_rounds FROM stage_clear s "
            "JOIN role r ON r.id = s.role_id WHERE r.name = ? AND s.stage_id = ?",
            (account, stage_id)).fetchone()
    finally:
        con.close()


def claim(client: Client) -> tuple[int, int, int]:
    r = Reader(client.call(CMD_NANM_GET_REWARD).payload)
    status, icons = r.u8(), r.u16()
    return status, icons, read_gold(client)


def step(name: str, ok: bool, detail: str = "") -> bool:
    print(f"  [{'PASS' if ok else 'FAIL'}] {name}{(' — ' + detail) if detail else ''}")
    return ok


# Port 12381 is the demo server the phone talks to; its database carries the
# curated state. This script creates and deletes roles, so it must never run there.
LIVE_PORT = 12381


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--port", type=int, default=12387)
    parser.add_argument("--db", default="/tmp/pkq-persist.db")
    parser.add_argument("--binary",
                        default=os.path.join(os.path.dirname(os.path.dirname(
                            os.path.abspath(__file__))), "build", "pkq-server"))
    parser.add_argument("--account", default=None)
    args = parser.parse_args()
    if int(args.port) == LIVE_PORT:
        parser.error(f"refusing to run against port {LIVE_PORT} (the phone's server)")

    if os.path.exists(args.db):
        os.remove(args.db)
    account = args.account or f"persist{int(time.time()) % 100000}"
    server = Server(args.binary, args.port, args.db)
    failures = 0
    try:
        print(f"phase 1: fight + claim as {account}")
        server.start()
        client = login(args.port, account)
        client.call(CMD_NANM_FIGHT)
        damage_1 = damage_of(client)
        end_1 = season_end(client)
        gold_before = read_gold(client)
        status_1, icons_1, gold_after = claim(client)
        rows_1 = report_rows(client)
        client.close()
        # The damage is the battle engine's output, so the check only pins that
        # it is non-zero and that every frame reports the same value.
        failures += not step("cs_nanm_fight recorded damage", damage_1 > 0,
                             f"damage={damage_1}")
        failures += not step("first claim pays the reward",
                             status_1 == 1 and icons_1 == 1 and gold_after - gold_before == REWARD,
                             f"status={status_1} icons={icons_1} "
                             f"gold {gold_before} -> {gold_after}")
        failures += not step("report lists the fighter",
                             len(rows_1) == 1 and rows_1[0][1] == damage_1, f"rows={rows_1}")

        server.stop()
        print("phase 2: restart on the same db")
        server.start()
        client = login(args.port, account)
        gold_restored = read_gold(client)
        damage_2 = damage_of(client)
        end_2 = season_end(client)
        rows_2 = report_rows(client)
        status_2, icons_2, gold_2 = claim(client)
        client.close()
        failures += not step("role gold survived the restart", gold_restored == gold_after,
                             f"gold {gold_after} -> {gold_restored}")
        failures += not step("leaderboard survived the restart", damage_2 == damage_1,
                             f"damage {damage_1} -> {damage_2}")
        failures += not step("report still lists the fighter", rows_2 == rows_1,
                             f"rows={rows_2}")
        failures += not step("second claim is refused after the restart",
                             status_2 == 1 and icons_2 == 0 and gold_2 == gold_restored,
                             f"status={status_2} icons={icons_2} "
                             f"gold {gold_restored} -> {gold_2}")
        failures += not step("season end time survived the restart", end_2 == end_1,
                             f"end {end_1} -> {end_2}")

        print("phase 3: a second role takes 最后一击, then a restart")
        rival = account + "_b"
        client = login(args.port, account)
        client.call(CMD_NANM_FIGHT)      # the owner fights again, damage grows
        rival_client = login(args.port, rival)
        rival_client.call(CMD_NANM_FIGHT)  # ... and then the rival fights last
        rival_client.close()
        rows_before = report_rows(client)
        client.close()
        server.stop()
        server.start()
        client = login(args.port, account)
        rows_after = report_rows(client)
        end_3 = season_end(client)
        client.close()
        failures += not step("最后一击 is the role that fought last",
                             len(rows_before) == 2 and rows_before[0][0] == rival,
                             f"rows={rows_before}")
        failures += not step("最后一击 survived the restart", rows_after == rows_before,
                             f"rows {rows_before} -> {rows_after}")
        failures += not step("third restart kept the season end time", end_3 == end_1,
                             f"end {end_1} -> {end_3}")

        print("phase 4: PKQ_NANM_RESET=1 rolls the season")
        server.stop()
        server.start({"PKQ_NANM_RESET": "1"})
        client = login(args.port, account)
        rows_reset = report_rows(client)
        end_4 = season_end(client)
        gold_reset = read_gold(client)
        client.close()
        failures += not step("rollover clears the board", rows_reset == [], f"rows={rows_reset}")
        # A rollover rebuilds the deadline from the wall clock, so comparing it
        # with now is what proves the season really restarted.
        failures += not step("rollover starts a new hour",
                             abs(end_4 - (time.time() + 3600)) <= 10,
                             f"end {end_1} -> {end_4} now={int(time.time())}")
        failures += not step("rollover keeps gold", gold_reset == gold_2,
                             f"gold {gold_2} -> {gold_reset}")

        print("phase 5: bag, energy and stage progress survive a restart")
        server.stop()
        server.start()
        client = login(args.port, account)
        before = role_snapshot(client)
        bag_before = bag_items(client)
        # Clear one stage: that costs energy and advances the highest stage, so a
        # single fight moves three of the fields M7 has to keep.
        win = Reader(client.call(CMD_BATTLE_CHALLENGE,
                                 struct.pack(">I", STAGE_ID)).payload).u8()
        after_fight = role_snapshot(client)
        bag_after_fight = bag_items(client)
        # The rating lands in stage_clear and in the perfect list of the next
        # sc_battle_progress (the chapter is full-star, so it appears there).
        clear_after_fight = stage_clear_row(args.db, account, STAGE_ID)
        progress_after_fight = battle_progress(client)
        client.close()
        failures += not step("a cleared stage costs energy and advances progress",
                             win == 0 and after_fight["energy"] == before["energy"] - 6
                             and after_fight["stage"] >= 1,
                             f"win={win} energy {before['energy']} -> "
                             f"{after_fight['energy']} stage {before['stage']} -> "
                             f"{after_fight['stage']}")
        failures += not step("the clear earned 1-3 stars and they were saved",
                             clear_after_fight is not None
                             and 1 <= clear_after_fight[0] <= 3
                             and clear_after_fight[1] >= 1,
                             f"stage_clear={clear_after_fight}")
        failures += not step("a full-star chapter is in the perfect list",
                             clear_after_fight is not None
                             and (progress_after_fight[1] == [STAGE_ID])
                             == (clear_after_fight[0] == 3),
                             f"stars={clear_after_fight and clear_after_fight[0]} "
                             f"perfect={progress_after_fight[1]}")
        server.stop()
        server.start()
        client = login(args.port, account)
        stored = role_snapshot(client)
        bag_stored = bag_items(client)
        progress_stored = battle_progress(client)
        clear_stored = stage_clear_row(args.db, account, STAGE_ID)
        client.close()
        failures += not step("stars survived the restart",
                             clear_stored == clear_after_fight
                             and progress_stored[1] == progress_after_fight[1]
                             and progress_stored[2] == progress_after_fight[2],
                             f"stage_clear {clear_after_fight} -> {clear_stored} "
                             f"perfect {progress_after_fight[1]} -> {progress_stored[1]}")
        failures += not step("energy survived the restart",
                             stored["energy"] == after_fight["energy"],
                             f"energy {after_fight['energy']} -> {stored['energy']}")
        failures += not step("highest stage survived the restart",
                             stored["stage"] == after_fight["stage"],
                             f"stage {after_fight['stage']} -> {stored['stage']}")
        failures += not step("bag survived the restart", bag_stored == bag_after_fight,
                             f"items {bag_after_fight} -> {bag_stored}")

        print("phase 6: a v1 database migrates in place")
        legacy_path = args.db + ".legacy"
        if os.path.exists(legacy_path):
            os.remove(legacy_path)
        con = sqlite3.connect(legacy_path)
        con.executescript(LEGACY_SCHEMA)
        con.execute("INSERT INTO account(name, token) VALUES('legacyacc', 'tok')")
        con.execute("INSERT INTO role(account_id, name, level, gold, energy, highest_stage) "
                    "VALUES(1, '老角色', 7, 1234, 55, 3)")
        con.commit()
        con.close()
        server.stop()
        server.db = legacy_path
        server.start()
        client = login(args.port, "legacyacc")
        legacy_gold = read_gold(client)
        client.close()
        server.stop()
        con = sqlite3.connect(legacy_path)
        version = con.execute("PRAGMA user_version").fetchone()[0]
        row = con.execute("SELECT name, level, gold, energy, highest_stage, "
                          "energy_updated_at FROM role").fetchone()
        con.close()
        os.remove(legacy_path)
        server.db = args.db
        failures += not step("legacy database lands on the current schema version",
                             version == SCHEMA_VERSION, f"user_version={version}")
        failures += not step("migration keeps the role row",
                             row == ("老角色", 7, 1234, 55, 3, 0), f"row={row}")
        failures += not step("login after migration reads the stored gold",
                             legacy_gold == 1234, f"gold={legacy_gold}")

        print("phase 7: offline energy regenerates from the wall clock")
        # The server is down here: the whole point is that the clock column
        # answers for the time the process did not run.
        con = sqlite3.connect(args.db)
        con.execute("UPDATE role SET energy=10, "
                    "energy_updated_at=strftime('%s','now')-10800")  # 3h earlier
        con.commit()
        con.close()
        server.start()
        client = login(args.port, account)
        three_hours = role_snapshot(client)["energy"]
        client.close()
        failures += not step("three offline hours refill 30 energy (360s each)",
                             three_hours == 40, f"energy={three_hours} want=40")
        server.stop()
        con = sqlite3.connect(args.db)
        con.execute("UPDATE role SET energy=5, "
                    "energy_updated_at=strftime('%s','now')-100*3600")  # way back
        con.commit()
        con.close()
        server.start()
        client = login(args.port, account)
        capped = role_snapshot(client)["energy"]
        client.close()
        failures += not step("regeneration caps at the energy cap",
                             capped == 120, f"energy={capped} want=120")

        print("phase 8: a request's effect outlives SIGKILL")
        client = login(args.port, account)
        before = role_snapshot(client)
        bag_before = bag_items(client)
        clear_before = stage_clear_row(args.db, account, STAGE_ID)
        # Two different handlers, both of which used to lean on the autosave:
        # cs_item_use (bag + spirit exp) and cs_battle_challenge (energy + stage).
        used = Reader(client.call(CMD_ITEM_USE,
                                  struct.pack(">IIQ", EXP_POTION, 1, 0)).payload).u8()
        # Phase 5 already put the highest stage at 1, so re-clearing STAGE_ID only
        # pays out again: energy and exp move, the stage number does not.
        fight_code = Reader(client.call(CMD_BATTLE_CHALLENGE,
                                        struct.pack(">I", STAGE_ID)).payload).u8()
        after = role_snapshot(client)
        bag_after = bag_items(client)
        clear_after = stage_clear_row(args.db, account, STAGE_ID)
        server.kill()
        server.start()
        client = login(args.port, account)
        stored = role_snapshot(client)
        bag_stored = bag_items(client)
        client.close()
        failures += not step("the potion was consumed and the stage was cleared",
                             used == 0 and fight_code == 0
                             and after["energy"] == before["energy"] - 6
                             and after["stage"] >= before["stage"],
                             f"used={used} fight={fight_code} "
                             f"energy {before['energy']} -> {after['energy']} "
                             f"stage {before['stage']} -> {after['stage']}")
        failures += not step("SIGKILL keeps the bag (cs_item_use saved)",
                             bag_stored != bag_before
                             and dict(bag_stored).get(EXP_POTION, 0) ==
                             dict(bag_before).get(EXP_POTION, 0) - 1,
                             f"items {bag_before} -> {bag_stored}")
        failures += not step("SIGKILL keeps energy and stage (cs_battle_challenge saved)",
                             stored["energy"] == after["energy"]
                             and stored["stage"] == after["stage"]
                             and stored["exp"] == after["exp"],
                             f"energy {after['energy']}->{stored['energy']} "
                             f"stage {after['stage']}->{stored['stage']} "
                             f"exp {after['exp']}->{stored['exp']}")
        failures += not step("a replay keeps the best star rating",
                             clear_after == clear_before,
                             f"stage_clear {clear_before} -> {clear_after}")

        print("phase 9: the season parameters come from the database")
        server.stop()
        con = sqlite3.connect(args.db)
        con.execute("UPDATE world_boss_season SET max_hp=2000000, boss_level=20, "
                    "reward_gold=7000")
        con.commit()
        con.close()
        server.start()
        edited = account + "_c"
        client = login(args.port, edited)
        panel = Reader(client.call(CMD_NANM_OPEN).payload)
        panel.u8()
        boss_type = panel.u32()
        max_hp = panel.u64()
        boss_level = panel.u16()
        client.call(CMD_NANM_FIGHT)
        gold_before = read_gold(client)
        status, icons, gold_after = claim(client)
        client.close()
        failures += not step("the panel reads max_hp / level from the season row",
                             max_hp == 2000000 and boss_level == 20 and boss_type == 5020,
                             f"type={boss_type} maxHp={max_hp} level={boss_level}")
        failures += not step("the claim pays the configured reward",
                             status == 1 and icons == 1 and gold_after - gold_before == 7000,
                             f"status={status} icons={icons} "
                             f"gold {gold_before} -> {gold_after}")
    finally:
        server.stop()

    print(f"\n{'ALL CHECKS PASSED' if failures == 0 else str(failures) + ' CHECK(S) FAILED'}")
    return 0 if failures == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main())
