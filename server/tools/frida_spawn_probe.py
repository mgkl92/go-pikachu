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
} catch (e) { send({ e: '[probe] CCBReader hook failed: ' + e.message }); }

try {
  let bound = 0;
  Interceptor.attach(base.add(0x13d2178), {
    onEnter(args) {
      bound++;
      let name = '?';
      try { name = args[1].readUtf8String(); } catch (e) {}
      if (bound <= 10) send({ e: '[ccb] bind #' + bound + ' "' + name + '"' });
    }
  });
  send({ e: '[probe] onAssignCCBMemberVariable hooked' });
} catch (e) { send({ e: '[probe] assign hook failed: ' + e.message }); }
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
