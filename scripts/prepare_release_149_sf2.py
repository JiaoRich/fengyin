"""Stage the nine confirmed SF2 submissions without rewriting sound states."""
from pathlib import Path
import hashlib
import io
import json
import shutil
import struct
import zipfile
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
TONES = [
    ('长号2', 'trombone', 'instrument_tenor_trombone.png'),
    ('哨笛', 'whistle', 'instrument_sf2_whistle.png'),
    ('排箫', 'panflute', 'instrument_sf2_panflute.png'),
    ('手风琴', 'accordion', 'instrument_sf2_accordion.png'),
    ('电音1', 'electronic-1', 'instrument_sf2_synth.png'),
    ('电音2', 'electronic-2', 'instrument_sf2_synth.png'),
    ('口琴', 'harmonica', 'instrument_sf2_harmonica.png'),
    ('陶笛', 'ocarina', 'instrument_sf2_ocarina.png'),
    ('北箫', 'beixiao', 'instrument_kong_xiao.png'),
]


def sha(data):
    return hashlib.sha256(data).hexdigest()


def main(source, output):
    source, output = Path(source), Path(output)
    resources = ROOT / 'assets/sf2'
    packages = ROOT / 'assets/tone-packages'
    resources.mkdir(exist_ok=True)
    records = []
    for name, key, artwork in TONES:
        path = source / f'sf2格式音源-{name}.zip'
        with zipfile.ZipFile(path) as outer:
            assert outer.testzip() is None
            package = outer.read('音色方案.fytonepack')
            with zipfile.ZipFile(io.BytesIO(package)) as inner:
                assert inner.testzip() is None
                manifest = json.loads(inner.read('manifest.json'))
                xml_bytes = inner.read('tone.xml')
                xml = ET.fromstring(xml_bytes)
                preset = xml.find('PRESET')
                assert preset is not None and preset.get('name') == name
                assert preset.get('pluginBrand') == 'sf2' and manifest['version'] == 5
                declared = next(f for f in manifest['files'] if f['path'] == 'tone.xml')
                assert sha(xml_bytes) == declared['sha256'] and len(xml_bytes) == declared['bytes']
                resource = manifest['resource']
                data = outer.read(resource['file'])
                assert sha(data) == resource['sha256'] and len(data) == resource['bytes']
                assert resource['file'] == sha(data) + '.sf2'
                assert data[:4] == b'RIFF' and data[8:12] == b'sfbk'
                assert struct.unpack_from('<I', data, 4)[0] + 8 == len(data)
            asset = f'sf2-{key}.fytonepack'
            (packages / asset).write_bytes(package)
            (resources / resource['file']).write_bytes(data)
            records.append(dict(id=f'sf2-{key}', name=name, instrumentKey='sf2-engine',
                artwork=artwork, assetName=asset, sha256=sha(package), xmlSha256=sha(xml_bytes),
                resource=resource, dependencies=manifest['dependencies'], sourceZipSha256=sha(path.read_bytes()),
                state='User complete package bytes unchanged'))
    (resources / 'catalog.json').write_text(json.dumps(records, ensure_ascii=False, indent=2)+'\n')
    output.mkdir(parents=True, exist_ok=True)
    (output/'sf2-preservation.json').write_text(json.dumps(records,ensure_ascii=False,indent=2)+'\n')
    # The confirmed 1130 source was separately checked by prepare_kensa_1130.py.
    candidate = ROOT/'outputs/next-release-20261130/candidates/kontakt-kensa.fytonepack'
    assert sha(candidate.read_bytes()) == 'c4d71915da56f5e8109c8166bc2f04f8aa2472a9b780f52ec20b120ebf41d309'
    shutil.copy2(candidate, packages/'kontakt-kensa.fytonepack')
    print('Staged nine exact packages/resources and the verified 1130 Kensa candidate.')


if __name__ == '__main__':
    import sys
    main(sys.argv[1], sys.argv[2])
