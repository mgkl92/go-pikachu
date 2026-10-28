"""Spawn the client and make QuickSDK report success without its servers.

The channel SDK never finishes init() here (logcat: `login failed content：
请先初始化`), so every forge attempt in native code is rejected before it can
reach the login flow. This script spawns the process, hooks the Java entry
points and answers them as if the channel had worked:

* QGManager.init(...)  -> callback.onSuccess()
* QGManager.login(...) -> callback.onSuccess()
* the identity getters -> fixed values, so native never sees a null token

Nothing talks to quicksdk.net, which is what makes this independent of DNS,
hosts or adb reverse.
"""

import subprocess
import sys
import time

import frida

PACKAGE = "net.crimoon.pm.quickgame"
ACTIVITY = "com.crimoon.common.SplashActivity"
ACCOUNT = "pkqtest001"
TOKEN = "pkqtesttoken0001"

SCRIPT = r"""
const ACCOUNT = '%s';
const TOKEN = '%s';

// QuickSDK's own login/loading window is a full-screen SubPanel with
// FLAG_DIM_BEHIND | FLAG_NOT_FOCUSABLE. Its dismissal lives in the SDK
// callbacks we are short-circuiting, so it stays up forever and swallows every
// touch (key events still reach the game, which makes the client look frozen).
// Suppress the dialogs and dismiss anything already showing.
function squashDialogs() {
  Java.perform(function () {
    try {
      const Dialog = Java.use('android.app.Dialog');
      Java.choose('android.app.Dialog', {
        onMatch: function (d) {
          try {
            const n = d.getClass().getName();
            d.dismiss();
            send({ e: 'dismissed ' + n });
          } catch (e) {}
        },
        onComplete: function () {}
      });
    } catch (e) { send({ e: 'dialog sweep failed: ' + e.message }); }
  });
}

function ok(cb) {
  try {
    const QGCallBack = Java.use('com.quickgamesdk.callback.QGCallBack');
    const obj = Java.cast(cb, QGCallBack);
    setTimeout(function () {
      try { obj.onSuccess(); } catch (e) { send({ e: 'onSuccess threw: ' + e.message }); }
      setTimeout(squashDialogs, 400);
    }, 120);
  } catch (e) { send({ e: 'callback cast failed: ' + e.message }); }
}

Java.perform(function () {
  // Every window goes through ViewRootImpl.setView. QuickSDK's login/loading
  // overlay is a full-screen window with FLAG_DIM_BEHIND | FLAG_NOT_FOCUSABLE;
  // its dismissal lives in the callbacks we short-circuit below, so it would
  // stay on screen forever and swallow every touch. Watch for it here and take
  // it down right after it is attached.
  try {
    const VRI = Java.use('android.view.ViewRootImpl');
    VRI.setView.overload('android.view.View', 'android.view.WindowManager$LayoutParams',
                         'android.view.View', 'int').implementation = function (view, attrs, panel, uid) {
      // QuickSDK's overlay is DIM_BEHIND | NOT_FOCUSABLE | FULLSCREEN. Removing it
      // makes removeViewImmediate() reject the view, and it would also break the
      // SDK's own reference to it. Adding FLAG_NOT_TOUCHABLE keeps the window in
      // place while letting touches fall through to the game underneath, which is
      // exactly what the short-circuited callbacks failed to do.
      try {
        const flags = attrs.flags.value;
        const dims = (flags & 0x2) !== 0;          // FLAG_DIM_BEHIND
        const notFocus = (flags & 0x8) !== 0;      // FLAG_NOT_FOCUSABLE
        if (dims && notFocus) {
          attrs.flags.value = flags | 0x10;        // FLAG_NOT_TOUCHABLE
          let title = '?';
          try { title = String(attrs.getTitle()); } catch (e) {}
          send({ e: 'overlay -> NOT_TOUCHABLE: ' + title });
        }
      } catch (e) { send({ e: 'flag patch failed: ' + e.message }); }
      return this.setView(view, attrs, panel, uid);
    };
    send({ e: 'ViewRootImpl.setView hooked' });
  } catch (e) { send({ e: 'setView hook failed: ' + e.message }); }
});

Java.perform(function () {
  const QG = Java.use('com.quickgamesdk.QGManager');

  QG.init.overload('android.app.Activity', 'java.lang.String',
                   'com.quickgamesdk.callback.QGCallBack').implementation = function (act, code, cb) {
    send({ e: 'init(' + code + ') -> forced success' });
    ok(cb);
  };

  QG.login.overload('android.app.Activity',
                    'com.quickgamesdk.callback.QGCallBack').implementation = function (act, cb) {
    send({ e: 'login() -> forced success' });
    ok(cb);
  };

  QG.slienceLogin.overload('android.app.Activity',
                           'com.quickgamesdk.callback.QGCallBack').implementation = function (act, cb) {
    send({ e: 'slienceLogin() -> forced success' });
    ok(cb);
  };

  const fakes = {
    getUID: ACCOUNT, getUserName: ACCOUNT, getLoginToken: TOKEN,
    getAuthToken: TOKEN, getChannelId: '0', getLoginType: 'guest',
    getOaid: '', getProductCode: 'pkq', getSDKOrderID: ''
  };
  Object.keys(fakes).forEach(function (name) {
    try {
      QG[name].overload().implementation = function () {
        send({ e: name + ' -> ' + fakes[name] });
        return fakes[name];
      };
    } catch (e) {}
  });
  [['isGuest', true], ['getRealName', true], ['isBindPhone', false], ['getAge', 20]].forEach(function (pair) {
    try {
      QG[pair[0]].overload().implementation = function () { return pair[1]; };
    } catch (e) {}
  });
  send({ e: 'sdk hooks installed' });
});
""" % (ACCOUNT, TOKEN)


def main() -> int:
    device = frida.get_device("emulator-5554", timeout=10)
    subprocess.run(["adb", "shell", "am", "force-stop", PACKAGE], capture_output=True)
    time.sleep(2)
    # Android spawn takes the package only; the launcher activity comes from
    # the manifest, which is what SplashActivity is.
    pid = device.spawn([PACKAGE])
    session = device.attach(pid)
    script = session.create_script(SCRIPT)
    script.on("message", lambda m, d: print("  ", (m.get("payload") or m).get("e", m)))
    script.load()
    device.resume(pid)
    print(f"[sdk-forge] spawned pid {pid}, hooks installed")
    seconds = int(sys.argv[1]) if len(sys.argv) > 1 else 60
    time.sleep(seconds)
    return 0


if __name__ == "__main__":
    sys.exit(main())
