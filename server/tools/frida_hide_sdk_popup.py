"""Hide the channel SDK's "lucky red packet" popup for the current session.

The SDK adds that popup as a *native* FrameLayout on top of the cocos surface
(`android.R.id.content` child 2, [351,814]-[729,1539] on the 1080x2340 screen).
It has no close button: the only clickable view inside it is 立即领取, which
opens `GameSliderBarActivityV2` (the user-center webview) -- and coming back
from that activity leaves the game socket reconnected but *not* re-logged in, so
every later click silently stops sending commands (HANDOFF_NEXT §8).

It also covers the middle of every panel, including the guild-create dialog's
name box and its 创建 button, so a real-device pass on those needs it gone.

Hiding it is a plain `View.setVisibility(GONE)` on the UI thread; it does not
touch the cocos scene (do not removeFromParent game nodes -- that crashes the
client, see HANDOFF_NEXT §8).

  ~/pkq-venv/bin/python -u tools/frida_hide_sdk_popup.py       # hide it
  adb shell uiautomator dump && adb shell cat /sdcard/window_dump.xml   # verify
"""
import subprocess
import sys

import frida

PACKAGE = "net.crimoon.pm.quickgame"

# The popup is the content child whose top is far below the marquee banner and
# which is tall/wide enough to be a dialog, not the full-screen cocos container.
SCRIPT = r"""
Java.perform(function () {
  var ActivityThread = Java.use('android.app.ActivityThread');
  if (ActivityThread.currentApplication() === null) {
    send({e: 'no application object'});
    return;
  }
  var acts = [];
  Java.choose('com.crimoon.common.ProjectTK', {
    onMatch: function (a) { acts.push(a); },
    onComplete: function () {}
  });
  if (acts.length === 0) {
    send({e: 'no ProjectTK instance'});
    return;
  }
  var decor = acts[0].getWindow().getDecorView();
  var content = decor.findViewById(16908290);   // android.R.id.content
  if (content === null) {
    send({e: 'no content view'});
    return;
  }
  var group = Java.cast(content, Java.use('android.view.ViewGroup'));
  var hidden = 0;
  for (var i = 0; i < group.getChildCount(); i++) {
    var child = group.getChildAt(i);
    var top = child.getTop();
    var h = child.getHeight();
    var w = child.getWidth();
    send({e: 'child ' + i + ' top=' + top + ' h=' + h + ' w=' + w});
    if (top > 500 && h > 600 && w > 200) {
      var target = Java.retain(child);
      Java.scheduleOnMainThread(function () {
        target.setVisibility(8);   // View.GONE
        send({e: 'hidden'});
      });
      hidden++;
    }
  }
  send({e: 'candidates hidden: ' + hidden});
});
"""


def main() -> int:
    pid = subprocess.run(["adb", "shell", "pidof", PACKAGE], capture_output=True,
                         text=True, timeout=30).stdout.strip()
    if not pid:
        print("client is not running")
        return 1
    device = frida.get_usb_device(timeout=15)
    session = device.attach(int(pid.split()[0]))
    script = session.create_script(SCRIPT)
    script.on("message", lambda message, data: print(message.get("payload", message)))
    script.load()
    session.detach()
    return 0


if __name__ == "__main__":
    sys.exit(main())
