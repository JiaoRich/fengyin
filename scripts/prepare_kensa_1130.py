"""Prepare the approved Kensa candidate without rewriting opaque plugin states."""
import hashlib
import html
import json
import re
import zipfile
from pathlib import Path
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'outputs/kensa-final-20261130/confirmed-source/肯萨1130定稿.fytonepack'
OUT = ROOT / 'outputs/next-release-20261130/candidates'
EXPECTED = '2d2459c0139bbedc27eacda4c6443ead54811d9e3a46fd0fcd200469f1fe46d4'
sha = lambda b: hashlib.sha256(b).hexdigest()

def main():
    assert sha(SOURCE.read_bytes()) == EXPECTED, 'Approved source changed'
    with zipfile.ZipFile(SOURCE) as src:
        assert src.testzip() is None
        entries = src.infolist()
        payload = {entry.filename: src.read(entry) for entry in entries}
    raw = payload['tone.xml']
    manifest = json.loads(payload['manifest.json'])
    for item in manifest['files']:
        assert len(payload[item['path']]) == item['bytes']
        assert sha(payload[item['path']]) == item['sha256']
    preset = ET.fromstring(raw).find('PRESET')
    assert preset.get('instrumentKey') == 'kontakt-kensa'
    name = re.search(rb'(<PRESET\b[^>]*?\bname=")([^"]*)(")', raw)
    assert name and html.unescape(name.group(2).decode()) == preset.get('name')
    changed = raw[:name.start(2)] + '肯萨'.encode() + raw[name.end(2):]
    # Undoing only the public name must reconstruct every original XML byte.
    assert changed[:name.start(2)] + name.group(2) + changed[name.start(2)+len('肯萨'.encode()):] == raw
    payload['tone.xml'] = changed
    manifest['style'] = '肯萨'
    for item in manifest['files']:
        data = payload[item['path']]
        item.update(bytes=len(data), sha256=sha(data))
    payload['manifest.json'] = (json.dumps(manifest, ensure_ascii=False, indent=2)+'\n').encode()
    OUT.mkdir(parents=True, exist_ok=True)
    target = OUT / 'kontakt-kensa.fytonepack'
    with zipfile.ZipFile(target, 'w') as dst:
        for entry in entries:
            dst.writestr(entry, payload[entry.filename])
    with zipfile.ZipFile(target) as check:
        assert check.testzip() is None
        assert check.read('tone.xml') == changed
    report = dict(source=str(SOURCE.relative_to(ROOT)), sourceSha256=EXPECTED,
                  sourceXmlSha256=sha(raw), candidate=str(target.relative_to(ROOT)),
                  candidateSha256=sha(target.read_bytes()), candidateXmlSha256=sha(changed),
                  changedFields=['PRESET.name', 'manifest.style', 'manifest XML size/SHA256'],
                  allSoundStateBytesPreserved=True, dependencies=manifest['dependencies'],
                  otherPackageHashes={p.name:sha(p.read_bytes()) for p in sorted((ROOT/'assets/tone-packages').glob('*.fytonepack'))},
                  productionReplaced=False, windowsInstallationVerified=False)
    (OUT/'kensa-preservation.json').write_text(json.dumps(report, ensure_ascii=False, indent=2)+'\n')
    print(json.dumps({key:report[key] for key in ['candidate','candidateSha256','allSoundStateBytesPreserved','productionReplaced']},ensure_ascii=False))

if __name__ == '__main__':
    main()
