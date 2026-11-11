#!/usr/bin/env python3
"""Turn DecompileAll's raw output into a readable source tree.

Ghidra's decompiler prints function names as whatever is in the listing.  With a
fully analysed project that is already the demangled C++ name, but the symbol
strings still leak in two places: `-noanalysis` runs, and the many call sites
whose target Ghidra kept as the raw dynamic-symbol name.  Either way the bodies
read like

    _ZN9SerBuffer10WriteUINT16Et(puVar2,0x2902);

which is correct but unreadable.  This pass rewrites every `_Z...` token against
the demangled symbol table we already have, moves each function into
`readable/<Class>/<method>.c`, and prints coverage so a bad rewrite cannot pass
silently.

The symbol table is `artifacts/allsyms.txt` (address + mangled) joined
line-for-line with `reverse/work/symbols_demangled.txt` (demangled) -- both are
the same 91,993-entry `llvm-nm -D` dump, which is why the join is by line number
rather than by parsing mangled names.

Usage:
  python3 tools/decompile_index.py --code /tmp/pkq-code --out reverse/code
  python3 tools/decompile_index.py --code /tmp/pkq-code --stats-only
"""
import argparse
import collections
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)                     # server/
REPO = os.path.dirname(ROOT)                     # pkq/

ALLSYMS = os.path.join(ROOT, 'artifacts', 'allsyms.txt')
DEMANGLED = os.path.join(REPO, 'reverse', 'work', 'symbols_demangled.txt')

# Itanium mangling: _Z followed by name fragments.  Locally-cloned symbols add a
# '.' suffix, so that has to be in the class.  Keep it greedy but stop at
# anything that cannot appear in a mangled name.
MANGLED = re.compile(r'\b_Z[0-9A-Za-z_.$]*')

# Names that are mangled but not in the exported table, so they need a small
# hand-written fallback to stay readable.
HANDWRITTEN = {
    '_Znwm': 'operator new(unsigned long)',
    '_Znam': 'operator new[](unsigned long)',
    '_ZdlPv': 'operator delete(void*)',
    '_ZdaPv': 'operator delete[](void*)',
    '_Znwj': 'operator new(unsigned int)',
    '_ZdlPvm': 'operator delete(void*, unsigned long)',
}


def load_symbols() -> dict:
    """mangled -> demangled, joined by line number."""
    try:
        with open(ALLSYMS, 'r', errors='replace') as fh:
            syms = [line.split(None, 1) for line in fh if line.strip()]
        with open(DEMANGLED, 'r', errors='replace') as fh:
            dem = fh.read().splitlines()
    except FileNotFoundError as exc:
        print('missing symbol table: %s' % exc, file=sys.stderr)
        return dict(HANDWRITTEN)
    table = dict(HANDWRITTEN)
    for i, parts in enumerate(syms):
        if len(parts) != 2 or i >= len(dem):
            continue
        _addr, mangled = parts
        table.setdefault(mangled.strip(), dem[i])
    return table


def sanitize(name: str) -> str:
    out = name.replace('::', '__')
    out = re.sub(r'[^A-Za-z0-9_.<>~-]', '_', out)
    return (out[:150] or 'empty')


def rectify(body: str, table: dict) -> tuple[str, list[str]]:
    """Rewrite mangled tokens; return (new text, names that had no translation)."""
    missing = []

    def sub(match):
        token = match.group(0)
        hit = table.get(token)
        if hit is None:
            # A trailing '.' only appears on local clones; retry without it.
            bare = token.rstrip('.')
            hit = table.get(bare)
            if hit is not None:
                return hit + token[len(bare):]
            missing.append(token)
            return token
        return hit

    return MANGLED.sub(sub, body), missing


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument('--code', required=True,
                        help='directory DecompileAll wrote (index.jsonl + src/)')
    parser.add_argument('--out', default=None,
                        help='where to write readable/<Class>/<method>.c')
    parser.add_argument('--stats-only', action='store_true')
    parser.add_argument('--top', type=int, default=25)
    args = parser.parse_args()

    index_path = os.path.join(args.code, 'index.jsonl')
    rows = []
    with open(index_path, 'r', errors='replace') as fh:
        for line in fh:
            line = line.strip()
            if line:
                rows.append(json.loads(line))
    print('functions in index: %d' % len(rows))

    table = load_symbols()
    print('symbol table entries: %d' % len(table))

    for row in rows:
        row['demangled'] = table.get(row['name'], table.get(row['full'], row['full']))

    per_ns = collections.Counter()
    for row in rows:
        per_ns[demangle_ns(row['demangled'])] += 1

    failed = [r for r in rows if not r.get('ok')]
    print('decompile failures: %d' % len(failed))
    with open(os.path.join(args.code, '_failures.txt'), 'a') as fh:
        for r in failed:
            fh.write('%s %s\n' % (r['addr'], r['demangled']))

    print('\nnamespaces (top %d):' % args.top)
    for ns, n in per_ns.most_common(args.top):
        print('  %-40s %5d' % (ns, n))

    if args.stats_only:
        return 0
    if not args.out:
        print('--out not given; nothing written')
        return 0

    total_missing = collections.Counter()
    written = 0
    # Overloads collapse to the same method name once the argument list is gone
    # (the analysed index already carries demangled names without signatures),
    # so a plain file-per-method layout silently overwrites them: 91,819
    # functions became 69,978 files before this was caught.  Disambiguate by
    # appending the address only when a name collides, so the common case stays
    # `Class/method.c` and nothing is ever lost.
    used = set()
    for row in rows:
        src = os.path.join(args.code, 'src',
                           sanitize_ghidra_ns(row['ns']),
                           sanitize_ghidra_name(row['name']) + '.c')
        try:
            with open(src, 'r', errors='replace') as fh:
                raw = fh.read()
        except FileNotFoundError:
            continue
        body, missing = rectify(raw, table)
        for m in missing:
            total_missing[m] += 1
        ns = demangle_ns(row['demangled'])
        method = row['demangled'].rsplit('::', 1)[-1]
        dest = os.path.join(args.out, 'readable', sanitize(ns))
        os.makedirs(dest, exist_ok=True)
        key = (sanitize(ns), sanitize(method))
        if key in used:
            key = (key[0], '%s_%s' % (key[1], row['addr']))
        used.add(key)
        head = ('// %s\n// addr %s  size %s bytes  decompiled in %s ms\n'
                % (row['demangled'], row['addr'], row['size'], row['ms']))
        if row['callers']:
            head += '// callers: %s\n' % ', '.join(
                table.get(c, c) for c in row['callers'])
        if row['callees']:
            head += '// callees: %s\n' % ', '.join(
                table.get(c, c) for c in row['callees'][:16])
        with open(os.path.join(dest, key[1] + '.c'), 'w') as fh:
            fh.write(head + '\n' + body)
        written += 1

    print('\nwrote %d functions under %s/readable' % (written, args.out))
    if total_missing:
        print('untranslated mangled tokens: %d distinct (top 10)' % len(total_missing))
        for tok, n in total_missing.most_common(10):
            print('  %-50s %4d' % (tok, n))
    else:
        print('untranslated mangled tokens: 0')
    return 0


def demangle_ns(demangled: str) -> str:
    """Class/namespace part of a demangled name ('' -> global)."""
    if '::' not in demangled:
        return 'global'
    head = demangled.split('(', 1)[0]
    return head.rsplit('::', 1)[0] or 'global'


def sanitize_ghidra_ns(ns: str) -> str:
    out = ns.replace('::', '__')
    out = re.sub(r'[^A-Za-z0-9_.<>~-]', '_', out)
    return out[:120] or 'global'


def sanitize_ghidra_name(name: str) -> str:
    out = re.sub(r'[^A-Za-z0-9_.<>~-]', '_', name)
    return out[:120] or 'empty'


if __name__ == '__main__':
    sys.exit(main())
