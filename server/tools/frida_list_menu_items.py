import os, signal, subprocess, sys, time
import frida
JS = r'''
var base=null;
for(var i=0;i<300&&base===null;i++){var m=Process.findModuleByName('libgame.so');if(m)base=m.base;else Thread.sleep(0.1);}
if(base===null){send('NO-MODULE');}else{
  var sd=new NativeFunction(base.add(0x1f35100),'pointer',[]);
  var kids=new NativeFunction(base.add(0x1f29940),'pointer',['pointer']);
  var cnt=new NativeFunction(base.add(0x1f3311c),'int',['pointer']);
  var at=new NativeFunction(base.add(0x1f3313c),'pointer',['pointer','uint']);
  var pos=new NativeFunction(base.add(0x1f29938),'pointer',['pointer']);
  function cname(p){
    try{ var vt=p.readPointer(); var ti=vt.sub(8).readPointer(); var np=ti.add(8).readPointer(); return np.readUtf8String(); }catch(e){ return '?'; }
  }
  var scene=sd().add(0xb0).readPointer();
  var hits=[];
  function walk(n,d){
    if(d>8) return;
    var nm=cname(n);
    if(nm.indexOf('CCMenuItem')>=0){
      var p=pos(n); hits.push(nm+'@'+p.readFloat().toFixed(0)+','+p.add(4).readFloat().toFixed(0)+' ptr='+n);
    }
    var k=kids(n); if(k.isNull()) return;
    var c=cnt(k);
    for(var i=0;i<c;i++) walk(at(k,i),d+1);
  }
  walk(scene,0);
  send('scene='+cname(scene)+' menuItems='+hits.length);
  hits.slice(0,12).forEach(function(h){ send('  '+h); });
}
'''
signal.signal(signal.SIGALRM, lambda *_: (print('HARD-TIMEOUT'), sys.stdout.flush(), os._exit(0)))
signal.alarm(45)
d=frida.get_usb_device(timeout=15)
o=subprocess.run(['adb','shell','pidof','net.crimoon.pm.quickgame'],capture_output=True,text=True,timeout=30).stdout.strip()
s=d.attach(int(o.split()[0]))
sc=s.create_script(JS); sc.on('message',lambda m,_: print(' ',m.get('payload',m),flush=True)); sc.load()
time.sleep(6); os._exit(0)
