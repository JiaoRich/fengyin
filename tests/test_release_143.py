"""Current catalogue checks, in addition to the historical originals."""
import hashlib
import re
import unittest
import xml.etree.ElementTree as ET
from release120_fidelity import REVISED_143
from test_release_140 import ROOT, PACKAGES, read_preset, swam_xml

class Release143(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        source = (ROOT/'native/Source/PublishedToneCatalog.h').read_text(encoding='utf-8')
        cls.rows = re.findall(r'\{ "([^"]+)", "([^"]+)", "([^"]+)", "[^"]+", PublishedToneKind::(\w+), "([^"]+)"', source)
        cls.presets = {ident: read_preset(asset) for ident, _, _, _, asset in cls.rows}

    def test_released_assets_are_embedded_and_exact(self):
        self.assertEqual(len(self.presets), 70)
        revised = {r[4] for r in self.rows if r[4].startswith('tone143-')}
        self.assertEqual(len(revised), 15)
        self.assertEqual(revised, {r['asset'] for r in REVISED_143.values()})
        cmake = (ROOT/'CMakeLists.txt').read_text(encoding='utf-8')
        for old, item in REVISED_143.items():
            asset = item['asset']
            self.assertIn('assets/tone-packages/'+asset, cmake)
            self.assertEqual(hashlib.sha256((PACKAGES/asset).read_bytes()).hexdigest(),item['sha256'])
            self.assertTrue((PACKAGES/old).is_file())

    def test_levels(self):
        saxes = [r for r in self.rows if '萨' in r[1]]
        self.assertEqual(len(saxes),28)
        for ident, name, key, kind, asset in saxes:
            preset = self.presets[ident]
            self.assertEqual(float(preset.get('outputGain')),1,name)
            if ident == 'kontakt-kensa':
                self.assertEqual(kind,'kontaktPackage')
                continue
            state = swam_xml(preset.findtext('INSTRUMENT_STATE'))
            self.assertEqual([float(p.get('value')) for p in state.iter('PARAM') if p.get('id')=='mainVolume'],[0.0],name)
            for p in preset.findall('TONE_PARAMETER'):
                if p.get('id','').endswith(':mainvolume'):
                    self.assertEqual(float(p.get('value')),1,name)
        q = self.presets['kong-qudi-straight']
        self.assertEqual(q.get('outputGain'), self.presets['kong-qudi'].get('outputGain'))
        self.assertEqual(float(q.find("TONE_PARAMETER[@id='index:5:gain']").get('value')),1)

    def test_accordion_identity_state_and_mix(self):
        self.assertEqual(sum(r[3]=='sf2Package' for r in self.rows),8)
        self.assertIn(('sf2-accordion','手风琴','kontakt-accordion','kontaktPackage','tone143-kontakt-accordion.fytonepack'),self.rows)
        p = self.presets['sf2-accordion']
        self.assertEqual(p.get('pluginBrand'),'kontakt')
        self.assertEqual(p.get('instrumentKey'),'kontakt-accordion')
        self.assertTrue(p.findtext('SAMPLER_STATE'))
        self.assertEqual(p.findtext('SAMPLER_STATE'),p.findtext('INSTRUMENT_STATE'))
        self.assertEqual(p.get('performanceReverb'),'1')
        self.assertAlmostEqual(float(p.get('reverbMix')),0.2)
        self.assertEqual([ET.tostring(e).strip() for e in p.findall('SERIAL_EFFECT')],
                         [ET.tostring(e).strip() for e in self.presets['kontakt-kensa'].findall('SERIAL_EFFECT')])
