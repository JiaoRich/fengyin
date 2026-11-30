"""Inspect the real release window in a disposable Windows user profile."""
import json, os, subprocess, sys, time
from pathlib import Path
import psutil
from pywinauto import Desktop
sys.stdout.reconfigure(encoding="utf-8", errors="replace")
if os.environ.get("GITHUB_ACTIONS") != "true": raise SystemExit('CI only')
root=Path(sys.argv[1]);exe=next(root.rglob('actual-application/FengYin.exe')).resolve()
desktop=Desktop(backend="uia")
app=subprocess.Popen([str(exe)],cwd=exe.parent)
def controls():
    out=[]
    for window in desktop.windows(process=app.pid,visible_only=False):
        out.extend([window, *window.descendants()])
    return out
def list_controls(nodes):
    return [(w.element_info.control_type,w.element_info.automation_id,w.window_text()[:95]) for w in nodes if w.element_info.control_type in ("Button","Hyperlink","Document","Window","CheckBox","Edit","Custom","Pane")][:170]
def find(nodes,name):
    return next((w for w in nodes if w.element_info.control_type in ('Button','Hyperlink','CheckBox') and name in w.window_text()),None)
def invoke(control):
    print('invoke',control.window_text(),flush=True)
    try:control.iface_invoke.Invoke()
    except Exception:
        control.set_focus();control.type_keys('{SPACE}')
try:
    advanced=set()
    for n in range(55):
        if app.poll() is not None:raise RuntimeError('app closed '+str(app.returncode))
        nodes=controls()
        if n in [2,10,25]:
            print('UI',list_controls(nodes),flush=True)
            print('WebView processes:',[(p.name(), [arg for arg in p.cmdline() if arg.startswith(('--remote-debug','--user-data-dir','--webview-exe-name','--force-renderer-accessibility'))]) for p in psutil.Process(app.pid).children(recursive=True) if p.name()=='msedgewebview2.exe'][:4],flush=True)
        button=next((b for s in ('暂不引导','开始1小时完整试用','音色方案') if s not in advanced and (b:=find(nodes,s)) is not None),None)
        if button:
            name=button.window_text()
            invoke(button)
            advanced.update(s for s in ('暂不引导','开始1小时完整试用','音色方案') if s in name)
            time.sleep(1)
            continue
        fav=find(nodes,'收藏肯萨')
        if fav:
            invoke(fav);time.sleep(1)
            path=Path(os.environ["APPDATA"])/"FengYin"/"tone-favorites.json"
            if path.exists():
                print('FAVORITES',path.read_text(encoding='utf-8-sig'),flush=True)
                print('CATALOGUE',list_controls(controls())[:100],flush=True)
                break
        time.sleep(.5)
    else:
        print('FINAL UI',list_controls(controls()),flush=True)
        raise RuntimeError('Production UI control unavailable')
finally:
    if app.poll() is None:app.terminate();app.wait(timeout=20)
