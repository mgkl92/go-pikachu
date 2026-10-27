#!/usr/bin/env python3
"""Rewrite a STORED (uncompressed) APK asset in place, without repacking.

The 1.29 GB APK keeps its 1033 `assets/xml/*.xb` tables stored rather than
deflated, so a same-size table can be replaced by writing the bytes and fixing
the two CRC-32 fields (local header + central directory). That avoids rebuilding
a 1.3 GB zip and, more importantly, avoids re-signing: the installed copy under
/data/app can be patched directly on a rooted device, which keeps the original
signature intact for everything the packer might check.

Usage:
  python3 tools/patch_apk_asset.py --apk in.apk --out out.apk \
      --entry assets/xml/platform_config.xb --data data/platform_config_patched.xb
"""
import argparse
import struct
import sys
import zlib

LOCAL_SIG = b"PK\x03\x04"
CENTRAL_SIG = b"PK\x01\x02"
EOCD_SIG = b"PK\x05\x06"


def find_local_offset(blob: bytes, name: bytes) -> tuple[int, int]:
    """Return (data_offset, compressed_size) for a STORED entry."""
    pos = 0
    while True:
        pos = blob.find(LOCAL_SIG, pos)
        if pos < 0:
            raise SystemExit(f"entry {name!r} not found")
        method, = struct.unpack_from("<H", blob, pos + 8)
        crc, csize, usize = struct.unpack_from("<III", blob, pos + 14)
        name_len, extra_len = struct.unpack_from("<HH", blob, pos + 26)
        entry_name = blob[pos + 30:pos + 30 + name_len]
        if entry_name == name:
            if method != 0:
                raise SystemExit(f"{name!r} is deflated (method={method}); cannot patch in place")
            return pos + 30 + name_len + extra_len, csize
        pos += 4


def find_central_offset(blob: bytes, name: bytes) -> int:
    eocd = blob.rfind(EOCD_SIG)
    if eocd < 0:
        raise SystemExit("EOCD not found")
    count, = struct.unpack_from("<H", blob, eocd + 10)
    pos, = struct.unpack_from("<I", blob, eocd + 16)
    for _ in range(count):
        if blob[pos:pos + 4] != CENTRAL_SIG:
            raise SystemExit("corrupt central directory")
        name_len, extra_len, comment_len = struct.unpack_from("<HHH", blob, pos + 28)
        entry_name = blob[pos + 46:pos + 46 + name_len]
        if entry_name == name:
            return pos
        pos += 46 + name_len + extra_len + comment_len
    raise SystemExit(f"{name!r} missing from central directory")


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--apk", required=True)
    parser.add_argument("--out", required=True)
    parser.add_argument("--entry", required=True)
    parser.add_argument("--data", required=True)
    args = parser.parse_args()

    payload = open(args.data, "rb").read()
    with open(args.apk, "rb") as handle:
        blob = bytearray(handle.read())

    name = args.entry.encode()
    data_offset, stored_size = find_local_offset(bytes(blob), name)
    if len(payload) != stored_size:
        print(f"size mismatch: entry holds {stored_size} bytes, replacement has "
              f"{len(payload)}; in-place patching needs equal sizes", file=sys.stderr)
        return 1

    blob[data_offset:data_offset + stored_size] = payload
    crc = zlib.crc32(payload) & 0xFFFFFFFF

    local_start = blob.rfind(LOCAL_SIG, 0, data_offset)
    struct.pack_into("<I", blob, local_start + 14, crc)

    central = find_central_offset(bytes(blob), name)
    struct.pack_into("<I", blob, central + 16, crc)

    with open(args.out, "wb") as handle:
        handle.write(blob)
    print(f"[apk] patched {args.entry} ({stored_size} bytes) crc={crc:#010x} -> {args.out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
