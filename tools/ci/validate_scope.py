#!/usr/bin/env python3
"""Validate feature_scope.toml against the scope tables in docs/PRD.md."""

import argparse
import re
import tomllib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
DEFAULT_SCOPE = ROOT / "config" / "feature_scope.toml"
DEFAULT_PRD = ROOT / "docs" / "PRD.md"


def fail(message):
    raise SystemExit(f"scope validation failed: {message}")


def parse_commands(raw, context):
    if not isinstance(raw, list):
        fail(f"{context} must be a list")
    parsed = []
    for entry in raw:
        if not isinstance(entry, dict) or not isinstance(entry.get("name"), str):
            fail(f"{context} contains a command without a string name")
        cmd = entry.get("cmd")
        if not isinstance(cmd, int) or isinstance(cmd, bool):
            fail(f"{context} command {entry['name']} has no integer cmd")
        if not 0 <= cmd <= 0xFFFF:
            fail(f"{context} command {entry['name']} has out-of-range cmd")
        parsed.append((entry["name"], cmd))
    return parsed


def parse_prd(path):
    text = path.read_text(encoding="utf-8")
    try:
        core = text.split("### 3.2", 1)[1].split("### 3.3", 1)[0]
        admission = text.split("### 3.3", 1)[1].split("### 3.4", 1)[0]
    except IndexError:
        fail(f"could not find §3.2/§3.3 in {path}")
    core_rows = re.findall(r"^\|\s*\d+\s*\|", core, re.MULTILINE)
    tasks = re.findall(r"^\|\s*`(ADMIT-\d+)`\s*\|", admission, re.MULTILINE)
    return len(core_rows), tasks


def validate(scope_path, prd_path):
    try:
        data = tomllib.loads(scope_path.read_text(encoding="utf-8"))
    except (OSError, tomllib.TOMLDecodeError) as error:
        fail(str(error))
    if data.get("schema_version") != 1:
        fail("schema_version must be 1")
    excluded = parse_commands(
        data.get("excluded", {}).get("commands"), "excluded.commands")
    if not excluded:
        fail("excluded.commands must not be empty")
    excluded_cmds = {cmd for _, cmd in excluded}
    excluded_names = {name for name, _ in excluded}

    modules = data.get("modules")
    if not isinstance(modules, list) or not modules:
        fail("modules must be a non-empty array")
    seen_ids = set()
    seen_commands = {}
    core_count = 0
    admission_tasks = []
    for module in modules:
        if not isinstance(module, dict):
            fail("each module must be a table")
        module_id = module.get("id")
        if not isinstance(module_id, str) or not module_id:
            fail("module id must be a non-empty string")
        if module_id in seen_ids:
            fail(f"duplicate module id {module_id}")
        seen_ids.add(module_id)
        scope = module.get("scope")
        if scope not in {"core", "admission"}:
            fail(f"modules.{module_id}.scope must be core or admission")
        if module.get("default_enabled") is not (scope == "core"):
            fail(f"modules.{module_id}.default_enabled must match scope")
        if not isinstance(module.get("function_types", []), list):
            fail(f"modules.{module_id}.function_types must be a list")
        for name, cmd in parse_commands(
                module.get("commands"), f"modules.{module_id}.commands"):
            if cmd in excluded_cmds or name in excluded_names:
                fail(
                    f"modules.{module_id} uses excluded command "
                    f"{name} (0x{cmd:04x})")
            if cmd in seen_commands:
                fail(
                    f"modules.{module_id} reuses cmd 0x{cmd:04x} "
                    f"from {seen_commands[cmd]}")
            seen_commands[cmd] = module_id
        if scope == "core":
            core_count += 1
        else:
            task = module.get("admission_task")
            if not isinstance(task, str) or task in admission_tasks:
                fail(f"modules.{module_id} needs a unique admission_task")
            admission_tasks.append(task)

    prd_core, prd_tasks = parse_prd(prd_path)
    if core_count != prd_core:
        fail(f"core module count {core_count} != PRD §3.2 count {prd_core}")
    if set(admission_tasks) != set(prd_tasks):
        fail("admission tasks do not match PRD §3.3")
    print(
        f"scope ok: {core_count} core, {len(admission_tasks)} admission, "
        f"{len(excluded)} excluded commands")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--scope", type=Path, default=DEFAULT_SCOPE)
    parser.add_argument("--prd", type=Path, default=DEFAULT_PRD)
    args = parser.parse_args()
    validate(args.scope, args.prd)


if __name__ == "__main__":
    main()
