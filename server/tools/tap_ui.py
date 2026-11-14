"""Tap the client by *name* instead of by coordinate.

Every coordinate under `tools/coords.json` was measured on a real run of the
1080x2340 emulator. Pointing `frida_ui_text.py` at a label is not enough: the
cocos node it reports sits ~120 px above the spot the touch has to land on (the
guild entry reports y=1599, the working tap is y=1722 -- see HANDOFF_NEXT §8).

  python3 tools/tap_ui.py --list
  python3 tools/tap_ui.py --name guild                    # main_city.guild
  python3 tools/tap_ui.py --name create_button
  python3 tools/tap_ui.py --flow guild_create --text pkqunion --shot /tmp/x.png

`--flow` walks `flow_<name>` from the json: taps every step in order, and the
step that follows a `text` step gets the `--text` value typed into the field that
was just focused.
"""
import argparse
import json
import os
import subprocess
import sys
import time

ADB = os.path.expanduser("~/android-sdk/platform-tools/adb")
HERE = os.path.dirname(os.path.abspath(__file__))
COORDS = os.path.join(HERE, "coords.json")

# The step whose tap focuses a text field. `--text` is typed right after it.
TEXT_STEP = "name_box"


def load() -> dict:
    with open(COORDS, encoding="utf-8") as handle:
        return json.load(handle)


def table() -> list:
    """[(screen, name, [x, y])], in file order."""
    data = load()
    rows = []
    for screen, spec in data["screens"].items():
        for name, xy in spec.get("taps", {}).items():
            rows.append((screen, name, xy))
    return rows


def resolve(name: str) -> list:
    hits = [(screen, xy) for screen, tap_name, xy in table() if tap_name == name]
    if not hits:
        names = ", ".join(tap_name for _, tap_name, _ in table())
        raise SystemExit(f"no tap named {name!r}; known: {names}")
    if len(hits) > 1:
        screens = ", ".join(screen for screen, _ in hits)
        raise SystemExit(f"{name!r} is ambiguous (screens: {screens}); "
                         f"use --flow or rename it")
    return hits[0][1]


def run_adb(*args: str, check: bool = False) -> str:
    result = subprocess.run([ADB, *args], capture_output=True, text=True)
    if check and result.returncode != 0:
        raise SystemExit(f"adb {' '.join(args)} failed: {result.stderr.strip()}")
    return result.stdout


def tap(xy) -> None:
    x, y = xy
    run_adb("shell", "input", "tap", str(x), str(y), check=True)
    print(f"  tap ({x},{y})")


def type_text(value: str) -> None:
    # `input text` cannot send spaces or non-ASCII; the guild name in the docs is
    # ASCII (PKQTEST is rejected by the client's own dirty-word table, see §8).
    escaped = value.replace(" ", "%s")
    run_adb("shell", "input", "text", escaped, check=True)
    print(f"  type {value!r}")


def wait_device() -> None:
    run_adb("wait-for-device")


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--list", action="store_true", help="print the coordinate table")
    parser.add_argument("--name", default=None, help="tap one entry")
    parser.add_argument("--flow", default=None, help="walk flow_<name> from coords.json")
    parser.add_argument("--text", default=None,
                        help=f"typed into the field focused by the {TEXT_STEP} step")
    parser.add_argument("--delay", type=float, default=1.2,
                        help="seconds between taps (the client is slow to open panels)")
    parser.add_argument("--shot", default=None, help="screenshot after the flow")
    parser.add_argument("--shot-delay", type=float, default=2.0)
    args = parser.parse_args()

    if args.list:
        for screen, name, xy in table():
            print(f"  {screen:<24} {name:<16} {xy}")
        return 0
    if not args.name and not args.flow:
        parser.error("give --name, --flow or --list")

    data = load()
    wait_device()
    if args.name:
        tap(resolve(args.name))
        if args.name == TEXT_STEP and args.text:
            time.sleep(args.delay)
            type_text(args.text)
    else:
        steps = data.get(f"flow_{args.flow}")
        if not steps:
            raise SystemExit(f"no flow_{args.flow} in {COORDS}")
        print(f"flow {args.flow}:")
        for screen, name in steps:
            xy = data["screens"][screen]["taps"][name]
            tap(xy)
            time.sleep(args.delay)
            if name == TEXT_STEP and args.text:
                type_text(args.text)
    if args.shot:
        time.sleep(args.shot_delay)
        raw = subprocess.run([ADB, "exec-out", "screencap", "-p"],
                             capture_output=True).stdout
        with open(args.shot, "wb") as handle:
            handle.write(raw)
        print(f"  shot {args.shot}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
