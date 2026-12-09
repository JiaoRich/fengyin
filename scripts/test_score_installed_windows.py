"""Drive the installed app and its isolated Windows WebView2 through score search."""
import json
import os
from pathlib import Path
import subprocess
import sys
from urllib.request import urlopen

from playwright.sync_api import sync_playwright
from test_release_catalogue_windows import until


def browser_endpoint(profile):
    for port_file in (profile / "EBWebView" / "DevToolsActivePort", profile / "DevToolsActivePort"):
        try:
            port = int(port_file.read_text().splitlines()[0])
            with urlopen(f"http://127.0.0.1:{port}/json/version", timeout=1) as response:
                return json.load(response)["webSocketDebuggerUrl"]
        except (IndexError, OSError, ValueError):
            pass
    return None


def app_page(browser, selector):
    for context in browser.contexts:
        for page in context.pages:
            if page.locator(selector).count():
                return page
    return None


def run(exe, dest):
    assert os.environ.get("GITHUB_ACTIONS") == "true"
    dest.mkdir(parents=True, exist_ok=True)
    profile = Path(os.environ["APPDATA"]) / "FengYin"
    catalogue = profile / "score-library-demo.json"
    saved_settings = catalogue.read_bytes() if catalogue.exists() else None
    folder = dest / "fixture"
    folder.mkdir(exist_ok=True)
    names = ["我爱你中国", "中国人", "爱我中华", "暗香", "茉莉花"]
    for name in names:
        (folder / f"{name}.mp4").touch()
    catalogue.write_text(json.dumps({"directory": str(folder), "favorites": []}), encoding="utf-8")
    env = dict(os.environ, WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS="--remote-debugging-port=0")
    process = subprocess.Popen([str(exe)], cwd=exe.parent, env=env)
    try:
        with sync_playwright() as playwright:
            main = playwright.chromium.connect_over_cdp(until(
                "main WebView2 endpoint", lambda: browser_endpoint(profile / "WebView2"), 60))
            page = until("FengYin accompaniment controls", lambda: app_page(main, "#score-query"))
            query = page.locator("#score-query")
            for prompt in ("暂不引导", "开始1小时完整试用"):
                button = page.get_by_role("button", name=prompt, exact=True)
                if button.is_visible():
                    button.click()
            page.locator("#score-local-tab").click()
            page.locator('#score-local-start-actions [data-library-view="library"]').click()
            titles = page.locator(".score-track-title")
            titles.filter(has_text="我爱你中国").wait_for()
            letters = page.locator("#score-letter-picker")
            prefix = ""
            for letter in "AWANZG":
                letters.get_by_role("button", name=letter, exact=True).click()
                prefix += letter
                assert query.input_value() == prefix
            assert titles.all_text_contents() == ["我爱你中国"]
            query.fill("wAnZg")
            assert titles.all_text_contents() == ["我爱你中国"]
            query.fill("nzg")
            assert titles.all_text_contents() == ["我爱你中国"]

            page.locator("#score-online-tab").click()
            query.fill("暗香")
            query.press("Enter")
            score = playwright.chromium.connect_over_cdp(until(
                "separate online WebView2 endpoint",
                lambda: browser_endpoint(profile / "online-score-demo-profile"), 60))
            score_page = until("online WebView2 page", lambda: next(
                (tab for ctx in score.contexts for tab in ctx.pages), None))

            # The official hosts can challenge datacenter IPs. Intercept the
            # next two ordinary navigations to test the actual WebView, native
            # viewport and navigation bridge deterministically.
            score_context = score_page.context
            hits = []
            def official_fixture(route):
                url = route.request.url
                hits.append(url)
                if "player.bilibili.com/" in url or "open.douyin.com/" in url:
                    html = "<title>Score Player Fixture</title><main>Score Player Fixture</main>"
                else:
                    target = ("https://www.bilibili.com/video/BV1xx411c7H3" if "bilibili.com/" in url
                              else "https://www.douyin.com/video/7480000000000000000")
                    html = ('<title>Online Score Fixture</title><main>Online Score Fixture</main>'
                            f'<a href="{target}" style="display:block;width:140px;height:64px">Play dynamic score</a>')
                route.fulfill(status=200, content_type="text/html; charset=utf-8", body=html)

            for origin in ("https://search.bilibili.com/**", "https://www.douyin.com/**",
                           "https://player.bilibili.com/**", "https://open.douyin.com/**"):
                score_context.route(origin, official_fixture)
            for site, domain in (("bili", "search.bilibili.com"), ("douyin", "www.douyin.com")):
                page.locator(f'[data-score-site="{site}"]').click()
                until(f"{site} search navigation", lambda: any(f"https://{domain}/" in url for url in hits))
                score_page.get_by_text("Online Score Fixture", exact=True).wait_for()
                page.wait_for_function("document.querySelector('#score-site-surface').getBoundingClientRect().height >= 100")
                assert not score_page.evaluate("typeof window.__JUCE__?.backend?.emitEvent === 'function'")
                score_page.get_by_role("link", name="Play dynamic score").click()
                score_page.get_by_text("Score Player Fixture", exact=True).wait_for()
                page.locator("#score-site-return").click()
                score_page.get_by_text("Online Score Fixture", exact=True).wait_for()

            (dest / "result.json").write_text(json.dumps({
                "continuousInitials": True, "twoSiteWebView2NavigationWithFixtures": True,
                "nativeBridgeIsolated": True, "realSitePlaybackAccepted": False, "microphoneAccepted": False,
            }, indent=2), encoding="utf-8")
    finally:
        if process.poll() is None:
            process.terminate()
            process.wait(timeout=20)
        if saved_settings is None:
            catalogue.unlink(missing_ok=True)
        else:
            catalogue.write_bytes(saved_settings)


if __name__ == "__main__":
    run(Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve())
