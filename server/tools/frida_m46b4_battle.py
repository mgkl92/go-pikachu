#!/usr/bin/env python3
"""Frida probe for the M46b-4 6v6 battle-frame regression on the real client.

Hooks the six functions requested by M46b-4 (runtime offsets from
artifacts/allsyms.txt) plus changeBoold / whenDead / startAction /
AttackactionOver / displayFightBuff for branch and HP evidence:

  TK_NetStructFight::structDatas      0x1d9b334
  TK_SceneGame::loadArmy              0x1e432c4
  TK_SceneGame::LoadOneFight          0x1e44fec
  TK_SceneGame::onMainOver            0x1e453b0
  TK_ActionManager::goPlay            0x1c60a5c
  PM_FightBuffManager::modifyFighterBuff 0x1297180
  TK_NodeShow::changeBoold            0x1df67e8
  TK_NodeShow::whenDead               0x1df6848
  TK_NodeShow::startAction            0x1df6ee0
  TK_ActionManager::AttackactionOver  0x1c60128
  TK_NodeShow::displayFightBuff       0x1df5f8c

Every event is sent as one JSON line prefixed with ``M46B4 `` so a capture log
can be grepped by event name.  Run with PATH containing the Android SDK
platform-tools (adb) and attach while the client is at the main city:

  PATH="$HOME/android-sdk/platform-tools:$PATH" \\
      ~/pkq-venv/bin/python3 -u tools/frida_m46b4_battle.py --seconds 300 \\
      > artifacts/M46/frida_m46b4_session.log 2>&1 &
"""
import argparse
import json
import os
import subprocess
import sys
import time

import frida

PKG = "net.crimoon.pm.quickgame"

JS = r"""
(function () {
  var base = null;
  for (var i = 0; i < 50 && base === null; i++) {
    var mod = Process.findModuleByName('libgame.so');
    if (mod) base = mod.base;
    else Thread.sleep(0.2);
  }
  if (base === null) { send({kind: 'error', msg: 'NO-MODULE'}); return; }

  function emit(kind, obj) {
    var out = {kind: kind};
    if (obj) for (var k in obj) out[k] = obj[k];
    send(out);
  }
  function safe(fn, fallback) {
    try { return fn(); } catch (e) { return fallback; }
  }
  function rp(p, off) {
    if (p === null || p.isNull()) return null;
    return safe(function () { return p.add(off).readPointer(); }, null);
  }
  function ru8(p, off) {
    if (p === null || p.isNull()) return -1;
    return safe(function () { return p.add(off).readU8(); }, -1);
  }
  function rs8(p, off) {
    if (p === null || p.isNull()) return 0;
    return safe(function () { return p.add(off).readS8(); }, 0);
  }
  function ru16(p, off) {
    if (p === null || p.isNull()) return 0;
    return safe(function () { return p.add(off).readU16(); }, 0);
  }
  function rs16(p, off) {
    if (p === null || p.isNull()) return 0;
    return safe(function () { return p.add(off).readS16(); }, 0);
  }
  function ru32(p, off) {
    if (p === null || p.isNull()) return 0;
    return safe(function () { return p.add(off).readU32(); }, 0);
  }
  function rs32(p, off) {
    if (p === null || p.isNull()) return 0;
    return safe(function () { return p.add(off).readS32(); }, 0);
  }
  function ru64(p, off) {
    if (p === null || p.isNull()) return '0';
    return safe(function () { return p.add(off).readU64().toString(); }, '?');
  }
  function rs64(p, off) {
    if (p === null || p.isNull()) return '0';
    return safe(function () { return p.add(off).readS64().toString(); }, '?');
  }
  function hex(p, off, n) {
    if (p === null || p.isNull()) return '';
    return safe(function () {
      var a = new Uint8Array(p.add(off).readByteArray(n));
      var s = '';
      for (var i = 0; i < a.length; i++) s += ('0' + a[i].toString(16)).slice(-2);
      return s;
    }, '?');
  }
  function flag(ctx, bit) { return (ctx.flagsRaw & bit) !== 0; }

  function describeAction(ap) {
    if (ap === null || ap.isNull()) return null;
    var act = rp(ap, 8);
    var actionID = (act && !act.isNull()) ? rs16(act, 0xdc) : -1;
    var isContinue = (act && !act.isNull()) ? rs32(act, 0x100) : -1;
    var desc = {
      pAction: ap.toString(),
      actionID: actionID,
      isContinue: isContinue,
      target: rs8(ap, 0),
      ext: ru8(ap, 0x19),
      targetListHex: hex(ap, 0x10, 9),
      hpDelta: rs64(ap, 0x20),
      secondary: rs64(ap, 0x28),
      flagsRaw: ru16(ap, 0x30),
      flags: '0x' + ('0000' + ru16(ap, 0x30).toString(16)).slice(-4)
    };
    desc.deathBit = flag(desc, 0x10);
    desc.reelBit = flag(desc, 0x20);
    desc.atkOverBit4 = flag(desc, 0x04);
    desc.atkOverBit8 = flag(desc, 0x08);
    desc.specialBit2 = flag(desc, 0x02);
    return desc;
  }

  function nodeInfo(node) {
    if (node === null || node.isNull()) return null;
    var f = rp(node, 0x168);
    var out = {node: node.toString(), fighter: f ? f.toString() : null};
    if (f && !f.isNull()) {
      out.uid = ru64(f, 0);
      out.typeID = ru16(f, 8);
      out.slot = rs8(f, 0x0c);
      out.hp = ru64(f, 0x10);
      out.maxHp = ru64(f, 0x18);
      out.attack = ru64(f, 0x20);
      out.speed = ru64(f, 0x28);
      out.pos1 = rs32(f, 0x30);
      out.pos2 = rs32(f, 0x34);
      out.camp = ru8(f, 0x38);
      out.extra = ru64(f, 0x40);
      out.harm = ru32(f, 0x48);
      out.deadFlag = ru8(f, 0x50);
      out.skin = ru8(f, 0x51);
    }
    out.isWillBeDead = ru8(node, 0x340);
    return out;
  }

  function fighterInfo(f) {
    if (f === null || f.isNull()) return null;
    return {
      ptr: f.toString(),
      uid: ru64(f, 0), typeID: ru16(f, 8), slot: rs8(f, 0x0c),
      hp: ru64(f, 0x10), maxHp: ru64(f, 0x18),
      attack: ru64(f, 0x20), speed: ru64(f, 0x28),
      pos1: rs32(f, 0x30), pos2: rs32(f, 0x34),
      camp: ru8(f, 0x38), extra: ru64(f, 0x40), harm: ru32(f, 0x48),
      dead: ru8(f, 0x50), skin: ru8(f, 0x51)
    };
  }

  function selectedNode(scene, target) {
    if (scene === null || scene.isNull() || target === 0) return null;
    var idx = Math.abs(target) - 1;
    if (idx < 0 || idx > 9) return null;
    if (target > 0) return rp(scene, 0x760 + idx * 8);
    return rp(scene, 0x7f0 + idx * 8);
  }

  // --- 1. structDatas (0x1d9b334) -----------------------------------------
  Interceptor.attach(base.add(0x1d9b334), {
    onEnter: function (args) {
      this.fight = args[2];
    },
    onLeave: function () {
      var fight = this.fight;
      var fighters = [];
      var p = rp(fight, 0);
      var guard = 0;
      while (p && !p.isNull() && guard < 32) {
        fighters.push(fighterInfo(p));
        p = rp(p, 0x58);
        guard++;
      }
      var rawActions = [];
      var ap = rp(fight, 8);
      guard = 0;
      while (ap && !ap.isNull() && guard < 128) {
        rawActions.push(ap);
        ap = rp(ap, 0x38);
        guard++;
      }
      // Fight+8 is the play-chain head (structDatas prepends each wire
      // p_action), so walking +0x38 already yields client playback order.
      var actions = [];
      for (var i = 0; i < rawActions.length; i++) {
        actions.push(describeAction(rawActions[i]));
      }
      emit('structDatas', {
        fight: fight ? fight.toString() : null,
        win: ru8(fight, 0x19),
        fighterCount: fighters.length,
        fighterChainRawOrder: fighters,
        actionCount: actions.length,
        actionChainRawOrder: rawActions.length,
        actions: actions
      });
    }
  });

  // --- 2. loadArmy (0x1e432c4) --------------------------------------------
  Interceptor.attach(base.add(0x1e432c4), {
    onEnter: function (args) { this.scene = args[0]; },
    onLeave: function () {
      var scene = this.scene;
      var players = [];
      var enemies = [];
      for (var i = 0; i < 10; i++) {
        var pn = rp(scene, 0x760 + i * 8);
        if (pn && !pn.isNull()) {
          var pl = rp(scene, 0x5d0 + i * 8);
          var pi = nodeInfo(pn);
          pi.arrayBase = 0x760; pi.arrayIndex = i;
          pi.layerAddr = pl ? pl.toString() : null;
          players.push(pi);
        }
        var en = rp(scene, 0x7f0 + i * 8);
        if (en && !en.isNull()) {
          var el = rp(scene, 0x4150 + i * 8);
          var ei = nodeInfo(en);
          ei.arrayBase = 0x7f0; ei.arrayIndex = i;
          ei.layerAddr = el ? el.toString() : null;
          enemies.push(ei);
        }
      }
      emit('loadArmy', {
        scene: scene ? scene.toString() : null,
        fightType: ru32(rp(scene, 0x4360), 0x1c),
        playerCount: players.length,
        enemyCount: enemies.length,
        playerNodes: players,
        enemyNodes: enemies
      });
    }
  });

  // --- 3. LoadOneFight (0x1e44fec) ----------------------------------------
  function logLoadOneFight(phase, scene) {
    var ap = rp(scene, 0x5a8);
    if (!ap || ap.isNull()) return;
    var desc = describeAction(ap);
    var node = selectedNode(scene, desc.target);
    var info = nodeInfo(node);
    emit('LoadOneFight', {
      phase: phase,
      scene: scene.toString(),
      action: desc,
      node: info
    });
  }
  Interceptor.attach(base.add(0x1e44fec), {
    onEnter: function (args) {
      this.scene = args[0];
      logLoadOneFight('enter', this.scene);
    },
    onLeave: function () {
      logLoadOneFight('leave', this.scene);
    }
  });

  // --- 4. onMainOver (0x1e453b0) ------------------------------------------
  Interceptor.attach(base.add(0x1e453b0), {
    onEnter: function (args) {
      var scene = args[0];
      this.scene = scene;
      var ap = rp(scene, 0x5a8);
      var desc = describeAction(ap);
      if (!desc) { emit('onMainOver', {scene: scene.toString(), action: null}); return; }
      var node = selectedNode(scene, desc.target);
      emit('onMainOver', {
        phase: 'enter',
        scene: scene.toString(),
        action: desc,
        node: nodeInfo(node),
        branch: {
          deathFlags: desc.deathBit || desc.actionID === 4,
          reelFlag: desc.reelBit,
          atkOver4: desc.atkOverBit4,
          atkOver8: desc.atkOverBit8,
          specialHpBit2: desc.specialBit2,
          positiveHpDelta: !desc.hpDelta.startsWith('-') && desc.hpDelta !== '0'
        }
      });
    },
    onLeave: function () {
      var scene = this.scene;
      var ap = rp(scene, 0x5a8);
      emit('onMainOver', {
        phase: 'leave',
        scene: scene ? scene.toString() : null,
        nextAction: describeAction(ap)
      });
    }
  });

  // --- 5. goPlay (0x1c60a5c) ----------------------------------------------
  function logGoPlay(phase, mgr) {
    var ap = rp(mgr, 0x128);
    var desc = describeAction(ap);
    var node = rp(mgr, 0x20);
    emit('goPlay', {
      phase: phase,
      manager: mgr.toString(),
      action: desc,
      node: nodeInfo(node),
      deadFlag30: ru8(mgr, 0x30),
      deadFlag31: ru8(mgr, 0x31),
      branch: desc ? {
        deathBranch: desc.deathBit || desc.actionID === 4,
        reelAction6: desc.reelBit,
        action7: desc.atkOverBit8,
        action8: desc.atkOverBit4,
        buffActionCandidate: desc.isContinue === 1
      } : null
    });
  }
  Interceptor.attach(base.add(0x1c60a5c), {
    onEnter: function (args) {
      this.mgr = args[0];
      logGoPlay('enter', this.mgr);
    },
    onLeave: function () {
      logGoPlay('leave', this.mgr);
    }
  });

  // --- 6. modifyFighterBuff (0x1297180) -----------------------------------
  var getArray = new NativeFunction(base.add(0x1296fa4), 'pointer',
                                    ['pointer', 'pointer']);
  var arrCount = new NativeFunction(base.add(0x1f3311c), 'uint', ['pointer']);
  var arrAt = new NativeFunction(base.add(0x1f3313c), 'pointer',
                                 ['pointer', 'uint']);
  function readBuffs(mgr, fighter) {
    var out = [];
    return safe(function () {
      var arr = getArray(mgr, fighter);
      if (arr === null || arr.isNull()) return out;
      var n = Math.min(arrCount(arr), 16);
      for (var i = 0; i < n; i++) {
        var d = arrAt(arr, i);
        if (d === null || d.isNull()) continue;
        out.push({ptr: d.toString(), buffId: ru32(d, 0x18),
                  layer: ru32(d, 0x1c)});
      }
      return out;
    }, []);
  }
  Interceptor.attach(base.add(0x1297180), {
    onEnter: function (args) {
      this.mgr = args[0];
      this.fighter = args[1];
      this.actionID = args[2].toUInt32();
      this.value = args[3].toInt32();
      this.add = (args[4].toInt32() & 0xff) !== 0;
      emit('modifyFighterBuff', {
        phase: 'enter',
        actionID: this.actionID,
        valueArg: this.value,
        add: this.add,
        fighter: fighterInfo(this.fighter),
        buffsBefore: readBuffs(this.mgr, this.fighter)
      });
    },
    onLeave: function () {
      emit('modifyFighterBuff', {
        phase: 'leave',
        actionID: this.actionID,
        valueArg: this.value,
        add: this.add,
        fighter: fighterInfo(this.fighter),
        buffsAfter: readBuffs(this.mgr, this.fighter)
      });
    }
  });

  // --- extras: HP application, death, node start and buff display ----------
  function argS64(value) {
    // 64-bit integer arguments arrive as NativePointer; take the low 32 bits
    // and sign-extend, which covers every HP delta in this regression.
    var text = String(value);
    if (text.indexOf('0x') === 0) {
      var lo = parseInt(text.slice(-8), 16);
      if (lo >= 0x80000000) lo -= 0x100000000;
      return String(lo);
    }
    return text;
  }
  Interceptor.attach(base.add(0x1df67e8), {   // changeBoold
    onEnter: function (args) {
      this.node = args[0];
      this.fighter = rp(args[0], 0x168);
      this.delta = argS64(args[1]);
      this.hpBefore = this.fighter ? ru64(this.fighter, 0x10) : '0';
      this.maxHp = this.fighter ? ru64(this.fighter, 0x18) : '0';
    },
    onLeave: function () {
      emit('changeBoold', {
        node: this.node.toString(),
        fighter: fighterInfo(this.fighter),
        delta: this.delta,
        hpBefore: this.hpBefore,
        hpAfter: ru64(this.fighter, 0x10),
        maxHp: this.maxHp
      });
    }
  });

  Interceptor.attach(base.add(0x1df6848), {   // whenDead
    onEnter: function (args) {
      var node = args[0];
      emit('whenDead', nodeInfo(node));
    }
  });

  Interceptor.attach(base.add(0x1df6ee0), {   // startAction
    onEnter: function (args) {
      emit('startAction', {
        node: args[0].toString(),
        action: describeAction(args[1]),
        nodeInfo: nodeInfo(args[0])
      });
    }
  });

  Interceptor.attach(base.add(0x1c60128), {   // AttackactionOver
    onEnter: function (args) {
      var action = args[1];
      var actionID = (action && !action.isNull()) ? rs16(action, 0xdc) : -1;
      emit('AttackactionOver', {
        manager: args[0].toString(),
        action: action ? action.toString() : null,
        actionID: actionID,
        deadFlag30: ru8(args[0], 0x30),
        deadFlag31: ru8(args[0], 0x31)
      });
    }
  });

  var buffManager = new NativeFunction(base.add(0x1296efc), 'pointer', []);
  Interceptor.attach(base.add(0x1df5f8c), {   // displayFightBuff
    onEnter: function (args) {
      var node = args[0];
      var f = rp(node, 0x168);
      emit('displayFightBuff', {
        nodeInfo: nodeInfo(node),
        buffs: f ? readBuffs(buffManager(), f) : []
      });
    }
  });

  emit('armed', {base: base.toString()});
})();
"""


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--seconds", type=float, default=300.0)
    parser.add_argument("--pid", type=int, default=0)
    parser.add_argument("--package", default=PKG)
    args = parser.parse_args()

    pid = args.pid
    if not pid:
        result = subprocess.run(["adb", "shell", "pidof", args.package],
                                capture_output=True, text=True, timeout=30)
        out = result.stdout.strip().split()
        if not out:
            print("M46B4 ERROR client not running", flush=True)
            return 1
        pid = int(out[0])
    device = frida.get_usb_device(timeout=15)
    session = device.attach(pid)
    script = session.create_script(JS)

    def on_message(message, data):
        payload = message.get("payload")
        if payload is None:
            print("M46B4 " + json.dumps(
                {"kind": "raw", "message": str(message)}), flush=True)
            return
        print("M46B4 " + json.dumps(payload, separators=(",", ":")),
              flush=True)

    script.on("message", on_message)
    script.load()
    print(f"M46B4 ATTACHED pid={pid}", flush=True)
    deadline = time.time() + args.seconds
    try:
        while time.time() < deadline:
            time.sleep(0.5)
    except KeyboardInterrupt:
        pass
    finally:
        try:
            session.detach()
        except Exception:
            pass
    return 0


if __name__ == "__main__":
    sys.exit(main())
