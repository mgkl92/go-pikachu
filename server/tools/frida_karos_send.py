"""Send one 飞机/karos command frame from inside the live client.

Some panels are gated behind state the server cannot fake from the outside: the war
map only opens when PM_KarosManager::isInWar is set, and that byte is only written by
sc_carlos_war_base_info 0x39e0 status 1 (`toShowTip` then creates PM_LayerKarosOpen,
which asks 0x39e4 and builds PM_LayerKarosMain on 0x39e5). So the honest way to see
the battlefield is to let the *client* send cs_carlos_sign 0x39d1 and then
cs_carlos_war_base_info 0x39df - the same two frames the page's own buttons send.

Frame layout comes from the decompiled builders (see frida_dev_panel.py §3):

    req = operator new(0x40); CCObject::CCObject(req);
    *(void**)req = &SocketRequest_vtable; *(SerBuffer**)(req+0x18) = buf;
    *(u16*)(req+0x20) = <expected reply cmd>;
    SerBuffer::WriteBegin/WriteUINT8(0)/WriteUINT16(cmd)/<body>/WriteEnd
    SocketClient::Send(SocketClient::getInstance(), req);

  ~/pkq-venv/bin/python -u tools/frida_karos_send.py --cmd 0x39d1
  ~/pkq-venv/bin/python -u tools/frida_karos_send.py --cmd 0x39d1 --then 0x39df

`--body` takes hex, e.g. `--cmd 0x39ea --body 02` for cs_carlos_ownMine mineID=2.
"""
import argparse
import subprocess
import sys
import time

import frida

PACKAGE = "net.crimoon.pm.quickgame"

SCRIPT = r"""
const base = Process.getModuleByName('libgame.so').base;
// Same offsets frida_dev_panel.py uses (artifacts/allsyms.txt vaddrs).
const operatorNew   = new NativeFunction(base.add(0x21e6604), 'pointer', ['uint']);
const ccoCtor       = new NativeFunction(base.add(0x1f31c54), 'void', ['pointer']);
const sockInstance  = new NativeFunction(base.add(0x112a268), 'pointer', []);
const sockSend      = new NativeFunction(base.add(0x1129d70), 'void', ['pointer','pointer']);
const writeBegin    = new NativeFunction(base.add(0x11289b0), 'void', ['pointer']);
const writeU8       = new NativeFunction(base.add(0x1128a74), 'void', ['pointer','uint']);
const writeU16      = new NativeFunction(base.add(0x1128b08), 'void', ['pointer','uint']);
const writeEnd      = new NativeFunction(base.add(0x1128a40), 'void', ['pointer']);
const SOCKETREQ_VTABLE = base.add(0x28f78b0);

function fire(cmd, reply, body) {
  const req = operatorNew(0x40);
  ccoCtor(req);
  req.writePointer(SOCKETREQ_VTABLE);
  const buf = operatorNew(0x28);
  for (let o = 0; o < 0x28; o += 4) buf.add(o).writeU32(0);
  req.add(0x18).writePointer(buf);
  req.add(0x20).writeU16(reply);
  req.add(0x28).writeU64(0);
  req.add(0x30).writeU64(0);
  req.add(0x38).writeU64(0);

  writeBegin(buf);
  writeU8(buf, 0);
  writeU16(buf, cmd);
  for (let i = 0; i < body.length; i++) writeU8(buf, body[i]);
  writeEnd(buf);

  sockSend(sockInstance(), req);
  const release = new NativeFunction(req.readPointer().add(0x18).readPointer(),
                                     'void', ['pointer']);
  release(req);
}

const steps = %(steps)s;
let at = 0;
Interceptor.attach(base.add(0x1f36748), {   // cocos2d::CCDirector::drawScene()
  onEnter: function () {
    if (at >= steps.length) return;
    const step = steps[at++];
    try {
      fire(step.cmd, step.reply, step.body);
      send({e: 'sent 0x' + step.cmd.toString(16) + ' (reply 0x' +
               step.reply.toString(16) + ') body=' + step.body.length + 'B'});
    } catch (err) {
      send({e: 'send failed: ' + err.message});
    }
  }
});
send({e: 'armed, ' + steps.length + ' frame(s)'});
"""


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--cmd", default="0x39d1", help="request command (hex)")
    parser.add_argument("--reply", default=None,
                        help="expected reply command (default: cmd + 1)")
    parser.add_argument("--body", default="", help="body bytes as hex, e.g. 02")
    parser.add_argument("--then", default=None,
                        help="second request sent one frame later, e.g. 0x39df")
    parser.add_argument("--then-body", default="", help="body of --then, hex")
    parser.add_argument("--then-reply", default=None, help="reply of --then")
    parser.add_argument("--wait", type=float, default=4.0)
    args = parser.parse_args()

    steps = []

    def step(cmd_hex, body_hex, reply_hex):
        cmd = int(cmd_hex, 16)
        reply = int(reply_hex, 16) if reply_hex else cmd + 1
        body = list(bytes.fromhex(body_hex)) if body_hex else []
        steps.append({"cmd": cmd, "reply": reply, "body": body})

    step(args.cmd, args.body, args.reply)
    if args.then:
        step(args.then, args.then_body, args.then_reply)
    js_steps = "[" + ",".join(
        "{cmd:%d,reply:%d,body:[%s]}" % (s["cmd"], s["reply"],
                                         ",".join(str(b) for b in s["body"]))
        for s in steps) + "]"

    pid = subprocess.run(["adb", "shell", "pidof", PACKAGE], capture_output=True,
                         text=True, timeout=30).stdout.strip()
    if not pid:
        print("client is not running")
        return 1
    device = frida.get_usb_device(timeout=10)
    session = device.attach(int(pid.split()[0]))
    script = session.create_script(SCRIPT % {"steps": js_steps})
    script.on("message", lambda message, data: print(message.get("payload", message)))
    script.load()
    time.sleep(args.wait)
    session.detach()
    return 0


if __name__ == "__main__":
    sys.exit(main())
