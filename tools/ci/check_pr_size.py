#!/usr/bin/env python3
"""Fail when a git diff exceeds the hand-written production code limit."""

import argparse
import re
import subprocess
import sys
from pathlib import PurePosixPath
from typing import NamedTuple

DEFAULT_LIMIT = 600
TEST_FILE_ADVISORY_LIMIT = 300
MAX_REPORTED_FILES = 10

CODE_SUFFIXES = {
    ".c", ".cc", ".cpp", ".h", ".hh", ".hpp", ".inl", ".ipp", ".ts",
    ".tsx", ".js", ".jsx", ".mjs", ".cjs", ".py", ".sql", ".sh", ".cmake",
}
CODE_NAMES = {"CMakeLists.txt"}
GENERATED_DIRS = {
    "__pycache__", "build", "coverage", "dist", "gen", "generated",
    "node_modules", "out",
}
LOCK_FILES = {"package-lock.json", "pnpm-lock.yaml"}
TEST_DIRS = {"__tests__", "test", "tests"}
TEST_SUFFIXES = (
    "_test.cc", "_test.cpp", "_test.h", "_test.hpp", ".spec.js",
    ".spec.mjs", ".spec.ts", ".spec.tsx", ".test.js", ".test.mjs",
    ".test.ts", ".test.tsx",
)
GENERATED_NAME = re.compile(r"(^|[._-])generated([._-]|$)")


class DiffEntry(NamedTuple):
    path: str
    added: int
    deleted: int

    @property
    def total(self):
        return self.added + self.deleted


def fail(message):
    raise SystemExit(f"pr size check failed: {message}")


def is_test_path(pure):
    if any(part in TEST_DIRS for part in pure.parts[:-1]):
        return True
    if pure.name.startswith("test_") and pure.name.endswith(".py"):
        return True
    return pure.name.endswith(TEST_SUFFIXES)


def is_generated_or_lock(pure):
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


def classify_path(path):
    pure = PurePosixPath(path)
    if is_generated_or_lock(pure):
        return "ignored"
    if is_test_path(pure):
        return "test"
    if pure.name in CODE_NAMES or pure.suffix.lower() in CODE_SUFFIXES:
        return "production"
    return "ignored"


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
            entries.append(DiffEntry(path, 0, 0))
            continue
        entries.append(DiffEntry(path, int(added_raw), int(deleted_raw)))
    return entries


def read_diff_numstat(base, head):
    command = [
        "git", "diff", "--numstat", "-z", "--find-renames",
        f"{base}...{head}",
    ]
    completed = subprocess.run(command, capture_output=True, check=False)
    if completed.returncode != 0:
        message = completed.stderr.decode("utf-8", errors="replace").strip()
        fail(message or "git diff failed")
    return parse_numstat_z(completed.stdout)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--base", default="refact",
        help="base git ref (use origin/refact in CI checkouts)",
    )
    parser.add_argument("--head", default="HEAD", help="head git ref")
    parser.add_argument(
        "--limit", type=int, default=DEFAULT_LIMIT,
        help=f"maximum production diff lines (default: {DEFAULT_LIMIT})",
    )
    args = parser.parse_args()
    if args.limit < 0:
        parser.error("--limit must be non-negative")
    entries = read_diff_numstat(args.base, args.head)

    production = []
    tests = []
    ignored = 0
    for entry in entries:
        category = classify_path(entry.path)
        if category == "production":
            if entry.total > 0:
                production.append(entry)
            else:
                ignored += 1
        elif category == "test":
            tests.append(entry)
        else:
            ignored += 1
    total = sum(entry.total for entry in production)
    test_total = sum(entry.total for entry in tests)
    if total <= args.limit:
        print(
            f"pr size ok: {total} production lines "
            f"(limit {args.limit}), {test_total} test lines in "
            f"{len(tests)} files, {ignored} files ignored"
        )
        for entry in tests:
            if entry.total > TEST_FILE_ADVISORY_LIMIT:
                print(
                    f"note: {entry.path} has {entry.total} changed test "
                    f"lines (suggested <= {TEST_FILE_ADVISORY_LIMIT})",
                    file=sys.stderr,
                )
        return 0

    print(
        f"pr size check failed: {total} production lines "
        f"exceeds limit {args.limit}",
        file=sys.stderr,
    )
    production.sort(key=lambda entry: (-entry.total, entry.path))
    for entry in production[:MAX_REPORTED_FILES]:
        print(
            f"  {entry.path}: +{entry.added} -{entry.deleted}",
            file=sys.stderr,
        )
    if len(production) > MAX_REPORTED_FILES:
        print(
            f"  ... and {len(production) - MAX_REPORTED_FILES} more files",
            file=sys.stderr,
        )
    print(
        f"hint: split this task into smaller PRs "
        f"(target <= 400, hard limit {args.limit})",
        file=sys.stderr,
    )
    return 1


if __name__ == "__main__":
    sys.exit(main())
