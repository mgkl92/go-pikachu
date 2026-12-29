#!/usr/bin/env python3
"""Report which generated command stubs the client actually hits.

The server logs every request as `[net] session N cmd=0xXXXX in=..B -> out=..B`
(main.cpp) and every generated handler prints its own name. This script joins
those hits with protocol.yaml and the real switch in World::HandleCommand so a
slice can pick the next stub to replace with a real handler.

Usage:
  python3 tools/stub_report.py [--log /tmp/pkq_srv.log] [--top 40]
  python3 tools/stub_report.py --no-log          # static table only
  python3 tools/stub_report.py --json /tmp/stub.json
"""
import argparse
import json
import os
import re
import sys
from collections import Counter

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
YAML_PATH = os.path.join(ROOT, "protocol.yaml")
WORLD_CPP = os.path.join(ROOT, "src", "world.cpp")
INCLUDE_DIR = os.path.join(ROOT, "include", "pkq")
READABLE_DIR = os.path.join(os.path.dirname(ROOT), "reverse", "code", "readable")


def parse_yaml() -> list[dict]:
    entries, current = [], None
    with open(YAML_PATH, encoding="utf-8") as handle:
        for raw in handle:
            line = raw.rstrip("\n")
            if line.startswith("  - name: "):
                if current:
                    entries.append(current)
                current = {"name": line.split(": ", 1)[1]}
            elif current is not None and line.startswith("    ") and ": " in line:
                key, value = line.strip().split(": ", 1)
                current[key] = value
    if current:
        entries.append(current)
    return entries


def load_constants() -> dict[str, int]:
    consts: dict[str, int] = {}
    for name in sorted(os.listdir(INCLUDE_DIR)):
        if not name.endswith(".hpp"):
            continue
        text = open(os.path.join(INCLUDE_DIR, name), encoding="utf-8").read()
        for match in re.finditer(r"(kCmd\w+|kSc\w+)\s*=\s*(0x[0-9A-Fa-f]+)", text):
            consts[match.group(1)] = int(match.group(2), 16)
    return consts


def implemented_commands(consts: dict[str, int]) -> set[int]:
    text = open(WORLD_CPP, encoding="utf-8").read()
    start = text.index("void World::HandleCommand")
    end = text.index("\n}\n", start)
    body = text[start:end]
    out: set[int] = set()
    for match in re.finditer(r"case\s+(kCmd\w+|kSc\w+|0x[0-9A-Fa-f]+)\s*:", body):
        token = match.group(1)
        if token in consts:
            out.add(consts[token])
        elif token.startswith("0x"):
            out.add(int(token, 16))
    return out


def caller_count(owner: str, name: str) -> int:
    path = os.path.join(READABLE_DIR, owner, name + ".c")
    if not os.path.exists(path):
        return 0
    with open(path, encoding="utf-8", errors="ignore") as handle:
        head = handle.read(4096)
    match = re.search(r"// callers:(.*)", head)
    if not match:
        return 0
    return len([c for c in match.group(1).split(",") if c.strip()])


def parse_log(path: str) -> Counter:
    hits: Counter = Counter()
    pattern = re.compile(r"\[net\][^\n]*cmd=0x([0-9A-Fa-f]{4})")
    with open(path, encoding="utf-8", errors="ignore") as handle:
        for line in handle:
            match = pattern.search(line)
            if match:
                hits[int(match.group(1), 16)] += 1
    return hits


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--log", default="/tmp/pkq_srv.log")
    parser.add_argument("--no-log", action="store_true")
    parser.add_argument("--top", type=int, default=40)
    parser.add_argument("--json", default="")
    args = parser.parse_args()

    entries = parse_yaml()
    consts = load_constants()
    handled = implemented_commands(consts)
    by_cmd: dict[int, dict] = {}
    for entry in entries:
        raw = entry.get("cmd", "")
        if raw and raw != "null":
            by_cmd[int(raw, 0)] = entry
    # Only protocol.yaml request ids count toward the table totals. The switch
    # also has server pushes and self-test hooks (for example 0xF003..0xF005)
    # that never appear in protocol.yaml; counting them as "implemented"
    # against the protocol total made the stub count too low.
    protocol_cmds = set(by_cmd)
    impl = handled & protocol_cmds
    extra_impl = handled - protocol_cmds

    hits = Counter() if args.no_log else parse_log(args.log)
    hit_stubs = []
    for cmd, count in hits.items():
        if cmd in impl or cmd not in by_cmd:
            continue
        entry = by_cmd[cmd]
        hit_stubs.append({
            "cmd": f"0x{cmd:04x}",
            "name": entry["name"],
            "owner": entry.get("owner", ""),
            "hits": count,
            "callers": caller_count(entry.get("owner", ""), entry["name"]),
            "request": entry.get("request_params", "[]"),
            "response": entry.get("response_fields", "[]"),
        })
    hit_stubs.sort(key=lambda row: (-row["hits"], row["cmd"]))

    print(f"commands with ids: {len(by_cmd)}  implemented: {len(impl)}  "
          f"stubs: {len(by_cmd) - len(impl)}")
    if extra_impl:
        print("non-protocol implemented ids: "
              f"{len(extra_impl)} ({', '.join(f'0x{x:04x}' for x in sorted(extra_impl))})")
    if args.no_log:
        print("log: skipped")
    else:
        total_requests = sum(hits.values())
        hit_impl = len([c for c in hits if c in impl])
        print(f"log: {args.log}  requests: {total_requests}  distinct cmds: {len(hits)}  "
              f"hit stubs: {len(hit_stubs)}  hit implemented: {hit_impl}")
    for row in hit_stubs[:args.top]:
        print(f"  {row['cmd']} {row['name']:<34} {row['owner']:<28} "
              f"hits={row['hits']:<4} callers={row['callers']:<3} "
              f"req={row['request']} resp={row['response']}")

    if args.json:
        with open(args.json, "w", encoding="utf-8") as handle:
            json.dump(hit_stubs, handle, indent=2, ensure_ascii=False)
        print(f"wrote {args.json}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
