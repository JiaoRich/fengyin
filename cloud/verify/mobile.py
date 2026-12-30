import sys
mode=sys.argv[1]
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
s=socket.socket(socket.AF_INET,socket.SOCK_DGRAM);s.bind(('127.0.0.1',39871));s.settimeout(.001)
seen=set();addr=None;tag=0;arrival=0
def serve():
 global addr,tag,arrival,audio
 audio=0;t=time.monotonic()
 while True:
  try:
   b,a=s.recvfrom(1024)
   if b[:4]!=b'FY01' or int.from_bytes(b[4:8],'little')!=12345678:continue
   if b[8]==1:
    if addr!=a:t=time.monotonic()
    assert b[10]==42;addr=a;s.sendto(b[:8]+bytes([4,11])+b[10:16],a)
   if b[8]==2:
    if int.from_bytes(b[12:16],'little')>tag:
     tag=int.from_bytes(b[12:16],'little');arrival=time.monotonic()
    for i in range(16,len(b),3):seen.add(tuple(b[i:i+3]))
  except socket.timeout:pass
  if addr and time.monotonic()>=t:
   t=max(t+128/48000,time.monotonic()-.03)
   audio+=1
   s.sendto(struct.pack('<4sIBBHI',b'FY01',12345678,5,128,48000,audio)+b'\x08\x00'*256+struct.pack('<5I',tag,int(1e6*(time.monotonic()-arrival)) if tag else 0,0,0,128),addr)
threading.Thread(target=serve,daemon=True).start()
sh('input','keyevent',82)
sh('settings','put','secure','show_ime_with_hard_keyboard','0')
time.sleep(12)
sh('wm','size','1080x2240');sh('wm','density','400')
sh('am','start','-W','-n','cn.fengyin.lanpilot9/.Pilot')
time.sleep(2)
if mode=='stable':
 sh("input","swipe",645,1710,645,300,450);time.sleep(.8)
 tap(item(tree(),"回调 · 点击切换"))
 time.sleep(.5)
 assert item(tree(),"稳健 · 点击切换") is not None
 sh("input","swipe",645,385,645,1990,350);time.sleep(.8)
t=tree()
inputs=[v for v in t.iter() if v.get('class')=='android.widget.EditText']
assert len(inputs)==2,ET.tostring(t)[:1200]
for node,text in zip(inputs,['10.0.2.2','12345678']):
 tap(node);sh('input','text',text);time.sleep(.6)
 if b'mInputShown=true' in sh('dumpsys','input_method'):sh('input','keyevent',4);time.sleep(.5)
t=tree()
tap(item(t,'连接风吟'))
time.sleep(2)
open(mode+'phone.png','wb').write(adb('exec-out','screencap','-p'))
assert addr
x,y,a,b=map(int,re.findall('[0-9]+',item(t,'按住试音').get('bounds')))
sh('input','swipe',x+50,y+30,x+50,y+30,600);time.sleep(.5)
print('MIDI',seen)
open(mode+'metrics.png','wb').write(adb('exec-out','screencap','-p'))
sh('input','swipe',700,1840,700,500,400);time.sleep(1)
open(mode+'stats.png','wb').write(adb('exec-out','screencap','-p'))
assert tag>=4
assert {(144,60,90),(128,60,0),(176,11,95),(176,11,0)}<=seen
assert b'FATAL EXCEPTION' not in sh('logcat','-d','-s','AndroidRuntime:E')


assert audio>300
print(mode, 'packets sent',audio, 'MIDI tags',tag)
time.sleep(4)
open(mode+'late.png','wb').write(adb('exec-out','screencap','-p'))
assert sh('pidof','cn.fengyin.lanpilot9').strip()
assert b'FATAL EXCEPTION' not in sh('logcat','-d','-s','AndroidRuntime:E')
