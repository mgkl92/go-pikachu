#!/usr/bin/env python3
"""Fail when a git diff exceeds the hand-written production code limit."""

import argparse
import re
import subprocess
import sys
from pathlib import PurePosixPath

DEFAULT_LIMIT = 600

CODE_SUFFIXES = {
    ".c", ".cc", ".cpp", ".cxx", ".h", ".hh", ".hpp", ".hxx", ".inl",
    ".ipp", ".ts", ".tsx", ".js", ".jsx", ".mjs", ".cjs", ".py", ".sql",
    ".sh", ".bash", ".cmake",
}
CODE_NAMES = {"CMakeLists.txt"}
GENERATED_DIRS = {
    "__pycache__", "build", "coverage", "dist", "gen", "generated",
    "node_modules", "out",
}
LOCK_FILES = {
    "Cargo.lock", "Gemfile.lock", "bun.lock", "bun.lockb", "composer.lock",
    "package-lock.json", "pnpm-lock.yaml", "poetry.lock", "uv.lock",
    "yarn.lock",
}
TEST_DIRS = {"__tests__", "test", "tests"}
TEST_SUFFIXES = (
    "_test.cc", "_test.cpp", "_test.h", "_test.hpp", ".spec.js",
    ".spec.jsx", ".spec.mjs", ".spec.ts", ".spec.tsx", ".test.js",
    ".test.jsx", ".test.mjs", ".test.ts", ".test.tsx",
)
GENERATED_NAME = re.compile(r"(^|[._-])generated([._-]|$)")


def is_test_path(path):
    pure = PurePosixPath(path)
    if any(part in TEST_DIRS for part in pure.parts[:-1]):
        return True
    if pure.name.startswith("test_") and pure.name.endswith(".py"):
        return True
    return pure.name.endswith(TEST_SUFFIXES)


def is_generated_or_lock(path):
    pure = PurePosixPath(path)
    if any(part in GENERATED_DIRS for part in pure.parts[:-1]):
        return True
    name = pure.name
    if name in LOCK_FILES or name.endswith(".lock"):
        return True
    if name.endswith("-lock.json") or name.endswith(".min.js"):
        return True
    if name.endswith(".min.css"):
        return True
    return GENERATED_NAME.search(name) is not None


def is_production_path(path):
    if is_test_path(path) or is_generated_or_lock(path):
        return False
    pure = PurePosixPath(path)
    if pure.name in CODE_NAMES:
        return True
    return pure.suffix.lower() in CODE_SUFFIXES


def parse_numstat_z(output):
    entries = []
    tokens = output.split(b"\0")
    index = 0
    while index < len(tokens):
        token = tokens[index]
        index += 1
        if not token:
            continue
        parts = token.split(b"\t", 2)
        if len(parts) != 3:
            continue
        added_raw, deleted_raw, path_raw = parts
        if not path_raw:
            if index + 1 >= len(tokens):
                break
            index += 1  # Skip the old path of a rename.
            path_raw = tokens[index]
            index += 1
        path = path_raw.decode("utf-8", errors="surrogateescape")
        if added_raw == b"-" or deleted_raw == b"-":
            entries.append((path, 0, 0))
            continue
        entries.append((path, int(added_raw), int(deleted_raw)))
    return entries


def read_diff_numstat(base, head):
    command = [
        "git", "diff", "--numstat", "-z", "--find-renames",
        f"{base}...{head}",
    ]
    completed = subprocess.run(command, capture_output=True, check=False)
    if completed.returncode != 0:
        message = completed.stderr.decode("utf-8", errors="replace").strip()
        raise RuntimeError(message or "git diff failed")
    return parse_numstat_z(completed.stdout)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--base", default="refact", help="base git ref")
    parser.add_argument("--head", default="HEAD", help="head git ref")
    parser.add_argument(
        "--limit", type=int, default=DEFAULT_LIMIT,
        help=f"maximum production diff lines (default: {DEFAULT_LIMIT})",
    )
    args = parser.parse_args()
    if args.limit < 0:
        parser.error("--limit must be non-negative")
    try:
        entries = read_diff_numstat(args.base, args.head)
    except RuntimeError as error:
        print(f"pr size check failed: {error}", file=sys.stderr)
        return 2

    production = [
        (path, added, deleted)
        for path, added, deleted in entries
        if is_production_path(path) and added + deleted > 0
    ]
    total = sum(added + deleted for _, added, deleted in production)
    ignored = len(entries) - len(production)
    if total <= args.limit:
        print(
            f"pr size ok: {total} production lines "
            f"(limit {args.limit}, {ignored} files ignored)"
        )
        return 0

    print(
        f"pr size check failed: {total} production lines "
        f"exceeds limit {args.limit}",
        file=sys.stderr,
    )
    production.sort(key=lambda item: (-(item[1] + item[2]), item[0]))
    for path, added, deleted in production[:10]:
        print(f"  {path}: +{added} -{deleted}", file=sys.stderr)
    if len(production) > 10:
        print(f"  ... and {len(production) - 10} more files", file=sys.stderr)
    return 1


if __name__ == "__main__":
    sys.exit(main())
