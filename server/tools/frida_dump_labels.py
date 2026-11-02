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
  var gs=new NativeFunction(base.add(0x1f48c34),'pointer',['pointer']);
  function cname(p){try{return p.readPointer().sub(8).readPointer().add(8).readPointer().readUtf8String();}catch(e){return '?';}}
  var out=[];
  (function walk(n,d){
    if(d>10) return;
    if(cname(n).indexOf('CCLabelTTF')>=0){
      try{ var s=gs(n); if(!s.isNull()){ var t=s.readUtf8String(); if(t) out.push(t); } }catch(e){}
    }
    var k=kids(n); if(k.isNull()) return;
    var c=cnt(k); for(var i=0;i<c;i++) walk(at(k,i),d+1);
  })(sd().add(0xb0).readPointer(),0);
  send('labels='+out.length);
  out.slice(0,25).forEach(function(t){send('  ['+t+']');});
}
'''
signal.signal(signal.SIGALRM, lambda *_: (print('HARD-TIMEOUT'), sys.stdout.flush(), os._exit(0)))
signal.alarm(40)
d=frida.get_usb_device(timeout=15)
o=subprocess.run(['adb','shell','pidof','net.crimoon.pm.quickgame'],capture_output=True,text=True,timeout=30).stdout.strip()
s=d.attach(int(o.split()[0]))
sc=s.create_script(JS); sc.on('message',lambda m,_: print(' ',m.get('payload',m),flush=True)); sc.load()
time.sleep(9); os._exit(0)
