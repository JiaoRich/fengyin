"""Exercise the shipping app using Windows UI Automation and its normal user profile."""
import hashlib
import json
import shutil
import os
from pathlib import Path
import subprocess
import sys
import time

from playwright.sync_api import sync_playwright
from pywinauto import Desktop
from pywinauto.uia_defines import NoPatternInterfaceError


def until(description, operation, timeout=45):
    deadline = time.monotonic() + timeout
    last_error = None
    while time.monotonic() < deadline:
        try:
            value = operation()
            if value:
                return value
        except (OSError, RuntimeError) as error:
            last_error = error
        time.sleep(.25)
    raise AssertionError(f"Timed out waiting for {description}; last error {last_error}")


class AppWindow:
    def __init__(self, exe, cwd):
        self.process = subprocess.Popen([str(exe)], cwd=cwd)
        self.desktop = Desktop(backend="uia")

    def document(self):
        if self.process.poll() is not None:
            raise AssertionError(f"Application exited with {self.process.returncode}")
        for window in self.desktop.windows(process=self.process.pid, visible_only=True):
            docs = [node for node in window.descendants(control_type="Document")
                    if node.element_info.automation_id == "RootWebArea"]
            if docs:
                return docs[0]
        return None

    def matching(self, name=None, role="Button", auto_id=None):
        document = self.document()
        if document is None:
            return []
        return [node for node in document.descendants(control_type=role)
                if (auto_id is None or node.element_info.automation_id == auto_id)
                and (name is None or node.window_text() == name)]

    def control(self, name=None, role="Button", auto_id=None, timeout=45):
        return until(name or auto_id, lambda: next(iter(self.matching(name, role, auto_id)), None), timeout)

    @staticmethod
    def press(button):
        try:
            button.iface_invoke.Invoke()
        except NoPatternInterfaceError:
            try:
                button.iface_toggle.Toggle()
            except NoPatternInterfaceError:
                button.set_focus()
                button.type_keys("{ENTER}")

    def click(self, name=None, auto_id=None):
        button = self.control(name, auto_id=auto_id)
        self.press(button)

    def open_catalogue(self):
        until("WebView document", self.document)
        def open_or_find():
            for name in ("暂不引导", "开始1小时完整试用"):
                prompts = self.matching(name)
                if prompts:
                    self.press(prompts[0])
                    return False
            if self.matching("收藏长号2"):
                return True
            buttons = self.matching("♫ 音色方案")
            if buttons:
                self.press(buttons[0])
            return False
        until("real catalogue star in the WebView", open_or_find, 75)

    def close(self):
        subprocess.run(["powershell","-NoProfile","-Command",
                        f"if (-not (Get-Process -Id {self.process.pid}).CloseMainWindow()) {{ exit 1 }}"], check=True)
        assert self.process.wait(timeout=30) == 0

    def cleanup(self):
        if self.process.poll() is None:
            self.process.terminate()
            self.process.wait(timeout=20)


def decode_artwork(profile):
    # Open the exact HTML and image resources extracted by the production
    # executable, using a separate Edge process with its own temporary profile.
    page_file = profile / "web-runtime" / "prototype" / "index.html"
    assert page_file.is_file()
    with sync_playwright() as runner:
        browser = runner.chromium.launch(channel="msedge", headless=True)
        try:
            page = browser.new_page()
            page.goto(page_file.as_uri())
            result = page.evaluate("""async () => {
              const rows = Object.entries(window.FENGYIN_TONE_MEDIA);
              for (const [id, item] of rows) {
                const img = new Image(); img.src = '../assets/instruments/' + item.artwork;
                await img.decode();
                if (!img.naturalWidth) throw Error(id);
              }
              return rows.length;
            }""")
            assert result == 69
            return result
        finally:
            browser.close()


TONES = [("口琴", "builtin:sf2-harmonica"), ("排箫", "builtin:sf2-panflute"), ("肯萨", "builtin:kontakt-kensa")]
PROFILE = "FengYinPerformanceTest"


def prepare_stage_sounds():
    root = Path(__file__).resolve().parents[1] / "assets" / "sf2"
    destination = Path(r"C:\fengyin\SF2")
    destination.mkdir(parents=True, exist_ok=True)
    for tone in json.loads((root / "catalog.json").read_text(encoding="utf-8")):
        resource = tone["resource"]
        source = root / resource["file"]
        assert source.name == resource["sha256"] + ".sf2"
        installed = destination / source.name
        if not installed.exists():
            shutil.copyfile(source, installed)
        with installed.open("rb") as binary:
            assert hashlib.sha256(binary.read()).hexdigest() == resource["sha256"]


def stage_workflow(app, profile, boot):
    app.click("演出模式")
    store_file = profile / "performance-plans.json"
    def plans():
        return json.loads(store_file.read_text(encoding="utf-8-sig"))["plans"]

    def choose(group, layer, stable_id, label):
        # In the production editor, built-ins precede custom tones. Use its
        # actual deployed order and confirm the selected ID in native storage.
        source = (profile / "web-runtime" / "prototype" / "app.js").read_text(encoding="utf-8-sig")
        tones, _ = json.JSONDecoder().raw_decode(source.split("window.FENGYIN_TONE_MEDIA = ", 1)[1])
        offset = list(tones).index(stable_id) + 1
        exact = app.matching(label, role="ComboBox")
        legacy = app.matching("音色", role="ComboBox") if not exact else []
        box = exact[0] if exact else legacy[layer]
        target = tones[stable_id]["name"]
        box.iface_expand_collapse.Expand()
        def options():
            roots = [box, app.document()] + [w for w in app.desktop.windows(visible_only=True)
                      if w.element_info.class_name in ("Chrome_WidgetWin_0", "Chrome_WidgetWin_1")]
            for root in roots:
                if root is None:
                    continue
                for item in root.descendants():
                    if item.window_text() == target and item.element_info.control_type in ("ListItem", "MenuItem", "DataItem"):
                        return item
            return None
        option = until("visible option " + target, options, 12)
        for action in (lambda: option.iface_selection_item.Select(),
                       lambda: option.iface_invoke.Invoke(),
                       lambda: option.iface_legacy_iaccessible.DoDefaultAction()):
            try:
                action()
                time.sleep(.25)
                if plans()[0]["groups"][group]["layers"][layer]["tone"] == "builtin:" + stable_id:
                    break
            except (NoPatternInterfaceError, OSError, RuntimeError):
                pass
        until(label + " " + stable_id, lambda:
              plans()[0]["groups"][group]["layers"][layer]["tone"] == "builtin:" + stable_id)

    if boot == 0:
        app.click(auto_id="stage-new")
        name = app.control("演出方案名称", role="Edit")
        name.iface_value.SetValue("Stage2")
        print("Edited through Windows accessibility", name.get_value(), flush=True)
        until("plan name committed", lambda: plans()[0]["name"] == "Stage2")
        choose(0, 0, "sf2-accordion", "主音色")
        app.click("添加辅助音色1")
        choose(0, 1, "sf2-harmonica", "辅助音色1")
        assert plans()[0]["groups"][0]["layers"][1]["gain"] == 100
        app.click("添加音色组")
        choose(1, 0, "sf2-ocarina", "主音色")
        app.click("完成")
    if boot == 2:
        assert plans() == []
        assert not app.matching("加载Stage2")
        return {"deletedAfterRestart": True}
    assert len(plans()) == 1 and len(plans()[0]["groups"]) == 2
    inventory = profile / "plugins.xml"
    def plugins_ready():
        if not inventory.is_file():
            return False
        data = inventory.read_text(encoding="utf-8-sig")
        return "FengYin SF2" in data and "Pro-R 2" in data
    until("normal SF2 and shared effect scan", plugins_ready, 180)
    app.click("加载Stage2")
    def load_outcome():
        if app.matching("请先选择可用的声音输出", role="Text"):
            return "no-output"
        cards = app.matching("加载Stage2")
        if cards:
            try:
                if cards[0].iface_toggle.CurrentToggleState == 1:
                    return "playing"
            except NoPatternInterfaceError:
                # The earlier staged binary had no selected-state accessibility label.
                app.click("◉ 开始演出")
                if app.matching("音色组1 · 手风琴", role="Text"):
                    app.click("♫ 演出方案")
                    return "playing"
                app.click("♫ 演出方案")
        return False
    outcome = until("actual project playback or explicit native no-device result", load_outcome, 180)
    if outcome == "playing":
        app.click("◉ 开始演出")
        app.control("音色组1 · 手风琴", role="Text")
        app.control("口琴", role="Text")
        app.click("下一个音色组")
        app.control("音色组2 · 陶笛", role="Text")
        app.click("下一个音色组")
        app.control("音色组1 · 手风琴", role="Text")
        app.click("♫ 演出方案")
    if boot == 1:
        app.click("编辑")
        assert app.control("演出方案名称", role="Edit").get_value() == "Stage2"
        app.click("完成")
        app.click("删除")
        # The confirmation modal has its own accessible heading and buttons.
        modal = until("delete confirmation", lambda: next(iter(
            (n for n in app.document().descendants() if n.element_info.automation_id == "stage-delete")), None))
        next(b for b in modal.descendants(control_type="Button") if b.window_text() == "删除").iface_invoke.Invoke()
        until("deleted plan persisted", lambda: plans() == [])
    return {"liveGroupSwitch": outcome == "playing", "noEndpointAfterPluginLoad": outcome == "no-output"}



def run(exe, destination):
    if os.environ.get("GITHUB_ACTIONS") != "true":
        raise RuntimeError("Run only on a disposable Windows CI account")
    destination.mkdir(parents=True, exist_ok=True)
    profile = Path(os.environ["APPDATA"]) / PROFILE
    prefs = profile / "tone-favorites.json"
    assert not prefs.exists(), "This test requires a fresh favorites profile"
    report = {"actualExeBoots": 0, "addRemovePersisted": False}
    prepare_stage_sounds()
    report["stage"] = []
    for boot in range(3):
        app = AppWindow(exe, exe.parent if boot == 1 else destination)
        try:
            print(f"Opening real catalogue on boot {boot + 1}", flush=True)
            app.open_catalogue()
            if not boot:
                report["catalogueArtworkDecoded"] = decode_artwork(profile)
            selected = [i for _, i in TONES] if boot == 1 else []
            for name, tone_id in TONES:
                was_selected = boot == 1
                label = ("取消收藏" if was_selected else "收藏") + name
                app.control(label)
                if boot < 2:
                    print(label, flush=True)
                    app.click(label)
                    if was_selected:
                        selected.remove(tone_id)
                    else:
                        selected.append(tone_id)
                    until("saved " + label, lambda: prefs.is_file() and
                          json.loads(prefs.read_text(encoding="utf-8-sig"))["ids"] == selected)
            report["stage"].append(stage_workflow(app, profile, boot))
            app.close()
            report["actualExeBoots"] += 1
            assert json.loads(prefs.read_text(encoding="utf-8-sig"))["ids"] == selected
        except Exception:
            try:
                document = app.document()
                if document:
                    nodes = [(n.element_info.control_type, n.element_info.automation_id, n.window_text()[:100]) for n in document.descendants()]
                    print("Visible UI and status from disposable CI:", nodes[-160:], flush=True)
                store = profile / "performance-plans.json"
                if store.exists():
                    print("Diagnostic generated plan:", store.read_text(encoding="utf-8-sig")[:3800], flush=True)
            except Exception as diagnostic_error:
                print("UI snapshot unavailable:", str(diagnostic_error), flush=True)
            raise
        finally:
            app.cleanup()
    report["addRemovePersisted"] = True
    (destination / "result.json").write_text(json.dumps(report, ensure_ascii=False), encoding="utf-8")
    print(report, flush=True)


if __name__ == "__main__":
    run(Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve())
