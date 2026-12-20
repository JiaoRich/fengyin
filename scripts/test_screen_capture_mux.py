"""Real media checks for the isolated recorder; never target performance claims."""
import array
import hashlib
import json
import math
from pathlib import Path
import shutil
import subprocess
import sys
import wave


def check(helper, ffmpeg_dir, directory):
    helper, ffmpeg_dir, directory = Path(helper).resolve(), Path(ffmpeg_dir).resolve(), Path(directory).resolve()
    directory.mkdir(parents=True, exist_ok=True)
    suffix = '.exe' if sys.platform == 'win32' else ''
    ffmpeg, ffprobe = ffmpeg_dir / ('ffmpeg' + suffix), ffmpeg_dir / ('ffprobe' + suffix)
    video, audio, output = directory / 'fixture.mp4', directory / 'fixture.wav', directory / 'muxed.mp4'

    def run(args, **kwargs):
        result = subprocess.run([str(a) for a in args], capture_output=True, timeout=120, **kwargs)
        if result.returncode:
            raise RuntimeError(f'Media check failed ({result.returncode}): {args}\n'
                               + result.stderr.decode(errors='replace'))
        return result.stdout

    fixture_encoder = None
    for encoder in ('libopenh264', 'h264_mf'):
        attempt = subprocess.run([str(ffmpeg), '-v', 'error', '-nostdin', '-y', '-f', 'lavfi', '-i',
                                  'testsrc2=s=1280x720:r=30', '-t', '2', '-c:v', encoder, str(video)],
                                 capture_output=True, timeout=120)
        if attempt.returncode == 0:
            fixture_encoder = encoder
            break
    assert fixture_encoder, 'No H264 fixture encoder; this is not a skipped mux test'
    run([ffmpeg, '-v', 'error', '-nostdin', '-y', '-f', 'lavfi', '-i',
         'aevalsrc=0.18*sin(2*PI*440*t)+0.08*sin(2*PI*997*t):s=48000:d=2.125',
         '-ac', '2', '-c:a', 'pcm_s16le', audio])
    run([helper, '--mux-existing', video, audio, output, '1250000', '20000000'])

    def hashes(path):
        data = json.loads(run([ffprobe, '-v', 'error', '-select_streams', 'v:0', '-show_packets',
                               '-show_data_hash', 'sha256', '-show_entries', 'packet=data_hash', '-of', 'json', path]))
        return [p['data_hash'] for p in data['packets']]

    source_hashes, result_hashes = hashes(video), hashes(output)
    assert len(source_hashes) == 60 and source_hashes == result_hashes, 'Video was changed or frames lost during mux'
    metadata = json.loads(run([ffprobe, '-v', 'error', '-show_streams', '-of', 'json', output]))
    stream = next(s for s in metadata['streams'] if s['codec_type'] == 'audio')
    assert stream['codec_name'] == 'aac' and stream['sample_rate'] == '48000' and stream['channels'] == 2
    raw = run([ffmpeg, '-v', 'error', '-i', output, '-vn', '-f', 's16le', '-ac', '2', '-ar', '48000', '-'])
    samples = array.array('h', raw)
    assert 96000 <= len(samples) // 2 <= 97024, 'Unexpected decoded audio duration'
    # AAC is lossy. Compare a stable central region with the explicitly trimmed
    # original; do not call compressed output lossless or ignore discontinuities.
    expected = array.array('h', run([ffmpeg, '-v', 'error', '-i', audio, '-af', 'atrim=start_sample=6000:end_sample=102000,asetpts=PTS-STARTPTS',
                                    '-f', 's16le', '-ac', '2', '-ar', '48000', '-']))
    begin, end = 8192 * 2, 88000 * 2
    signal = sum(float(v) ** 2 for v in expected[begin:end])
    noise = sum(float(a - b) ** 2 for a, b in zip(expected[begin:end], samples[begin:end]))
    snr = 10 * math.log10(signal / max(1, noise))
    assert snr > 25, f'Trim/alignment or AAC quality regression: SNR {snr}'
    before = hashlib.sha256(output.read_bytes()).hexdigest()
    refused = subprocess.run([str(helper), '--mux-existing', str(video), str(audio), str(output), '0', '20000000'], capture_output=True, timeout=120)
    assert refused.returncode != 0 and hashlib.sha256(output.read_bytes()).hexdigest() == before
    short = subprocess.run([str(helper), '--mux-existing', str(video), str(audio), str(directory / 'insufficient.mp4'), '1250000', '30000000'], capture_output=True, timeout=120)
    assert short.returncode != 0, 'Missing audio was silently padded'
    session = directory / 'dual-output-session'
    session.mkdir()
    software_video = session / 'video.partial.mp4'
    run([helper, '--compatibility-selftest', software_video])
    software_hashes = hashes(software_video)
    assert len(software_hashes) == 40, 'Compatibility encoder lost frames'
    soft_stream = json.loads(run([ffprobe, '-v', 'error', '-select_streams', 'v:0',
                                  '-show_streams', '-of', 'json', software_video]))['streams'][0]
    assert (soft_stream['codec_name'], soft_stream['width'], soft_stream['height'],
            soft_stream['avg_frame_rate']) == ('h264', 1280, 720, '20/1')
    rgb = run([ffmpeg, '-v', 'error', '-i', software_video, '-frames:v', '1', '-pix_fmt',
               'rgb24', '-f', 'rawvideo', '-'])
    top = (180*1280+640)*3
    bottom = (540*1280+640)*3
    assert rgb[top] > 215 and max(rgb[top+1:top+3]) < 40, 'Red probe did not survive encoding'
    assert rgb[bottom+2] > 215 and max(rgb[bottom:bottom+2]) < 40, 'Blue probe did not survive encoding'
    source_pcm = run([ffmpeg, '-v', 'error', '-i', audio, '-f', 's16le', '-ac', '2', '-ar', '48000', '-'])
    with wave.open(str(session / 'audio.wav'), 'wb') as wav:
        wav.setparams((2, 2, 48000, 0, 'NONE', 'not compressed'))
        wav.writeframes(source_pcm)
    (session / 'alignment.txt').write_text('1250000 20000000\n')
    run([helper, '--mux-session', session])
    assert (session / 'state.txt').read_text().strip() == 'saved'
    assert hashes(session / 'recording.mp4') == software_hashes
    with wave.open(str(session / 'recording.wav'), 'rb') as wav:
        assert wav.getnframes() == 96000 and wav.getframerate() == 48000
        assert wav.readframes(96000) == source_pcm[6000*4:102000*4], 'WAV altered samples or included cue'
    for deficit in (1, 240, 2400):
        short_session = directory / f'short-tail-{deficit}'
        short_session.mkdir()
        shutil.copyfile(video, short_session / 'video.partial.mp4')
        expected_frames = 96000 - deficit
        original_pcm = source_pcm[:(6000 + expected_frames)*4]
        with wave.open(str(short_session / 'audio.wav'), 'wb') as wav:
            wav.setparams((2, 2, 48000, 0, 'NONE', 'not compressed'))
            wav.writeframes(original_pcm)
        (short_session / 'alignment.txt').write_text('1250000 20000000\n')
        run([helper, '--mux-session', short_session])
        assert (short_session / 'state.txt').read_text().strip() == 'saved-incomplete-audio'
        with wave.open(str(short_session / 'recording.wav'), 'rb') as wav:
            assert wav.getnframes() == expected_frames
            assert wav.readframes(expected_frames) == original_pcm[6000*4:]
        with wave.open(str(short_session / 'audio.wav'), 'rb') as wav:
            assert wav.readframes(wav.getnframes()) == original_pcm
        assert hashes(short_session / 'video.partial.mp4') == source_hashes
        recovered = short_session / 'recording.mp4'
        recovered_hashes = hashes(recovered)
        assert recovered_hashes == source_hashes, 'Short audio caused loss of video frames'
        recovered_pcm = run([ffmpeg, '-v', 'error', '-i', recovered, '-vn', '-f', 's16le', '-'])
        assert expected_frames <= len(recovered_pcm)//4 <= expected_frames + 1024
    video_only = directory / 'video-only-session'
    video_only.mkdir()
    shutil.copyfile(video, video_only / 'video.partial.mp4')
    (video_only / 'alignment.txt').write_text('1250000 20000000\n')
    run([helper, '--mux-session', video_only])
    assert (video_only / 'state.txt').read_text().strip() == 'saved-video-only'
    assert not (video_only / 'recording.wav').exists()
    assert hashes(video_only / 'recording.mp4') == source_hashes
    assert hashes(video_only / 'video.partial.mp4') == source_hashes
    result = dict(fixtureEncoder=fixture_encoder, videoPackets=60, compressedVideoUnchanged=True, audioDecodedFrames=len(samples)//2,
                  audioSnrDb=snr, overwriteRefused=True, insufficientAudioRefused=True,
                  compatibilityVideoPackets=len(software_hashes), compatibilityColorVerified=True,
                  defaultWaveSampleExact=True, recoveredShortSessionTails=[1, 240, 2400],
                  recoveryKeptFullVideo=True, videoOnlyRecovered=True,
                  recoveryKeptOriginals=True, targetPerformanceAccepted=False, hardwareCaptureAccepted=False)
    (directory / 'mux-verification.json').write_text(json.dumps(result, indent=2) + '\n', encoding='utf-8')
    print(json.dumps(result))


if __name__ == '__main__':
    check(*sys.argv[1:])
