import os, signal, subprocess, sys, time
import frida
JS = r'''
var base=null;
for(var i=0;i<300&&base===null;i++){var m=Process.findModuleByName('libgame.so');if(m)base=m.base;else Thread.sleep(0.1);}
if(base===null){send('NO-MODULE');}else{
  var create=new NativeFunction(base.add(0x1e58290),'pointer',[]);
  var sd=new NativeFunction(base.add(0x1f35100),'pointer',[]);
  var rs=new NativeFunction(base.add(0x1f35c9c),'void',['pointer','pointer']);
  var done=false, frames=0;
  // drawScene runs on the render thread, so creating and installing the scene
  // here keeps all cocos work on the main thread.
  Interceptor.attach(base.add(0x1f36748),{onEnter:function(){
    if(done) return;
    frames++;
    if(frames<3) return;          // let the current frame finish first
    done=true;
    try{ var sc=create(); send('create()='+sc); if(!sc.isNull()){ rs(sd(),sc); send('replaceScene done'); } }
    catch(e){ send('ERR '+e); }
  }});
  send('hook ok');
}
'''
signal.signal(signal.SIGALRM, lambda *_: (print('HARD-TIMEOUT'), sys.stdout.flush(), os._exit(0)))
signal.alarm(60)
d=frida.get_usb_device(timeout=15)
o=subprocess.run(['adb','shell','pidof','net.crimoon.pm.quickgame'],capture_output=True,text=True,timeout=30).stdout.strip()
print('pid',o,flush=True)
s=d.attach(int(o.split()[0]))
sc=s.create_script(JS); sc.on('message',lambda m,_: print(' ',m.get('payload',m),flush=True)); sc.load()
time.sleep(12); os._exit(0)
