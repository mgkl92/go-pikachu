#!/usr/bin/env python3
"""Create the throw-away M46b-4 database and seed the 6+6 regression roster.

Starts the server once on a high port against a fresh DB, logs in the client's
patched account (`vsh11106`) to materialise the account/role, stops it, then
writes six player spirits and places them in formation slots 1..6.  The first
four are starter ids because the client's entrance scene requires them; the
frame fixture itself carries the full 2010..2060 / 3010..3060 roster and enemy
spirits are encoded directly in the fixture frame.

Usage:
  python3 tools/m46b4_prepare.py --port 12393 \\
      --db /tmp/pkq_m46b4_dev.db --binary build/pkq-server
"""
import argparse
import os
import sqlite3
import struct
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import m46b4_fixture

ACCOUNT = "vsh11106"
# The entrance scene derives its first-ger pick spine from cs_gather_get_list
# kind 1 and requires the first fielded spirit to be one of the four starter
# ids (its fallback text points at a spine path the APK does not ship).
PLAYER_TYPES = [5130, 5120, 5020, 5100, 2010, 2020]


def wait_port(port: int, timeout: float = 15.0) -> bool:
    import socket
    deadline = time.time() + timeout
    while time.time() < deadline:
        try:
            with socket.create_connection(("127.0.0.1", port), timeout=0.5):
                return True
        except OSError:
            time.sleep(0.1)
    return False


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--port", type=int, default=12393)
    parser.add_argument("--db", default="/tmp/pkq_m46b4_dev.db")
    parser.add_argument("--binary", default="build/pkq-server")
    parser.add_argument("--account", default=ACCOUNT)
    args = parser.parse_args()

    for suffix in ("", "-wal", "-shm"):
        try:
            os.remove(args.db + suffix)
        except FileNotFoundError:
            pass

    env = dict(os.environ)
    env["PKQ_TEAM_BATTLE"] = "1"
    server = subprocess.Popen(
        [args.binary, "--port", str(args.port),
         "--http-ports", f"{args.port + 1000},{args.port + 2000}",
         "--advertise-ip", "127.0.0.1", "--db", args.db],
        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, env=env)
    try:
        if not wait_port(args.port):
            print("server did not listen", file=sys.stderr)
            return 1
        import vertical_slice as vs
        client = vs.Client(args.port)
        client.call(vs.CMD_VERSION)
        raw = args.account.encode()
        client.call(vs.CMD_LOGIN, struct.pack(">H", len(raw)) + raw)
        client.close()
    finally:
        server.terminate()
        try:
            server.wait(timeout=10)
        except subprocess.TimeoutExpired:
            server.kill()
            server.wait(timeout=10)

    con = sqlite3.connect(args.db)
    role_id, = con.execute(
        "SELECT id FROM role WHERE name=? OR account_id IN "
        "(SELECT id FROM account WHERE name=?) ORDER BY id LIMIT 1",
        (args.account, args.account)).fetchone()
    con.execute(
        "UPDATE role SET level=120, exp=0, gold=500000, diamond=8888, "
        "energy=120, highest_stage=0, guide_state=189, pvp_used=0, "
        "nanm_buff_percent=0, coin_buy_times=0 WHERE id=?",
        (role_id,))
    con.execute("DELETE FROM ger WHERE role_id=?", (role_id,))
    ger_ids = []
    for type_id in PLAYER_TYPES:
        cur = con.execute(
            "INSERT INTO ger(role_id, type_id, star, level, exp) "
            "VALUES (?, ?, 5, 80, 0)", (role_id, type_id))
        ger_ids.append(cur.lastrowid)
    con.execute("DELETE FROM role_formation WHERE role_id=?", (role_id,))
    for pos in range(1, 9):
        ger_id = ger_ids[pos - 1] if pos <= 6 else 0
        con.execute(
            "INSERT INTO role_formation(role_id, pos, ger_id) VALUES (?,?,?)",
            (role_id, pos, ger_id))
    con.commit()
    rows = con.execute(
        "SELECT pos, ger_id FROM role_formation WHERE role_id=? ORDER BY pos",
        (role_id,)).fetchall()
    gers = con.execute(
        "SELECT id, type_id, star, level FROM ger WHERE role_id=? ORDER BY id",
        (role_id,)).fetchall()
    guide, level = con.execute(
        "SELECT guide_state, level FROM role WHERE id=?", (role_id,)).fetchone()
    con.close()
    assert [r[0] for r in rows] == list(range(1, 9))
    assert [r[1] for r in rows[:6]] == ger_ids and rows[6][1] == 0 and rows[7][1] == 0
    assert [g[1] for g in gers] == PLAYER_TYPES
    print(f"prepared db={args.db} role_id={role_id} account={args.account} "
          f"level={level} guide_state={guide}")
    print(f"formation={[(p, g) for p, g in rows]}")
    print(f"gers={gers}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
