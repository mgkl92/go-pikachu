"""Log every JSON key the client reads, with the reading class.

The account-service replies (/v1/api/init, /v2/users/checkVersion, the login
repost) are parsed in Java, so the only reliable way to learn which fields the
client requires is to watch org.json.JSONObject reads. Each line is
`key = value  <- caller`, and the caller names the class doing the parse.
"""

import subprocess
import sys
import time

import frida

PACKAGE = "net.crimoon.pm.quickgame"

SCRIPT = r"""
Java.perform(function () {
  const JSONObject = Java.use('org.json.JSONObject');
  const T = Java.use('java.lang.Thread');
  let budget = 4000;

  function caller() {
    try {
      const st = T.currentThread().getStackTrace();
      for (let i = 0; i < st.length; i++) {
        const s = String(st[i].getClassName());
        if (s.indexOf('org.json') >= 0) continue;
        if (s.indexOf('com.crimoon') >= 0 || s.indexOf('quicksdk') >= 0 ||
            s.indexOf('titanium') >= 0 || s.indexOf('SdkManager') >= 0) {
          return s + '.' + st[i].getMethodName();
        }
      }
    } catch (e) {}
    return '?';
  }

  function watch(name, sig, ret) {
    try {
      JSONObject[name].overload(sig).implementation = function (a, b, c, d) {
        let out = null;
        try { out = this[name].apply(this, arguments); } catch (e) {}
        if (budget-- > 0) {
          send({ e: name + ' "' + a + '" = ' + out + '  <- ' + caller() });
        }
        return out;
      };
    } catch (e) {}
  }
  watch('getString', 'java.lang.String', 'string');
  watch('optString', 'java.lang.String');
  watch('optString', 'java.lang.String', 'java.lang.String');
  watch('getInt', 'java.lang.String', 'int');
  watch('optInt', 'java.lang.String');
  watch('optInt', 'java.lang.String', 'int');
  watch('getBoolean', 'java.lang.String', 'boolean');
  watch('optBoolean', 'java.lang.String');
  watch('getJSONObject', 'java.lang.String', 'org.json.JSONObject');
  watch('getJSONArray', 'java.lang.String', 'org.json.JSONArray');
  send({ e: 'ready' });
});
"""


def main() -> int:
    seconds = int(sys.argv[1]) if len(sys.argv) > 1 else 90
    pid = subprocess.run(["adb", "shell", "pidof", PACKAGE],
                         capture_output=True, text=True).stdout.split()
    if not pid:
        print("client not running")
        return 1
    session = frida.get_device("emulator-5554", timeout=10).attach(int(pid[0]))
    script = session.create_script(SCRIPT)
    script.on("message", lambda m, d: print("  ", (m.get("payload") or m).get("e", m)))
    script.load()
    time.sleep(seconds)
    return 0


if __name__ == "__main__":
    sys.exit(main())
