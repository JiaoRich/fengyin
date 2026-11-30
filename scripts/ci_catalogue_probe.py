"""Exercise the shipping app using Windows UI Automation and its normal user profile."""
import json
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
PROFILE = "FengYin"


def run(exe, destination):
    if os.environ.get("GITHUB_ACTIONS") != "true":
        raise RuntimeError("Run only on a disposable Windows CI account")
    destination.mkdir(parents=True, exist_ok=True)
    profile = Path(os.environ["APPDATA"]) / PROFILE
    prefs = profile / "tone-favorites.json"
    assert not prefs.exists(), "This test requires a fresh favorites profile"
    report = {"actualExeBoots": 0, "addRemovePersisted": False}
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
            app.close()
            report["actualExeBoots"] += 1
            assert json.loads(prefs.read_text(encoding="utf-8-sig"))["ids"] == selected
        finally:
            app.cleanup()
    report["addRemovePersisted"] = True
    (destination / "result.json").write_text(json.dumps(report, ensure_ascii=False), encoding="utf-8")
    print(report, flush=True)


if __name__ == "__main__":
    run(Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve())
