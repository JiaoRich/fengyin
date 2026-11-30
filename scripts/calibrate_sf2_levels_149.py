"""Apply the authorised SF2 gain-only calibration; prove every other byte."""
from pathlib import Path
import importlib.util
import json
import re
import zipfile

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('sf2_level_codec', ROOT/'scripts/apply_swam_gain_curve_119.py')
codec = importlib.util.module_from_spec(spec)
spec.loader.exec_module(codec)


def patch_gain(xml, value):
    """Patch the innermost gain and its two binary-XML/base64 envelopes only."""
    match = re.search(rb'<INSTRUMENT_STATE>([^<]+)</INSTRUMENT_STATE>', xml)
    assert match
    state = codec.decode(match[1].decode('ascii'))
    outer = codec.xml_bytes(state)
    component = re.search(rb'<IComponent>([^<]+)</IComponent>', outer)
    assert component
    inner_state = codec.decode(component[1].decode('ascii'))
    inner = codec.xml_bytes(inner_state)
    assert b'<FENGYIN_SF2 ' in inner
    replaced, count = re.subn(rb'\bgain="[^"]+"', b'gain="'+str(value).encode('ascii')+b'"', inner)
    assert count == 1
    new_component = codec.encode(codec.replace_xml(inner_state, replaced)).encode('ascii')
    new_outer = outer[:component.start(1)]+new_component+outer[component.end(1):]
    new_state = codec.encode(codec.replace_xml(state, new_outer)).encode('ascii')
    return xml[:match.start(1)]+new_state+xml[match.end(1):]


def main():
    plan = json.loads((ROOT/'assets/sf2/levels-149.json').read_text(encoding='utf-8'))
    catalog_path = ROOT/'assets/sf2/catalog.json'
    catalog = json.loads(catalog_path.read_text(encoding='utf-8'))
    audit_path = ROOT/'assets/tone-packages/release-149-audit.json'
    audit = json.loads(audit_path.read_text(encoding='utf-8'))
    assert len(plan['targets']) == len(catalog) == 9
    targets = {r['id']: r for r in plan['targets']}
    for row in catalog:
        target = targets[row['id']]
        gain = target['gain']
        assert 0 < gain < 2
        # The actual JUCE float parameter uses a 0.01 interval. A finer saved
        # value is snapped by the plug-in and rejected by Host state readback.
        assert abs(gain*100-round(gain*100)) < 1e-8
        path = ROOT/'assets/tone-packages'/row['assetName']
        with zipfile.ZipFile(path) as z:
            assert z.testzip() is None
            infos = z.infolist()
            entries = {i.filename: z.read(i) for i in infos}
        before = entries['tone.xml']
        # Reversing ONLY gain must reproduce the complete user XML exactly,
        # including effect states, dynamics, sample/program and all formatting.
        assert codec.sha(patch_gain(before, '2.0')) == target['sourceXmlSha256']
        changed = patch_gain(before, gain)
        assert patch_gain(changed, '2.0') == patch_gain(before, '2.0')
        entries['tone.xml'] = changed
        manifest = json.loads(entries['manifest.json'])
        assert manifest['dependencies'] == row['dependencies']
        for f in manifest['files']:
            assert codec.sha(before if f['path'] == 'tone.xml' else entries[f['path']]) == f['sha256']
            if f['path'] == 'tone.xml':
                f.update(sha256=codec.sha(changed), bytes=len(changed))
        entries['manifest.json'] = (json.dumps(manifest, ensure_ascii=False, indent=2)+'\n').encode('utf-8')
        with zipfile.ZipFile(path, 'w') as z:
            for info in infos:
                z.writestr(info, entries[info.filename])
        row.setdefault('sourcePackageSha256', target['sourcePackageSha256'])
        row.setdefault('sourceXmlSha256', target['sourceXmlSha256'])
        row.update(sha256=codec.sha(path.read_bytes()), xmlSha256=codec.sha(changed),
                   state='Authorised gain-only calibration; all other user parameters unchanged')
        published = next(r for r in audit['rows'] if r['id'] == row['id'])
        published['sha256'] = row['sha256']
    catalog_path.write_text(json.dumps(catalog, ensure_ascii=False, indent=2)+'\n', encoding='utf-8')
    audit_path.write_text(json.dumps(audit, ensure_ascii=False, indent=2)+'\n', encoding='utf-8')
    print('Nine gain-only calibrations applied; all complete states reverse-verified.')


if __name__ == '__main__':
    main()
