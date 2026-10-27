#!/usr/bin/env python3
"""Point the shipped client at a self-hosted server by patching libgame.so.

The client keeps every backend URL as a NUL-terminated string in `.rodata`, e.g.
`http://pmcheck.crimoon.net:11010/`. Those strings are still plaintext in the
APK (only the DEX is packed), so the endpoints can be rewritten in place as long
as the replacement is not longer than the original -- the remaining bytes are
zeroed, which keeps the following strings intact because each one is separately
NUL-terminated.

Ports are preserved on purpose: the client distinguishes the account/config
service (11010), the game service (12380) and the resource CDN (80) by port, and
the server side keys off the same split.

Usage:
  python3 tools/patch_client.py --host 10.0.2.2
  python3 tools/patch_client.py --host 192.168.1.20 --so out/libgame.so
  python3 tools/patch_client.py --host 10.0.2.2 --push
"""
import argparse
import os
import re
import shutil
import subprocess
import sys

# Original endpoint -> (path suffix after the port, default port)
ENDPOINTS = [
    ("pmcheck.crimoon.net", 11010, "/"),
    ("pmcheck.crimoon.net", 11010, "/notice?type=1"),
    ("pmcheck.crimoon.net", 11010, "/notice?type=2"),
    ("pmcheck.crimoon.net", 11010, "/notice?type=4"),
    ("pmhlcheck.crimoon.net", 11010, "/"),
    ("pmhlcheck.crimoon.net", 11010, "/notice?type=1"),
    ("pm101.crimoon.net", 12380, "/"),
    ("pmapp140.crimoon.net", 12380, "/"),
    ("pmhllogin.crimoon.net", 12380, "/"),
    ("pmzf.crimoon.net", 12380, "/"),
    ("pmpay.crimoon.net", 0, ""),
    ("pmzfpay.crimoon.net", 0, ""),
    ("pmdownload.crimoon.net", 0, "/pm/chn/"),
    ("pmdownload.crimoon.net", 0, "/pm/chnzf/"),
    ("pmdownload.crimoon.net", 0, "/pm/chnhl/"),
    ("pmdownload.crimoon.net", 0, "/pm/chnapp/"),
    ("120.132.60.123", 0, ""),
]

DEFAULT_APK = os.path.expanduser(
    "~/pi-cwd/20261023/pkq/reverse/rxjlw_971_quickgame.apk")
SO_IN_APK = "lib/arm64-v8a/libgame.so"
# Recommended install location on a rooted device/emulator.
DEVICE_LIB_DIR = "/data/app"


def build_replacements(host: str) -> list[tuple[str, str]]:
    """Map each original URL string onto its replacement, longest first."""
    pairs = []
    for hostname, port, suffix in ENDPOINTS:
        original = f"http://{hostname}" + (f":{port}" if port else "") + suffix
        replacement = f"http://{host}" + (f":{port}" if port else "") + suffix
        pairs.append((original, replacement))
    return sorted(pairs, key=lambda pair: -len(pair[0]))


def extract_so(apk: str, out_path: str) -> None:
    os.makedirs(os.path.dirname(out_path) or ".", exist_ok=True)
    with zipfile_open(apk) as archive:
        with archive.open(SO_IN_APK) as source, open(out_path, "wb") as target:
            shutil.copyfileobj(source, target)


def zipfile_open(apk: str):
    import zipfile
    return zipfile.ZipFile(apk)


def patch(blob: bytearray, host: str) -> list[tuple[str, str, int]]:
    """Rewrite every known endpoint in place. Returns (original, replacement, count)."""
    report = []
    for original, replacement in build_replacements(host):
        if len(replacement) > len(original):
            raise SystemExit(
                f"replacement too long: {original!r} ({len(original)}) -> "
                f"{replacement!r} ({len(replacement)}); pick a shorter --host")
        needle = original.encode()
        positions = [m.start() for m in re.finditer(re.escape(needle), bytes(blob))]
        for pos in positions:
            blob[pos:pos + len(replacement)] = replacement.encode()
            blob[pos + len(replacement):pos + len(needle)] = b"\x00" * (
                len(needle) - len(replacement))
        if positions:
            report.append((original, replacement, len(positions)))
    return report


def device_lib_path(package: str) -> str | None:
    result = subprocess.run(["adb", "shell", "pm", "path", package],
                            capture_output=True, text=True)
    line = result.stdout.strip().splitlines()
    if not line or not line[0].startswith("package:"):
        return None
    # `pm path` reports .../base.apk; the native libraries live beside it.
    code_dir = line[0][len("package:"):].strip()
    if code_dir.endswith("/base.apk"):
        code_dir = code_dir[: -len("/base.apk")]
    if not code_dir.startswith("/data/app/"):
        return None  # only the root-installed copy is writable
    return f"{code_dir}/lib/arm64/libgame.so"


def push(patched: str, package: str) -> int:
    subprocess.run(["adb", "shell", "am", "force-stop", package], check=False)
    target = device_lib_path(package)
    if target is None:
        print("cannot resolve a writable lib path; install the base.apk (not a split) first")
        return 1
    print(f"[patch] pushing to {target}")
    subprocess.run(["adb", "push", patched, target], check=True)
    subprocess.run(["adb", "shell", "chown", "system:system", target], check=False)
    subprocess.run(["adb", "shell", "chmod", "0644", target], check=False)
    subprocess.run(["adb", "shell", "restorecon", target], check=False)
    return 0


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--apk", default=DEFAULT_APK)
    parser.add_argument("--so", default=None, help="patch this .so instead of extracting")
    parser.add_argument("--out", default="build/libgame_patched.so")
    parser.add_argument("--host", required=True, help="server address the client should use")
    parser.add_argument("--push", action="store_true", help="also install onto the device")
    parser.add_argument("--package", default="net.crimoon.pm.quickgame")
    args = parser.parse_args()

    if args.so:
        blob = bytearray(open(args.so, "rb").read())
    else:
        print(f"[patch] extracting {SO_IN_APK} from {args.apk}")
        extract_so(args.apk, args.out)
        blob = bytearray(open(args.out, "rb").read())

    report = patch(blob, args.host)
    if not report:
        print("no known endpoints found -- wrong .so?")
        return 1

    os.makedirs(os.path.dirname(args.out) or ".", exist_ok=True)
    with open(args.out, "wb") as handle:
        handle.write(blob)

    width = max(len(original) for original, _, _ in report)
    for original, replacement, count in report:
        print(f"  {original:<{width}}  ->  {replacement:<{width}}  x{count}")
    print(f"[patch] wrote {args.out} ({len(blob)} bytes)")

    if args.push:
        return push(args.out, args.package)
    return 0


if __name__ == "__main__":
    sys.exit(main())
