#!/usr/bin/env python3
"""Fail when C++ modules or client features cross dependency boundaries.

- C++ under server/src/: no private includes from another modules/<feature>/.
  modules/api/ and modules/manifest.cc are the public seams.
- client/features/<feature>/: no private paths of another feature; only the
  public feature entry (index) is allowed.
- client/packages/{wire,protocol,core}/: no 'cc' or 'cc/...' engine imports.
"""

import argparse
import posixpath
import re
import sys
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


class Violation(NamedTuple):
    path: str
    line: int
    rule: str
    message: str


def strip_comments(text):
    """Return (line_number, code) pairs with C/C++ and TS comments removed."""
    result = []
    in_block = False
    for number, raw in enumerate(text.splitlines(), 1):
        out = []
        quote = None
        index = 0
        while index < len(raw):
            char = raw[index]
            if in_block:
                if raw.startswith("*/", index):
                    in_block = False
                    index += 2
                    out.append(" ")
                else:
                    index += 1
                continue
            if quote is not None:
                out.append(char)
                if char == "\\" and index + 1 < len(raw):
                    out.append(raw[index + 1])
                    index += 2
                    continue
                if char == quote:
                    quote = None
                index += 1
                continue
            if char in "'\"`":
                quote = char
                out.append(char)
                index += 1
                continue
            if raw.startswith("//", index):
                break
            if raw.startswith("/*", index):
                in_block = True
                index += 2
                out.append(" ")
                continue
            out.append(char)
            index += 1
        result.append((number, "".join(out)))
    return result


def iter_ts_imports(lines):
    """Yield (line_number, module_specifier) for import/export statements."""
    pending_line = None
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
        if not STATEMENT_START_RE.match(line):
            continue
        match = FROM_RE.search(line)
        if match:
            yield number, match.group(1)
        elif ";" not in line:
            pending_line = number


def read_lines(path):
    return strip_comments(path.read_text(encoding="utf-8", errors="replace"))


def resolve_feature_spec(relative_path, specifier):
    if specifier.startswith("."):
        resolved = posixpath.normpath(
            posixpath.join(posixpath.dirname(relative_path), specifier))
    else:
        resolved = specifier.lstrip("/")
        for prefix in ALIAS_PREFIXES:
            if resolved.startswith(prefix):
                resolved = resolved[len(prefix):]
                break
    match = FEATURE_SPEC_RE.match(resolved)
    if not match:
        return None
    return match.group(1), match.group(2) or ""


def check_cpp_file(relative_path, lines, violations):
    parts = PurePosixPath(relative_path).parts
    current = parts[3] if len(parts) >= 5 and parts[2] == "modules" else None
    is_manifest = parts[:4] == ("server", "src", "modules", "manifest.cc")
    for number, line in lines:
        match = INCLUDE_RE.match(line)
        if not match:
            continue
        spec = match.group(1)
        target_path = spec
        if spec.startswith("."):
            target_path = posixpath.normpath(
                posixpath.join(posixpath.dirname(relative_path), spec))
        module_match = MODULE_INCLUDE_RE.match(target_path)
        if not module_match:
            continue
        target = module_match.group(1)
        if target in ("api", current) or is_manifest:
            continue
        owner = f"module '{current}'" if current else "non-module code"
        violations.append(Violation(
            relative_path, number, "cpp-cross-module-include",
            f"{owner} includes private header from module '{target}': {spec}",
        ))


def check_feature_file(relative_path, lines, violations):
    current = PurePosixPath(relative_path).parts[2]
    for number, spec in iter_ts_imports(lines):
        target = resolve_feature_spec(relative_path, spec)
        if target is None:
            continue
        feature, subpath = target
        if feature == current or subpath in PUBLIC_FEATURE_ENTRIES:
            continue
        violations.append(Violation(
            relative_path, number, "ts-cross-feature-import",
            f"feature '{current}' imports private path of feature "
            f"'{feature}': {spec}",
        ))


def check_package_file(relative_path, lines, violations):
    package = PurePosixPath(relative_path).parts[2]
    if package not in PURE_PACKAGES:
        return
    for number, spec in iter_ts_imports(lines):
        if spec == "cc" or spec.startswith("cc/"):
            violations.append(Violation(
                relative_path, number, "ts-pure-package-import-cc",
                f"pure package '{package}' must not import engine module: "
                f"{spec}",
            ))


def iter_files(root, relative_dir, suffixes):
    base = root / relative_dir
    if not base.is_dir():
        return
    for path in sorted(base.rglob("*")):
        if not path.is_file() or path.suffix.lower() not in suffixes:
            continue
        parts = path.relative_to(root).parts
        if any(part in SKIP_DIRS or part.startswith(".") for part in parts[:-1]):
            continue
        yield path


def collect(root):
    violations = []
    cpp_count = 0
    client_count = 0
    for path in iter_files(root, "server/src", CPP_SUFFIXES):
        cpp_count += 1
        relative = path.relative_to(root).as_posix()
        check_cpp_file(relative, read_lines(path), violations)
    for path in iter_files(root, "client", CLIENT_SUFFIXES):
        relative = path.relative_to(root).as_posix()
        parts = PurePosixPath(relative).parts
        if len(parts) < 4 or parts[1] not in ("features", "packages"):
            continue
        client_count += 1
        if parts[1] == "features":
            check_feature_file(relative, read_lines(path), violations)
        else:
            check_package_file(relative, read_lines(path), violations)
    violations.sort(key=lambda item: (item.path, item.line, item.rule,
                                      item.message))
    return violations, cpp_count, client_count


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--root", type=Path, default=ROOT,
        help="repository root to scan (default: this worktree)")
    args = parser.parse_args()
    if not args.root.is_dir():
        parser.error(f"root directory does not exist: {args.root}")
    root = args.root.resolve()
    violations, cpp_count, client_count = collect(root)
    for violation in violations:
        print(f"{violation.path}:{violation.line}: {violation.rule}: "
              f"{violation.message}", file=sys.stderr)
    summary = (f"{len(violations)} violation(s) in {cpp_count} C++ files and "
               f"{client_count} client files")
    if violations:
        print(f"boundary check failed: {summary}", file=sys.stderr)
        return 1
    print(f"boundary check ok: {summary}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
