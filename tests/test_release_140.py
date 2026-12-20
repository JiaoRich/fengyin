"""Verify authorized native edits and unchanged state for the restored tones."""
import json
from pathlib import Path
import re
import unittest
import xml.etree.ElementTree as ET
import zipfile

from test_release_147 import codec, restore_state

ROOT = Path(__file__).resolve().parents[1]
PACKAGES = ROOT / 'assets/tone-packages'
ASSET_OVERRIDES = {
    'kontakt-kensa': 'tone140-kontakt-kensa.fytonepack',
    'violin-soft': 'tone140-violin-soft.fytonepack',
    'dj-source-27': 'tone140-dj-source-27.fytonepack',
    'trumpet': 'tone140-trumpet.fytonepack',
    'trumpet-2': 'tone140-tone137-trumpet-2.fytonepack',
    'piccolo-trumpet': 'tone140-piccolo-trumpet.fytonepack',
}
URBAN = ('dj-source-08', '都市中萨', 'tone140-dj-source-08.fytonepack')


def read_preset(asset):
    with zipfile.ZipFile(PACKAGES / asset) as z:
        return ET.fromstring(z.read('tone.xml')).find('PRESET')


def swam_xml(state):
    outer = ET.fromstring(codec.xml_bytes(codec.decode(state)).rstrip(b'\0'))
    return ET.fromstring(codec.xml_bytes(codec.decode(outer.findtext('IComponent'))[176:]).rstrip(b'\0'))


class Release140(unittest.TestCase):
    def test_kensa_state_and_alto_reverb(self):
        asset = ASSET_OVERRIDES['kontakt-kensa']
        with zipfile.ZipFile(PACKAGES / asset) as package:
            self.assertEqual(json.loads(package.read('manifest.json'))['version'], 4)
        preset = read_preset(asset)
        state = codec.decode(preset.findtext('INSTRUMENT_STATE'))
        self.assertEqual(codec.sha(state), 'ba5450265eac9b9950eae9dc919a0a5b1787045ede436d5a0726169198c1ea0a')
        self.assertEqual(preset.get('id'), read_preset('kontakt-kensa.fytonepack').get('id'))
        self.assertEqual(preset.get('instrumentKey'), 'kontakt-kensa')
        self.assertEqual(preset.get('name'), '肯萨')
        self.assertEqual(preset.get('performanceReverb'), '1')
        alto = read_preset('alto-jazz.fytonepack')
        self.assertEqual(preset.get('reverbMix'), alto.get('reverbMix'))
        self.assertEqual([ET.tostring(f) for f in preset.findall('SERIAL_EFFECT')],
                         [ET.tostring(f) for f in alto.findall('SERIAL_EFFECT')])

    def test_urban_only_changes_the_public_name(self):
        old = read_preset('dj-source-08.fytonepack')
        old.set('name', URBAN[1])
        self.assertEqual(ET.tostring(read_preset(URBAN[2])), ET.tostring(old))

    def test_exact_violin_and_trumpet_native_changes(self):
        violins = {
            'violin-soft': {'EQmidGain': 3., 'EQhighGain': 6., 'bowNoiseParam': .07},
            'dj-source-27': {'EQmidGain': 7.8, 'EQhighGain': 10.2, 'bowNoiseParam': .47},
        }
        for ident, asset in ASSET_OVERRIDES.items():
            if ident == 'kontakt-kensa':
                continue
            with self.subTest(ident=ident):
                old = read_preset(asset.removeprefix('tone140-'))
                new = read_preset(asset)
                before_state = old.findtext('INSTRUMENT_STATE')
                after_state = new.findtext('INSTRUMENT_STATE')
                before, after = swam_xml(before_state), swam_xml(after_state)
                if ident in violins:
                    values = lambda xml: {x.get('id'): x.get('value') for x in xml.iter('PARAM')}
                    edits = [{'parameter': key, 'before': values(before)[key]} for key in violins[ident]]
                    self.assertEqual({key: float(values(after)[key]) for key in violins[ident]}, violins[ident])
                else:
                    def curve(xml):
                        route = next(e for e in xml.iter('MIDIRemappingEntry') if e.get('parameterId') == 'vibratoDepth')
                        return route.find('MIDIRemappingCurve')
                    bounds = ('out_min', 'out_max')
                    edits = [{'curve': 'vibratoDepth', 'before': {key: curve(before).get(key) for key in bounds}}]
                    self.assertEqual([float(curve(after).get(key)) for key in bounds],
                                     [0., 35. if ident == 'trumpet-2' else 32.])
                self.assertEqual(restore_state(after_state, edits), before_state)
                new.find('INSTRUMENT_STATE').text = before_state
                self.assertEqual(ET.tostring(new), ET.tostring(old))

    def test_all_factory_swam_tones_have_a_dedicated_vibrato_controller(self):
        catalog = (ROOT / 'native/Source/PublishedToneCatalog.h').read_text(encoding='utf-8')
        paths = re.findall(r'PublishedToneKind::swamPackage, "([^"]+)"', catalog)
        self.assertEqual(len(paths), 41)
        for asset in paths:
            with self.subTest(asset=asset):
                state = swam_xml(read_preset(asset).findtext('INSTRUMENT_STATE'))
                routes = [r for r in state.iter('MIDIRemappingEntry')
                          if r.get('enabled') == '1' and r.get('messageType') in ('1', '2')]
                vibrato = [r for r in routes if r.get('parameterId') == 'vibratoDepth']
                self.assertEqual(len(vibrato), 1)
                route = vibrato[0]
                self.assertEqual(route.get('messageType'), '1')
                cc = route.get('msb')
                for r in routes:
                    if r is route:
                        continue
                    self.assertNotEqual(r.get('msb'), cc)
                    if r.get('messageType') == '2':
                        self.assertNotEqual(r.get('lsb'), cc)
