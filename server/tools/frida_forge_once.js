// Forge one channel login and print the chain's own diagnostics.
//
// The game-server address is baked into libgame.so by tools/patch_so.py, so this
// script only has to stand in for the channel SDK login callback: replace the two
// JNI string getters with constants and invoke TK_SDKManager::login(CCArray).
const base = Process.getModuleByName('libgame.so').base;
const at = (o) => base.add(o);
const t0 = Date.now();
const since = () => ((Date.now() - t0) / 1000).toFixed(1);

const CC_LOG = 0x1f70064;
const GET_UNI_STRING = 0x111f690;
const GET_QDEVID = 0x111f820;
const SDK_LOGIN = 0x116161c;
const SDK_GET_INSTANCE = 0x1165820;
const ARRAY_CREATE = 0x1f32fe0;
const ARRAY_ADD_OBJECT = 0x1f332ec;
const STRING_CREATE = 0x1f32b7c;

Interceptor.attach(at(CC_LOG), {
  onEnter(args) {
    let fmt = '';
    try { fmt = args[0].readUtf8String() || ''; } catch (e) { return; }
    if (!/server|socket|go to|login|connect/i.test(fmt)) return;
    let arg = '';
    try { arg = args[1].readUtf8String(); } catch (e) {
      try { arg = String(args[1].toInt32()); } catch (e2) { arg = '?'; }
    }
    send({ e: fmt.slice(0, 44) + ' <- ' + String(arg).slice(0, 50) + ' @' + since() });
  }
});

const FAKE = Memory.allocUtf8String('pkqtest001');
const FAKEDEV = Memory.allocUtf8String('fakedevid0001');
Interceptor.replace(at(GET_UNI_STRING), new NativeCallback(() => FAKE, 'pointer', []));
Interceptor.replace(at(GET_QDEVID), new NativeCallback(() => FAKEDEV, 'pointer', []));

function fire() {
  const array = new NativeFunction(at(ARRAY_CREATE), 'pointer', [])();
  const addObject = new NativeFunction(at(ARRAY_ADD_OBJECT), 'void', ['pointer', 'pointer']);
  const stringCreate = new NativeFunction(at(STRING_CREATE), 'pointer', ['pointer']);
  addObject(array, stringCreate(Memory.allocUtf8String('')));
  addObject(array, stringCreate(Memory.allocUtf8String('pkqtest001')));
  new NativeFunction(at(SDK_LOGIN), 'void', ['pointer', 'pointer'])(
    new NativeFunction(at(SDK_GET_INSTANCE), 'pointer', [])(), array);
  send({ e: 'FIRE @' + since() });
}

rpc.exports = {
  fire() { fire(); return 'ok'; }
};
