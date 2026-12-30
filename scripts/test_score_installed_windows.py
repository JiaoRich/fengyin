"""Check the installed Windows accompaniment and recording location workflows."""
import ctypes
from ctypes import wintypes
import json
import os
from pathlib import Path
import re
import sys
import time
from xml.etree import ElementTree

from PIL import ImageGrab
from playwright.sync_api import sync_playwright
from pywinauto.keyboard import send_keys
from pywinauto.mouse import click

from test_release_catalogue_windows import AppWindow, until


SONGS = [
    "我爱你中国", "中国人", "爱我中华", "暗香 [♭E调]", "长音 1＝♭E",
    "红河谷 调性为D", "橄榄树 F#m调", "绒花 KEY: Bb major",
    "茉莉花（降B调）", "未命名练习", "A股之歌", "AB调音演示",
]


class ScoreAppWindow(AppWindow):
    def document(self):
        if self.process.poll() is not None:
            raise AssertionError(f"Application exited with {self.process.returncode}")
        for window in self.desktop.windows(process=self.process.pid, visible_only=True):
            for node in window.descendants(control_type="Document"):
                if (node.element_info.automation_id == "RootWebArea"
                        and "电吹管演奏工作站" in node.window_text()):
                    return node
        return super().document()


def show_performance(app):
    def play_button():
        return next((button for button in app.document().descendants(control_type="Button")
                     if button.window_text().replace("◉", "").strip() == "开始演奏"), None)
    app.press(until("left navigation to performance", play_button))
    app.control("在线伴奏")


def open_performance(app):
    app.open_catalogue()
    normal = app.matching("普通模式")
    if normal:
        app.press(normal[0])
    show_performance(app)
    for skip in app.matching("暂不引导"):
        app.press(skip)


def check_live_navigation(app, log_file):
    # Inspect the shipping native browser through the real GUI. A cloud
    # runner can be challenged by Douyin. Its document and Bilibili's actual
    # rendered result cards are separate acceptance checks.
    start_at = log_file.stat().st_size
    query = app.control(auto_id="score-query", role="Edit")
    query.set_focus()
    send_keys("暗香{ENTER}", pause=.1)
    states = {}
    for source, text, host in [("douyin", "抖音", "www.douyin.com"),
                               ("bili", "B站", "search.bilibili.com")]:
        if source == "bili":
            app.click(text)
        def navigate():
            with log_file.open("rb") as stream:
                stream.seek(start_at)
                log = stream.read().decode("utf-8", errors="replace")
            request_ids = re.findall(rf"Online score request (\d+) kind=siteSearch site={source}\b", log)
            if not request_ids:
                return None
            request = request_ids[-1]
            if f"Online score navigation {request} host={host}" not in log:
                return None
            document = re.search(rf"Online score document {request} host=([^\s]+)", log)
            failure = re.search(rf"Online score failure {request} ([^\r\n]+)", log)
            if failure:
                raise AssertionError(f"{text} failed to load in the installed app: {failure.group(1)}")
            if document:
                state = {"navigationStarted": True, "documentHost": document.group(1)}
                if source == "bili":
                    if f"Online score visible Bilibili results {request}" not in log:
                        return None
                    state["renderedVideoResults"] = True
                return state
            return None
        # The page has its own timeout. Missing native navigation is a failure.
        states[source] = until("official navigation and outcome for " + text, navigate, 45)
    until("search loading status cleared", lambda: not app.matching("正在打开站内搜索…", role="Text"), 10)
    return states



def bilibili_guest_close(image, pane):
    """Locate the white X on the blue guest prompt inside the native browser."""
    left, top, right, bottom = (pane.left, pane.top, pane.right, pane.bottom)
    if right - left < 190 or bottom - top < 100:
        return None
    pixels = image.convert("RGB").load()

    def blue(x, y):
        r, g, b = pixels[x, y]
        return r < 40 and 145 < g < 203 and b > 215

    def white(x, y):
        return min(pixels[x, y]) > 215

    # The banner may appear at a different vertical offset on each viewport.
    # Find its blue top edge, then verify the actual X strokes against blue.
    for y in range(top + 2, min(bottom - 82, top + 175), 2):
        span_start = left
        for x in range(left, right + 1):
            if x < right and blue(x, y):
                continue
            if x - span_start >= 175 and all(
                blue(sample_x, y + offset)
                for sample_x in (span_start + 12, x - 12)
                for offset in (8, 46, 77)
            ):
                for cy in range(y + 12, y + 37):
                    for cx in range(x - 34, x - 10):
                        diagonals = ((-5, -5), (5, 5), (-5, 5), (5, -5))
                        if white(cx, cy) and all(
                            any(white(cx + dx + antialias, cy + dy) for antialias in (-1, 0, 1))
                            for dx, dy in diagonals
                        ) and all(blue(cx + dx, cy + dy) for dx, dy in (
                            (-7, 0), (7, 0), (0, -7), (0, 7)
                        )):
                            return cx, cy
            span_start = x + 1
    return None


def check_bilibili_click(app, log_file, dest):
    def result_pane():
        return next((node.rectangle() for node in app.document().descendants()
                     if node.element_info.automation_id == "score-site-surface"), None)

    def visible_video():
        pane = result_pane()
        if pane is None:
            return None
        for window in app.desktop.windows(process=app.process.pid, visible_only=True):
            for link in window.descendants(control_type="Hyperlink"):
                label = link.window_text()
                if "暗香" not in label or not any(word in label for word in ("动态谱", "动态简谱", "7-70-暗香")):
                    continue
                point = link.rectangle().mid_point()
                if pane.left + 5 < point.x < pane.right - 5 and pane.top + 5 < point.y < pane.bottom - 5:
                    return link
        return None

    skip = app.matching("暂不引导")
    if skip:
        app.press(skip[0])
        until("welcome guide dismissed", lambda: not app.matching("暂不引导"), 12)

    def dismiss_guest_prompt():
        pane = result_pane()
        if pane is None:
            return None
        close = bilibili_guest_close(ImageGrab.grab(), pane)
        if close is not None:
            click(coords=close)
            return None
        return pane

    pane = until("Bilibili viewport without a guest promotion covering it",
                 dismiss_guest_prompt, 15)
    from pywinauto.mouse import scroll
    def locate():
        for step in range(5):
            try:
                return until("visible Bilibili dynamic score link",visible_video, 10 if step==0 else 4)
            except AssertionError:
                names=[x.window_text()[:64] for win in app.desktop.windows(process=app.process.pid, visible_only=True) for x in win.descendants(control_type='Hyperlink') if '暗香' in x.window_text()]
                print('Bili page',step,pane,names[:8],flush=True)
                if step==4: raise
                mid=pane.mid_point()
                scroll(coords=(mid.x,mid.y),wheel_dist=-2)
                time.sleep(1)
                dismiss_guest_prompt()
    card = locate()
    point = card.rectangle().mid_point()
    card_label = card.window_text()
    # A real pointer action catches native occlusion that leaves the
    # webpage's accessibility tree and navigation callbacks available.
    start_at = log_file.stat().st_size
    click(coords=(point.x, point.y))

    def new_log_entries():
        with log_file.open("rb") as stream:
            stream.seek(start_at)
            return stream.read().decode("utf-8", errors="replace")

    try:
        until("pointer click reached the embedded Bilibili player",
              lambda: re.search(r"Online score document \d+ host=player\.bilibili\.com", new_log_entries()), 32)
    except AssertionError:
        ImageGrab.grab().save(dest / "bilibili-click-timeout.png")
        (dest / "bilibili-click-timeout.txt").write_text(
            f"Clicked {card_label!r} at ({point.x}, {point.y}) inside {pane}.\n"
            + new_log_entries(), encoding="utf-8")
        raise
    app.control("小窗", timeout=12)
    start_at = log_file.stat().st_size
    app.click("返回结果")
    until("existing result page restored", lambda: "Online score restored results" in new_log_entries(), 15)
    until("previous result card visible", visible_video, 15)
    assert "kind=siteSearch" not in new_log_entries()
    return True


def check_practice_controls(app, dest):
    from win32gui import GetForegroundWindow

    main = max(app.desktop.windows(process=app.process.pid, visible_only=True),
               key=lambda window: window.rectangle().width() * window.rectangle().height())
    # The folder chooser is a native window. Give the application the focus
    # back explicitly before interacting with WebView2 by physical pointer.
    if GetForegroundWindow() != main.handle:
        main.set_focus()
    until("performance window is foreground", lambda: GetForegroundWindow() == main.handle, 5)

    def click_visible(control):
        button = app.control(auto_id=control, timeout=12)
        point = button.rectangle().mid_point()
        print(f"Clicking {control} at {(point.x, point.y)}, foreground HWND {GetForegroundWindow()}", flush=True)
        button.click_input()

    try:
        click_visible("mix-open")
        try:
            app.control(auto_id="mix-close", timeout=5)
        except AssertionError:
            ImageGrab.grab().save(dest / "practice-first-click.png")
            if not app.matching(auto_id="mix-close"):
                click_visible("mix-open")
            app.control(auto_id="mix-close", timeout=12)
        app.control(auto_id="mix-reset", timeout=12)
        ImageGrab.grab().save(dest / "practice-mixer.png")
        click_visible("mix-close")

        idle_button = app.control("节拍器", auto_id="metro-entry", timeout=12).rectangle()
        click_visible("metro-entry")
        app.control("开始", auto_id="metro-play", timeout=12)
        click_visible("metro-play")
        app.control("停止", auto_id="metro-play", timeout=12)
        running_button = app.control(auto_id="metro-entry", timeout=12).rectangle()
        assert (running_button.width(), running_button.top) == (idle_button.width(), idle_button.top)
        assert not app.matching(auto_id="metro-quick-stop")
        ImageGrab.grab().save(dest / "practice-metronome.png")
        click_visible("metro-close")
        until("metronome panel closed", lambda: not app.matching(auto_id="metro-play"), 12)
        click_visible("metro-entry")
        app.control("停止", auto_id="metro-play", timeout=12)
        click_visible("metro-play")
        app.control("开始", auto_id="metro-play", timeout=12)
        app.control("节拍器", auto_id="metro-entry", timeout=12)
        click_visible("metro-close")
    except AssertionError:
        ImageGrab.grab().save(dest / "practice-timeout.png")
        (dest / "practice-controls.txt").write_text(
            "\n".join(f"{c.element_info.automation_id} {c.window_text()!r} {c.rectangle()}"
                      for c in app.document().descendants(control_type="Button")),
            encoding="utf-8")
        raise
    return True


def check_exit_dialog(app, dest):
    from win32api import GetMonitorInfo, MonitorFromWindow
    from win32con import SW_MINIMIZE, SW_RESTORE, WM_CLOSE
    from win32gui import IsIconic, PostMessage, ShowWindow

    main = max(app.desktop.windows(process=app.process.pid, visible_only=True),
               key=lambda window: window.rectangle().width() * window.rectangle().height())
    hwnd = main.handle
    work_area = GetMonitorInfo(MonitorFromWindow(hwnd, 2))["Work"]
    app.control("主题：空山静")
    PostMessage(hwnd, WM_CLOSE, 0, 0)
    confirm = app.control("退出", auto_id="confirm-exit")
    ImageGrab.grab().save(dest / "exit-visible.png")
    assert confirm.rectangle().left > main.rectangle().left
    cancel = app.control("取消", auto_id="cancel-exit")
    center = cancel.rectangle().mid_point()
    click(coords=(center.x, center.y))
    until("web exit dialog closed", lambda: not app.matching(auto_id="confirm-exit"))

    ShowWindow(hwnd, SW_MINIMIZE)
    until("main window minimised", lambda: IsIconic(hwnd))
    try:
        PostMessage(hwnd, WM_CLOSE, 0, 0)
        def desktop_dialog():
            return next((window for window in app.desktop.windows(process=app.process.pid, visible_only=True)
                         if window.handle != hwnd and window.window_text() == "退出风吟？"), None)

        dialog = until("standalone exit confirmation while main window remains minimised", desktop_dialog)
        bounds = wintypes.RECT()
        ctypes.windll.user32.GetWindowRect(wintypes.HWND(dialog.handle), ctypes.byref(bounds))
        assert abs(bounds.left + bounds.right - work_area[0] - work_area[2]) <= 12
        assert abs(bounds.top + bounds.bottom - work_area[1] - work_area[3]) <= 12
        ImageGrab.grab().save(dest / "exit-minimised.png")
        cancel = next(button for button in dialog.descendants(control_type="Button")
                      if button.window_text() == "取消")
        app.press(cancel)
        until("desktop exit cancelled", lambda: desktop_dialog() is None)
        assert IsIconic(hwnd)
    finally:
        ShowWindow(hwnd, SW_RESTORE)
    until("main window restored", lambda: not IsIconic(hwnd))


def choose_recording_location(app, location, settings, require_top=True):
    app.click("高级设置")
    change = app.control("更改录制保存位置")
    if require_top:
        assert change.rectangle().top < app.document().rectangle().bottom, "Location must be visible on opening settings"
    change.click_input()

    def chooser():
        return next((window for window in app.desktop.windows(visible_only=True)
                     if window.window_text() == "选择录制保存文件夹"), None)

    dialog = until("native folder chooser", chooser)
    dialog.set_focus()
    send_keys("%d", pause=.1)
    send_keys("^a" + str(location) + "{ENTER}", with_spaces=True, pause=.02)
    def accept_button():
        return next((button for button in dialog.descendants(control_type="Button")
                     if button.element_info.automation_id == "1"
                     or button.window_text() in ("Select Folder", "选择文件夹")), None)
    app.press(until("select folder button", accept_button))

    def saved_path():
        if settings.exists():
            try:
                return ElementTree.parse(settings).find("./VALUE[@name='recordingLocation']").attrib.get("val")
            except (ElementTree.ParseError, AttributeError):
                pass
        return None

    until("persistent selected recording location", lambda: saved_path() == str(location), 25)
    for folder in ("录音文件", "录屏文件", "临时文件"):
        assert (location / folder).is_dir()
    app.control(str(location), role="Text")


def check_settings_cards_and_modes(page):
    page.locator('button[data-page="settings"]').click()
    cards = page.locator('#page-settings .advanced-grid > section')
    assert cards.locator('h3').filter(has_text='授权与激活').count() == 1
    assert page.locator('#page-audio #license-title').count() == 0

    standard = 'Windows Audio (Low Latency Mode)'
    raw = 'Windows Audio (RAW Test Mode)'
    options = [standard, raw, 'Windows Audio', 'ASIO']
    select = page.locator('#audio-driver-select')

    def response(active):
        page.evaluate("state=>window.fixtureReply('audioSettingsState',state)", {
            "types": options, "type": active, "output": "Speakers", "outputs": ["Speakers"],
            "sampleRates": [48000], "sampleRate": 48000, "bufferSizes": [128, 240], "bufferSize": 128,
            "actualEnginePeriod": 128, "latency": 2.7, "success": True, "asioOutputs": ["Example ASIO"],
        })
        assert select.input_value() == active
        assert select.locator('option').evaluate_all('(options) => options.map(option => option.value)') == options

    response(raw)
    for mode in (standard, raw):
        select.select_option(mode)
        assert page.evaluate("window.fixtureEvents.findLast(x=>x.event==='applyAudioSettings').data.type") == mode
        response(mode)
    page.reload()
    page.locator('button[data-page="settings"]').click()
    response(standard)
    page.locator('button[data-page="play"]').click()


def installed_web_assets(profile):
    # Browser checks run on the exact UI files extracted by the newly
    # installed executable. Simulated callbacks cover otherwise unreliable
    # networking paths without reporting public-site playback as a pass.
    file = profile / "web-runtime" / "prototype" / "index.html"
    with sync_playwright() as playwright:
        browser = playwright.chromium.launch(channel="msedge", headless=True)
        try:
            page = browser.new_page(viewport={"width": 800, "height": 600})
            page.add_init_script("""
              const listeners = new Map();
              window.fixtureEvents = [];
              window.fixtureReply = (event, data) => {
                for (const listener of listeners.get(event) || []) listener(data);
              };
              window.__JUCE__ = {
                initialisationData: {onlineScoreDemo:[true],scoreVoiceInput:[true]},
                backend: {
                  addEventListener(event, f) {
                    if (!listeners.has(event)) listeners.set(event, []);
                    listeners.get(event).push(f);
                  },
                  removeEventListener() {},
                  emitEvent(event, data) { window.fixtureEvents.push({event, data}); }
                }
              };
            """)
            page.goto(file.as_uri())
            check_settings_cards_and_modes(page)
            field = page.locator("#score-query")
            page.locator("#score-local-tab").click()
            page.evaluate("""songs=>window.fixtureReply('scoreLibraryState',{
              status:'ready',revision:1,directory:'D:/score-test',
              entries:songs.map((name,id)=>({name,id:String(id),favorite:false}))
            })""", SONGS)
            page.locator('#score-local-start-actions [data-library-view="library"]').click()
            titles = page.locator(".score-track-title")
            letters = page.locator("#score-letter-picker")
            prefix = ""
            for letter in "AWANZG":
                letters.get_by_role("button", name=letter, exact=True).click()
                prefix += letter
                assert field.input_value() == prefix
            assert titles.all_text_contents() == ["我爱你中国"]
            for initials in ("wAnZg", "nzg"):
                field.fill(initials)
                assert titles.all_text_contents() == ["我爱你中国"]
            field.fill("")
            key = page.locator("#score-library-key")
            for value, expected in [
                ("E♭", {"暗香 [♭E调]", "长音 1＝♭E"}), ("D", {"红河谷 调性为D"}),
                ("F♯m", {"橄榄树 F#m调"}), ("B♭", {"绒花 KEY: Bb major", "茉莉花（降B调）"}),
            ]:
                key.select_option(value)
                assert set(titles.all_text_contents()) == expected
            key.select_option("unmarked")
            assert set(titles.all_text_contents()) == {"我爱你中国", "中国人", "爱我中华", "未命名练习", "A股之歌", "AB调音演示"}
            page.locator("#score-online-tab").click()
            page.evaluate("""() => {
              const later = window.setTimeout;
              window.setTimeout=(callback,delay,...args)=>{
                if(delay===20000) window.forceScoreTimeout=callback;
                return later(callback,delay,...args);
              };
            }""")
            field.fill("暗香")
            field.press("Enter")
            request = page.evaluate("window.fixtureEvents.findLast(x=>x.event==='onlineScoreRequest').data")
            print("Viewport check",request,page.evaluate("""()=>[document.body.className,document.visibilityState,document.querySelector('#score-site-surface').getBoundingClientRect().toJSON(),[...document.querySelectorAll('.dialog-backdrop,[role="dialog"],[aria-modal="true"],.guide-overlay,.onboarding-overlay')].filter(n=>!n.hidden&&n.getClientRects().length&&getComputedStyle(n).visibility!=='hidden').map(n=>n.className+n.id)]"""),flush=True)
            assert request["viewport"]["height"] >= 100
            page.evaluate("() => window.forceScoreTimeout()")
            assert page.locator("#score-site-notice-text").inner_text() == "内嵌网页启动超时，请重试。"
            page.locator("#score-site-retry").click()
            request = page.evaluate("window.fixtureEvents.findLast(x=>x.event==='onlineScoreRequest').data.request")
            page.evaluate("id=>window.fixtureReply('onlineScoreNavigation',{request:id})", request)
            page.evaluate("() => window.forceScoreTimeout()")
            assert page.locator("#score-site-notice-text").inner_text() == "网站加载超时，请重试。"
            page.evaluate("id=>window.fixtureReply('onlineScorePage',{request:id,ready:true})", request)
            assert page.locator("#score-site-status").inner_text() == ""
            assert not page.locator("#score-site-notice").is_visible()
            ready = page.locator("#score-site-surface").get_attribute("aria-busy")
            assert ready is None
        finally:
            browser.close()


def run(exe, dest):
    assert os.environ.get("GITHUB_ACTIONS") == "true"
    dest.mkdir(parents=True, exist_ok=True)
    profile = Path(os.environ["APPDATA"]) / "FengYin"
    log = profile / "plugin-host.log"
    settings = profile / "performance-controls.xml"
    saved_settings = settings.read_bytes() if settings.exists() else None
    location = dest / "recording-path-check"
    location.mkdir(exist_ok=True)
    try:
        app = ScoreAppWindow(exe, exe.parent)
        try:
            open_performance(app)
            choose_recording_location(app, location, settings)
            show_performance(app)
            practice = check_practice_controls(app, dest)
            installed_web_assets(profile)
            print("Installed settings layout, audio mode choices and score fixtures passed", flush=True)
            navigation = check_live_navigation(app, log)
            clicked_player = check_bilibili_click(app, log, dest)
            check_exit_dialog(app, dest)
            app.close()
        finally:
            app.cleanup()

        app = ScoreAppWindow(exe, exe.parent)
        try:
            open_performance(app)
            app.click("高级设置")
            app.control(str(location), role="Text")
            app.close()
        finally:
            app.cleanup()

        result = {
            "recordingFolderChooserAndRestart": True, "continuousInitials": True,
            "musicalKeyFiltering": True, "onlineLoadingStates": True, "liveNavigation": navigation,
            "bilibiliPointerOpenedPlayer": clicked_player, "practiceControls": practice, "themedExitDialog": True,
            "settingsCardsAndAudioModeFlow": True,
            "minimisedExitCentred": True,
            "realSitePlaybackAccepted": False, "microphoneAccepted": False,
        }
        (dest / "result.json").write_text(json.dumps(result, ensure_ascii=False, indent=2), encoding="utf-8")
        print(result, flush=True)
    finally:
        # This is a disposable test account. Restore the initial preferences so
        # the extra installed-app check does not affect other release checks.
        if saved_settings is None:
            settings.unlink(missing_ok=True)
        else:
            settings.write_bytes(saved_settings)


if __name__ == "__main__":
    run(Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve())
