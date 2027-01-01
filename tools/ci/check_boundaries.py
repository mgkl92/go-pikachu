#!/usr/bin/env python3
"""Fail when C++ modules or client features cross dependency boundaries."""

from __future__ import annotations

import argparse
import posixpath
import re
import sys
from collections.abc import Iterator
from pathlib import Path, PurePosixPath
from typing import NamedTuple

ROOT = Path(__file__).resolve().parents[2]
CPP_SUFFIXES = {".cc", ".cpp", ".cxx", ".h", ".hh", ".hpp", ".inl", ".ipp"}
CLIENT_SUFFIXES = {".ts", ".tsx", ".js", ".jsx", ".mjs", ".cjs"}
PURE_PACKAGES = {"wire", "protocol", "core"}
SKIP_DIRS = {".git", "build", "coverage", "dist", "node_modules", "out"}
PUBLIC_FEATURE_ENTRIES = {"", "index", "index.ts", "index.tsx", "index.js"}
ALIAS_PREFIXES = ("@/", "~/", "@app/", "@client/")
INCLUDE_RE = re.compile(r'^\s*#\s*include\s*[<"]([^>"]+)[>"]')
MODULE_INCLUDE_RE = re.compile(r"^(?:server/src/)?modules/([^/]+)(?:/|$)")
FEATURE_SPEC_RE = re.compile(
    r"^(?:client/)?features/([A-Za-z0-9_-]+)(?:/(.*))?$")
STATEMENT_START_RE = re.compile(r"^\s*(?:import|export)\b")
SIDE_EFFECT_IMPORT_RE = re.compile(r"""^\s*import\s*['"]([^'"]+)['"]""")
DYNAMIC_IMPORT_RE = re.compile(r"""\bimport\s*\(\s*['"]([^'"]+)['"]""")
FROM_RE = re.compile(r"""\bfrom\s*['"]([^'"]+)['"]""")
COMMENT_OR_STRING_RE = re.compile(
    r"""(?P<quote>"(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*')"""
    r"""|(?P<raw>R"(?P<delim>[^()\s\\]{0,16})\(.*?\)(?P=delim)")"""
    r"""|(?P<template>`(?:\\.|[^`\\])*`)|(?P<line>//[^\n]*)"""
    r"""|(?P<block>/\*.*?\*/)""", re.DOTALL)


class Violation(NamedTuple):
    path: str
    line: int
    rule: str
    message: str


Lines = list[tuple[int, str]]
Violations = list[Violation]


def _strip_match(match: re.Match[str]) -> str:
    value = match.group(0)
    if match.group("quote") is not None:
        return value
    if match.group("raw") is not None or match.group("template") is not None:
        return "".join("\n" if char == "\n" else " " for char in value)
    return "\n" * value.count("\n")


def strip_comments(text: str) -> Lines:
    stripped = COMMENT_OR_STRING_RE.sub(_strip_match, text)
    return list(enumerate(stripped.splitlines(), 1))


def iter_ts_imports(lines: Lines) -> Iterator[tuple[int, str]]:
    pending_line: int | None = None
    for number, line in lines:
        side_effect = SIDE_EFFECT_IMPORT_RE.match(line)
        if side_effect:
            yield number, side_effect.group(1)
            continue
        for match in DYNAMIC_IMPORT_RE.finditer(line):
            yield number, match.group(1)
        if pending_line is not None:
            match = FROM_RE.search(line)
            if match:
                yield pending_line, match.group(1)
                pending_line = None
            elif ";" in line:
                pending_line = None
            continue
        if STATEMENT_START_RE.match(line):
            match = FROM_RE.search(line)
            if match:
                yield number, match.group(1)
            elif ";" not in line:
                pending_line = number


def read_code_lines(path: Path) -> Lines:
    return strip_comments(path.read_text(encoding="utf-8", errors="replace"))


def resolve_feature_spec(
    relative_path: str, specifier: str) -> tuple[str, str] | None:
    if specifier.startswith("."):
        base = posixpath.dirname(relative_path)
        resolved = posixpath.normpath(posixpath.join(base, specifier))
    else:
        resolved = specifier.lstrip("/")
        for prefix in ALIAS_PREFIXES:
            if resolved.startswith(prefix):
                resolved = resolved[len(prefix):]
                break
        if not FEATURE_SPEC_RE.match(resolved) and "features/" in resolved:
            resolved = resolved[resolved.index("features/"):]
    match = FEATURE_SPEC_RE.match(resolved)
    if not match:
        return None
    return match.group(1), match.group(2) or ""


def module_of(parts: tuple[str, ...]) -> str | None:
    if len(parts) >= 5 and parts[:3] == ("server", "src", "modules"):
        return parts[3]
    return None


def client_owner(parts: tuple[str, ...]) -> tuple[str, str] | None:
    if len(parts) >= 4 and parts[1] in ("features", "packages"):
        return parts[1], parts[2]
    return None


def check_cpp_file(
    relative_path: str, lines: Lines, modules: set[str]) -> Violations:
    parts = PurePosixPath(relative_path).parts
    current = module_of(parts)
    is_manifest = parts[:4] == ("server", "src", "modules", "manifest.cc")
    violations: Violations = []
    for number, line in lines:
        match = INCLUDE_RE.match(line)
        if not match:
            continue
        spec = match.group(1)
        target_path = spec
        if spec.startswith("."):
            base = posixpath.dirname(relative_path)
            target_path = posixpath.normpath(posixpath.join(base, spec))
        module_match = MODULE_INCLUDE_RE.match(target_path)
        target = module_match.group(1) if module_match else None
        if target is None and current and "/" in target_path:
            head = target_path.split("/", 1)[0]
            if head in modules:
                target = head
        if target is None or target in ("api", current) or is_manifest:
            continue
        owner = f"module '{current}'" if current else "non-module code"
        violations.append(Violation(
            relative_path, number, "cpp-cross-module-include",
            f"{owner} includes private header from module '{target}': {spec}",
        ))
    return violations


def check_feature_file(relative_path: str, lines: Lines) -> Violations:
    owner = client_owner(PurePosixPath(relative_path).parts)
    if owner is None or owner[0] != "features":
        return []
    current = owner[1]
    violations: Violations = []
    for number, spec in iter_ts_imports(lines):
        target = resolve_feature_spec(relative_path, spec)
        if target is None:
            continue
        feature, subpath = target
        if feature == current or subpath in PUBLIC_FEATURE_ENTRIES:
            continue
        violations.append(Violation(
            relative_path, number, "ts-cross-feature-import",
            f"feature '{current}' imports private path of "
            f"feature '{feature}': {spec}"))
    return violations


def check_package_file(relative_path: str, lines: Lines) -> Violations:
    owner = client_owner(PurePosixPath(relative_path).parts)
    if owner is None or owner[0] != "packages":
        return []
    package = owner[1]
    if package not in PURE_PACKAGES:
        return []
    return [
        Violation(relative_path, number, "ts-pure-package-import-cc",
                  f"pure package '{package}' must not import engine: {spec}")
        for number, spec in iter_ts_imports(lines)
        if spec == "cc" or spec.startswith("cc/")
    ]


def iter_files(
    root: Path, relative_dir: str, suffixes: set[str]
) -> Iterator[Path]:
    base = root / relative_dir
    if not base.is_dir():
        return
    for path in sorted(base.rglob("*")):
        if not path.is_file() or path.suffix.lower() not in suffixes:
            continue
        parts = path.relative_to(root).parts
        if any(p in SKIP_DIRS or p.startswith(".") for p in parts[:-1]):
            continue
        yield path


def collect(root: Path) -> tuple[Violations, int, int]:
    cpp_files = list(iter_files(root, "server/src", CPP_SUFFIXES))
    modules = {module for path in cpp_files
               if (module := module_of(path.relative_to(root).parts))}
    violations: Violations = []
    for path in cpp_files:
        relative = path.relative_to(root).as_posix()
        lines = read_code_lines(path)
        violations.extend(check_cpp_file(relative, lines, modules))
    client_count = 0
    for path in iter_files(root, "client", CLIENT_SUFFIXES):
        relative = path.relative_to(root).as_posix()
        owner = client_owner(PurePosixPath(relative).parts)
        if owner is None:
            continue
        client_count += 1
        lines = read_code_lines(path)
        if owner[0] == "features":
            violations.extend(check_feature_file(relative, lines))
        else:
            violations.extend(check_package_file(relative, lines))
    violations.sort(
        key=lambda item: (item.path, item.line, item.rule, item.message))
    return violations, len(cpp_files), client_count


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=ROOT,
                        help="repository root to scan")
    args = parser.parse_args()
    if not args.root.is_dir():
        parser.error(f"root directory does not exist: {args.root}")
    root = args.root.resolve()
    violations, cpp_count, client_count = collect(root)
    for violation in violations:
        print(f"{violation.path}:{violation.line}: "
              f"{violation.rule}: {violation.message}", file=sys.stderr)
    summary = (f"{len(violations)} violation(s) in {cpp_count} C++ files "
               f"and {client_count} client files")
    if violations:
        print(f"boundary check failed: {summary}", file=sys.stderr)
        return 1
    print(f"boundary check ok: {summary}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
