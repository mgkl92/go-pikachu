"""Dump the world-boss panel state and which CCBI parts onResetWnd shows.

Usage: reach the world boss panel, then
  ~/pkq-venv/bin/python -u tools/frida_nanm_state.py

It reads [[nanm+0x298]+0x32] (the sc_nanm_open state byte), the parsed fields,
TK_RoleData+0xbc and the visibility of the members that onResetWnd toggles.
Do not call onResetWnd from the Frida thread: it touches the UI and needs the
GL thread, so the tool is read-only.
"""
import subprocess
import sys
import time

import frida

PACKAGE = 'net.crimoon.pm.quickgame'

SCRIPT = r"""
const base = Process.getModuleByName('libgame.so').base;
const sd = new NativeFunction(base.add(0x1f35100), 'pointer', []);
const kids = new NativeFunction(base.add(0x1f29940), 'pointer', ['pointer']);
const cnt = new NativeFunction(base.add(0x1f3311c), 'int', ['pointer']);
const at = new NativeFunction(base.add(0x1f3313c), 'pointer', ['pointer', 'uint']);
const vis = new NativeFunction(base.add(0x1f299a0), 'bool', ['pointer']);
const roleGet = new NativeFunction(base.add(0x1e38014), 'pointer', []);

function cls(o) {
  try {
    const v = o.readPointer();
    const t = v.sub(8).readPointer();
    return t.add(8).readPointer().readCString();
  } catch (e) { return '?'; }
}

let nanm = null;
(function walk(n, d) {
  if (d > 10 || n.isNull() || nanm) return;
  if (cls(n).indexOf('TK_NodeNanMan') >= 0) { nanm = n; return; }
  let k = null;
  try { k = kids(n); } catch (e) {}
  if (!k || k.isNull()) return;
  const c = cnt(k);
  for (let i = 0; i < c; i++) { try { walk(at(k, i), d + 1); } catch (e) {} }
})(sd().add(0xb0).readPointer(), 0);

if (!nanm) {
  send('no nanm (open the world boss panel first)');
} else {
  const data = nanm.add(0x298).readPointer();
  send('nanm=' + nanm + ' data=' + data +
       ' state=' + data.add(0x32).readU8() +
       ' boss=' + data.add(0x34).readU32() +
       ' hp=' + data.add(0x40).readU64() +
       ' lv=' + data.add(0x48).readU16() +
       ' b4a=' + data.add(0x4a).readU8() +
       ' pct=' + data.add(0x4c).readU16() +
       ' b4e=' + data.add(0x4e).readU16() +
       ' hpSync50=' + data.add(0x50).readU64() +
       ' total58=' + data.add(0x58).readU64() +
       ' b60=' + data.add(0x60).readU16() +
       ' b64=' + data.add(0x64).readU32() +
       ' end=' + data.add(0x6c).readU32() +
       ' b70=' + data.add(0x70).readU8());
  send('role+0xbc=' + roleGet().add(0xbc).readU8());
  // Member offsets come from TK_NodeNanMan::onAssignCCBMemberVariable
  // (0x1de3c9c): each strcmp against a CCB name stores into one member, so the
  // name list below is exact, not guessed. Visibility is read straight off the
  // node; a tap target is only computed for the ones that are visible.
  // convertToWorldSpaceAR could give the world position directly, but it
  // returns its CCPoint as a float aggregate (s0/s1) so x0 holds nothing
  // usable. Rebuild the world position from the ancestor position chain
  // instead, then map the client's 640x1223 canvas onto
  // the 1080x2340 device: device_x = ui_x * 1.6875,
  // device_y = (1223 - ui_y) * 1.9131.
  const posX = new NativeFunction(base.add(0x1f2b46c), 'float', ['pointer']);
  const posY = new NativeFunction(base.add(0x1f2b474), 'float', ['pointer']);
  const parentOf = new NativeFunction(base.add(0x1f299d0), 'pointer', ['pointer']);
  function worldOf(node) {
    let x = 0, y = 0, n = node, guard = 0;
    try {
      while (n && !n.isNull() && guard++ < 24) {
        x += posX(n);
        y += posY(n);
        n = parentOf(n);
      }
    } catch (e) { return null; }
    return [x, y];
  }
  const members = [
    [0x1d8, 'm_pChapterTile'], [0x1e0, 'm_pTimeStart'],
    [0x1e8, 'm_pAutoRellifeTime'], [0x1f0, 'm_pNodeBoss'],
    [0x1f8, 'm_pNotAcive'], [0x208, 'm_pNodeActive'],
    [0x218, 'm_pNodeLife'], [0x220, 'm_pNodeDie'],
    [0x228, 'm_pNodeAddBuff'], [0x230, 'm_pNodeAddBuffYuanJun'],
    [0x238, 'm_pAutoVip'], [0x240, 'm_pBloodBar'],
    [0x250, 'm_pBossLevel'], [0x258, 'm_pBossBlood'],
    [0x260, 'm_pReward'], [0x268, 'm_pOfflineCost'],
    [0x270, 'm_pRelifeCost'], [0x278, 'm_pNowTotalDamage'],
    [0x280, 'm_pNowRank'], [0x288, 'm_pBossSprite'],
    [0x290, 'damagezone'], [0x2a0, 'm_pAutoOffLineBt'],
    [0x2a8, 'm_pAutoFight'], [0x2b0, 'm_pAutoFight2'],
    [0x2b8, 'm_pWillDo'], [0x2c0, 'm_pDone'],
    [0x2c8, 'm_pBuffNum'], [0x2d0, 'm_pBuffMenu'],
    [0x2d8, 'm_pBloodBar3'], [0x2e0, 'm_pBloodBar2'],
    [0x2e8, 'm_pBloodBar1'], [0x328, 'm_pDamageBack'],
    [0x368, 'm_pNewBossNode'], [0x370, 'm_pBeatBossRewardNode'],
    [0x380, 'm_pBeatBossEffect'], [0x388, 'm_pVirtualBossEffect'],
    [0x390, 'm_pRewardImage'], [0x398, 'm_pTimeStartText'],
    [0x3a8, 'm_pHpNode'], [0x3c8, 'm_pCloseStatusEffectNode'],
    [0x3d0, 'm_pFailNode'],
  ];
  const out = [];
  for (const [o, name] of members) {
    let p = null;
    try { p = nanm.add(o).readPointer(); } catch (e) {}
    if (!p || p.isNull()) continue;
    let v = false;
    try { v = vis(p); } catch (e) {}
    let ui = '';
    if (v) {
      const w = worldOf(p);
      if (w) {
        ui = ' ui=(' + w[0].toFixed(1) + ',' + w[1].toFixed(1) +
             ') tap=(' + Math.round(w[0] * 1.6875) + ',' +
             Math.round((1223 - w[1]) * 1.9131) + ')';
      }
    }
    out.push('+0x' + o.toString(16) + ' vis=' + (v ? 1 : 0) + ' ' + name +
             ' ' + cls(p) + ui);
  }
  send(out.join('\n'));
}
send('done');
"""


def main():
    dev = frida.get_usb_device(timeout=15)
    pid = subprocess.run(['adb', 'shell', 'pidof', PACKAGE], capture_output=True,
                         text=True, timeout=30).stdout.strip()
    if not pid:
        print('no pid')
        return 1
    session = dev.attach(int(pid.split()[0]))
    script = session.create_script(SCRIPT)
    script.on('message', lambda m, _d: print(m.get('payload', m), flush=True))
    script.load()
    time.sleep(4)
    return 0


if __name__ == '__main__':
    sys.exit(main())
