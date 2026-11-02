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


# goLogin2 (0x1162054) is what the client calls when the player taps "enter game".
# It builds a JNI call into QuickSDK; against a dead backend that path ends with
# `login failed: 请先初始化` and the client exits. TK_SDKManager::login already
# takes the good branch whenever its login layer (this+0x18) is non-null, so we
# jump straight there with a literal account name instead.
CS_VERSION_VADDR = 0x1D0678C
SCENE_LOGIN_ONENTER = 0x1E4E6F8
# 4 KiB-alignment fill inside .text between PM_KarosAirCraftTempleteD0Ev and
# PM_AlubsBoatTempleteD0Ev; 4084 zero bytes we own, safe to turn into a stub.
ONENTER_CAVE = 0x11B8178
JNI_LOGIN_VADDR = 0x111A7B0        # Java_com_crimoon_common_CommonSdkManager_login
JSTRING_TOSTRING = 0x111CDF0       # JavaCppHelper::jstringTostring (member)
JAVACPPHELPER_GET = 0x111CA34      # JavaCppHelper::getInstance
CCDIRECTOR_SHARED = 0x1F35100
CCNODE_GET_CHILD_BY_TAG = 0x1F2B6CC
GO_CHECK_RES = 0x1165AE0
STARTCHECK_PERMISSION = 0x1576D0C
STARTCHECK_PRIVACY = 0x1576DF0
STARTCHECK_INIT = 0x1576E74
STARTCHECK_OVER = 0x1576C4C
STARTCHECK_OVER_SDKCHECK = 0x1576C54
STARTCHECK_OVER_SCENE = 0x1576C6C
STARTCHECK_OVER_NULLGUARD = 0x1576C74
STARTCHECK_TICK = 0x1577094
STARTCHECK_INIT_BRANCH = 0x1576E90
SDK_MANAGER_GET_INSTANCE = 0x1165820
GOLOGIN2_VADDR = 0x1162054
ON_LOGIN_WITH_PATH = 0x1D040F0
ACCOUNT_LITERAL_VADDR = 0x2370091   # 8 NUL bytes right after "setZBURL\0"
ACCOUNT_LITERAL = b"guest\x00"


def build_tick_checkover(insn_addr: int, check_over: int) -> bytes:
    """tick(float) -> frame; bl CheckOver(this); ret."""
    def bl(ins, tgt):
        return 0x94000000 | (((tgt - ins) >> 2) & 0x3FFFFFF)
    words = [
        0xA9BF7BFD,
        0x910003FD,
        bl(insn_addr + 8, check_over),
        0xA8C17BFD,
        0xD65F03C0,
    ]
    return b"".join(struct.pack("<I", w) for w in words)


def build_init_checkover(insn_addr: int, check_over: int) -> bytes:
    """stp frame; bl CheckOver(this); mov w0,#1; ldp; ret."""
    def bl(ins, tgt):
        return 0x94000000 | (((tgt - ins) >> 2) & 0x3FFFFFF)
    words = [
        0xA9BF7BFD,                       # stp x29,x30,[sp,#-0x10]!
        0x910003FD,                       # mov x29,sp
        bl(insn_addr + 8, check_over),
        0x52800020,                       # mov w0,#1
        0xA8C17BFD,                       # ldp x29,x30,[sp],#0x10
        0xD65F03C0,                       # ret
    ]
    return b"".join(struct.pack("<I", w) for w in words)


def build_onenter_trampoline(cave: int, insn0: int, literal_addr: int,
                             get_instance: int, target: int):
    """onEnter hook that keeps the original body.

    TK_SceneLoginBackground::onEnter starts with `sub sp,sp,#0x20` /
    `str x30,[sp,#0x10]` / `stp x19,x20,[sp]` / `mov x20,x0`, then calls the
    base onEnter and registers two NotificationCenter observers -- all of it was
    lost to the whole-function replacement (no buttons, no layer, no callbacks).

    Only the first instruction becomes `b cave`; the cave reproduces that
    `sub`, fires onLoginWithPath when the login layer exists, restores the
    caller-saved registers and jumps back to instruction 2, so the original
    prologue and body run untouched. The frame arithmetic is sub 0x50 / add 0x30
    to end up exactly 0x20 below the entry sp, matching the instruction it
    replaced.
    """
    def adrp(pc, tgt, rd):
        d = ((tgt & ~0xFFF) - (pc & ~0xFFF)) >> 12
        im = d & 0x1FFFFF
        return 0x90000000 | ((im & 3) << 29) | (((im >> 2) & 0x7FFFF) << 5) | rd

    def add_i(pc, rd, rn, imm):
        return 0x91000000 | ((imm & 0xFFF) << 10) | (rn << 5) | rd

    def bl(pc, tgt):
        return 0x94000000 | (((tgt - pc) >> 2) & 0x3FFFFFF)

    def b(pc, tgt):
        return 0x14000000 | (((tgt - pc) >> 2) & 0x3FFFFFF)

    words = []
    def E(w):
        words.append(w)
    E(0xD10143FF)              # sub  sp, sp, #0x50
    E(0xA90007E0)              # stp  x0, x1, [sp]
    E(0xA9017BE2)              # stp  x2, x30, [sp, #0x10]
    E(bl(cave + 0x0C, get_instance))
    E(0xF9400C00)              # ldr  x0, [x0, #0x18]
    E(0xB40000A0)              # cbz  x0, cave+0x28 (skip the call)
    E(adrp(cave + 0x18, literal_addr, 1))
    E(add_i(cave + 0x1C, 1, 1, literal_addr & 0xFFF))
    E(0xAA0103E2)              # mov  x2, x1
    E(bl(cave + 0x24, target))
    E(0xA9417BE2)              # ldp  x2, x30, [sp, #0x10]
    E(0xA94007E0)              # ldp  x0, x1, [sp]
    E(0x9100C3FF)              # add  sp, sp, #0x30   (net -0x20)
    E(b(cave + 0x34, insn0 + 4))
    return struct.pack("<" + "I" * len(words), *words), b(insn0, cave)


def build_onenter_login(insn_addr: int, literal_addr: int, get_instance: int,
                        target: int) -> bytes:
    """Login-scene onEnter stub: layer = manager->[0x18]; onLoginWithPath(layer, lit, lit)."""
    def adrp(ins, tgt, rd):
        d = ((tgt & ~0xFFF) - (ins & ~0xFFF)) >> 12
        im = d & 0x1FFFFF
        return 0x90000000 | ((im & 3) << 29) | (((im >> 2) & 0x7FFFF) << 5) | rd

    def add_i(rd, rn, imm):
        return 0x91000000 | ((imm & 0xFFF) << 10) | (rn << 5) | rd

    def bl(ins, tgt):
        return 0x94000000 | (((tgt - ins) >> 2) & 0x3FFFFFF)

    words = [
        0xA9BE7BFD,                       # stp x29,x30,[sp,#-0x20]!
        0x910003FD,                       # mov x29,sp
        bl(insn_addr + 8, get_instance),
        0xF9400C00,                       # ldr x0,[x0,#0x18]
        0xB40000A0,                       # cbz x0, epilogue(+36): layer not created
                                          # yet -> the channel SDK has not finished;
                                          # bail out so the stock onEnter keeps
                                          # running and the SDK flow creates it.
        adrp(insn_addr + 20, literal_addr, 1),
        add_i(1, 1, literal_addr & 0xFFF),
        0xAA0103E2,                       # mov x2,x1
        bl(insn_addr + 32, target),
        0xA8C27BFD,                       # epilogue: ldp x29,x30,[sp],#0x20
        0xD65F03C0,                       # ret
    ]
    return b"".join(struct.pack("<I", w) for w in words)


def build_auto_login(insn_addr: int, literal_addr: int, target: int) -> bytes:
    """stp/mov frame, load the literal into x1, x2 = x1, call onLoginWithPath, ret."""
    def adrp(insn, tgt, rd):
        delta = ((tgt & ~0xFFF) - (insn & ~0xFFF)) >> 12
        imm = delta & 0x1FFFFF
        return 0x90000000 | ((imm & 3) << 29) | (((imm >> 2) & 0x7FFFF) << 5) | rd

    def add_i(rd, rn, imm):
        return 0x91000000 | ((imm & 0xFFF) << 10) | (rn << 5) | rd

    words = [
        0xA9BF7BFD,
        0x910003FD,
        adrp(insn_addr + 8, literal_addr, 1),
        add_i(1, 1, literal_addr & 0xFFF),
        0xAA0103E2,
        0x94000000 | (((target - (insn_addr + 20)) >> 2) & 0x3FFFFFF),
        0xA8C17BFD,
        0xD65F03C0,
    ]
    return b"".join(struct.pack("<I", w) for w in words)


def build_jni_login(insn_addr: int, tostring: int, java_cpp_helper: int,
                    shared_director: int, get_child_by_tag: int,
                    target: int) -> bytes:
    """Java_CommonSdkManager_login stub. Runs on the JNI (main) thread:
      user = tostring(env, jstr_user)
      token = tostring(env, jstr_token)
      scene = director->running scene
      layer = scene->getChildByTag(101)
      if layer: onLoginWithPath(layer, user, token)
    """
    def bl(ins, tgt):
        return 0x94000000 | (((tgt - ins) >> 2) & 0x3FFFFFF)

    o = insn_addr
    words = []
    p = o
    def E(w):
        nonlocal p
        words.append(w)
        p += 4

    E(0xD10203FF)      # sub sp, sp, #0x80
    E(0xA90053F3)      # stp x19, x20, [sp]
    E(0xA9015BF5)      # stp x21, x22, [sp, #0x10]
    E(0xA90263F7)      # stp x23, x24, [sp, #0x20]
    E(0xF9001FFE)      # str x30, [sp, #0x38]
    E(0xAA0003F4)      # mov x20, x0        env
    E(0xAA0103F3)      # mov x19, x1        thiz (reuse as scratch later)
    E(0xAA0203F5)      # mov x21, x2        user jstring
    E(0xAA0303F6)      # mov x22, x3        token jstring

    # user = helper->tostring(env, user)   (member fn: this, env, jstring)
    E(bl(p, java_cpp_helper))
    E(0xAA1403E1)      # mov x1, x20   env
    E(0xAA1503E2)      # mov x2, x21   user jstring
    E(bl(p, tostring))
    E(0xF9002BE0)      # str x0, [sp, #0x50]   user cstr

    # token = helper->tostring(env, token)
    E(bl(p, java_cpp_helper))
    E(0xAA1403E1)      # mov x1, x20   env
    E(0xAA1603E2)      # mov x2, x22   token jstring
    E(bl(p, tostring))
    E(0xF9002FE0)      # str x0, [sp, #0x58]   token cstr

    # scene = sharedDirector()
    E(bl(p, shared_director))
    E(0xAA0003F3)      # mov x19, x0           director
    E(0xF9405A60)      # ldr x0, [x19, #0xb0]  running scene

    # layer = getChildByTag(scene, 101): X0 = node, W1 = tag
    E(0xD2800CA1)      # movz x1, #0x65 (101)
    E(bl(p, get_child_by_tag))

    # if (layer == 0) skip
    E(0xB4000080)      # cbz x0, epilogue(+0x10)
    # X1 = user, X2 = token
    E(0xF9402BE1)      # ldr x1, [sp, #0x50]
    E(0xF9402FE2)      # ldr x2, [sp, #0x58]
    E(bl(p, target))

    # epilogue
    E(0xF9401FFE)      # ldr x30, [sp, #0x38]
    E(0xA94053F3)      # ldp x19, x20, [sp]
    E(0xA9415BF5)      # ldp x21, x22, [sp, #0x10]
    E(0xA94263F7)      # ldp x23, x24, [sp, #0x20]
    E(0x910203FF)      # add sp, sp, #0x80
    E(0xD65F03C0)      # ret
    return b"".join(struct.pack("<I", w) for w in words)


def build_init_checkover(insn_addr: int, check_over: int) -> bytes:
    """stp frame; bl CheckOver(this); mov w0,#1; ldp; ret."""
    def bl(ins, tgt):
        return 0x94000000 | (((tgt - ins) >> 2) & 0x3FFFFFF)
    words = [
        0xA9BF7BFD,                       # stp x29,x30,[sp,#-0x10]!
        0x910003FD,                       # mov x29,sp
        bl(insn_addr + 8, check_over),
        0x52800020,                       # mov w0,#1
        0xA8C17BFD,                       # ldp x29,x30,[sp],#0x10
        0xD65F03C0,                       # ret
    ]
    return b"".join(struct.pack("<I", w) for w in words)


def build_onenter_login(insn_addr: int, literal_addr: int, get_instance: int,
                        target: int) -> bytes:
    """Login-scene onEnter stub: layer = manager->[0x18]; onLoginWithPath(layer, lit, lit)."""
    def adrp(ins, tgt, rd):
        d = ((tgt & ~0xFFF) - (ins & ~0xFFF)) >> 12
        im = d & 0x1FFFFF
        return 0x90000000 | ((im & 3) << 29) | (((im >> 2) & 0x7FFFF) << 5) | rd

    def add_i(rd, rn, imm):
        return 0x91000000 | ((imm & 0xFFF) << 10) | (rn << 5) | rd

    def bl(ins, tgt):
        return 0x94000000 | (((tgt - ins) >> 2) & 0x3FFFFFF)

    words = [
        0xA9BE7BFD,                       # stp x29,x30,[sp,#-0x20]!
        0x910003FD,                       # mov x29,sp
        bl(insn_addr + 8, get_instance),
        0xF9400C00,                       # ldr x0,[x0,#0x18]
        0xB40000A0,                       # cbz x0, epilogue(+36): layer not created
                                          # yet -> the channel SDK has not finished;
                                          # bail out so the stock onEnter keeps
                                          # running and the SDK flow creates it.
        adrp(insn_addr + 20, literal_addr, 1),
        add_i(1, 1, literal_addr & 0xFFF),
        0xAA0103E2,                       # mov x2,x1
        bl(insn_addr + 32, target),
        0xA8C27BFD,                       # epilogue: ldp x29,x30,[sp],#0x20
        0xD65F03C0,                       # ret
    ]
    return b"".join(struct.pack("<I", w) for w in words)


def build_auto_login(insn_addr: int, literal_addr: int, target: int) -> bytes:
    """stp/mov frame, load the literal into x1, x2 = x1, call onLoginWithPath, ret."""
    def adrp(insn, tgt, rd):
        delta = ((tgt & ~0xFFF) - (insn & ~0xFFF)) >> 12
        imm = delta & 0x1FFFFF
        return 0x90000000 | ((imm & 3) << 29) | (((imm >> 2) & 0x7FFFF) << 5) | rd

    def add_i(rd, rn, imm):
        return 0x91000000 | ((imm & 0xFFF) << 10) | (rn << 5) | rd

    words = [
        0xA9BF7BFD,
        0x910003FD,
        adrp(insn_addr + 8, literal_addr, 1),
        add_i(1, 1, literal_addr & 0xFFF),
        0xAA0103E2,
        0x94000000 | (((target - (insn_addr + 20)) >> 2) & 0x3FFFFFF),
        0xA8C17BFD,
        0xD65F03C0,
    ]
    return b"".join(struct.pack("<I", w) for w in words)


def emit_go_login2(insn_addr: int, literal_addr: int, target: int) -> bytes:
    """ldr x0,[x0,#0x18] / adrp+add x1,literal / mov x2,x1 / b onLoginWithPath."""
    page_delta = ((literal_addr & ~0xFFF) - (insn_addr + 4 & ~0xFFF)) >> 12
    imm = page_delta & 0x1FFFFF
    adrp = 0x90000000 | ((imm & 3) << 29) | (((imm >> 2) & 0x7FFFF) << 5) | 1
    add = 0x91000000 | ((literal_addr & 0xFFF) << 10) | (1 << 5) | 1
    b = 0x14000000 | (((target - (insn_addr + 16)) >> 2) & 0x3FFFFFF)
    return struct.pack("<IIIII", 0xF9400C00, adrp, add, 0xAA0103E2, b)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--so", default="build/libgame_patched.so")
    parser.add_argument("--out", default="build/libgame_local.so")
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=12380)
    parser.add_argument("--push", action="store_true")
    parser.add_argument("--no-startcheck-patch", action="store_true",
                        help="leave the runtime-permission gate enabled")
    parser.add_argument("--no-rescheck-patch", action="store_true",
                        help="leave the hot-update resource check enabled")
    parser.add_argument("--tick-checkover", action="store_true",
                        help="drive CheckOver from tick() (rebuilds the scene "
                             "every frame; usually harmful)")
    parser.add_argument("--no-onenter-patch", action="store_true",
                        help="keep the stock SceneLoginBackground::onEnter")
    parser.add_argument("--no-auto-login-patch", action="store_true",
                        help="leave cs_version() alone instead of auto-logging in")
    parser.add_argument("--no-login-patch", action="store_true",
                        help="leave goLogin2() calling the channel SDK")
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

    # Feed SocketClient::setServerIP/setServerPort the patched accessors instead
    # of TK_LayerFirstLogin's own members. In cs_version():
    #   1d068dc  ldr x0, [x19, #0x10]   <- server IP member, never initialised in
    #                                      our flow, so setServerIP(null) ends in
    #                                      strlen() and SIGSEGV at fault -24
    #   1d068e4  ldr w0, [x19, #0x18]   <- same story for the port
    # Both are single 4-byte instructions, so a `bl <accessor>` replaces them
    # exactly and reuses the getters patched just above.
    if not args.no_cs_version_patch:
        for insn, target, label in (
                (0x1D068DC, "getServerIP", "setServerIP argument"),
                (0x1D068E4, "getServerPort", "setServerPort argument")):
            delta = (SYMBOL_VADDR[target] - insn) >> 2
            blob[vaddr_to_file(insn):vaddr_to_file(insn) + 4] = struct.pack(
                "<I", 0x94000000 | (delta & 0x3FFFFFF))
            print(f"[patch] {label} @ {insn:#x} -> bl {target}")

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

    # CheckOver bails out when the running scene is still null, which is exactly
    # the case while GameStartCheck::init() runs (cocos has not called
    # runWithScene yet), so the switch never happens. NOP the guard: replaceScene
    # is given the director, not the running scene, so the check is only a
    # sanity test we can safely skip.
    # (The running-scene null guard at 0x1576c74 must stay: NOP-ing it makes
    # replaceScene run before runWithScene and the process dies immediately.)

    # Second setServerIP call site: TK_LayerFirstLogin::setDefaultServerInfo
    # (0x1d05234) loads the literal through [[this+0x1c8]+0x30], another member that
    # is never filled in our flow, so setServerIP gets null and strlen faults.
    # Point it at the patched accessor instead.
    if not args.no_cs_version_patch:
        for insn, target in ((0x1D05244, "getServerIP"), (0x1D05248, None)):
            if target is None:
                blob[vaddr_to_file(insn):vaddr_to_file(insn) + 4] = bytes.fromhex("1f2003d5")
            else:
                delta = (SYMBOL_VADDR[target] - insn) >> 2
                blob[vaddr_to_file(insn):vaddr_to_file(insn) + 4] = struct.pack(
                    "<I", 0x94000000 | (delta & 0x3FFFFFF))
        print("[patch] setDefaultServerInfo setServerIP argument -> bl getServerIP")

    # CheckOver needs a running scene, but nothing calls it once the modal is gone.
    # PM_LayerGameStartCheck::tick(float) runs every frame, and by then cocos has
    # set +0xb0, so invoking CheckOver from tick lets its own guard decide when to
    # switch; after the scene changes this layer stops ticking, so it fires once.
    # NOTE: driving CheckOver from tick() makes it run *every frame*, and
    # CheckOver's tail does replaceScene(PM_LayerStart::scene()) -- so the whole
    # scene tree is rebuilt each frame and anything created in between (e.g. the
    # TK_LayerFirstLogin that enterVersionLayer adds) is discarded. init() already
    # calls CheckOver once, which is enough, so this hook is opt-in only.
    if args.tick_checkover:
        code = build_tick_checkover(STARTCHECK_TICK, STARTCHECK_OVER)
        blob[vaddr_to_file(STARTCHECK_TICK):vaddr_to_file(STARTCHECK_TICK) + len(code)] = code
        print(f"[patch] PM_LayerGameStartCheck::tick -> CheckOver()")

    # CheckOver() asks TK_SDKManager for the login state through a virtual call
    # (vtable+0x148) before choosing a scene. The manager object is only half
    # constructed in our flow, so that call returns garbage and the scene never
    # switches. Skipping straight to the "not logged in -> PM_LayerStart" arm is
    # exactly the behaviour we want anyway.
    if not args.no_startcheck_patch:
        addr = STARTCHECK_OVER_SDKCHECK
        blob[vaddr_to_file(addr):vaddr_to_file(addr) + 4] = struct.pack(
            "<I", 0x14000000 | (((STARTCHECK_OVER_SCENE - addr) >> 2) & 0x3FFFFFF))
        print(f"[patch] CheckOver login-state probe @ {addr:#x} -> b {STARTCHECK_OVER_SCENE:#x}")

    # init(bool) builds the privacy modal and never calls CheckOver(), so the
    # startup check stalls. Replacing init's body with `CheckOver(); return true`
    # lets the layer report success immediately and lets CheckOver pick the next
    # scene (PM_LayerStart when the login state is not 2).
    if not args.no_startcheck_patch:
        code = build_init_checkover(STARTCHECK_INIT, STARTCHECK_OVER)
        blob[vaddr_to_file(STARTCHECK_INIT):vaddr_to_file(STARTCHECK_INIT) + len(code)] = code
        print(f"[patch] PM_LayerGameStartCheck::init -> CheckOver()")

    # PM_LayerGameStartCheck::init(bool) builds a full-screen touch-blocking layer
    # plus a TK_MessageBox3 privacy dialog and only returns early when
    # CCLayer::init() reports failure (`cbnz w20, 0x1576ea8` after
    # `uxtb w20, w0`). NOP-ing that branch skips the whole modal, which no tap can
    # dismiss because it is a cocos overlay rather than a Java dialog.
    if not args.no_startcheck_patch:
        addr = STARTCHECK_INIT_BRANCH
        original = blob[vaddr_to_file(addr):vaddr_to_file(addr) + 4]
        blob[vaddr_to_file(addr):vaddr_to_file(addr) + 4] = bytes.fromhex("1f2003d5")
        print(f"[patch] PM_LayerGameStartCheck::init modal branch @ {addr:#x} -> nop "
              f"(was {original.hex()})")

    # PM_LayerGameStartCheck gates startup behind a runtime-permission prompt that
    # cannot be tapped from outside (it is a cocos modal, see TK_MessageBox3).
    # CheckPermission returns a bool (`uxtb w20, w0` right after the call), so
    # forcing it true lets the layer continue to privacy/login.
    if not args.no_startcheck_patch:
        for name, addr in (("CheckPermission", STARTCHECK_PERMISSION),
                           ("CheckPrivacy", STARTCHECK_PRIVACY)):
            original = blob[vaddr_to_file(addr):vaddr_to_file(addr) + 8]
            # Both are void/bool-ish gates: permission returns a bool, privacy just
            # decides whether to show the agreement dialog. Returning immediately
            # skips the modal, and PrivacyAgreed is already true in
            # Cocos2dxPrefsFile.xml so the rest of the flow is consistent.
            blob[vaddr_to_file(addr):vaddr_to_file(addr) + 8] = bytes.fromhex(
                "20008052" "c0035fd6")   # mov w0, #1 ; ret
            print(f"[patch] PM_LayerGameStartCheck::{name} @ {addr:#x} -> true")

    # The hot-update check blocks startup: it asks for NewRes/minres.json and
    # retries on a timer when the reply has no usable minresID, so the client
    # never reaches the first scene. Resources ship inside the APK, so skipping
    # the incremental update entirely is safe here.
    if not args.no_rescheck_patch:
        addr = GO_CHECK_RES
        original = blob[vaddr_to_file(addr):vaddr_to_file(addr) + 4]
        blob[vaddr_to_file(addr):vaddr_to_file(addr) + 4] = bytes.fromhex("c0035fd6")
        print(f"[patch] TK_SDKManager::goCheckRes @ {addr:#x} -> ret (was {original.hex()})")

    # The client never reaches cs_version() on its own: tapping "enter game" makes
    # the Java SDK open its own Activity and the flow stalls there. onEnter of the
    # login background scene fires much earlier, so hand the flow to
    # onLoginWithPath right there (this is the earliest native hook available).
    if not args.no_onenter_patch:
        stub, branch = build_onenter_trampoline(
            ONENTER_CAVE, SCENE_LOGIN_ONENTER, ACCOUNT_LITERAL_VADDR,
            SDK_MANAGER_GET_INSTANCE, ON_LOGIN_WITH_PATH)
        c = vaddr_to_file(ONENTER_CAVE)
        blob[c:c + len(stub)] = stub
        blob[vaddr_to_file(SCENE_LOGIN_ONENTER):
             vaddr_to_file(SCENE_LOGIN_ONENTER) + 4] = struct.pack("<I", branch)
        print(f"[patch] SceneLoginBackground::onEnter -> b trampoline @ {ONENTER_CAVE:#x}"
              " (original body kept)")

    # cs_version() shows a TK_Message dialog ("fetching server list") on the
    # socket thread; the message box reaches Java through
    # org.cocos2dx.lib.Cocos2dxHelper.showDialog, but the multi-thread JNI
    # classloader is never initialized on that thread, the FindClass fails and
    # ART aborts the whole process. Nop the showMessage call out; the frame
    # itself is what matters.
    # enterVersionLayer() gates layer creation on an SDK virtual call
    # (mgr->vtable[0xf8]() returning nonzero). With the channel SDK neutered that
    # predicate is always false, so TK_LayerFirstLogin is never created and the
    # login flow stalls. Force the create+addChild branch unconditionally.
    SCENE_LOGIN_ENTERVERSION_CB = 0x1E4CD3C
    # b (unconditional) from 0x1e4cd3c to 0x1e4cda4: off = 0x68
    blob[vaddr_to_file(SCENE_LOGIN_ENTERVERSION_CB):
         vaddr_to_file(SCENE_LOGIN_ENTERVERSION_CB) + 4] = bytes.fromhex("1a000014")
    print(f"[patch] enterVersionLayer cbnz @ {SCENE_LOGIN_ENTERVERSION_CB:#x} -> b 0x1e4cda4")

    # TK_LayerFirstLogin::sc_account_login calls TK_TextMgr::release right before
    # deciding between the main-city load and the starter-selection scene. With
    # our stub resources the manager tears down a corrupt pointer and the client
    # jumps to garbage (tombstone pc ffffffb058000050). Leaking the manager is
    # harmless, so drop both release calls.
    for addr, why in ((0x1D07428, "sc_account_login flag1!=1"),
                      (0x1D07A3C, "sc_account_login flag1==1")):
        original = blob[vaddr_to_file(addr):vaddr_to_file(addr) + 4]
        if original != bytes.fromhex("1f2003d5"):
            blob[vaddr_to_file(addr):vaddr_to_file(addr) + 4] = bytes.fromhex("1f2003d5")
            print(f"[patch] TK_TextMgr::release @ {addr:#x} ({why}) -> nop")

    # cs_version() resets the singletons right before it (re)connects:
    # TK_TeamData/TK_RoleData/PM_TrainerData::destroyInstance. That is correct for
    # the client's own flow, but we drive cs_version ourselves from frida while
    # the ServerList scene is already live, so the destroys hand a dangling
    # TK_ServerList to the sc_account_login handler and it jumps into freed
    # memory (tombstone pc ffffffb058000050, fault addr ...58000050). Keep the
    # singletons alive; the request itself does not depend on the reset.
    for addr in (0x1D06844, 0x1D06848, 0x1D0684C):
        blob[vaddr_to_file(addr):vaddr_to_file(addr) + 4] = bytes.fromhex("1f2003d5")
    print("[patch] cs_version singleton destroys -> nop (keeps ServerList alive)")

    # TK_SceneLoginBackground::enterVersionLayer adds TK_LayerFirstLogin with
    # tag 0 (`mov w2,#0` at 0x1e4cdc0). The stock login fallback and our
    # build_jni_login stub both locate the layer with getChildByTag(101), so the
    # layer was never found and the login callback did nothing. Add it with the
    # tag the rest of the code expects.
    ENTER_VERSION_ADD_TAG = 0x1E4CDC0
    blob[vaddr_to_file(ENTER_VERSION_ADD_TAG):
         vaddr_to_file(ENTER_VERSION_ADD_TAG) + 4] = bytes.fromhex("a20c8052")  # mov w2, #0x65
    print(f"[patch] enterVersionLayer addChild tag 0 -> 101 @ {ENTER_VERSION_ADD_TAG:#x}")

    # PM_LayerGameStartCheck::CheckOver is driven from tick() by an earlier patch,
    # so it runs every frame. Its tail calls
    #   PM_LayerStart::scene()            (0x17fdb94)
    #   CCDirector::replaceScene(...)     (0x1f35c9c)
    # and PM_LayerStart::scene() hands back a bare cocos2d::CCScene, i.e. every
    # frame the whole scene tree is thrown away and replaced by an empty scene --
    # that is the black screen and why TK_LayerFirstLogin (created moments later
    # by enterVersionLayer) never shows up. Keep the check, drop the replacement.
    CHECKOVER_REPLACE = 0x1576C8C
    blob[vaddr_to_file(CHECKOVER_REPLACE):
         vaddr_to_file(CHECKOVER_REPLACE) + 4] = bytes.fromhex("1f2003d5")
    print(f"[patch] PM_LayerGameStartCheck::CheckOver replaceScene @ "
          f"{CHECKOVER_REPLACE:#x} -> nop (scene was reset to an empty CCScene)")

    CS_VERSION_SHOWMESSAGE = 0x1D067FC
    if not args.no_cs_version_patch:
        blob[vaddr_to_file(CS_VERSION_SHOWMESSAGE):
             vaddr_to_file(CS_VERSION_SHOWMESSAGE) + 4] = bytes.fromhex("1f2003d5")
        print(f"[patch] cs_version showMessage @ {CS_VERSION_SHOWMESSAGE:#x} -> nop")

    # The autoLogin handshake ends in Java calling this JNI login with
    # (url, empty-token); the original body builds a CCArray and schedules
    # TK_SDKManager::login via addActionThreadSafe, but the third CCString is
    # built from an uninitialized helper context and throws -> terminate -> abort.
    # Replace the whole thing with the delegate==null fallback inlined:
    # running scene child tag 101 == TK_LayerFirstLogin, straight to
    # onLoginWithPath(layer, user, token).
    if not args.no_login_patch:
        code = build_jni_login(JNI_LOGIN_VADDR, JSTRING_TOSTRING, JAVACPPHELPER_GET,
                               CCDIRECTOR_SHARED, CCNODE_GET_CHILD_BY_TAG,
                               ON_LOGIN_WITH_PATH)
        blob[vaddr_to_file(JNI_LOGIN_VADDR):
             vaddr_to_file(JNI_LOGIN_VADDR) + len(code)] = code
        print(f"[patch] Java_ComSdkManager_login @ {JNI_LOGIN_VADDR:#x} -> inline fallback")

    # Bypass the channel SDK login entirely (see GOLOGIN2_VADDR comment).
    if not args.no_login_patch:
        file_off = vaddr_to_file(ACCOUNT_LITERAL_VADDR)
        blob[file_off:file_off + len(ACCOUNT_LITERAL)] = ACCOUNT_LITERAL
        print(f"[patch] account literal {ACCOUNT_LITERAL!r} @ {ACCOUNT_LITERAL_VADDR:#x}")
        blob[vaddr_to_file(GOLOGIN2_VADDR):vaddr_to_file(GOLOGIN2_VADDR) + 20] = emit_go_login2(
            GOLOGIN2_VADDR, ACCOUNT_LITERAL_VADDR, ON_LOGIN_WITH_PATH)
        print(f"[patch] goLogin2 -> onLoginWithPath")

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
