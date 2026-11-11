#!/usr/bin/env python3
"""Recover the whole client protocol table from the decompiled tree.

`reverse/CODE_MAP.md` turned the client into readable C; this turns that C into
the thing every server slice actually needs: for each command number, who sends
it, with what payload, which dispatcher routes it, and which handler parses the
reply with which field sequence.

Four mechanical shapes make this extractable without guessing:

1. `*::RegisterProto` registers every *reply* it accepts, one call per command:
       SocketClient::registerResponseObject(client, (fn*)0x28a2,
                                            (CCObject*)onServerMsgRecv);
   That is the authoritative cmd -> dispatcher map; nothing has to be inferred
   from handler names.

2. A request builder writes its own id and the reply id it expects:
       SerBuffer::WriteUINT16(buf, 0x2d5b);
       *(undefined2 *)(req + 0x20) = 0x2d5c;

3. A dispatcher reads the id into a local and then compares it down a flat
   if-chain, each arm calling exactly one handler:
       SerBuffer::ReadUINT16(buf, &local_a);
       if (local_a == 0x28fd) { sc_ger_second_transmigration(this, buf); ... }

4. A parser's field order *is* its Read* sequence, and struct parsers are called
   from the outer parser, so nesting falls out of the call graph
   `DecompileAll.java` already recorded.

Outputs (under --code):
  protocol.jsonl   one record per command
  protocol.md      the same as a table, for reading

Usage:
  python3 tools/proto_extract.py --code reverse/code
  python3 tools/proto_extract.py --code reverse/code --cmd 0x2d5b
  python3 tools/proto_extract.py --code reverse/code --missing
"""
import argparse
import collections
import json
import os
import re
import sys

READ = re.compile(r'SerBuffer::(ReadString|ReadUINT8|ReadUINT16|ReadUINT32|ReadUINT64|'
                  r'ReadUINT128|PreReadUINT8|PreReadUINT16|PreReadUINT32|PreReadUINT64|'
                  r'SkipUINT8|SkipUINT16|SkipUINT32|SkipUINT64)\s*\(')
WRITE = re.compile(r'SerBuffer::(WriteString|WriteUINT8|WriteUINT16|WriteUINT32|'
                   r'WriteUINT64|WriteUINT128)\s*\(')

WROTE_CMD = re.compile(r'SerBuffer::WriteUINT16\s*\([^,]+,\s*0x([0-9a-fA-F]+)\s*\)')
EXPECTS = re.compile(r'\*\s*\(\s*undefined2\s*\*\s*\)\s*\(\s*\w+\s*\+\s*0x20\s*\)\s*='
                     r'\s*0x([0-9a-fA-F]+)')
CMD_READ = re.compile(r'SerBuffer::ReadUINT16\s*\([^,]+,\s*&(\w+)\s*\)')
# Large dispatchers render as a switch, not an if-chain: Ghidra emits
# `case 0x28a2: ... break;` per command.  Across the 43 managers that is ~1,385
# cases, i.e. the authoritative cmd -> handler map.  (RegisterProto only
# registers ~400 of them, so it is a cross-check, not the source.)
CASE = re.compile(r'\bcase\s+0x([0-9a-fA-F]{4})\s*:')
CMP = re.compile(r'\b(\w+)\s*==\s*0x([0-9a-fA-F]{4})\b')
# A handler call inside a dispatcher arm is usually *unqualified* (same class),
# so `sc_ger_info(this, buf)` has no '::' at all.  Match bare identifiers and
# resolve them against the dispatcher's own namespace.
CALL = re.compile(r'\b([A-Za-z_]\w*(?:::~?[A-Za-z_]\w*)*)\s*\(')
KEYWORDS = {'if', 'while', 'for', 'switch', 'return', 'goto', 'sizeof', 'else',
            'do', 'case', 'break', 'continue', 'defined'}

TYPE_OF = {
    'ReadUINT8': 'u8', 'ReadUINT16': 'u16', 'ReadUINT32': 'u32',
    'ReadUINT64': 'u64', 'ReadUINT128': 'u128', 'ReadString': 'string',
    'PreReadUINT8': 'u8(pre)', 'PreReadUINT16': 'u16(pre)',
    'PreReadUINT32': 'u32(pre)', 'PreReadUINT64': 'u64(pre)',
    'SkipUINT8': 'skip8', 'SkipUINT16': 'skip16',
    'SkipUINT32': 'skip32', 'SkipUINT64': 'skip64',
    'WriteUINT8': 'u8', 'WriteUINT16': 'u16', 'WriteUINT32': 'u32',
    'WriteUINT64': 'u64', 'WriteUINT128': 'u128', 'WriteString': 'string',
}

# Calls that are never a protocol handler even when they appear inside an arm.
BY_FULL = {}
CODE_DIR = ''
_READ_CACHE = {}

NOT_A_HANDLER = ('SerBuffer::', 'cocos2d::', 'operator', 'TK_Message::',
                 'std::', '__', 'ItemManager::getItemEntityCount')


def sanitize(name, limit=120):
    out = re.sub(r'[^A-Za-z0-9_.<>~-]', '_', name.replace('::', '__'))
    return out[:limit] or 'empty'


def readable_path(code, row):
    for cand in (sanitize(row['name']) + '.c',
                 '%s_%s.c' % (sanitize(row['name']), row['addr'])):
        p = os.path.join(code, 'readable', sanitize(row['ns']), cand)
        if os.path.exists(p):
            return p
    return None


def body_of(text):
    """Strip the two header comment blocks DecompileAll writes."""
    idx = text.find('*/')
    return text[idx + 2:] if idx >= 0 else text


def field_sequence(body):
    return [TYPE_OF.get(m.group(1), m.group(1)) for m in WRITE.finditer(body)]


def read_sequence(body):
    return [TYPE_OF.get(m.group(1), m.group(1)) for m in READ.finditer(body)]


def payload_of(seq):
    """Drop the framing bytes (mode u8 + command u16) from a write sequence."""
    if len(seq) >= 2 and seq[0] == 'u8' and seq[1] == 'u16':
        return seq[2:]
    return seq


def reg_pairs(body):
    """cmd -> dispatcher short name, from one RegisterProto body."""
    out = []
    for chunk in body.split('registerResponseObject')[1:]:
        chunk = chunk[:500]
        m = re.search(r'0x([0-9a-fA-F]{4})', chunk)
        if not m:
            continue
        rest = chunk[m.end():]
        name = re.search(r'\(\s*[A-Za-z_][\w:]*\s*\*\s*\)\s*(\w+)\s*\)', rest)
        if name is None:
            name = re.search(r'(\w+)\s*\)\s*;', rest)
        out.append((int(m.group(1), 16), name.group(1) if name else None))
    return out


def read_sequence_in(name):
    """Read* sequence of a function by index key, or [] (memoised)."""
    cached = _READ_CACHE.get(name)
    if cached is not None:
        return cached
    row = BY_FULL.get(name)
    _READ_CACHE[name] = []
    if row is None:
        return []
    path = readable_path(CODE_DIR, row)
    if path is None:
        return []
    seq = read_sequence(body_of(open(path, 'r', errors='replace').read()))
    _READ_CACHE[name] = seq
    return seq


def dispatch_pairs(body, ns=''):
    """(cmd -> handler) for one dispatcher body.

    Handles both shapes Ghidra produces: a `switch` with one `case 0xNNNN:` per
    command (large dispatchers) and an if-chain on the id local (small ones).
    """
    cases = [(int(m.group(1), 16), m.start()) for m in CASE.finditer(body)]
    if len(cases) >= 2:
        out = {}
        for i, (cmd, pos) in enumerate(cases):
            stop = cases[i + 1][1] if i + 1 < len(cases) else min(len(body), pos + 600)
            first = None
            for call in CALL.finditer(body, pos, stop):
                target = call.group(1)
                if target in KEYWORDS or target.startswith(NOT_A_HANDLER):
                    continue
                if first is None:
                    first = target
                # Prefer the call that actually parses the buffer.  Arms often
                # touch a singleton first (`ItemManager::getInstance()`) and then
                # hand the buffer to the real parser, so resolve the bare name
                # against the dispatcher namespace before judging it.
                full = target if '::' in target else ('%s::%s' % (ns, target) if ns else target)
                if full in BY_FULL and (read_sequence_in(full) or 'sc_' in target):
                    out[cmd] = target
                    break
            else:
                if first is not None:
                    out.setdefault(cmd, first)
            if cmd not in out and first is not None:
                out[cmd] = first
        if out:
            return out

    counts = collections.Counter()
    for m in CMP.finditer(body):
        counts[m.group(1)] += 1
    if not counts:
        return {}
    # The command id is the local the dispatcher read with ReadUINT16 and then
    # compared most often; other comparisons are on unrelated flags.
    read_vars = set(CMD_READ.findall(body))
    ranked = [v for v in counts.most_common() if not read_vars or v[0] in read_vars]
    if not ranked:
        return {}
    var = ranked[0][0]
    pairs = [(int(m.group(2), 16), m.start()) for m in CMP.finditer(body)
             if m.group(1) == var]
    out = {}
    for i, (cmd, pos) in enumerate(pairs):
        stop = pairs[i + 1][1] if i + 1 < len(pairs) else min(len(body), pos + 600)
        for call in CALL.finditer(body, pos, stop):
            target = call.group(1)
            if target in KEYWORDS or target.startswith(NOT_A_HANDLER):
                continue
            out.setdefault(cmd, target)
            break
    return out


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument('--code', required=True)
    ap.add_argument('--cmd', default=None, help='print one command (e.g. 0x2d5b)')
    ap.add_argument('--missing', action='store_true',
                    help='list requests whose reply handler is still unknown')
    ap.add_argument('--top', type=int, default=15)
    args = ap.parse_args()

    by_full = {}
    with open(os.path.join(args.code, 'index.jsonl'), 'r', errors='replace') as fh:
        for line in fh:
            line = line.strip()
            if line:
                row = json.loads(line)
                by_full.setdefault(row['full'], row)
    global BY_FULL, CODE_DIR
    BY_FULL = by_full
    CODE_DIR = args.code
    print('index entries: %d' % len(by_full), file=sys.stderr)

    cache = {}

    def body_for(full):
        if full not in cache:
            row = by_full.get(full)
            path = readable_path(args.code, row) if row else None
            cache[full] = open(path, 'r', errors='replace').read() if path else None
        text = cache[full]
        return body_of(text) if text else None

    # --- 1. authoritative cmd -> dispatcher, straight out of RegisterProto ---
    registered = {}
    for full, row in by_full.items():
        if 'RegisterProto' not in row['name']:
            continue
        body = body_for(full)
        if not body:
            continue
        for cmd, short in reg_pairs(body):
            if short is None:
                continue
            registered.setdefault(cmd, '%s::%s' % (row['ns'], short))
    print('registered reply commands: %d' % len(registered), file=sys.stderr)

    # --- 2. requests: id, expected reply, payload ---
    requests = {}
    for full, row in by_full.items():
        if not row['name'].startswith('cs_'):
            continue
        body = body_for(full)
        if not body:
            continue
        ids = WROTE_CMD.findall(body)
        if not ids:
            continue
        cmd = int(ids[0], 16)
        expect = EXPECTS.findall(body)
        requests.setdefault(cmd, {
            'cmd': cmd,
            'writer': full,
            'owner': row['ns'],
            'payload': payload_of(field_sequence(body)),
            'expects': int(expect[0], 16) if expect else None,
            'callers': row['callers'],
        })
    print('request builders: %d' % len(requests), file=sys.stderr)

    # --- 3. every dispatcher, discovered from the shape rather than the name ---
    dispatch_cache = {}
    for full, row in by_full.items():
        body = body_for(full)
        if not body:
            continue
        if len(CASE.findall(body)) < 2 and 'MsgRecv' not in row['name']:
            continue
        dispatch_cache[full] = dispatch_pairs(body, row['ns'])
    parsed = sum(1 for v in dispatch_cache.values() if v)
    print('dispatchers found: %d (with at least one arm: %d), cases extracted: %d'
          % (len(dispatch_cache), parsed, sum(len(v) for v in dispatch_cache.values())),
          file=sys.stderr)

    def resolve(dispatcher, target):
        if '::' in target:
            return target if target in by_full else None
        ns = dispatcher.rsplit('::', 1)[0]
        guess = '%s::%s' % (ns, target)
        if guess in by_full:
            return guess
        for key in by_full:
            if key.endswith('::' + target):
                return key
        return None

    # Several switches can carry the same constant (a cmd id and an unrelated
    # enum value can collide), so keep every candidate and rank them.
    candidates = collections.defaultdict(list)
    for dispatcher, pairs in dispatch_cache.items():
        for cmd, raw in pairs.items():
            candidates[cmd].append((dispatcher, raw))

    reg_dispatch = {d for d in registered.values()}

    def score(dispatcher, raw):
        s = 0
        if dispatcher.endswith('onServerMsgRecv'):
            s += 4
        if dispatcher in reg_dispatch:
            s += 3
        if 'sc_' in raw.rsplit('::', 1)[-1]:
            s += 3
        if read_sequence_in(resolve(dispatcher, raw) or ''):
            s += 2
        return s

    discovered = {}
    confidence = {}
    for cmd, cands in candidates.items():
        best = max(cands, key=lambda c: score(*c))
        discovered[cmd] = best
        # Two independent switches carrying the same constant is genuinely
        # ambiguous; report how many there were so a reader knows to check.
        confidence[cmd] = {'candidates': len(cands), 'score': score(*best)}
    only_registered = [c for c in registered if c not in discovered]
    both_seen = [c for c in registered if c in discovered]
    # Compare the *dispatcher* both sources name; comparing a dispatcher with a
    # handler name disagreed 100% of the time, which is how this was caught.
    disagree = [c for c in both_seen
                if registered[c].rsplit('::', 1)[-1]
                != discovered[c][0].rsplit('::', 1)[-1]]
    print('cmd seen by both RegisterProto and a switch: %d, disagreeing: %d, '
          'registered-only: %d' % (len(both_seen), len(disagree), len(only_registered)),
          file=sys.stderr)

    handlers = {}
    for cmd, (dispatcher, raw) in discovered.items():
        target = resolve(dispatcher, raw) if raw else None
        if not target:
            handlers.setdefault(cmd, {'handler': None, 'dispatcher': dispatcher,
                                  'confidence': confidence.get(cmd)})
            continue
        hrow = by_full[target]
        hbody = body_for(target)
        handlers.setdefault(cmd, {}).update({
            'confidence': confidence.get(cmd),
            'handler': target,
            'owner': hrow['ns'],
            'dispatcher': dispatcher,
            'payload': read_sequence(hbody) if hbody else [],
            'callers': hrow['callers'],
        })
    resolved = sum(1 for h in handlers.values() if h.get('handler'))
    print('reply handlers resolved: %d of %d' % (resolved, len(handlers)),
          file=sys.stderr)

    # --- 4. join: a request's reply is the command it says it expects ---
    table = {}
    for cmd, rec in requests.items():
        table.setdefault(cmd, {}).update(rec)
    for cmd, rec in handlers.items():
        table.setdefault(cmd, {}).update({k: v for k, v in rec.items()
                                          if k != 'payload' or 'handler' in rec})
        if 'handler' not in rec or rec.get('handler') is None:
            table[cmd].pop('handler', None)

    paired = [(c, r['expects']) for c, r in requests.items()
              if r['expects'] is not None
              and handlers.get(r['expects'], {}).get('handler')]
    print('\npairs fully resolved (request -> reply handler): %d of %d requests'
          % (len(paired), len(requests)))
    print('registered replies with a handler: %d of %d'
          % (resolved, len(registered)))
    print('total distinct commands: %d' % len(table))

    out = os.path.join(args.code, 'protocol.jsonl')
    with open(out, 'w') as fh:
        for cmd in sorted(table):
            rec = dict(table[cmd], cmd='0x%04x' % cmd)
            if isinstance(rec.get('expects'), int):
                rec['expects'] = '0x%04x' % rec['expects']
            fh.write(json.dumps(rec, ensure_ascii=False) + '\n')
    print('\nwrote %s' % out)

    if args.cmd:
        want = int(args.cmd, 16)
        print(json.dumps(table.get(want, {'missing': args.cmd}),
                         indent=2, ensure_ascii=False))
        return 0

    if args.missing:
        rows = [(c, r) for c, r in requests.items()
                if not handlers.get(r['expects'] or -1, {}).get('handler')]
        print('\nrequests whose reply handler is unresolved: %d' % len(rows))
        for c, r in sorted(rows)[:40]:
            print('  0x%04x -> expects %s   %s' % (
                c, ('0x%04x' % r['expects']) if r['expects'] else '?', r['writer']))
        return 0

    owners = collections.Counter(r.get('owner', '?').split('::')[0]
                                 for r in table.values())
    print('\nowner classes (top %d):' % args.top)
    for ns, n in owners.most_common(args.top):
        print('  %-38s %5d' % (ns, n))

    md = os.path.join(args.code, 'protocol.md')
    with open(md, 'w') as fh:
        fh.write('# 协议表（由反编译代码自动提取）\n\n')
        fh.write('生成：`python3 server/tools/proto_extract.py --code reverse/code`。\n')
        fh.write('**不要手改**——它读的是四个机械形状：`RegisterProto` 里的\n')
        fh.write('`registerResponseObject(client,(fn*)0xNNNN,(CCObject*)handler)`、\n')
        fh.write('builder 的 `WriteUINT16(buf,cmd)` 与 `*(req+0x20)=reply`、\n')
        fh.write('dispatcher 的 `ReadUINT16(buf,&var)` + `if (var == cmd)`、\n')
        fh.write('以及 parser 自身的 `Read*` 序列。\n\n')
        fh.write('| cmd | 方向 | owner | payload | 期望应答 / 处理函数 |\n')
        fh.write('|---|---|---|---|---|\n')
        for cmd in sorted(table):
            rec = table[cmd]
            dirs = ('cs' if 'writer' in rec else '') + \
                   ('+sc' if rec.get('handler') else '')
            exp = rec.get('expects')
            exp_s = ('0x%04x' % exp) if isinstance(exp, int) else '—'
            if rec.get('handler'):
                exp_s += ' → `%s`' % rec['handler'].rsplit('::', 1)[-1]
                conf = rec.get('confidence') or {}
                if conf.get('candidates', 1) > 1:
                    exp_s += ' (歧义 %d)' % conf['candidates']
            fh.write('| `0x%04x` | %s | `%s` | %s | %s |\n' % (
                cmd, dirs or 'sc', rec.get('owner', '?'),
                ', '.join(rec.get('payload') or []) or '—', exp_s))
    print('wrote %s' % md)
    return 0


if __name__ == '__main__':
    sys.exit(main())
