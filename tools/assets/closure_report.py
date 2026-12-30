#!/usr/bin/env python3
"""Build the first-phase UI closure report from feature_scope.toml.

Input: asset_index.json (module/function_type -> root_ccb) plus *.ccb.json
descriptors (nodes with file/skeleton/atlas/plist/texture/table/command
fields); plist/atlas text files may reference .png pages. Complexity is L
for interactive nodes or >=200 nodes, M for list nodes, >=50 nodes or >=4
commands, else S; L panels or unlisted commands require review.
"""

import argparse
import json
import re
import tomllib
from pathlib import Path, PurePosixPath

ROOT = Path(__file__).resolve().parents[2]
DEFAULT_SCOPE = ROOT / "config" / "feature_scope.toml"
PNG_RE = re.compile(r"[A-Za-z0-9_./-]+\.png")
LIST_TYPES = {
    "ListView", "TableView", "PageView", "GridView", "ScrollView", "TabBar",
    "TabControl"}
COMPLEX_TYPES = {
    "DragList", "FormationBoard", "CustomRender", "MiniGame", "TouchDrag",
    "SpineSlotBinder"}


def fail(message):
    raise SystemExit(f"closure validation failed: {message}")


def normalize_rel(raw, context):
    if not isinstance(raw, str) or not raw:
        fail(f"{context}: expected a relative path")
    path = PurePosixPath(raw)
    if path.is_absolute() or ".." in path.parts:
        fail(f"{context}: unsafe asset path {raw}")
    return path.as_posix()


def resolve_path(assets_dir, rel, context):
    root = assets_dir.resolve()
    path = (root / rel).resolve()
    if not path.is_relative_to(root):
        fail(f"{context}: asset escapes root: {rel}")
    if not path.is_file():
        fail(f"{context}: missing asset {rel}")
    return path


def relative_label(path):
    resolved = path.resolve()
    return resolved.relative_to(ROOT).as_posix() if resolved.is_relative_to(ROOT) else path.name


def load_scope(path):
    data = tomllib.loads(path.read_text(encoding="utf-8"))
    excluded_by_cmd = {}
    excluded_by_name = {}
    for entry in data.get("excluded", {}).get("commands", []):
        excluded_by_cmd[entry["cmd"]] = entry["name"]
        excluded_by_name[entry["name"]] = entry["cmd"]
    all_module_ids = set()
    enabled = {}
    function_type_to_module = {}
    for module in data.get("modules", []):
        module_id = module["id"]
        all_module_ids.add(module_id)
        commands = [(c["name"], c["cmd"]) for c in module.get("commands", [])]
        for function_type in module.get("function_types", []):
            owner = function_type_to_module.setdefault(function_type, module_id)
            if owner != module_id:
                fail(f"function_type 0x{function_type:x} maps to multiple modules")
        if module.get("default_enabled") is True:
            enabled[module_id] = commands
    cmd_names = dict(excluded_by_cmd)
    open_by_name = {}
    open_cmd_ids = set()
    for commands in enabled.values():
        for name, cmd in commands:
            cmd_names[cmd] = name
            open_by_name[name] = cmd
            open_cmd_ids.add(cmd)
    return {
        "excluded_by_cmd": excluded_by_cmd,
        "excluded_by_name": excluded_by_name,
        "cmd_names": cmd_names,
        "open_by_name": open_by_name,
        "open_cmd_ids": open_cmd_ids,
        "enabled": enabled,
        "all_module_ids": all_module_ids,
        "function_type_to_module": function_type_to_module,
    }


def resolve_command(scope, raw, context):
    if isinstance(raw, int) and not isinstance(raw, bool):
        cmd = raw
        name = scope["cmd_names"].get(cmd)
    elif isinstance(raw, str) and raw.lower().startswith("0x"):
        try:
            cmd = int(raw, 16)
        except ValueError:
            fail(f"{context}: invalid command {raw}")
        name = scope["cmd_names"].get(cmd)
    elif isinstance(raw, str):
        name = raw
        if name in scope["excluded_by_name"]:
            cmd = scope["excluded_by_name"][name]
        elif name in scope["open_by_name"]:
            cmd = scope["open_by_name"][name]
        else:
            fail(f"{context}: unknown command {name}")
    else:
        fail(f"{context}: invalid command value")
    if cmd in scope["excluded_by_cmd"] or name in scope["excluded_by_name"]:
        label = f"{name} " if name else ""
        fail(f"{context}: references excluded command {label}(0x{cmd:04x})")
    return name or "", cmd


def extract_png_refs(path, rel):
    text = path.read_text(encoding="utf-8", errors="ignore")
    base = PurePosixPath(rel).parent
    refs = set()
    for match in PNG_RE.finditer(text):
        ref = PurePosixPath(match.group(0))
        if ref.is_absolute() or ".." in ref.parts:
            continue
        refs.add((base / ref).as_posix())
    return refs


class PanelScan:
    def __init__(self, assets_dir, scope):
        self.assets_dir = assets_dir
        self.scope = scope
        self.ccbs = set()
        self.spine = set()
        self.atlases = set()
        self.plists = set()
        self.textures = set()
        self.configs = set()
        self.commands = set()
        self.unlisted = set()
        self.visited = set()
        self.node_count = 0
        self.list_nodes = 0
        self.complex_nodes = 0

    def add_file(self, category, raw, context):
        rel = normalize_rel(raw, context)
        resolve_path(self.assets_dir, rel, context)
        getattr(self, category).add(rel)
        return rel

    def _add_page_file(self, category, raw, context):
        rel = self.add_file(category, raw, context)
        path = resolve_path(self.assets_dir, rel, context)
        for png in extract_png_refs(path, rel):
            self.add_file("textures", png, f"{context} page")

    def add_command(self, raw, context):
        name, cmd = resolve_command(self.scope, raw, context)
        self.commands.add((name, cmd))
        if cmd not in self.scope["open_cmd_ids"]:
            self.unlisted.add((name, cmd))

    def scan_ccb(self, raw_root, context):
        root = self.add_file("ccbs", raw_root, context)
        self._visit_ccb(root, [], context)
        return root

    def _visit_ccb(self, rel, chain, context):
        if rel in chain:
            cycle = " -> ".join(chain + [rel])
            fail(f"{context}: CCB cycle detected: {cycle}")
        if rel in self.visited:
            return
        self.visited.add(rel)
        path = resolve_path(self.assets_dir, rel, context)
        try:
            data = json.loads(path.read_text(encoding="utf-8"))
        except (OSError, json.JSONDecodeError) as error:
            fail(f"{context}: {rel}: {error}")
        if not isinstance(data, dict) or not isinstance(data.get("nodes"), list):
            fail(f"{context}: {rel}: expected a nodes array")
        self._walk_nodes(data["nodes"], rel, chain + [rel], context)

    def _walk_nodes(self, nodes, rel, chain, context):
        for node in nodes:
            if not isinstance(node, dict):
                fail(f"{context}: {rel}: node must be an object")
            self.node_count += 1
            node_type = node.get("type", "")
            if node_type in LIST_TYPES:
                self.list_nodes += 1
            if node_type in COMPLEX_TYPES:
                self.complex_nodes += 1
            node_context = f"{context} ({rel})"
            if node_type == "CCBFile":
                child = normalize_rel(node.get("file"), node_context)
                self.ccbs.add(child)
                resolve_path(self.assets_dir, child, node_context)
                self._visit_ccb(child, chain, node_context)
            if "plist" in node:
                self._add_page_file("plists", node["plist"], node_context)
            if "texture" in node:
                self.add_file("textures", node["texture"], node_context)
            if "skeleton" in node:
                self.add_file("spine", node["skeleton"], node_context)
            if "atlas" in node:
                self._add_page_file("atlases", node["atlas"], node_context)
            for key in ("table", "config"):
                if key in node:
                    self.add_file("configs", node[key], node_context)
            if "command" in node:
                self.add_command(node["command"], node_context)
            children = node.get("children")
            if children is not None:
                if not isinstance(children, list):
                    fail(f"{node_context}: children must be an array")
                self._walk_nodes(children, rel, chain, node_context)

    def to_entry(self, module_id, panel, root):
        level = "S"
        if self.complex_nodes > 0 or self.node_count >= 200:
            level = "L"
        elif self.list_nodes > 0 or self.node_count >= 50 or len(self.commands) >= 4:
            level = "M"
        commands = [
            {"name": name or None, "cmd": f"0x{cmd:04x}"}
            for name, cmd in sorted(self.commands, key=lambda item: (item[1], item[0]))
        ]
        unlisted = [
            {"name": name or None, "cmd": f"0x{cmd:04x}"}
            for name, cmd in sorted(self.unlisted, key=lambda item: (item[1], item[0]))
        ]
        return {
            "module": module_id,
            "panel": panel,
            "root_ccb": root,
            "complexity": level,
            "review_required": level == "L" or bool(unlisted),
            "metrics": {
                "node_count": self.node_count,
                "list_node_count": self.list_nodes,
                "complex_node_count": self.complex_nodes,
                "command_count": len(commands),
            },
            "dependencies": {
                "ccbs": sorted(self.ccbs),
                "spine": sorted(self.spine),
                "atlases": sorted(self.atlases),
                "plists": sorted(self.plists),
                "textures": sorted(self.textures),
                "configs": sorted(self.configs),
            },
            "commands": commands,
            "unlisted_commands": unlisted,
        }


def build_report(scope_path, assets_dir):
    scope = load_scope(scope_path)
    index_path = assets_dir / "asset_index.json"
    try:
        index = json.loads(index_path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as error:
        fail(f"{index_path}: {error}")
    if not isinstance(index, dict) or not isinstance(index.get("entries"), list):
        fail(f"{index_path}: expected an entries array")
    panels = []
    seen = set()
    ignored = 0
    for entry in index["entries"]:
        if not isinstance(entry, dict):
            fail(f"{index_path}: entry must be an object")
        panel = entry.get("panel")
        if not isinstance(panel, str) or not panel:
            fail(f"{index_path}: entry needs a panel name")
        module_id = entry.get("module")
        if "function_type" in entry:
            function_type = entry["function_type"]
            if not isinstance(function_type, int) or isinstance(function_type, bool):
                fail(f"{index_path}: function_type must be an integer")
            owner = scope["function_type_to_module"].get(function_type)
            if owner is None:
                fail(f"{index_path}: unknown function_type 0x{function_type:x}")
            if module_id is not None and module_id != owner:
                fail(f"{index_path}: module/function_type mismatch for {panel}")
            module_id = owner
        if module_id not in scope["all_module_ids"]:
            fail(f"{index_path}: unknown module {module_id}")
        if module_id not in scope["enabled"]:
            ignored += 1
            continue
        key = (module_id, panel)
        if key in seen:
            fail(f"{index_path}: duplicate panel {module_id}/{panel}")
        seen.add(key)
        scan = PanelScan(assets_dir, scope)
        root = scan.scan_ccb(entry.get("root_ccb"), f"{module_id}/{panel}")
        panels.append(scan.to_entry(module_id, panel, root))
    panels.sort(key=lambda item: (item["module"], item["panel"], item["root_ccb"]))
    covered = {panel["module"] for panel in panels}
    counts = {level: 0 for level in ("S", "M", "L")}
    for panel in panels:
        counts[panel["complexity"]] += 1
    return {
        "schema_version": 1,
        "scope_file": relative_label(scope_path),
        "summary": {
            "enabled_modules": len(scope["enabled"]),
            "panel_count": len(panels),
            "complexity": counts,
            "ignored_disabled_entries": ignored,
        },
        "modules_without_entries": sorted(set(scope["enabled"]) - covered),
        "panels": panels,
    }


def render_markdown(report):
    summary = report["summary"]
    counts = summary["complexity"]
    lines = [
        "# Feature UI Closure Summary",
        "",
        f"- Scope file: `{report['scope_file']}`",
        f"- Enabled modules: {summary['enabled_modules']}",
        f"- Panels: {summary['panel_count']} "
        f"(S={counts['S']}, M={counts['M']}, L={counts['L']})",
        f"- Ignored disabled entries: {summary['ignored_disabled_entries']}",
        "- Modules without entries: "
        + (", ".join(f"`{name}`" for name in report["modules_without_entries"]) or "none"),
        "",
        "| Module | Panel | Level | Review | Nodes | Lists | CCB | Spine | Plist | Texture | Config | Commands |",
        "|---|---|---|---|---|---|---|---|---|---|---|---|",
    ]
    for panel in report["panels"]:
        deps = panel["dependencies"]
        metrics = panel["metrics"]
        lines.append(
            f"| {panel['module']} | {panel['panel']} | {panel['complexity']} | "
            f"{'yes' if panel['review_required'] else 'no'} | "
            f"{metrics['node_count']} | {metrics['list_node_count']} | "
            f"{len(deps['ccbs'])} | {len(deps['spine'])} | {len(deps['plists'])} | "
            f"{len(deps['textures'])} | {len(deps['configs'])} | "
            f"{metrics['command_count']} |"
        )
    for panel in report["panels"]:
        deps = panel["dependencies"]
        commands = ", ".join(
            f"`{item['name']}` (0x{int(item['cmd'], 16):04x})"
            if item["name"]
            else item["cmd"]
            for item in panel["commands"]
        ) or "none"
        lines.extend([
            "",
            f"## {panel['module']} / {panel['panel']}",
            "",
            f"- Root CCB: `{panel['root_ccb']}`",
            f"- Commands: {commands}",
        ])
        if panel["unlisted_commands"]:
            lines.append(
                "- Unlisted commands: "
                + ", ".join(item["cmd"] for item in panel["unlisted_commands"])
            )
        for key in ("ccbs", "spine", "atlases", "plists", "textures", "configs"):
            if deps[key]:
                lines.append(f"- {key}: " + ", ".join(f"`{p}`" for p in deps[key]))
    return "\n".join(lines) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--scope", type=Path, default=DEFAULT_SCOPE)
    parser.add_argument("--assets", type=Path, required=True)
    parser.add_argument("--out-json", type=Path,
                        default=ROOT / "FEATURE_UI_CLOSURE.json")
    parser.add_argument("--out-md", type=Path,
                        default=ROOT / "FEATURE_UI_CLOSURE.md")
    args = parser.parse_args()
    report = build_report(args.scope, args.assets)
    args.out_json.parent.mkdir(parents=True, exist_ok=True)
    args.out_json.write_text(
        json.dumps(report, indent=2, sort_keys=True, ensure_ascii=False) + "\n",
        encoding="utf-8")
    args.out_md.parent.mkdir(parents=True, exist_ok=True)
    args.out_md.write_text(render_markdown(report), encoding="utf-8")
    counts = report["summary"]["complexity"]
    print(f"closure ok: {report['summary']['panel_count']} panels "
          f"(S={counts['S']}, M={counts['M']}, L={counts['L']})")


if __name__ == "__main__":
    main()
