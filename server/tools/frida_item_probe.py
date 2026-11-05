"""Query ItemManager's item template map from a running client.

Answers one question without racing the login burst: which item ids does the
client's `m_mapItemTemplete` actually contain, and what do the fields the
formation screen reads (`Type` +0x1a, `SType` +0x1b, `Star` +0x20) hold?

Background: adding item 3105 to `cs_item_bag` crashed the client in
`ItemManager::sendTheDataToArray+140`, where `getItemTempleteByID(item+0x28)`
returned null. `initItemTemplete` inserts every `<Item>` node without filtering,
so either the device assets differ from the decoded `xml/item/item.xb` or the
bag record alignment is off.

The map is a global (`[[libgame.so+0x2c1ee48]]`), so the function can be called
from a Frida thread with a dummy `this` and no UI is touched.

Usage:
  ~/pkq-venv/bin/python -u tools/frida_item_probe.py              # gem ids
  ~/pkq-venv/bin/python -u tools/frida_item_probe.py 3105 32128
  ~/pkq-venv/bin/python -u tools/frida_item_probe.py --all        # every xml id
"""
import json
import os
import re
import subprocess
import sys

import frida

PACKAGE = 'net.crimoon.pm.quickgame'
HERE = os.path.dirname(os.path.abspath(__file__))
XML_ITEMS = [
    os.environ.get('PKQ_ITEM_XML', ''),
    os.path.join(HERE, '..', '..', 'reverse', 'work', 'decoded_xb', 'xml', 'item', 'item'),
]
XML_ITEM = next((p for p in XML_ITEMS if p and os.path.exists(p)), '')

JS = r"""
const base = Process.getModuleByName('libgame.so').base;
const kGetTpl = base.add(0x1c9b734);   // ItemManager::getItemTempleteByID(u16)
const kMapSlot = base.add(0x2c1ee48);  // ItemManager::m_mapItemTemplete
const getTpl = new NativeFunction(kGetTpl, 'pointer', ['pointer', 'uint16']);

function u16(p, off) { return p.add(off).readU16(); }
function u8(p, off) { return p.add(off).readU8(); }

let mapPtr = null;
try { mapPtr = kMapSlot.readPointer(); } catch (e) { mapPtr = null; }

const out = { map: String(mapPtr), size: -1, found: [], missing: [], dump: {} };
if (mapPtr !== null && !mapPtr.isNull()) {
  // libstdc++ std::_Rb_tree: _Rb_tree_header { _Rb_tree_node_base, size_type },
  // node_base = color(4+4 pad) + parent + left + right, so the count sits at
  // +0x20 when the header starts at +0x0, +0x28 when it starts at +0x8.
  try {
    out.size = mapPtr.add(0x20).readU64().toNumber();
    out.size2 = mapPtr.add(0x28).readU64().toNumber();
    out.head = Array.from(new Uint8Array(mapPtr.readByteArray(0x40)))
      .map(function (b) { return ('0' + b.toString(16)).slice(-2); }).join('');
  } catch (e) {
    out.size = -2;
  }
} else {
  out.note = 'map slot is null: initItemTemplete has not run yet';
}

const WANT = IDS;
for (const id of WANT) {
  const tpl = getTpl(mapPtr === null ? ptr(0) : mapPtr, id);
  if (tpl.isNull()) { out.missing.push(id); continue; }
  out.found.push(id);
  out.dump[id] = {
    id: u16(tpl, 0x18),
    type: u8(tpl, 0x1a),
    stype: u8(tpl, 0x1b),
    star: u8(tpl, 0x20),
    hex: Array.from(new Uint8Array(tpl.add(0x18).readByteArray(0x10)))
         .map(function (b) { return ('0' + b.toString(16)).slice(-2); }).join(''),
  };
}
send(out);
"""


def load_xml_ids():
    """Return {id: attrs} for the decoded item.xml (may be a stale version)."""
    if not XML_ITEM:
        return {}
    text = open(XML_ITEM, encoding='utf-8', errors='replace').read()
    out = {}
    for raw in re.findall(r'<Item\b([^>]*)>', text):
        attrs = dict(re.findall(r'(\w+)\s*=\s*"([^"]*)"', raw))
        if 'Id' in attrs:
            out[int(attrs['Id'])] = attrs
    return out


def main():
    args = [a for a in sys.argv[1:]]
    xml = load_xml_ids()
    if not args:
        # Formation gems: SType 1..4 (what PM_NodeFormationTeamEffect matches).
        ids = [i for i, a in xml.items() if a.get('SType', '0') in ('1', '2', '3', '4')]
        ids = sorted(ids)
    elif args[0] == '--all':
        ids = sorted(xml.keys())
    else:
        ids = [int(a) for a in args]

    dev = frida.get_usb_device(timeout=15)
    pid = subprocess.run(['adb', 'shell', 'pidof', PACKAGE], capture_output=True,
                         text=True, timeout=30).stdout.strip()
    if not pid:
        print('no pid: start the client first')
        return 1
    session = dev.attach(int(pid.split()[0]))
    script = session.create_script(JS.replace('IDS', json.dumps(ids)))
    result = {}

    def on_message(msg, _data):
        payload = msg.get('payload', msg)
        if isinstance(payload, dict):
            result.update(payload)
        else:
            print(payload, flush=True)

    script.on('message', on_message)
    script.load()

    if not result:
        print('no reply from the script')
        return 1
    print('map=%s templates(+0x20)=%s (+0x28)=%s' % (
        result.get('map'), result.get('size'), result.get('size2')))
    if result.get('head'):
        print('map head: %s' % result['head'])
    if result.get('note'):
        print(result['note'])
    print('asked=%d found=%d missing=%d' % (
        len(ids), len(result.get('found', [])), len(result.get('missing', []))))
    for i in result.get('found', [])[:40]:
        d = result['dump'][str(i)]
        print('  tpl(%d) type=%d stype=%d star=%d +0x18=%s' % (
            i, d['type'], d['stype'], d['star'], d['hex']))
    missing = result.get('missing', [])
    if missing:
        print('missing[%d]: %s%s' % (len(missing), missing[:30],
                                     ' ...' if len(missing) > 30 else ''))
    return 0


if __name__ == '__main__':
    sys.exit(main())
