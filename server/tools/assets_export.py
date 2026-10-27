#!/usr/bin/env python3
"""Extract Cocos2d-x textures from the client APK into PNG.

Every texture in this APK is an uncompressed PVR v2 container whose channel
layout is declared by the header bitmasks:

  16 bpp  R=0xF000 G=0x0F00 B=0x00F0 A=0x000F   (RGBA4444, little-endian words)
  32 bpp  R=0x000000FF G=0x0000FF00 B=0x00FF0000 A=0xFF000000  (RGBA8888, byte order)

Both are little-endian in this build; big-endian decoding swaps red/blue and
produces plausible-but-wrong colours (verified against the starter icons).

So decoding is a mask-driven unpack, no PVRTC involved.

Usage:
  python3 tools/assets_export.py <apk> <out_dir> [--filter substr] [--limit N]
"""
import argparse
import os
import struct
import zipfile
import zlib

from PIL import Image

CCZ_MAGIC = b"CCZ!"
PVR_HEADER = "<13I"  # headerLength, height, width, mipmaps, flags, dataLength, bitCount,
                     # redMask, greenMask, blueMask, alphaMask, pvrTag, numSurfaces


def _extract_channel(value, mask, shift_cache):
    if mask == 0:
        return 255
    shift, bits = shift_cache[mask]
    raw = (value & mask) >> shift
    max_value = (1 << bits) - 1
    return raw * 255 // max_value


def _mask_shift(mask):
    shift = 0
    while mask and (mask & 1) == 0:
        mask >>= 1
        shift += 1
    bits = 0
    while mask & 1:
        mask >>= 1
        bits += 1
    return shift, bits


def decode_ccz(blob: bytes) -> Image.Image:
    if blob[:4] != CCZ_MAGIC:
        raise ValueError(f"not a CCZ container: {blob[:4]!r}")
    raw = zlib.decompress(blob[16:])
    (header_len, height, width, _mips, _flags, data_len,
     bit_count, red_mask, green_mask, blue_mask, alpha_mask, tag, _surfs) = struct.unpack_from(PVR_HEADER, raw, 0)
    if tag != int.from_bytes(b"PVR!", "little"):
        raise ValueError(f"unexpected PVR tag: {tag:#x}")

    payload = raw[header_len:header_len + data_len]
    pixels = width * height
    if bit_count == 16 and data_len == pixels * 2:
        words = struct.unpack_from(f"<{pixels}H", payload, 0)  # little-endian words
    elif bit_count == 32 and data_len == pixels * 4:
        words = struct.unpack_from(f"<{pixels}I", payload, 0)  # little-endian
    else:
        raise ValueError(f"unexpected bitCount={bit_count} dataLength={data_len} size={width}x{height}")

    cache = {m: _mask_shift(m) for m in (red_mask, green_mask, blue_mask, alpha_mask) if m}
    out = bytearray(pixels * 4)
    index = 0
    for value in words:
        out[index] = _extract_channel(value, red_mask, cache)
        out[index + 1] = _extract_channel(value, green_mask, cache)
        out[index + 2] = _extract_channel(value, blue_mask, cache)
        out[index + 3] = _extract_channel(value, alpha_mask, cache)
        index += 4
    return Image.frombytes("RGBA", (width, height), bytes(out))


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("apk")
    parser.add_argument("out_dir")
    parser.add_argument("--filter", default="")
    parser.add_argument("--limit", type=int, default=0)
    args = parser.parse_args()

    archive = zipfile.ZipFile(args.apk)
    names = [n for n in archive.namelist() if n.endswith(".pvr.ccz") and args.filter in n]
    if args.limit:
        names = names[: args.limit]

    ok, failed = 0, []
    for name in names:
        try:
            image = decode_ccz(archive.read(name))
        except Exception as exc:  # noqa: BLE001 - keep going, report at the end
            failed.append((name, str(exc)))
            continue
        relative = name[len("assets/"):].replace("/", "__")[:-4] + ".png"
        target = os.path.join(args.out_dir, relative)
        os.makedirs(os.path.dirname(target) or ".", exist_ok=True)
        image.save(target)
        ok += 1

    print(f"converted {ok}/{len(names)} textures -> {args.out_dir}")
    for name, reason in failed[:8]:
        print(f"  FAIL {name}: {reason}")
    if len(failed) > 8:
        print(f"  ... and {len(failed) - 8} more")
    return 0 if not failed else 1


if __name__ == "__main__":
    raise SystemExit(main())
