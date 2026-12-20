"""Exercise the shipping app and record the native responses from its own WebView."""
import hashlib
import json
import os
from pathlib import Path
import shutil
import socket
import statistics
import subprocess
import sys
import urllib.request
import wave

from playwright.sync_api import sync_playwright

from test_release_catalogue_windows import until
from test_score_installed_windows import ScoreAppWindow, choose_recording_location, open_performance


STANDARD = 'Windows Audio (Low Latency Mode)'
RAW = 'Windows Audio (RAW Test Mode)'
SETTINGS = "button[data-page='settings']"
PERFORMANCE = "button[data-page='play']"
MODE = '#audio-driver-select'


def connect(playwright, exe):
    with socket.socket() as free:
        free.bind(('127.0.0.1', 0))
        port = free.getsockname()[1]
    address = f'http://127.0.0.1:{port}'
    # Only this disposable runner's app inherits the loopback-only debugger.
    key = 'WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS'
    previous = os.environ.get(key)
    os.environ[key] = f'--remote-debugging-address=127.0.0.1 --remote-debugging-port={port}'
    try:
        app = ScoreAppWindow(exe, exe.parent)
    finally:
        if previous is None:
            os.environ.pop(key)
        else:
            os.environ[key] = previous
    try:
        open_performance(app)

        def endpoint_ready():
            with urllib.request.urlopen(address + '/json/version', timeout=2) as response:
                return json.load(response).get('webSocketDebuggerUrl')

        until('installed app WebView debugger on loopback', endpoint_ready, 20)
        browser = playwright.chromium.connect_over_cdp(address, timeout=10000)
        page = next(p for context in browser.contexts for p in context.pages
                    if p.locator(MODE).count())
        page.evaluate('''() => {
            const backend = window.__JUCE__.backend;
            const trace = window.build420Audit = { modes: [], beats: [], messages: [], screen: false };
            backend.addEventListener('audioSettingsState', s => trace.modes.push({
                type:s.type, types:s.types, success:s.success, output:s.output, outputs:s.outputs,
                sampleRate:s.sampleRate, enginePeriod:s.actualEnginePeriod,
                bufferSize:s.bufferSize, latency:s.latency, message:s.message
            }));
            backend.addEventListener('metronomeBeat', beat => {
                if (beat) trace.beats.push({ beat, time:performance.now() });
            });
            backend.addEventListener('backendState', s => { trace.screen = Boolean(s.screenRecording); });
            backend.addEventListener('screenRecordingMessage', m => trace.messages.push(String(m)));
        }''')
        return app, browser, page
    except Exception:
        app.cleanup()
        raise


def receive_mode(page, action):
    before = page.evaluate('window.build420Audit.modes.length')
    action()
    page.wait_for_function('count => window.build420Audit.modes.length > count', arg=before, timeout=20000)
    current = page.evaluate('window.build420Audit.modes.at(-1)')
    visible = page.locator(MODE + ' option').evaluate_all('(options) => options.map(x => x.value)')
    assert STANDARD in visible and RAW in visible and set(visible) == set(current['types']), current
    if current['type']:
        assert page.locator(MODE).input_value() == current['type'], current
    return current


def test_modes(page, report):
    report['initial'] = receive_mode(page, lambda: page.locator(SETTINGS).click())
    for name, mode in [('recommended', STANDARD), ('raw', RAW), ('recommendedAgain', STANDARD)]:
        report[name] = receive_mode(page, lambda: page.locator(MODE).select_option(mode))
    before, raw, after = (report[name] for name in ('recommended', 'raw', 'recommendedAgain'))
    if before['success']:
        assert before['type'] == STANDARD
        assert after['success'] and after['type'] == STANDARD, after
        if raw['success']:
            assert raw['type'] == RAW and raw['output'] == before['output'] and raw['enginePeriod'] > 0, raw
            report['physicalRawOutcome'] = 'stream-opened'
        else:
            assert raw['type'] == before['type'] and raw['output'] == before['output'] and raw['message'], raw
            report['physicalRawOutcome'] = 'previous-stream-restored'
    else:
        assert not raw['success'] and not after['success'] and raw['message'], raw
        report['physicalRawOutcome'] = 'no-working-audio-endpoint'
    page.locator(PERFORMANCE).click()


def set_eq(page):
    page.locator('#mix-open').click()
    for name, key, limit in [('high', 'End', '12'), ('mid', 'Home', '-12'), ('low', 'End', '12')]:
        dial = page.locator(f'[data-key="{name}"] [role=slider]')
        dial.press(key)
        assert dial.get_attribute('aria-valuenow') == limit
    page.locator('.mix-slot').first.click()
    page.locator('#mix-close').click()


def start_metronome(page):
    entry = page.locator('#metro-entry')
    width = entry.bounding_box()['width']
    entry.click()
    page.locator('[data-metro-meter="6/8"]').click()
    bpm = int(page.locator('#metro-bpm').inner_text())
    page.locator('#metro-play').click()
    assert entry.inner_text() == str(bpm) and abs(entry.bounding_box()['width'] - width) < 1
    assert page.locator('#metro-quick-stop').count() == 0
    return bpm


def test_beat_sequence(page, bpm):
    page.wait_for_function('window.build420Audit.beats.length >= 10', timeout=16000)
    beats = page.evaluate('window.build420Audit.beats.slice(0, 10)')
    assert [event['beat'] for event in beats] == [25 + i % 6 for i in range(10)], beats
    intervals = [b['time'] - a['time'] for a, b in zip(beats, beats[1:])]
    expected = 60000 / bpm / 3
    assert abs(statistics.median(intervals) - expected) < 45, intervals
    return {'bpm': bpm, 'nativeBeatCount': len(beats), 'medianIntervalMs': round(statistics.median(intervals), 1)}


def test_screen(page, directory, sound_ready):
    # Close the metronome panel while leaving its audio running, as a player would.
    page.locator('#metro-close').click()
    record = page.locator('#record')
    record.click()
    page.locator('[data-record-kind="video"]').click()
    page.wait_for_function('window.build420Audit.screen || window.build420Audit.messages.length > 0', timeout=55000)
    if not page.evaluate('window.build420Audit.screen'):
        messages = page.evaluate('window.build420Audit.messages')
        page.wait_for_function("document.querySelector('#record').dataset.recordState === 'idle'", timeout=10000)
        assert messages, 'The recorder left no visible diagnostic.'
        return {'outcome': 'start-rejected', 'message': messages[-1], 'soundReady': sound_ready}

    page.wait_for_timeout(4200)
    record.click()
    page.wait_for_function("document.querySelector('#record').dataset.recordState === 'idle'", timeout=45000)
    videos = list(directory.rglob('录屏文件/*.mp4'))
    assert len(videos) == 1 and videos[0].stat().st_size > 4096, videos
    waves = list(directory.rglob('录音文件/*.wav'))
    result = {'outcome': 'saved', 'videoBytes': videos[0].stat().st_size}
    probe = shutil.which('ffprobe')
    if probe:
        meta = json.loads(subprocess.check_output([probe, '-v', 'error', '-show_format', '-show_streams', '-of', 'json', str(videos[0])]))
        assert any(track['codec_type'] == 'video' for track in meta['streams']), meta
        assert float(meta['format']['duration']) >= 3.5, meta
        result['durationSeconds'] = float(meta['format']['duration'])
        result['tracks'] = [track['codec_type'] for track in meta['streams']]
    if waves:
        with wave.open(str(waves[0]), 'rb') as audio:
            result['wavSeconds'] = audio.getnframes() / audio.getframerate()
    return result


def run(exe, destination):
    assert os.environ.get('GITHUB_ACTIONS') == 'true'
    destination.mkdir(parents=True, exist_ok=True)
    installed_hash = hashlib.sha256(exe.read_bytes()).hexdigest()
    installer = json.loads((destination.parent / 'result.json').read_text(encoding='utf-8-sig'))
    assert installer['installerSha256'] == 'a541f47c9e097d8616e7642fc84790dfda4a8aa8a30f99564e328a28b0d8154a'
    report = {'build': 420, 'installerSha256': installer['installerSha256'], 'applicationSha256': installed_hash}
    recordings = Path(os.environ['RUNNER_TEMP']) / 'build420-recording-exercise'
    recordings.mkdir(exist_ok=True)
    profile = Path(os.environ['APPDATA']) / 'FengYin'
    try:
        with sync_playwright() as runner:
            app, browser, page = connect(runner, exe)
            try:
                choose_recording_location(app, recordings, profile / 'performance-controls.xml')
                page.locator(PERFORMANCE).click()
                test_modes(page, report)
                sound_ready = bool(report['recommendedAgain']['success'])
                set_eq(page)
                bpm = start_metronome(page)
                report['equalizerAndMetronomeControls'] = 'passed'
                report['beatTiming'] = test_beat_sequence(page, bpm) if sound_ready else 'no audio endpoint'
                report['screenRecording'] = test_screen(page, recordings, sound_ready)
                if sound_ready:
                    assert report['screenRecording']['outcome'] == 'saved', report['screenRecording']
                page.locator('#metro-entry').click()
                page.locator('#metro-play').click()
                assert page.locator('#metro-entry').inner_text() == '节拍器'
                page.locator('#metro-close').click()
                expected_restart = STANDARD
                if report['physicalRawOutcome'] == 'stream-opened':
                    receive_mode(page, lambda: page.locator(SETTINGS).click())
                    saved_raw = receive_mode(page, lambda: page.locator(MODE).select_option(RAW))
                    assert saved_raw['success'] and saved_raw['type'] == RAW, saved_raw
                    expected_restart = RAW
                app.close()
            finally:
                app.cleanup()

            app, browser, page = connect(runner, exe)
            try:
                restored = receive_mode(page, lambda: page.locator(SETTINGS).click())
                if sound_ready:
                    assert restored['success'] and restored['type'] == expected_restart, restored
                assert page.locator('#recording-location-path').inner_text().casefold() == str(recordings).casefold()
                page.locator(PERFORMANCE).click()
                page.locator('#mix-open').click()
                assert [page.locator(f'[data-key="{name}"] [role=slider]').get_attribute('aria-valuenow')
                        for name in ('high', 'mid', 'low')] == ['12', '-12', '12']
                report['restart'] = {'audio': restored, 'recordingPathPreserved': True, 'equalizerPreserved': True}
                app.close()
            finally:
                app.cleanup()
    finally:
        (destination / 'result.json').write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding='utf-8')
        print(json.dumps(report, ensure_ascii=False), flush=True)


if __name__ == '__main__':
    run(Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve())
