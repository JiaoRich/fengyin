"""Reverse only the approved display-name change for historical package comparisons."""
import hashlib
import io
import json
import zipfile
from xml.etree import ElementTree

def legacy_sha(data):
    digest = lambda b: hashlib.sha256(b).hexdigest()
    with zipfile.ZipFile(io.BytesIO(data)) as source:
        xml = source.read('tone.xml')
        item = ElementTree.fromstring(xml).find('PRESET')
        if not item.get('id','').startswith('dj-source-') or item.get('name','').startswith('#'):
            return digest(data)
        name = item.get('name')
        manifest = json.loads(source.read('manifest.json'))
        assert manifest['style'] == name
        entry = next(e for e in manifest['files'] if e['path']=='tone.xml')
        assert entry['sha256']==digest(xml) and entry['bytes']==len(xml)
        old = (' name="'+name+'"').encode()
        assert xml.count(old)==1
        xml = xml.replace(old,(' name="#'+name+'"').encode())
        contents={'tone.xml':xml,'manifest.json':(json.dumps(manifest,ensure_ascii=False,indent=2)+'\n').encode()}
        from pathlib import Path
        record=json.loads(Path(__file__).with_name('release120_names.json').read_text())[item.get('id')]
        assert digest(xml)==record['previousXml'] and digest(data)==record['current']
        return record['previous']

def release_order(rows):
    family=['sf2-ocarina','kong-qudi-straight','kong-qudi','kong-bangdi','sf2-panflute','kong-nanxiao','kong-dongxiao','sf2-beixiao']
    by_id={row['id']:row for row in rows}
    result=[r for r in rows if r['id'] not in family]
    anchor='sf2-whistle' if 'sf2-whistle' in by_id else 'piccolo'
    at=next(i for i,r in enumerate(result) if r['id']==anchor)+1
    result[at:at]=[by_id[k] for k in family if k in by_id]
    return result
