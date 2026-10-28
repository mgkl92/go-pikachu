"""Drive the real client by observed scene state instead of fixed sleeps.

The old round script slept blindly between taps, so a few seconds of boot jitter
made a round silently do nothing. This driver polls the RPC surface exposed by
tools/frida_driver.py and advances only when the expected scene actually shows up.
"""

import sys
import time

import frida_driver
from frida_driver import adb


def tap(x: int, y: int) -> None:
    adb("shell", "input", "tap", str(x), str(y))


def wait_scene(script, wanted: set[str], timeout: float, label: str) -> str:
    """Poll the running scene until its first child matches one of `wanted`."""
    deadline = time.time() + timeout
    last = ""
    while time.time() < deadline:
        scene = script.exports_sync.scene()
        if scene != last:
            print(f"  [{label}] scene={scene}")
            last = scene
        # RTTI names arrive length-prefixed ("18TK_SceneRoleCreate"), so match by
        # substring rather than equality.
        if any(w in scene for w in wanted):
            return scene
        time.sleep(0.7)
    print(f"  [{label}] TIMEOUT after {timeout}s (last={last})")
    return last


def main() -> int:
    session, script, pid = frida_driver.launch()

    # 1) wait for the game to be up, then tap "enter game"
    scene = wait_scene(script, {"TK_SceneLoginBackground", "PM_LayerStart"}, 90, "boot")
    time.sleep(2)
    tap(562, 1917)
    print("  [tap] title (562,1917)")

    # 2) QuickSDK login dialog then the game; tap through whatever appears
    for attempt in range(6):
        scene = wait_scene(script, {"TK_SceneServerList", "TK_SceneRoleCreate",
                                    "PM_LayerCampaign"}, 25, f"after-tap{attempt}")
        if any(w in scene for w in ("TK_SceneServerList", "TK_SceneRoleCreate",
                                    "PM_LayerCampaign")):
            break
        tap(539, 1917)

    # 3) activate the tree and request trSpecial_info so 0x3b62 switches the scene
    if "TK_SceneRoleCreate" in script.exports_sync.scene():
        print("  [drive] activating RoleCreate")
        print("  [drive] activate ->", script.exports_sync.activate())
        time.sleep(1)
        print("  [drive] trspecial ->", script.exports_sync.trspecial())
        wait_scene(script, {"PM_LayerCampaign"}, 30, "switch")

    # 4) report the containers once the picker is up
    if "PM_LayerCampaign" in script.exports_sync.scene():
        for delay in (1.5, 4.5):
            time.sleep(delay)
            print(f"  [boxes +{delay}s] {script.exports_sync.boxes()}")
        report = script.exports_sync.addchilds()
        print("  [addchilds]", report[:600])

    print("  [entries]", script.exports_sync.entries())
    print("  [final] scene =", script.exports_sync.scene())
    return 0


if __name__ == "__main__":
    sys.exit(main())
