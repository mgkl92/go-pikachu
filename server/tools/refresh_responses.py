#!/usr/bin/env python3
"""Refresh protocol.yaml response_fields from a saved Ghidra ScDump log.

This makes the protocol contract reproducible without re-running Ghidra:
  python3 tools/refresh_responses.py artifacts/scdump.log

The command ids in protocol.yaml were originally recovered by
ghidra-scripts/ProtoDump.java; they are already baked into protocol.yaml, so
this script only re-derives the response field sequences.
"""
import collections
import re
import sys

DUMP = sys.argv[1] if len(sys.argv) > 1 else "artifacts/scdump.log"
LINE = re.compile(r"^INFO\s+ScDump\.java>\s+SC\t(.*?)\t([A-Za-z_][A-Za-z0-9_:~]*)")


def main() -> int:
    sc_by_suffix = collections.defaultdict(list)
    total = 0
    for line in open(DUMP, encoding="utf-8", errors="ignore"):
        m = LINE.match(line.rstrip("\n"))
        if not m:
            continue
        fields, name = m.group(1), m.group(2)
        total += 1
        if fields:
            sc_by_suffix[name.split("::")[-1]].append((name, fields))

    text = open("protocol.yaml", encoding="utf-8").read()
    blocks = text.split("  - name: ")
    out = [blocks[0].rstrip()]
    filled = 0
    for block in blocks[1:]:
        lines = block.split("\n")
        name = lines[0].strip()
        owner = next((l.strip()[7:] for l in lines if l.strip().startswith("owner: ")), "")
        sc_name = "sc_" + name[3:] if name.startswith("cs_") else None
        fields = ""
        if sc_name:
            candidates = sc_by_suffix.get(sc_name, [])
            same_owner = [f for n, f in candidates if n.startswith(owner + "::")]
            fields = same_owner[0] if same_owner else (candidates[0][1] if candidates else "")
        if fields:
            filled += 1
            rendered = ", ".join(repr(f) for f in fields.split(","))
            lines = [l for l in lines if not l.strip().startswith("response_fields:")]
            lines.insert(4, f"    response_fields: [{rendered}]")
        out.append("\n".join(lines))
    open("protocol.yaml", "w", encoding="utf-8").write("\n  - name: ".join(out) + "\n")
    print(f"sc_ functions in dump: {total}; response_fields filled: {filled}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
