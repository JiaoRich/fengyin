"""Exercise the verified build420 using its actual Windows controls and device log."""
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import time

from PIL import ImageGrab
from pywinauto.keyboard import send_keys

from test_release_catalogue_windows import until
from test_score_installed_windows import ScoreAppWindow, choose_recording_location, open_performance, show_performance


STANDARD = 'Windows Audio (Low Latency Mode)'
RAW = 'Windows Audio (RAW Test Mode)'
MODE_LABELS = ['Windows 音频（兼容·共享）', 'Windows 低延迟（推荐·共享）', 'Windows 低延迟（RAW 共享）']


def native_outputs(profile):
    log = profile / 'audio-source-diagnostic.log'
    if not log.is_file():
        return []
    text = log.read_text(encoding='utf-8-sig', errors='replace')
    return [{'mode': mode, 'sampleRate': int(rate), 'buffer': int(buffer)}
            for mode, rate, buffer in re.findall(r' type=(.*?) rate=(\d+) buffer=(\d+)', text)]


def visible_message(app, pattern):
    doc = app.document()
    if doc:
        for node in doc.descendants(control_type='Text'):
            text = node.window_text()
            if pattern.search(text) and node.is_visible():
                return text
    return None


def choose_mode(app, label, index, expected, profile, dest):
    before = len(native_outputs(profile))
    combo = app.control(role='ComboBox', auto_id='audio-driver-select')
    combo.click_input()
    ImageGrab.grab().save(dest / f'audio-modes-{index}.png')
    # Use the named option when the WebView exposes its popup items. Keyboard
    # navigation is also the normal path for Chromium's collapsed native select.
    matches = [n for n in app.matching(label, role='ListItem') + app.matching(label, role='MenuItem')
               if n.is_visible() and n.rectangle().width() > 0]
    if matches:
        matches[0].click_input()
    else:
        send_keys('{HOME}' + '{DOWN}' * index + '{ENTER}', pause=.08)
    unavailable = re.compile(r'无法启用 RAW|没有可用的 RAW|没有可用的声音输出|音频尚未启动|无法启用所选声音驱动')

    def outcome():
        fresh = native_outputs(profile)[before:]
        for status in fresh:
            if status['mode'] == expected and status['sampleRate'] > 0:
                return {'stream': status}
        message = visible_message(app, unavailable)
        if message and (expected != RAW or 'RAW' in message):
            return {'message': message, 'lastNativeState': native_outputs(profile)[-1:]}
        return None

    return until(f'native result after choosing {label}', outcome, 18)


def test_eq(app, restore=False):
    app.click(auto_id='mix-open')
    for label, key, value in [('高音', '{END}', 12), ('中音', '{HOME}', -12), ('低音', '{END}', 12)]:
        dial = app.control(label, role='Slider')
        if not restore:
            dial.set_focus()
            send_keys(key)
        until(f'{label} shows {value} dB',
              lambda: app.control(label, role='Slider').iface_range_value.CurrentValue == value, 8)
    if not restore:
        preset = next(button for button in app.document().descendants(control_type='Button')
                      if button.window_text().startswith('预设1，空'))
        app.press(preset)
    app.click(auto_id='mix-close')


def test_recorder(app, directory, expect_audio):
    app.click(auto_id='record')
    app.control('录屏', role='MenuItem').click_input()
    pattern = re.compile('录制准备或启动失败|录制启动超时|未开始录制|录屏组件不可用|无法启动|录屏保存失败')

    def begin():
        for button in app.matching(auto_id='record'):
            if '录制中' in button.window_text():
                return 'recording'
        return visible_message(app, pattern)

    result = until('recorder starts or gives a visible reason', begin, 55)
    if result != 'recording':
        app.control('开始录制', auto_id='record', timeout=12)
        assert not expect_audio, result
        return {'outcome': 'start-rejected', 'message': result}

    time.sleep(4)
    app.click(auto_id='record')
    app.control('开始录制', auto_id='record', timeout=50)
    files = list((directory / '录屏文件').glob('*.mp4'))
    assert len(files) == 1 and files[0].stat().st_size > 4096, files
    evidence = {'outcome': 'saved', 'videoBytes': files[0].stat().st_size}
    if probe := shutil.which('ffprobe'):
        contents = json.loads(subprocess.check_output([probe, '-v', 'error', '-show_format', '-show_streams', '-of', 'json', str(files[0])]))
        evidence['durationSeconds'] = float(contents['format']['duration'])
        evidence['tracks'] = [track['codec_type'] for track in contents['streams']]
        assert evidence['durationSeconds'] >= 3.5 and 'video' in evidence['tracks'], evidence
    return evidence


def run(exe, dest):
    assert os.environ.get('GITHUB_ACTIONS') == 'true'
    dest.mkdir(parents=True, exist_ok=True)
    profile = Path(os.environ['APPDATA']) / 'FengYin'
    recordings = Path(os.environ['RUNNER_TEMP']) / 'build420-uia-check'
    recordings.mkdir(exist_ok=True)
    report = json.loads((dest.parent / 'result.json').read_text(encoding='utf-8-sig'))
    assert report['installerSha256'] == 'a541f47c9e097d8616e7642fc84790dfda4a8aa8a30f99564e328a28b0d8154a'
    try:
        app = ScoreAppWindow(exe, exe.parent)
        try:
            open_performance(app)
            choose_recording_location(app, recordings, profile / 'performance-controls.xml')
            report['recommended'] = choose_mode(app, MODE_LABELS[1], 1, STANDARD, profile, dest)
            report['raw'] = choose_mode(app, MODE_LABELS[2], 2, RAW, profile, dest)
            report['recommendedAgain'] = choose_mode(app, MODE_LABELS[1], 1, STANDARD, profile, dest)
            show_performance(app)

            test_eq(app)
            metro = app.control(auto_id='metro-entry')
            width = metro.rectangle().width()
            metro.click_input()
            app.control('6/8').click_input()
            app.control('开始', auto_id='metro-play').click_input()
            app.control('停止', auto_id='metro-play')
            assert app.control(auto_id='metro-entry').rectangle().width() == width
            assert not app.matching(auto_id='metro-quick-stop')
            app.click(auto_id='metro-close')
            report['metronomeControls'] = 'passed'
            report['recording'] = test_recorder(app, recordings, 'stream' in report['recommendedAgain'])
            app.click(auto_id='metro-entry')
            app.control('停止', auto_id='metro-play').click_input()
            app.control('节拍器', auto_id='metro-entry')
            app.close()
        finally:
            app.cleanup()

        app = ScoreAppWindow(exe, exe.parent)
        try:
            open_performance(app)
            test_eq(app, restore=True)
            app.click('高级设置')
            app.control(str(recordings), role='Text')
            report['restart'] = {'mixerPresetAndRecordingPath': 'passed'}
            report['restart']['rawChoice'] = choose_mode(app, MODE_LABELS[2], 2, RAW, profile, dest)
            app.close()
        finally:
            app.cleanup()
    finally:
        (dest / 'result.json').write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding='utf-8')
        print(json.dumps(report, ensure_ascii=False), flush=True)


if __name__ == '__main__':
    run(Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve())
