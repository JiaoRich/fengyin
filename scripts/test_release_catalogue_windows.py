"""UI test of the staged Windows executable with its normal per-user preferences."""
import json
import os
from pathlib import Path
import socket
import subprocess
import sys
import time
from urllib.request import urlopen

from playwright.sync_api import sync_playwright


def open_window(playwright, exe, cwd):
    with socket.socket() as addr:
        addr.bind(("127.0.0.1", 0))
        port = addr.getsockname()[1]
    env = dict(os.environ, WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS=f"--remote-debugging-port={port}")
    process = subprocess.Popen([str(exe)], cwd=cwd, env=env)
    try:
        url = f"http://127.0.0.1:{port}"
        for _ in range(200):
            if process.poll() is not None:
                raise RuntimeError(f"Application exited during startup: {process.returncode}")
            try:
                with urlopen(url + "/json/list", timeout=1) as response:
                    if any("index.html" in item.get("url", "") or "juce.backend" in item.get("url", "") for item in json.load(response)):
                        break
            except OSError:
                pass
            time.sleep(0.3)
        browser = playwright.chromium.connect_over_cdp(url)
        page = next(p for ctx in browser.contexts for p in ctx.pages if 'index.html' in p.url or 'juce.backend' in p.url)
        page.wait_for_function("typeof favoriteStoreReady !== 'undefined' && favoriteStoreReady", timeout=60000)
        # Only user-facing first-run controls; keep the normal license path.
        for selector in ("#fy-guide-no", "#license-lock-primary", "#fy-guide-no"):
            control = page.locator(selector)
            if control.is_visible():
                control.click(timeout=8000)
                page.wait_for_timeout(300)
        page.locator('button[data-page="sounds"]').click()
        page.wait_for_function("document.querySelectorAll('#preset-grid .tone-favorite').length >= 69", timeout=60000)
        return process, browser, page
    except BaseException:
        process.terminate()
        process.wait(timeout=20)
        raise


def run(exe, destination):
    destination.mkdir(parents=True, exist_ok=True)
    if not os.environ.get("GITHUB_ACTIONS"):
        raise RuntimeError("Run only on a disposable Windows CI account")
    ids = ["builtin:sf2-harmonica", "builtin:sf2-panflute", "builtin:kontakt-kensa"]
    preference = Path(os.environ["APPDATA"]) / "FengYin" / "tone-favorites.json"
    assert not preference.exists(), "Test requires an unused CI profile"
    with sync_playwright() as driver:
        for boot in range(3):
            process, browser, page = open_window(driver, exe, exe.parent if boot == 1 else destination)
            try:
                slots = page.locator("#favorite-slots .favorite-slot[data-favorite-id]")
                expected = [[], ids, []][boot]
                assert slots.evaluate_all("(rows) => rows.map(row => row.dataset.favoriteId)") == expected
                for stable_id in ids:
                    star = page.locator(f'[data-card-key="{stable_id}"] .tone-favorite')
                    assert star.get_attribute("aria-pressed") == str(boot == 1).lower()
                    if boot < 2:
                        star.click()
                if boot == 0:
                    artwork = page.evaluate("""async () => {
                      const entries = Object.values(window.FENGYIN_TONE_MEDIA);
                      for (const item of entries) {
                        const img = new Image(); img.src = '../assets/instruments/' + item.artwork;
                        await img.decode();
                        if (!img.naturalWidth) throw Error(item.name);
                      }
                      return entries.length;
                    }""")
                    assert artwork == 69
                if boot < 2:
                    page.wait_for_function("(n) => document.querySelectorAll('#favorite-slots [data-favorite-id]').length === n", arg=3 if boot == 0 else 0)
                # Send the normal close request to the actual native main window.
                subprocess.run(["powershell", "-NoProfile", "-Command",
                                f"if (-not (Get-Process -Id {process.pid}).CloseMainWindow()) {{ exit 1 }}"], check=True)
                assert process.wait(timeout=30) == 0
                assert json.loads(preference.read_text(encoding="utf-8-sig"))["ids"] == (ids if boot == 0 else [])
            finally:
                if process.poll() is None:
                    process.terminate()
                    process.wait(timeout=20)
                browser.close()
    (destination / "result.json").write_text(json.dumps({"actualExeBoots": 3, "addRemovePersisted": True, "catalogueArtworkDecoded": artwork}), encoding="utf-8")


if __name__ == "__main__":
    run(Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve())
