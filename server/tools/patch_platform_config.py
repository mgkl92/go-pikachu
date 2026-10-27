#!/usr/bin/env python3
"""Flip the client's channel routing table (xml/platform_config.xb).

The table maps "package name -> account type". The 光环 build ships as
`net.crimoon.pm.quickgame` -> `ACCOUNT_TYPE_QUICK`, i.e. every login goes through
the QuickSDK channel, whose servers are the only part of the stack we cannot
emulate. Rows 0/1 are the official builds (`ACCOUNT_TYPE_NORMAL_HD` /
`ACCOUNT_TYPE_NORMAL`) which use the game's own account service on :11010 - the
port this project already serves.

The names have different lengths (`ACCOUNT_TYPE_QUICK` is 18 bytes,
`ACCOUNT_TYPE_NORMAL` is 19), so instead of rewriting a name this moves the
package name onto the official row and clears it from the channel row. One row
grows by exactly as many bytes as the other shrinks, so the file size is
unchanged and the trailing 0xFF terminator stays put.

.xb files are `nibble_swap(byte) ^ 0x1A`, and both operations are involutions, so
the same function decodes and encodes; the round trip is verified before writing.

Usage:
  python3 tools/patch_platform_config.py --in data/platform_config.xb --out data/platform_config_patched.xb
  python3 tools/patch_platform_config.py --package net.crimoon.pm.quickgame --to ACCOUNT_TYPE_NORMAL
"""
import argparse
import sys


# .xb files are stored as nibble_swap(plain) ^ 0xA1, which means the decoder is
# nibble_swap(cipher) ^ 0x1A. The two transforms are not the same function, so
# encode and decode are defined separately and the round trip is checked.
def decode(blob: bytes) -> bytes:
    return bytes((((b << 4) | (b >> 4)) & 0xFF) ^ 0x1A for b in blob)


def encode(blob: bytes) -> bytes:
    return bytes((((b << 4) | (b >> 4)) & 0xFF) ^ 0xA1 for b in blob)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--in", dest="source", default="data/platform_config.xb")
    parser.add_argument("--out", dest="target", default="data/platform_config_patched.xb")
    parser.add_argument("--package", default="net.crimoon.pm.quickgame")
    parser.add_argument("--to", dest="account_type", default="ACCOUNT_TYPE_NORMAL")
    args = parser.parse_args()
    original = open(args.source, "rb").read()
    plain = decode(original)
    if encode(plain) != original:
        print("round trip mismatch -- wrong transform", file=sys.stderr)
        return 1

    # The table ends with a single 0xFF terminator, which is not UTF-8 text.
    trailer = b""
    if plain.endswith(b"\xff"):
        trailer = b"\xff"
        plain = plain[:-1]

    text = plain.decode("utf-8")
    rows = text.split("\r")
    header = rows[0]
    print("[xb] columns:", "\t".join(header.split("\t")))

    patched = 0
    source_index = None
    target_index = None
    for index, row in enumerate(rows):
        fields = row.split("\t")
        if len(fields) < 4:
            continue
        if fields[3] == args.package:
            source_index = index
        if fields[1] == args.account_type and fields[3] == "":
            target_index = index

    if source_index is None:
        print(f"no row for package {args.package}", file=sys.stderr)
        return 1
    if target_index is None:
        print(f"no empty-bundle row named {args.account_type}", file=sys.stderr)
        return 1

    source_fields = rows[source_index].split("\t")
    print(f"[xb] source row {source_fields[0]}: {source_fields[1]} <- {args.package}")
    source_fields[3] = ""
    rows[source_index] = "\t".join(source_fields)

    target_fields = rows[target_index].split("\t")
    print(f"[xb] target row {target_fields[0]}: {target_fields[1]} <- {args.package} "
          f"(srctype={target_fields[2]})")
    target_fields[3] = args.package
    rows[target_index] = "\t".join(target_fields)
    patched = 2

    encoded = encode("\r".join(rows).encode("utf-8") + trailer)
    if len(encoded) != len(original):
        print(f"size changed ({len(original)} -> {len(encoded)}); refusing", file=sys.stderr)
        return 1
    with open(args.target, "wb") as handle:
        handle.write(encoded)
    print(f"[xb] wrote {args.target} ({len(encoded)} bytes, {patched} row(s) touched)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
