// Trace who asks TK_GerManager::getGerDataByUID for a non-existent ger uid.
//
// The client logs "UID:%llu ger instance not exist." from inside
// getGerDataByUID (log site 0x1ea1394) and then silently drops whatever it was
// building, which is why the create scene never finishes loading. Logging the
// caller's backtrace turns "122 unexplained messages" into a concrete reply
// field to fix.
const base = Process.getModuleByName('libgame.so').base;
const GET_GER_BY_UID = 0x1ea131c;

const reported = {};
let total = 0;
let missing = 0;

Interceptor.attach(base.add(GET_GER_BY_UID), {
  onEnter(args) {
    total += 1;
    const uid = args[1];
    if (!uid.isNull()) return;
    missing += 1;
    // One report per distinct caller is enough to identify the reply field.
    const frames = Thread.backtrace(this.context, Backtracer.ACCURATE)
      .slice(0, 6)
      .map((a) => DebugSymbol.fromAddress(a).toString());
    const caller = frames[1] || '?';
    const key = caller.replace(/\+0x[0-9a-f]+$/, '');
    if (reported[key]) {
      reported[key] += 1;
      return;
    }
    reported[key] = 1;
    send({ e: 'UID0 #' + missing + ' via ' + caller + '\n    ' + frames.slice(1).join('\n    ') });
  },
});

setInterval(() => {
  send({ e: 'stats getGerDataByUID total=' + total + ' missing=' + missing });
}, 8000);
