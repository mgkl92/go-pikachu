#!/usr/bin/env python3
"""Dump `addr<TAB>size<TAB>name` for every STT_FUNC symbol in an ELF.

Feeds `ghidra-scripts/DecompileAll.java` arg 5.  The ELF already records each
function's real length in `st_size`; using it to bound the body is what keeps a
symbol-driven decompile honest when the program has not been fully analysed --
otherwise flow-following walks out of one function and into the next through
unresolved PLT stubs, and the second function's prologue shows up inside the
first one's stack-canary branch.

Only `.dynsym` is read: libgame.so is stripped, so `.symtab` is empty and the
88,395 exported functions are the whole recoverable API surface.

Usage:
  python3 tools/elf_symbol_sizes.py <elf> [--out reverse/code/symbol_sizes.tsv]
"""
import argparse
import struct
import sys

SHT_DYNSYM = 11
STT_FUNC = 2


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument('elf')
    parser.add_argument('--out', default='-')
    args = parser.parse_args()

    with open(args.elf, 'rb') as fh:
        data = fh.read()
    if data[:4] != b'\x7fELF' or data[4] != 2:
        print('not an ELF64 file: %s' % args.elf, file=sys.stderr)
        return 1

    e_shoff, = struct.unpack_from('<Q', data, 0x28)
    e_shentsize, e_shnum, e_shstrndx = struct.unpack_from('<HHH', data, 0x3a)

    sections = []
    for i in range(e_shnum):
        off = e_shoff + i * e_shentsize
        fields = struct.unpack_from('<IIQQQQIIQQ', data, off)
        sections.append({
            'name': fields[0], 'type': fields[1], 'offset': fields[4],
            'size': fields[5], 'link': fields[6], 'entsize': fields[9],
        })

    dynsyms = [s for s in sections if s['type'] == SHT_DYNSYM]
    if not dynsyms:
        print('no .dynsym section', file=sys.stderr)
        return 1

    rows = []
    for sect in dynsyms:
        strtab = sections[sect['link']]
        count = sect['size'] // sect['entsize']
        for i in range(count):
            off = sect['offset'] + i * sect['entsize']
            st_name, st_info, _other, _shndx, st_value, st_size = \
                struct.unpack_from('<IBBHQQ', data, off)
            if st_info & 0xf != STT_FUNC:
                continue
            end = data.index(b'\0', strtab['offset'] + st_name)
            name = data[strtab['offset'] + st_name:end].decode('latin1')
            rows.append((st_value, st_size, name))

    rows.sort()
    lines = ['%x\t%d\t%s' % r for r in rows]
    text = '\n'.join(lines) + '\n'
    if args.out == '-':
        sys.stdout.write(text)
    else:
        with open(args.out, 'w') as fh:
            fh.write(text)
        print('%d STT_FUNC symbols (%d with a size) -> %s'
              % (len(rows), sum(1 for r in rows if r[1] > 0), args.out),
              file=sys.stderr)
    return 0


if __name__ == '__main__':
    sys.exit(main())
