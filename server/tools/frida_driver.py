"""Spawn the client and expose the scene state as an RPC surface.

Every previous driver script relied on fixed sleeps, so a four-second drift in the
client's boot time silently wasted a whole round. This one exports a small RPC
API instead (scene name, activation, request trSpecial_info, container child
counts) so the Python side can advance on observed state rather than on timing.
"""

import subprocess
import time

import frida

import os
import subprocess

ADB = os.environ.get("ADB") or os.path.expanduser("~/android-sdk/platform-tools/adb")


def adb(*args: str) -> str:
    return subprocess.run([ADB, *args], capture_output=True, text=True).stdout


PACKAGE = "net.crimoon.pm.quickgame"

SCRIPT = r"""
// libgame.so is not mapped yet when spawn attaches; exporting the RPC before it
// loads throws and leaves the whole surface unavailable, so wait for it.
const HANDLERS = {};
rpc.exports = {
  ready: function () { return Object.keys(HANDLERS).length > 0; },
  scene: function () { return HANDLERS.scene ? HANDLERS.scene() : 'loading'; },
  childcount: function () { return HANDLERS.childcount ? HANDLERS.childcount() : -1; },
  activate: function () { return HANDLERS.activate ? HANDLERS.activate() : 'loading'; },
  trspecial: function () { return HANDLERS.trspecial ? HANDLERS.trspecial() : 'loading'; },
  initlayer: function (p) { return HANDLERS.initlayer ? HANDLERS.initlayer(p) : 'loading'; },
  boxes: function () { return HANDLERS.boxes ? HANDLERS.boxes() : '{}'; },
  addchilds: function () { return HANDLERS.addchilds ? HANDLERS.addchilds() : '[]'; },
  entries: function () { return HANDLERS.entries ? HANDLERS.entries() : '[]'; }
};

function whenLibReady(fn) {
  if (Process.findModuleByName('libgame.so') === null) {
    setTimeout(function () { whenLibReady(fn); }, 120);
    return;
  }
  fn();
}

whenLibReady(function () {
const base = Process.getModuleByName('libgame.so').base;
const sharedDirector = new NativeFunction(base.add(0x1f35100), 'pointer', []);
const onEnter = new NativeFunction(base.add(0x1f2c740), 'void', ['pointer']);
const getChildren = new NativeFunction(base.add(0x1f29940), 'pointer', ['pointer']);
const arrCount = new NativeFunction(base.add(0x1f3311c), 'int', ['pointer']);
const arrAt = new NativeFunction(base.add(0x1f3313c), 'pointer', ['pointer', 'uint']);
const trainerInst = new NativeFunction(base.add(0x1c0f284), 'pointer', []);
const csTrSpecialInfo = new NativeFunction(base.add(0x1c0f984), 'void', ['pointer']);
const campaignInit = new NativeFunction(base.add(0x13d1d70), 'void', ['pointer']);

function cls(o) {
  try { return o.readPointer().sub(8).readPointer().add(8).readPointer().readCString(); }
  catch (e) { return '?'; }
}
function running() { try { return sharedDirector().add(0xb0).readPointer(); } catch (e) { return null; } }
function firstChild() {
  try {
    const kids = getChildren(running());
    if (kids.isNull() || arrCount(kids) === 0) return null;
    return arrAt(kids, 0);
  } catch (e) { return null; }
}

const containers = {};

// Record every addChild instead of comparing in real time: containers is only
// filled by onAssignCCBMemberVariable, which may run AFTER onEnter (where the
// spirits are created), so a live comparison silently skips everything.
const addChildLog = [];
[0x1f29e54, 0x1f29dc4, 0x1f2b9dc].forEach(function (addr) {
  try {
    Interceptor.attach(base.add(addr), {
      onEnter(args) {
        if (addChildLog.length >= 4000) return;
        let childName = '?';
        try { childName = args[1].readPointer().sub(8).readPointer().add(8).readPointer().readCString(); } catch (e) {}
        addChildLog.push({ parent: args[0], child: childName });
      }
    });
  } catch (e) { send({ e: '[addChild] hook failed: ' + e.message }); }
});
send({ e: '[driver] addChild recorder installed' });

// Which of the candidate spirit-creation entry points ever runs?
const CALLED = {};
[[0x13d8324, 'onSelectGerClick'],
 [0x13d9fbc, 'toShowGetNormalGer'],
 [0x13d9fb4, 'toShowGetLigntGer'],
 [0x13d9e14, 'createSlectGer'],
 [0x13da188, 'eventType2'],
 [0x13dac38, 'endEvent2'],
 [0x13daf10, 'endEvent3'],
 [0x13d4854, 'endEvent4']].forEach(function (t) {
  try {
    Interceptor.attach(base.add(t[0]), {
      onEnter() {
        if (CALLED[t[1]]) return;
        CALLED[t[1]] = 1;
        send({ e: '[entry] ' + t[1] + ' called' });
      }
    });
  } catch (e) {}
});
HANDLERS.entries = function () { return JSON.stringify(Object.keys(CALLED)); };

Interceptor.attach(base.add(0x13d2178), {          // onAssignCCBMemberVariable
  onEnter(args) {
    let name = '';
    try { name = args[2].readUtf8String(); } catch (e) { return; }
    if (/m_pNodeGer|m_pEventStartGer1|m_pEventEndGer1/.test(name)) {
      containers[name] = args[3];
      send({ e: '[box] ' + name + ' = ' + args[3] });
    }
    if (name === 'm_pNodeGer') send({ e: '[box] layer this = ' + args[0] });
  }
});

HANDLERS.scene = function () { const c = firstChild(); return c === null ? 'none' : cls(c); };
HANDLERS.childcount = function () {
    try { const k = getChildren(running()); return k.isNull() ? 0 : arrCount(k); }
    catch (e) { return -1; }
};
HANDLERS.activate = function () { try { onEnter(running()); return true; } catch (e) { return String(e); } };
HANDLERS.trspecial = function () { try { csTrSpecialInfo(trainerInst()); return true; } catch (e) { return String(e); } };
HANDLERS.initlayer = function (layerPtr) {
    try { campaignInit(ptr(layerPtr)); return true; } catch (e) { return String(e); }
};
HANDLERS.boxes = function () {
    const out = {};
    Object.keys(containers).forEach(function (k) {
      try {
        const kids = getChildren(containers[k]);
        out[k] = kids.isNull() ? 0 : arrCount(kids);
      } catch (e) { out[k] = -1; }
    });
    return JSON.stringify(out);
};
HANDLERS.addchilds = function () {
  const names = Object.keys(containers);
  const out = [];
  addChildLog.forEach(function (rec) {
    let hits = [];
    names.forEach(function (k) {
      try { if (containers[k].equals(rec.parent)) hits.push(k); } catch (e) {}
    });
    out.push((hits.length ? '<<' + hits.join('|') + '>> ' : '') + rec.child);
  });
  return JSON.stringify({ total: addChildLog.length, hits: out });
};
send({ e: '[driver] rpc ready' });
});
"""


def launch(timeout: int = 60):
    """Spawn the client and return (session, script, pid)."""
    device = frida.get_device("emulator-5554", timeout=10)
    adb("shell", "am", "force-stop", PACKAGE)
    time.sleep(2)
    pid = device.spawn([PACKAGE])
    session = device.attach(pid)
    script = session.create_script(SCRIPT)
    script.on("message", lambda m, d: print("  ", (m.get("payload") or m).get("e", m)))

    # QuickSDK forge first, so the client can log in without the real channel
    forge = session.create_script(r"""
    Java.perform(function () {
      function ok(cb) {
        try {
          const C = Java.use('com.quickgamesdk.callback.QGCallBack');
          const o = Java.cast(cb, C);
          setTimeout(function () { try { o.onSuccess(); } catch (e) {} }, 120);
        } catch (e) {}
      }
      const QG = Java.use('com.quickgamesdk.QGManager');
      QG.init.overload('android.app.Activity', 'java.lang.String',
                       'com.quickgamesdk.callback.QGCallBack').implementation = function (a, c, cb) {
        send({ e: '[sdk] init ok' }); ok(cb);
      };
      QG.login.overload('android.app.Activity',
                        'com.quickgamesdk.callback.QGCallBack').implementation = function (a, cb) {
        send({ e: '[sdk] login ok' }); ok(cb);
      };
      ['getUID', 'getUserName'].forEach(function (k) {
        try { QG[k].overload().implementation = function () { return 'pkqtest001'; }; } catch (e) {}
      });
      ['getLoginToken', 'getAuthToken'].forEach(function (k) {
        try { QG[k].overload().implementation = function () { return 'pkqtesttoken0001'; }; } catch (e) {}
      });
    });
    """)
    forge.on("message", lambda m, d: print("  ", (m.get("payload") or m).get("e", m)))
    forge.load()
    script.load()
    device.resume(pid)
    print(f"[driver] spawned {pid}")
    return session, script, pid
