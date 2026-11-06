#!/usr/bin/env python3
"""Acceptance check for the first slice of M7: world-boss state survives a restart.

What the check owns:
  1. start the server on a throwaway db, log a fresh account in, hit the boss once
     and claim the reward (gold grows by kNanmRewardGold);
  2. stop the server, start it again on the same db;
  3. log the same account back in and require:
       - gold is exactly what phase 1 left (the role row was saved),
       - the leaderboard still reports the same accumulated damage (0x3084),
       - 0x307D still lists the role (report is not empty),
       - a second claim answers status 1 with zero icons and no gold change
         (the claim flag is persisted instead of living in a process-local set).

Usage: python3 tools/persistence_check.py [--port 12387] [--db /tmp/pkq-persist.db]
"""
import argparse
import os
import signal
import socket
import struct
import subprocess
import sys
import time

from vertical_slice import (Client, CMD_BATTLE_PROGRESS, CMD_LOGIN, CMD_NANM_FIGHT,
                            CMD_NANM_GET_REWARD, CMD_NANM_LAST_INFO,
                            CMD_NANM_LAST_INFO_WIN, CMD_NANM_OPEN, CMD_VERSION, Reader,
                            read_gold)

REWARD = 5000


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

    def start(self) -> None:
        self.proc = subprocess.Popen(
            [self.binary, "--port", str(self.port), "--http-ports", str(self.port + 100),
             "--advertise-ip", "127.0.0.1", "--db", self.db],
            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        if not wait_for_port(self.port):
            raise RuntimeError(f"server did not listen on {self.port}")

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


def report_rows(client: Client) -> list[tuple[str, int]]:
    last = client.call(CMD_NANM_LAST_INFO)
    if last.cmd != CMD_NANM_LAST_INFO_WIN:
        return []
    r = Reader(last.payload)
    r.u16(); r.u32(); r.u64()
    rows = [(r.string(), r.u64()) for _ in range(r.u16())]
    return rows


def claim(client: Client) -> tuple[int, int, int]:
    r = Reader(client.call(CMD_NANM_GET_REWARD).payload)
    status, icons = r.u8(), r.u16()
    return status, icons, read_gold(client)


def step(name: str, ok: bool, detail: str = "") -> bool:
    print(f"  [{'PASS' if ok else 'FAIL'}] {name}{(' — ' + detail) if detail else ''}")
    return ok


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--port", type=int, default=12387)
    parser.add_argument("--db", default="/tmp/pkq-persist.db")
    parser.add_argument("--binary",
                        default=os.path.join(os.path.dirname(os.path.dirname(
                            os.path.abspath(__file__))), "build", "pkq-server"))
    parser.add_argument("--account", default=None)
    args = parser.parse_args()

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
    finally:
        server.stop()

    print(f"\n{'ALL CHECKS PASSED' if failures == 0 else str(failures) + ' CHECK(S) FAILED'}")
    return 0 if failures == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main())
