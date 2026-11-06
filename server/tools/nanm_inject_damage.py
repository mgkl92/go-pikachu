#!/usr/bin/env python3
"""Add world-boss damage to an existing role from a second session.

The phone client cannot reach the challenge button while it sits on the report
layer, but `nanm_damage_` is keyed by role id, so a test session that logs in as
the same account can run cs_nanm_fight and the phone's next cs_nanm_last_info
gets the 0x307D record.

Usage: python3 tools/nanm_inject_damage.py <port> <account> [fights]
"""
import struct
import sys

from vertical_slice import Client, CMD_LOGIN, CMD_NANM_FIGHT, CMD_VERSION, Reader


def main() -> int:
    port = int(sys.argv[1])
    account = sys.argv[2]
    fights = int(sys.argv[3]) if len(sys.argv) > 3 else 1
    client = Client(port)
    client.call(CMD_VERSION)
    name = account.encode()
    r = Reader(client.call(CMD_LOGIN, struct.pack(">H", len(name)) + name).payload)
    role_id = r.u64()
    for i in range(fights):
        rep = Reader(client.call(CMD_NANM_FIGHT).payload)
        result = rep.u8()
        print(f"fight {i + 1}: role={role_id} result={result}")
    client.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
