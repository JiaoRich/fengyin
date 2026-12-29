import subprocess as sp,socket,time,threading,struct,math,xml.etree.ElementTree as ET,re
def adb(*a):return sp.check_output(['adb',*map(str,a)],timeout=30)
def sh(*a):return adb('shell',*a)
def tree():
 sh('uiautomator','dump','/sdcard/u.xml')
 root=ET.fromstring(sh('cat','/sdcard/u.xml'))
 for n in root.iter('node'):
  if n.get('text')=='Close app' and 'Pixel Launcher' in str(ET.tostring(root)):
   tap(n);time.sleep(2);return tree()
 return root
def tap(node):
 x,y,a,b=map(int,re.findall('[0-9]+',node.get('bounds')))
 sh('input','tap',(x+a)//2,(y+b)//2)
def item(t,s):
 return next(v for v in t.iter('node') if s in v.get('text',''))
s=socket.socket(socket.AF_INET,socket.SOCK_DGRAM);s.bind(('127.0.0.1',39871));s.settimeout(.005)
seen=set();addr=None
def serve():
 global addr
 audio=0;t=time.monotonic()
 while True:
  try:
   b,a=s.recvfrom(1024)
   if b[:4]!=b'FY01' or int.from_bytes(b[4:8],'little')!=12345678:continue
   if b[8]==1:
    addr=a;s.sendto(b[:8]+bytes([4,11])+b[10:16],a)
   if b[8]==2:
    for i in range(16,len(b),3):seen.add(tuple(b[i:i+3]))
  except socket.timeout:pass
  if addr:
   audio+=1
   s.sendto(struct.pack('<4sIBBHI',b'FY01',12345678,5,240,48000,audio)+b'\x08\x00'*480,addr)
threading.Thread(target=serve,daemon=True).start()
sh('input','keyevent',82)
sh('settings','put','secure','show_ime_with_hard_keyboard','0')
time.sleep(12)
sh('wm','size','1080x2240');sh('wm','density','400')
sh('am','start','-W','-n','cn.fengyin.lanpilot/.Pilot')
time.sleep(2)
t=tree()
inputs=[v for v in t.iter() if v.get('class')=='android.widget.EditText']
assert len(inputs)==2,ET.tostring(t)[:1200]
for node,text in zip(inputs,['10.0.2.2','12345678']):
 tap(node);sh('input','text',text);time.sleep(.6)
 if b'mInputShown=true' in sh('dumpsys','input_method'):sh('input','keyevent',4);time.sleep(.5)
tap(item(tree(),'连接风吟'))
time.sleep(2)
open('phone.png','wb').write(adb('exec-out','screencap','-p'))
t=tree()
print([v.get('text') for v in t.iter('node') if v.get('text')])
assert addr
item(t,'音频回传中')
x,y,a,b=map(int,re.findall('[0-9]+',item(t,'按住试音').get('bounds')))
sh('input','swipe',x+50,y+30,x+50,y+30,600);time.sleep(.5)
print('MIDI',seen)
assert {(144,60,90),(128,60,0),(176,11,95),(176,11,0)}<=seen
assert b'FATAL EXCEPTION' not in sh('logcat','-d','-s','AndroidRuntime:E')
