"""Disposable Windows runner only. Record the visible launch state using only test data."""
import json,os,subprocess,sys,time,winreg
from pathlib import Path
import psutil
from pywinauto import Desktop
from urllib.request import urlopen
from playwright.sync_api import sync_playwright
if os.environ.get("GITHUB_ACTIONS") != "true": raise SystemExit('CI only')
root=Path(sys.argv[1]); exe=next(root.rglob('actual-application/FengYin.exe')).resolve()
port=44391
args=f'--remote-debugging-port={port} --remote-debugging-address=127.0.0.1'
key=winreg.CreateKey(winreg.HKEY_CURRENT_USER,r"Software\Policies\Microsoft\Edge\WebView2\AdditionalBrowserArguments")
try:
 winreg.QueryValueEx(key,exe.name)
except FileNotFoundError:
 pass
else:
 raise RuntimeError("Existing test policy")
winreg.SetValueEx(key,exe.name,0,winreg.REG_SZ,args)
app=subprocess.Popen([str(exe)],cwd=exe.parent,env=dict(os.environ,WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS=args))
def report():
 child=[(p.pid,p.name()) for p in psutil.Process(app.pid).children(recursive=True)] if app.poll() is None else []
 print('application exit:',app.poll(),'children:',child,flush=True)
 try:
  ds=Desktop(backend='uia').windows(process=app.pid,visible_only=False)
  for w in ds:
   items=w.descendants()[:140]
   print('window:',w.window_text(),'controls:',[(e.element_info.control_type,e.window_text()[:65]) for e in items if e.window_text()][:65],flush=True)
 except Exception as err: print('ui state unavailable:',str(err)[:200])
 folders=[Path(os.environ['APPDATA'])/'FengYin',Path(os.environ['APPDATA'])/'FengYinPerformanceTest']
 for folder in folders:
  if folder.exists():
   print('profile:',[f.name for f in folder.iterdir()][:24],flush=True)
   for log in list(folder.rglob('plugin-host.log'))[:1]:
    print('app log:',log.read_text(errors='replace')[-2200:],flush=True)
try:
 for n in range(30):
  if app.poll() is not None:break
  try:
   with urlopen(f'http://127.0.0.1:{port}/json/list',timeout=.6) as r: tabs=json.load(r)
   print('Debug pages:',[(t.get('type'),t.get('url','')[:240]) for t in tabs],flush=True)
   if any('index.html' in t.get('url','') or 'juce.backend' in t.get('url','') for t in tabs):break
  except OSError:pass
  if n in (4,12): report()
  time.sleep(1)
 report()
finally:
 if app.poll() is None: app.terminate();app.wait(timeout=20)
 winreg.DeleteValue(key,exe.name);key.Close()
