#!/usr/bin/env python3
"""Mark the normal (page 1) chapters up to <chapter> as cleared for one role.

Why this exists: several panels are gated behind chapter progress that only a
long manual run can produce, and the acceptance checks for those panels need a
role that has already been there. Seeding `dungeon_clear` writes exactly the rows
`cs_battle_challenge` would have written (same table, same columns, three stars
by default), so the server reads it back through the normal code path
(Role::DungeonStars -> World::ChapterCompleted) and there is nothing to undo once
the role fights for real.

Concretely it is what opens the 道馆 (World::DojangFeatureOpen reads
xml/dojangchapter's `unlockchapterid`, 1006 = 普通第6章).

Examples:
    # what a fresh role would look like, no writes
    python3 tools/seed_chapter_progress.py --db data/pkq.db --account vsh11106 \\
        --through 1006 --dry-run
    # open the 道馆 on the demo database (stop the server first, it caches roles)
    pkill -f "pkq-server --port 12381"
    python3 tools/seed_chapter_progress.py --db data/pkq.db --account vsh11106 \\
        --through 1006
"""
import argparse
import os
import sqlite3
import sys

DEFAULT_TABLES = os.environ.get(
    "PKQ_TABLES",
    os.path.expanduser("~/pi-cwd/20261023/pkq/reverse/work/decoded_xb/xml"))


def read_file(path: str) -> str:
    try:
        with open(path, encoding="utf-8", errors="replace") as handle:
            return handle.read()
    except OSError:
        return ""


def page_one_chapters(tables: str) -> list[tuple[int, int]]:
    """(chapterId, number) of chapterlist, i.e. the normal difficulty page.

    chapterlist2/chapterlist3 are the hard and archipelago pages: they restart
    their numbering at 1 and no dojang gate points at them, so they stay out.
    """
    text = read_file(os.path.join(tables, "chapter", "chapterlist"))
    chapters = []
    for line in text.splitlines():
        if "chapter id=" not in line:
            continue
        attributes = dict(
            pair.split("=", 1) for pair in line.replace("/>", "").split()
            if "=" in pair)
        chapter_id = attributes.get("id", "").strip('"')
        number = attributes.get("number", "").strip('"')
        if chapter_id.isdigit() and number.isdigit():
            chapters.append((int(chapter_id), int(number)))
    return sorted(chapters, key=lambda row: row[1])


def chapter_dungeons(tables: str, chapter_id: int) -> list[int]:
    text = read_file(os.path.join(tables, "chapter", f"chapter_{chapter_id}"))
    ids = []
    for line in text.splitlines():
        stripped = line.strip()
        if not stripped.startswith("ID"):
            continue
        value = stripped.split("=", 1)[1].strip().strip('"')
        if value.isdigit():
            ids.append(int(value))
    return ids


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--db", required=True, help="server database to write")
    parser.add_argument("--account", required=True, help="role name inside that db")
    parser.add_argument("--through", type=int, default=1006,
                        help="chapter id to progress to (default 1006 = 普通第6章)")
    parser.add_argument("--stars", type=int, default=3, choices=(1, 2, 3),
                        help="star rating to write for every dungeon (default 3)")
    parser.add_argument("--tables", default=DEFAULT_TABLES,
                        help="decoded_xb/xml directory (PKQ_TABLES)")
    parser.add_argument("--dry-run", action="store_true")
    args = parser.parse_args()

    chapters = page_one_chapters(args.tables)
    if not chapters:
        print(f"cannot read {args.tables}/chapter/chapterlist", file=sys.stderr)
        return 1
    target = [row for row in chapters if row[0] <= args.through]
    if not target or target[-1][0] != args.through:
        print(f"chapter {args.through} is not on the normal page", file=sys.stderr)
        return 1

    dungeons = [dungeon_id for chapter_id, _ in target
                for dungeon_id in chapter_dungeons(args.tables, chapter_id)]
    if not dungeons:
        print(f"no dungeon rows for chapters up to {args.through}", file=sys.stderr)
        return 1

    connection = sqlite3.connect(args.db)
    try:
        row = connection.execute("SELECT id, level FROM role WHERE name = ?",
                                 (args.account,)).fetchone()
        if row is None:
            print(f"no role named {args.account} in {args.db}", file=sys.stderr)
            return 1
        role_id, level = row
        done = connection.execute(
            "SELECT COUNT(*) FROM dungeon_clear WHERE role_id = ? AND dungeon_id IN "
            f"({','.join('?' * len(dungeons))})", [role_id, *dungeons]).fetchone()[0]
        print(f"role {args.account} (id {role_id}, level {level}): "
              f"{len(target)} chapters / {len(dungeons)} dungeons, {done} already cleared")
        if args.dry_run:
            print("dry run: nothing written")
            return 0
        connection.executemany(
            "INSERT INTO dungeon_clear(role_id, dungeon_id, stars, best_rounds) "
            "VALUES (?, ?, ?, 1) ON CONFLICT(role_id, dungeon_id) DO UPDATE SET "
            "stars = max(stars, excluded.stars)",
            [(role_id, dungeon_id, args.stars) for dungeon_id in dungeons])
        # highest_stage counts completed normal chapters (cs_battle_challenge bumps
        # it the same way), so keep the snapshot consistent with the new rows.
        highest = max(number for _, number in target)
        connection.execute("UPDATE role SET highest_stage = max(highest_stage, ?) "
                           "WHERE id = ?", (highest, role_id))
        connection.commit()
        print(f"wrote {len(dungeons)} dungeon_clear rows, highest_stage >= {highest}")
    finally:
        connection.close()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
