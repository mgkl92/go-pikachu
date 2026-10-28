"""Spawn the client and log scene lifecycle calls from the very first frame.

Attaching to an already-running client cannot tell whether TK_SceneRoleCreate was
ever initialised: the splash -> role-create transition happens before attach. This
probe spawns the process, installs both the QuickSDK forge hooks and the scene
lifecycle hooks, then resumes, so create/init/onEnter/onServerMsgRecv and the
CCNode::onEnter base call are all observable from the beginning.
"""

import subprocess
import sys
import time

import frida

PACKAGE = "net.crimoon.pm.quickgame"

SCRIPT = r"""
// ---- QuickSDK forge (same idea as frida_forge_sdk.py) -----------------------
function ok(cb) {
  try {
    const QGCallBack = Java.use('com.quickgamesdk.callback.QGCallBack');
    const obj = Java.cast(cb, QGCallBack);
    setTimeout(function () { try { obj.onSuccess(); } catch (e) {} }, 120);
  } catch (e) {}
}

Java.perform(function () {
  const QG = Java.use('com.quickgamesdk.QGManager');
  QG.init.overload('android.app.Activity', 'java.lang.String',
                   'com.quickgamesdk.callback.QGCallBack').implementation = function (a, c, cb) {
    send({ e: '[sdk] init -> success' }); ok(cb);
  };
  QG.login.overload('android.app.Activity',
                    'com.quickgamesdk.callback.QGCallBack').implementation = function (a, cb) {
    send({ e: '[sdk] login -> success' }); ok(cb);
  };
  const fakes = { getUID: 'pkqtest001', getUserName: 'pkqtest001',
                  getLoginToken: 'pkqtesttoken0001', getAuthToken: 'pkqtesttoken0001',
                  getChannelId: '0', getLoginType: 'guest', getOaid: '', getProductCode: 'pkq' };
  Object.keys(fakes).forEach(function (k) {
    try { QG[k].overload().implementation = function () { return fakes[k]; }; } catch (e) {}
  });
});

// ---- scene lifecycle ------------------------------------------------------
// libgame.so is not loaded yet when spawn attaches, so wait for it instead of
// calling getModuleByName straight away (that threw and killed the whole script).
let base = null;
function whenLibReady(fn) {
  const mod = Process.findModuleByName('libgame.so');
  if (mod === null) { setTimeout(function () { whenLibReady(fn); }, 100); return; }
  base = mod.base;
  fn();
}
whenLibReady(function () {
function cls(o) {
  try { return o.readPointer().sub(8).readPointer().add(8).readPointer().readCString(); }
  catch (e) { return '?'; }
}

const TARGETS = [
  ['TK_SceneRoleCreate::init',           0x1e57a08],
  ['TK_SceneRoleCreate::onEnter',        0x1e57bf4],
  ['TK_SceneRoleCreate::onServerMsgRecv',0x1e56940],
  ['PM_LayerCampaign::init',             0x13d1d70],
  ['PM_LayerCampaign::onEnter',          0x13de6b8],
  ['CCNode::onEnter',                    0x1f2c740],
];
const seen = {};
TARGETS.forEach(function (t) {
  try {
    Interceptor.attach(base.add(t[1]), {
      onEnter(args) {
        const name = cls(args[0]);
        const key = t[0] + ' <' + name.split('2d').pop() + '>';
        if (seen[key]) return;
        seen[key] = 1;
        send({ e: 'FIRST ' + key });
      }
    });
  } catch (e) { send({ e: 'hook ' + t[0] + ' failed: ' + e.message }); }
});
send({ e: '[probe] lifecycle hooks installed' });

// CCB loading: which graph file is read, and whether the campaign layer gets its
// member variables bound (that is what leaves every menu selector null).
try {
  Interceptor.attach(base.add(0x1ebce68), {
    onEnter(args) {
      let f = '?';
      try { f = args[1].readUtf8String(); } catch (e) {}
      send({ e: '[ccb] readNodeGraphFromFile("' + f + '")' });
    }
  });
  send({ e: '[probe] CCBReader hooked' });

  // Drive the flow: poll until TK_SceneRoleCreate is the running scene's child,
  // then activate it and ask for trSpecial_info so 0x3b62 switches the scene.
  // Without this the probe only waits and never reaches the campaign CCB parse.
  const pollDirector = new NativeFunction(base.add(0x1f35100), 'pointer', []);
  const pollGetChildren = new NativeFunction(base.add(0x1f29940), 'pointer', ['pointer']);
  const pollArrCount = new NativeFunction(base.add(0x1f3311c), 'int', ['pointer']);
  const pollArrAt = new NativeFunction(base.add(0x1f3313c), 'pointer', ['pointer', 'uint']);
  const pollOnEnter = new NativeFunction(base.add(0x1f2c740), 'void', ['pointer']);
  const pollTrainer = new NativeFunction(base.add(0x1c0f284), 'pointer', []);
  const pollTrSpecial = new NativeFunction(base.add(0x1c0f984), 'void', ['pointer']);
  let drove = false;
  const poll = setInterval(function () {
    if (drove) return;
    try {
      const sc = pollDirector().add(0xb0).readPointer();
      const kids = pollGetChildren(sc);
      const n = kids.isNull() ? 0 : pollArrCount(kids);
      for (let i = 0; i < n; i++) {
        const c = pollArrAt(kids, i);
        let name = '';
        try { name = c.readPointer().sub(8).readPointer().add(8).readPointer().readCString(); } catch (e) {}
        if (name.indexOf('TK_SceneRoleCreate') >= 0) {
          drove = true;
          clearInterval(poll);
          send({ e: '[drive] RoleCreate found -> activate + trSpecial' });
          pollOnEnter(sc);
          setTimeout(function () { try { pollTrSpecial(pollTrainer()); } catch (e) {} }, 900);
          return;
        }
      }
    } catch (e) {}
  }, 1500);
} catch (e) { send({ e: '[probe] CCBReader hook failed: ' + e.message }); }

  send({ e: '[probe] onAssignCCBMemberVariable hooked (single hook)' });

  // The third argument of onAssignCCBMemberVariable is the node being bound, so
  // when the name is m_pNodeGer that node IS the spirit container. Prepare the
  // layer (init after the graph is loaded) and report each spirit's screen
  // position, all from the same spawn-time probe.
  const getChildren = new NativeFunction(base.add(0x1f29940), 'pointer', ['pointer']);
  const arrCount = new NativeFunction(base.add(0x1f3311c), 'int', ['pointer']);
  const arrAt = new NativeFunction(base.add(0x1f3313c), 'pointer', ['pointer', 'uint']);
  const getSize = new NativeFunction(base.add(0x1f299c0), 'pointer', ['pointer']);
  const toWorldAR = new NativeFunction(base.add(0x1f2ca84), 'pointer', ['pointer', 'pointer']);
  const toUI = new NativeFunction(base.add(0x1f35a44), 'pointer', ['pointer', 'pointer']);
  const campaignInit = new NativeFunction(base.add(0x13d1d70), 'void', ['pointer']);
  const sharedDirector = new NativeFunction(base.add(0x1f35100), 'pointer', []);
  const zeroPt = Memory.alloc(8); zeroPt.writeFloat(0); zeroPt.add(4).writeFloat(0);

  function screenOf(node) {
    const w = toWorldAR(node, zeroPt);
    const t = Memory.alloc(8);
    t.writeFloat(w.readFloat()); t.add(4).writeFloat(w.add(4).readFloat());
    const ui = toUI(sharedDirector(), t);
    const SCALE = 1080 / 640;
    return [ui.readFloat() * SCALE, ui.add(4).readFloat() * SCALE];
  }

  let prepared = false;
  let bindCount = 0;
  const containers = {};
  Interceptor.attach(base.add(0x13d2178), {
    onEnter(args) {
      let name = '';
      try { name = args[2].readUtf8String(); } catch (e) { return; }
      bindCount++;
      if (bindCount <= 20) send({ e: '[bind] #' + bindCount + ' "' + name + '"' });
      if (/m_pNodeGer|m_pEventStartGer1|m_pEventEndGer1/.test(name)) {
        containers[name] = args[3];
        send({ e: '[box] ' + name + ' = ' + args[3] });
      }
      if (name !== 'm_pNodeGer') return;
      const box = args[3];
      if (prepared) return;
      prepared = true;
      setTimeout(function () {
        try { campaignInit(args[0]); send({ e: '[ger] layer init after graph load' }); } catch (e) {}
        // spirits may be created asynchronously after init, so sample twice
        [1500, 4500].forEach(function (delay) {
          setTimeout(function () {
            Object.keys(containers).forEach(function (key) {
              const cbox = containers[key];
              const kids = getChildren(cbox);
              const n = kids.isNull() ? 0 : arrCount(kids);
              send({ e: '[box] +' + delay + 'ms ' + key + ' children=' + n });
              for (let i = 0; i < n && i < 12; i++) {
                const node = arrAt(kids, i);
                let w = 0, h = 0;
                try { const s2 = getSize(node); w = s2.readFloat(); h = s2.add(4).readFloat(); } catch (e) {}
                const p = screenOf(node);
                send({ e: '[box]   ' + i + ' ' + w.toFixed(0) + 'x' + h.toFixed(0) +
                         ' screen=' + p[0].toFixed(0) + ',' + p[1].toFixed(0) });
              }
            });
          }, delay);
        });
      }, 900);
    }
  });
});
"""


def main() -> int:
    seconds = int(sys.argv[1]) if len(sys.argv) > 1 else 60
    device = frida.get_device("emulator-5554", timeout=10)
    subprocess.run(["adb", "shell", "am", "force-stop", PACKAGE], capture_output=True)
    time.sleep(2)
    pid = device.spawn([PACKAGE])
    session = device.attach(pid)
    script = session.create_script(SCRIPT)
    script.on("message", lambda m, d: print("  ", (m.get("payload") or m).get("e", m)))
    script.load()
    device.resume(pid)
    print(f"[probe] spawned {pid}")
    time.sleep(seconds)
    return 0


if __name__ == "__main__":
    sys.exit(main())
