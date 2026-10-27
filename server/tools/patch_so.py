#!/usr/bin/env python3
"""Point the client at a self-hosted server with small, surgical code patches.

Run this on the output of `patch_client.py` (which rewrites the backend URLs).
Two things are added here:

1. **Server address getters.** The client never obtains a game-server address from
   any reply: `server_list` carries only status/display/id/port, the `/select`
   reply has no callback registered at all, and the reconnect loop therefore keeps
   logging `connect ip:` with an empty string. `SocketClient::getServerIP*()` and
   `getServerPort*()` are 12-byte accessors, so they can simply be replaced with
   functions returning a fixed address - no runtime instrumentation needed.

       getServerIP   / getServerIP6    -> adrp/add/ret pointing at "<host>"
       getServerPort / getServerPort6  -> movz w0, #<port>; ret

   The host literal is written into the NUL padding left behind by the URL patch
   (`patch_client.py` shortens `http://pmdownload.crimoon.net/pm/chnapp/` to
   `http://<host>/pm/chnapp/`, and the leftover bytes are free), so no new
   segment is needed.

2. **JNI workaround** (optional, off by default) - see `EMPTY_STRING_AND_RET`.

Usage:
  python3 tools/patch_client.py --host 127.0.0.1 --out build/libgame_patched.so
  python3 tools/patch_so.py --host 127.0.0.1 --port 12380 --out build/libgame_local.so --push
"""
import argparse
import struct
import sys

# Virtual addresses of the accessors in the shipped libgame.so (`objdump -T`).
SYMBOL_VADDR = {
    # cs_version(): "socket already alive -> skip registering the 12302 handler".
    # The client reaches this with a live socket in our flow, so the version reply
    # is dropped (testResponse finds no callback). NOP the branch to force the
    # register + setServerIP/setServerPort path every time.
    "csVersionSkipRegister": 0x1D068A4,
    "getServerIP": 0x1129EEC,
    "getServerIP6": 0x1129EF8,
    "getServerPort": 0x1129F04,
    "getServerPort6": 0x1129F10,
}

# `http://pmdownload.crimoon.net/pm/chnapp/` (38 bytes) becomes
# `http://<host>/pm/chnapp/`; the tail is free space we can reuse.
# The three `isAlive()` guards in cs_version() that skip the 12302 registration.
CS_VERSION_GUARDS = (0x1D068A4, 0x1D068B0, 0x1D068BC)

PMDOWNLOAD_CHNAPP_VADDR = 0x237002F
PMDOWNLOAD_CHNAPP_SUFFIX = "/pm/chnapp/"

RET = bytes.fromhex("c0035fd6")


def text_mapping(blob: bytes) -> tuple[int, int]:
    """Return (virtual_address, file_offset) of the largest executable segment."""
    if blob[:4] != b"\x7fELF":
        raise SystemExit("not an ELF file")
    if blob[4] != 2:
        raise SystemExit("only 64-bit ELF is supported")
    e_phoff, = struct.unpack_from("<Q", blob, 0x20)
    e_phentsize, e_phnum = struct.unpack_from("<HH", blob, 0x36)
    best = None
    for i in range(e_phnum):
        base = e_phoff + i * e_phentsize
        p_type, p_flags = struct.unpack_from("<II", blob, base)
        if p_type != 1:  # PT_LOAD
            continue
        p_offset, p_vaddr = struct.unpack_from("<QQ", blob, base + 0x08)
        p_filesz, = struct.unpack_from("<Q", blob, base + 0x20)
        if p_flags & 0x1 and (best is None or p_filesz > best[2]):  # PF_X
            best = (p_vaddr, p_offset, p_filesz)
    if best is None:
        raise SystemExit("no executable segment found")
    return best[0], best[1]


def vaddr_to_file(vaddr: int) -> int:
    # For this library the executable segment maps 1:1 (vaddr == file offset);
    # keep the helper so the assumption stays visible in one place.
    return vaddr


def emit_return_pointer(insn_addr: int, target_addr: int) -> bytes:
    """`adrp x0, <page>` / `add x0, x0, #<off>` / `ret`."""
    delta = ((target_addr & ~0xFFF) - (insn_addr & ~0xFFF)) >> 12
    imm = delta & 0x1FFFFF
    immlo = imm & 0x3
    immhi = (imm >> 2) & 0x7FFFF
    adrp = 0x90000000 | (immlo << 29) | (immhi << 5) | 0
    add = 0x91000000 | ((target_addr & 0xFFF) << 10) | 0
    return struct.pack("<III", adrp, add, 0xD65F03C0)


def emit_return_int(value: int) -> bytes:
    """`movz w0, #<value>` / `ret` (value must fit in 16 bits)."""
    if not 0 <= value <= 0xFFFF:
        raise SystemExit(f"port {value} does not fit in movz")
    movz = 0x52800000 | (value << 5) | 0
    return struct.pack("<II", movz, 0xD65F03C0)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--so", default="build/libgame_patched.so")
    parser.add_argument("--out", default="build/libgame_local.so")
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=12380)
    parser.add_argument("--push", action="store_true")
    parser.add_argument("--no-cs-version-patch", action="store_true",
                        help="leave cs_version()'s isAlive branch untouched")
    parser.add_argument("--package", default="net.crimoon.pm.quickgame")
    args = parser.parse_args()

    blob = bytearray(open(args.so, "rb").read())

    # 1) locates the free tail of the shortened chnapp URL for the host literal
    literal_text = args.host.encode() + b"\x00"
    slot_start = PMDOWNLOAD_CHNAPP_VADDR
    used = len(b"http://") + len(args.host) + len(PMDOWNLOAD_CHNAPP_SUFFIX)
    original = len(b"http://pmdownload.crimoon.net/pm/chnapp/")
    free = original - used
    if free < len(literal_text):
        print(f"not enough free space in the URL slot: need {len(literal_text)}, have {free}",
              file=sys.stderr)
        return 1
    literal_addr = slot_start + used
    literal_file = vaddr_to_file(literal_addr)
    blob[literal_file:literal_file + len(literal_text)] = literal_text
    print(f"[patch] host literal {args.host!r} @ {literal_addr:#x}")

    # 2) replace the address accessors
    for name in ("getServerIP", "getServerIP6"):
        addr = SYMBOL_VADDR[name]
        blob[vaddr_to_file(addr):vaddr_to_file(addr) + 12] = emit_return_pointer(addr, literal_addr)
        print(f"[patch] {name} -> adrp/add/ret ({args.host})")
    for name in ("getServerPort", "getServerPort6"):
        addr = SYMBOL_VADDR[name]
        code = emit_return_int(args.port)
        blob[vaddr_to_file(addr):vaddr_to_file(addr) + len(code)] = code
        print(f"[patch] {name} -> movz w0, #{args.port}; ret")

    # Force cs_version() to register the 12302 handler even when the socket is
    # already connected. There are three `isAlive()` guards, one per branch, so
    # all of them become nop.
    if not args.no_cs_version_patch:
        for addr in CS_VERSION_GUARDS:
            original = blob[vaddr_to_file(addr):vaddr_to_file(addr) + 4]
            if (struct.unpack("<I", original)[0] & 0xFF00001F) == 0x35000000:
                blob[vaddr_to_file(addr):vaddr_to_file(addr) + 4] = bytes.fromhex("1f2003d5")
                print(f"[patch] cs_version() isAlive guard @ {addr:#x} -> nop")
            else:
                print(f"[patch] guard @ {addr:#x} bytes differ ({original.hex()}); skipped")

    with open(args.out, "wb") as handle:
        handle.write(blob)
    print(f"[patch] wrote {args.out}")

    if args.push:
        import subprocess
        subprocess.run(["adb", "shell", "am", "force-stop", args.package], check=False)
        result = subprocess.run(["adb", "shell", "pm", "path", args.package],
                                capture_output=True, text=True)
        lines = result.stdout.strip().splitlines()
        if not lines:
            print("package not installed", file=sys.stderr)
            return 1
        code_dir = lines[0][len("package:"):].strip()
        if code_dir.endswith("/base.apk"):
            code_dir = code_dir[: -len("/base.apk")]
        target = f"{code_dir}/lib/arm64/libgame.so"
        subprocess.run(["adb", "push", args.out, target], check=True)
        subprocess.run(["adb", "shell", f"chown system:system {target}; "
                                        f"chmod 0644 {target}; restorecon {target}"], check=False)
        print(f"[patch] installed to {target}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
