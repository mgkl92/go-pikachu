#!/usr/bin/env python3
"""Apply the client-side patches that let the original client reach the main city.

Base: build/libgame_fix12.so (already has the URL/server-address patches).
Output: build/libgame_fix20.so (or any --out path).

Three independent fixes, all discovered while driving TK_SceneLoading:

1. `PM_AbsolvedInterface::allowShow` returns true, so the command layer builds an
   entrance dialog whose Spine skeleton path is empty in our data snapshot and
   `spSkeleton_create(NULL)` dereferences 0x38. Return false: that optional entry
   is hidden, the rest of the main city is unaffected.

2. `NSGameHelper::setRoleHeadFrame` looks the avatar frame up in dynamic table 82
   (`PM_TableGetString(82, id-1000, "frame")`). The table is not populated by the
   captured loading replies, so `createSpriteFrame(NULL)` calls `strnlen(NULL)`.
   Return immediately: the role-info layer is still built, only the avatar frame
   is left empty.

3. `--m6`: `PM_LayerAllResult::showHarm2` dereferences the enemy army's first
   p_fighter, which the world-boss payload does not carry. Skip that optional
   chart; the result/reward screen still renders.

4. `--m6b`: `TK_NodeNanMan::onResetWnd` only shows the fight panel (+0x208
   挑战, +0x238 自动挑战) for state 3, but it runs once, when the layer is
   created, and never again when `sc_nanm_open` updates the state. Answering
   state 3 makes the panel skip onResetWnd entirely (raw CCB with a spinner),
   so the state-2 arm is redirected into the state-3 arm instead.

5. `SocketClient::lazyInitThreadSemphore` has a check-then-set race: ~20 modules
   call Send at once, every caller sees the "started" byte as 0 and creates another
   connect/recv thread. All recv threads read the same `[SocketClient+0x20]` fd, so
   they steal each other's bytes and the 200-reply loading burst desynchronises
   (`error get <huge>`). Replace the check with a load-acquire/store-exclusive CAS
   in an unused 4 KB code cave; exactly one caller creates the connection.

Usage:
  python3 tools/patch_client_loading.py --in build/libgame_fix12.so \
      --out build/libgame_fix20.so
  python3 tools/patch_client_loading.py --in build/libgame_fix12.so \
      --out build/libgame_fix27.so --m6 --m6b
"""
import argparse
import struct
import sys

CAVE = 0x1219078           # zero-filled, not covered by any dynamic symbol
CREATE = 0x1129CF0         # lazyInitThreadSemphore: bl _Znwm
RET_BLOCK = 0x1129CD4      # original return path (restores x19/x20 and sp)


def b_enc(pc, target):
    offset = (target - pc) >> 2
    assert -(1 << 25) <= offset < (1 << 25), (hex(pc), hex(target))
    return 0x14000000 | (offset & 0x03FFFFFF)


def cbnz(pc, target, rt):
    offset = (target - pc) >> 2
    assert -(1 << 18) <= offset < (1 << 18), (hex(pc), hex(target))
    return 0x35000000 | ((offset & 0x7FFFF) << 5) | rt


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--in", dest="src", default="build/libgame_fix12.so")
    parser.add_argument("--out", dest="dst", default="build/libgame_fix20.so")
    parser.add_argument("--m6", action="store_true",
                        help="also skip PM_LayerAllResult::showHarm2 (enemy harm chart)")
    parser.add_argument("--m6b", action="store_true",
                        help="also render the world-boss fight panel for state 2")
    args = parser.parse_args()

    data = bytearray(open(args.src, "rb").read())

    def patch(off, old_hex, new_bytes, what):
        old = bytes.fromhex(old_hex)
        assert data[off:off + len(old)] == old, (
            f"{what}: unexpected bytes at {off:#x}: "
            f"{data[off:off + len(old)].hex(' ')}")
        data[off:off + len(new_bytes)] = new_bytes

    # 1. PM_AbsolvedInterface::allowShow -> false
    patch(0x118762C, "20008052c0035fd6", bytes.fromhex("00008052c0035fd6"),
          "allowShow")

    # 2. NSGameHelper::setRoleHeadFrame -> ret
    patch(0x11421E8, "ffc301d1", bytes.fromhex("c0035fd6"), "setRoleHeadFrame")

    if args.m6:
        # PM_LayerAllResult::showHarm2 dereferences the first p_fighter of the
        # enemy array unconditionally. With a world-boss payload that only has a
        # player-side army that array is null, so skip the optional enemy harm
        # chart; the result/reward screen still renders.
        patch(0x1363C24, "ff8302d1", bytes.fromhex("c0035fd6"), "showHarm2")

    if args.m6b:
        # TK_NodeNanMan::onResetWnd renders the prepare UI for state 2 (boss card
        # plus "距离战斗阶段还剩", branch at 0x1de8e20) and only shows the fight
        # panel (+0x208 挑战, +0x238 自动挑战) for state 3 (branch at 0x1de8380).
        # The node runs onResetWnd once, when the layer is created, and nothing
        # re-runs it when sc_nanm_open later updates the state, so answering
        # state 3 makes the panel skip onResetWnd altogether and stay on the raw
        # CCB (spinner + Lv:100 placeholders). Pointing the state-2 arm at the
        # state-3 arm gives the fight UI from the prepare-phase payload the
        # server sends:
        #   0x1de8100  b.eq 0x1de8e20  ->  b.eq 0x1de8380
        patch(0x1DE8100, "00690054", struct.pack("<I", 0x54001400),
              "world-boss fight panel")

    # 3. lazyInitThreadSemphore: branch to the CAS stub.
    patch(0x1129CD0, "93124039", struct.pack("<I", b_enc(0x1129CD0, CAVE)),
          "lazyInit gate")
    assert data[CAVE:CAVE + 0x28] == b"\x00" * 0x28, "code cave is not empty"

    stub = [
        (0x00, 0x91001282),  # add  x2, x20, #4
        (0x04, 0x085FFC53),  # ldaxrb w19, [x2]
        (0x08, cbnz(CAVE + 0x08, CAVE + 0x20, 19)),  # already initialised
        (0x0C, 0x52800023),  # mov  w3, #1
        (0x10, 0x08017C43),  # stxrb w1, w3, [x2]
        (0x14, cbnz(CAVE + 0x14, CAVE + 0x00, 1)),   # lost the race -> retry
        (0x18, 0xd2800200),  # mov  x0, #0x10
        (0x1C, b_enc(CAVE + 0x1C, CREATE)),
        (0x20, 0x52800033),  # mov  w19, #1
        (0x24, b_enc(CAVE + 0x24, RET_BLOCK)),
    ]
    for off, ins in stub:
        data[CAVE + off:CAVE + off + 4] = struct.pack("<I", ins)

    open(args.dst, "wb").write(data)
    print(f"patched {args.src} -> {args.dst}")


if __name__ == "__main__":
    sys.exit(main())
