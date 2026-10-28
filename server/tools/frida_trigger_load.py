"""Kick off the post-selection load chain without touching the UI.

sc_role_select_ger only shows a message and then asks for three things:
  TK_RoleData::cs_role_info      (0x2775)
  TK_GerManager::cs_ger_info     (0x28a1)
  TK_TeamData::cs_ger_pos_list   (0x28ab)
Driving it through the reply handler requires TK_Message's UI, which is exactly
what aborts (see tombstone_30, a spine destructor after the scene switch). Calling
the three senders directly issues the same requests with no UI involvement.
"""

import subprocess
import sys
import time

import frida

PACKAGE = "net.crimoon.pm.quickgame"

STEPS = [
    (0x1E38014, "TK_RoleData::getInstance", "instance", None),
    (0x1E2FAD8, "TK_RoleData::cs_role_info", "void", "role"),
    (0x1EA4DF0, "TK_GerManager::getInstance", "instance", None),
    (0x1EA1994, "TK_GerManager::cs_ger_info", "void", "ger"),
    (0x1E82538, "TK_TeamData::getInstance", "instance", None),
    (0x1E79DBC, "TK_TeamData::cs_ger_pos_list", "void", "team"),
]

SCRIPT = r"""
const base = Process.getModuleByName('libgame.so').base;
const roleData = new NativeFunction(base.add(0x1e38014), 'pointer', [])();
send({e: 'TK_RoleData   = ' + roleData});
const gerMgr = new NativeFunction(base.add(0x1ea4df0), 'pointer', [])();
send({e: 'TK_GerManager = ' + gerMgr});
const teamData = new NativeFunction(base.add(0x1e82538), 'pointer', [])();
send({e: 'TK_TeamData  = ' + teamData});
[[0x1e2fad8, 'cs_role_info', roleData],
 [0x1ea1994, 'cs_ger_info', gerMgr],
 [0x1e79dbc, 'cs_ger_pos_list', teamData]].forEach(function (item) {
  try {
    new NativeFunction(base.add(item[0]), 'void', ['pointer'])(item[2]);
    send({e: item[1] + '() sent'});
  } catch (e) { send({e: item[1] + ' threw: ' + e.message}); }
});
"""


def main() -> int:
    pid = subprocess.run(["adb", "shell", "pidof", PACKAGE],
                         capture_output=True, text=True).stdout.split()
    if not pid:
        print("client not running")
        return 1
    session = frida.get_device("emulator-5554", timeout=10).attach(int(pid[0]))
    script = session.create_script(SCRIPT)
    script.on("message", lambda m, d: print("  ", (m.get("payload") or m).get("e", m)))
    script.load()
    time.sleep(3)
    return 0


if __name__ == "__main__":
    sys.exit(main())
