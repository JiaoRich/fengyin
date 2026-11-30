"""Protect exact approved tuning and installed SF2 resource identities."""
import hashlib,importlib.util,json,re,struct,unittest,wave,zipfile
from pathlib import Path
import xml.etree.ElementTree as E
R=Path(__file__).resolve().parents[1]
s=importlib.util.spec_from_file_location('codec149',R/'scripts/apply_swam_gain_curve_119.py');codec=importlib.util.module_from_spec(s);s.loader.exec_module(codec)
sha=lambda b:hashlib.sha256(b).hexdigest()
audit=json.loads((R/'assets/tone-packages/release-149-audit.json').read_text(encoding='utf-8'))

class Release149(unittest.TestCase):
 def test_every_published_tone_has_new_exact_name_lingyuyan_audio(self):
  spec=importlib.util.spec_from_file_location('voice149',R/'scripts/integrate_tone_voice_149.py');voice=importlib.util.module_from_spec(spec);spec.loader.exec_module(voice)
  records=json.loads((R/'assets/voice/release-149-audit.json').read_text(encoding='utf-8'))
  self.assertEqual(len(records),69);by_id={r['id']:r for r in records}
  self.assertEqual(set(by_id),{v for _,v,_ in voice.plan()})
  source=(R/'prototype/app.js').read_text(encoding='utf-8')
  for ident,voice_id,spoken in voice.plan():
   row=by_id[voice_id];self.assertEqual(row['text'],spoken);self.assertEqual(row['voice'],'x6_lingyuyan_pro')
   self.assertRegex(source,re.escape('"'+ident+'"')+r':\s*\{[^}]*"voiceId":\s*"'+voice_id+'"')
   file=R/'assets/voice'/(voice_id+'.wav');self.assertEqual(sha(file.read_bytes()),row['sha256'])
   with wave.open(str(file)) as w:
    self.assertEqual((w.getnchannels(),w.getsampwidth(),w.getframerate()),(1,2,24000));self.assertGreater(w.getnframes(),7200)

 def test_complete_catalogue_and_59_untouched_packages(self):
  actual=re.findall(r'\{ "([^"]+)", "([^"]+)", "[^"]+", "[^"]+", PublishedToneKind::\w+, "([^"]+)"',(R/'native/Source/PublishedToneCatalog.h').read_text(encoding='utf-8'))
  self.assertEqual(len(actual),69);self.assertEqual(actual,[(r['id'],r['name'],r['asset']) for r in audit['rows']])
  self.assertEqual(len({i for i,_,_ in actual}),69)
  for row in audit['rows']:
   data=(R/'assets/tone-packages'/row['asset']).read_bytes();self.assertEqual(sha(data),row['sha256'])
   if not row['id'].startswith('sf2-') and row['id']!='kontakt-kensa':self.assertEqual(row['sha256'],row['baseSha256'])
  self.assertEqual(sum(r.get('baseSha256')==r['sha256'] for r in audit['rows']),59)
  ids=[r[0] for r in actual]
  self.assertEqual(ids[ids.index('tenor-air-pocket'):ids.index('tenor-air-pocket')+3],['tenor-air-pocket','dj-source-16','dj-source-18'])
  self.assertEqual(ids[ids.index('bass-trombone')+1],'sf2-trombone')
  self.assertEqual(ids[ids.index('kong-dongxiao')+1],'sf2-beixiao')
  self.assertLess(ids.index('sf2-electronic-1'),ids.index('kong-erhu'));self.assertLess(ids.index('cello'),ids.index('sf2-harmonica'))

 def test_nine_submissions_exact_state_and_selected_presets(self):
  resources=json.loads((R/'assets/sf2/catalog.json').read_text(encoding='utf-8'))
  levels=json.loads((R/'assets/sf2/levels-149.json').read_text(encoding='utf-8'))
  targets={r['id']:r for r in levels['targets']}
  spec=importlib.util.spec_from_file_location('sf2gain149',R/'scripts/calibrate_sf2_levels_149.py');gain=importlib.util.module_from_spec(spec);spec.loader.exec_module(gain)
  self.assertEqual(len(resources),9)
  expected={'sf2-trombone':0,'sf2-whistle':0,'sf2-panflute':75,'sf2-accordion':0,'sf2-electronic-1':80,'sf2-electronic-2':0,'sf2-harmonica':0,'sf2-ocarina':1,'sf2-beixiao':0}
  for row in resources:
   with self.subTest(tone=row['id']),zipfile.ZipFile(R/'assets/tone-packages'/row['assetName']) as z:
    self.assertIsNone(z.testzip());self.assertEqual(sha((R/'assets/tone-packages'/row['assetName']).read_bytes()),row['sha256'])
    self.assertEqual(sha(z.read('tone.xml')),row['xmlSha256'])
    p=E.fromstring(z.read('tone.xml')).find('PRESET');self.assertEqual(p.get('name'),row['name'])
    outer=E.fromstring(codec.xml_bytes(codec.decode(p.findtext('INSTRUMENT_STATE'))));st=E.fromstring(codec.xml_bytes(codec.decode(outer.findtext('IComponent'))))
    self.assertEqual(st.tag,'FENGYIN_SF2');self.assertEqual(int(st.get('bank')),0);self.assertEqual(int(st.get('program')),expected[row['id']])
    self.assertEqual(st.get('hash'),row['resource']['sha256']);self.assertEqual(float(st.get('gain')),targets[row['id']]['gain']);self.assertEqual(st.get('boostDb'),'18.0')
    self.assertEqual(sha(gain.patch_gain(z.read('tone.xml'),'2.0')),row['sourceXmlSha256'])
    self.assertEqual(row['sourceXmlSha256'],targets[row['id']]['sourceXmlSha256'])
    self.assertEqual(row['sourcePackageSha256'],targets[row['id']]['sourcePackageSha256'])
    self.assertGreater(float(st.get('gain')),0);self.assertLess(float(st.get('gain')),2)
    self.assertAlmostEqual(float(st.get('gain'))*100,round(float(st.get('gain'))*100),places=8)
    data=(R/'assets/sf2'/row['resource']['file']).read_bytes();self.assertEqual(sha(data),st.get('hash'));self.assertEqual(len(data),int(st.get('bytes')))
    self.assertEqual(data[:4],b'RIFF');self.assertEqual(data[8:12],b'sfbk');self.assertEqual(struct.unpack_from('<I',data,4)[0]+8,len(data))
    manifest=json.loads(z.read('manifest.json'));self.assertEqual(manifest['dependencies'],row['dependencies'])
    self.assertTrue((R/'assets/instruments'/row['artwork']).is_file())

 def test_gain_calibration_preserves_all_other_sixty_packages(self):
  levels=json.loads((R/'assets/sf2/levels-149.json').read_text(encoding='utf-8'))
  self.assertEqual(len(levels['unchangedSixty']),60)
  for row in levels['unchangedSixty']:
   self.assertFalse(row['file'].startswith('sf2-'))
   self.assertEqual(sha((R/'assets/tone-packages'/row['file']).read_bytes()),row['sha256'])

 def test_confirmed_kensa_only_public_name_normalised(self):
  with zipfile.ZipFile(R/'assets/tone-packages/kontakt-kensa.fytonepack') as z:
   raw=z.read('tone.xml');p=E.fromstring(raw).find('PRESET')
   self.assertEqual(sha(raw),'a887f1ee8bf372f0cc8ecef51f0dfd8fbe7066a30a74433059b73ee90604ce49')
   self.assertEqual(sha(codec.decode(p.findtext('INSTRUMENT_STATE'))),'031d606403fcf2599219f294df111a89baf1b127b46823acd8bc154f11f188ec')
   self.assertEqual(p.get('name'),'肯萨');self.assertEqual(p.get('instrumentKey'),'kontakt-kensa')
   self.assertEqual([(E.fromstring(e.findtext('DESCRIPTION')).get('name'),e.get('bypassed')) for e in p.findall('SERIAL_EFFECT')],[('KeySpace','0'),('Pro-R 2','1')])

 def test_resources_are_deployed_to_managed_c_drive_without_uninstall_delete(self):
  iss=(R/'installer/FengYin.iss').read_text(encoding='utf-8');self.assertIn('DestDir: "C:\\fengyin\\SF2"; Flags: ignoreversion uninsneveruninstall',iss)
  self.assertIn("prepare-sf2-resources.ps1",(R/'scripts/build-windows.ps1').read_text(encoding='utf-8'))

if __name__=='__main__':unittest.main()
