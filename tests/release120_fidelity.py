from pathlib import Path
"""Reverse only the approved display-name change for historical package comparisons."""
import hashlib
import io
import json
import zipfile
from xml.etree import ElementTree

# Historical checks undo only the two representations of the 1.4.1 switch.
MANUAL_GLIDE = {
    "84ca25338f87657b2c18a650f9228a413768856dc1cbf13621e58c8ed4c1fce2": [
        "7a594b4d92a5a113beff513b2a9adfd7343e92a460176012eb3175dd54c109f9",
        "db88d5e57fbfd110fedf37e778b1481df8078249f7edf917946ce8c33bdfa4ab"
    ],
    "23bf93a65a0d55a6f6c51d52a6f3e74eacd7dccb1a623fdcbc8c1a9da982b333": [
        "76ab7d8a21b8b9817ae65462d6b8db19f8dd718b7aec52747cce55a335561131",
        "974570c9434fdf8d6851f8f42ebc05116d770a7f4372862290270f139540f260"
    ],
    "2e0c4a83fd543c9a8544ade6363cd82b0319a2e4547c4439988cb3f646b62eb7": [
        "a3ea229ddc34be46e8915e3e492e14b6ca50bfcd6feff5125fd17f2b6a79c88b",
        "c1b7a95e53fedafe22e63cf3c41d5fc3f72c11e5f2cf03f6400b8744a4c26ab7"
    ],
    "dbdbc8f4c8db4e81b5b087347a30510ba7669f109f4bf0d023eb46f3e34a96fb": [
        "863d70856bc3505f71c5f3c55485abcd11f8110c1a5e1c99b2bd99e1cb91d7ee",
        "bf1c833875e43c3e7f852443dc201facf6d58bbf8e4caad1548f44454f9aabe5"
    ],
    "a87e97c8d54d957c083f0bac31f2941ef33394f00f88075e9c049baadcbc8e4f": [
        "f69a8b0b447a06fc933f5c73c6ab38ec5c5d1a63981278d91eb9909c09bce8ae",
        "dc8f83396a544f52d16e2f9934673b0541ab249be00213732e49eab8615cdc4b"
    ],
    "f75275b519a6f48cb1c42e10308a355dc3eca5ab2827003d9c0c7309566bd7f8": [
        "7357907072351a271190da93c505a63ca92180e0b8b98f826f2f79feb6bcf3d3",
        "0a9afa7a65f590fffa7e7d2f7febf80c19a8c67c1e4082fb8c50eaa97b49627d"
    ],
    "9807b28a91edc2977164c588dcaef381a546d4d406f4753d7d91c27a3c21d54f": [
        "fe584e694d08aa4a8ae3d09bd4396ecb4603280f30c027bfac60db0d68efb12d",
        "127ffb6e7e31a913557db3a18db67283576ebd03eccd017a81122df7c8b9e147"
    ],
    "bf7376de6719cd2419e97d6d3d860b6001d60498a2a781b6801d25b022e8bdaa": [
        "266128e6cb73a8856ea91b7f1f43c1101e260859c6df977979d60230497a6da7",
        "aec12f04f6e38f85781deee077dd8088a05701d02e24f77cfa6940faab0c98ae"
    ],
    "e2be3093bce95d1ed80fae1ad2b5561f7733ec7d0be9eeb3c788c154fb1405d2": [
        "2bf7500de14e7451c789eaddbc6fcd4e97b37bb99d81ce40755fe8a1e644c9ed",
        "fedee60022c09ccfcd96af1df5b5ad8b09207bfd28438d576aa14054d2d92693"
    ],
    "ab13ff0e732fc843b3c551a51087dfec32cd95b91d8149b4e167b6c5cdf94534": [
        "8e4cdcb8bc71ceb83087dbe17fd14323599ec8cf28396afd60ef59d3833facb3",
        "866c362d5979ee260ee752dca67fa310dd28b117dd42826071a674da5bc6c19e"
    ],
    "e44995392c7b1a1c24efda9ad145c0cab8d94abd9b47e772fa9aa24678b71a95": [
        "4c2dc391784a3467821142db25b07545675cda6b9e5c4f467f5b81d5265f6071",
        "a3d9856cbf3820b50325e62e22db6ce882c96c65d3dd54595020b1a2a050d804"
    ]
}

def before_glide(xml):
    import importlib.util
    from pathlib import Path
    spec = importlib.util.spec_from_file_location('glide_codec', Path(__file__).resolve().parents[1]/'scripts/apply_swam_gain_curve_119.py')
    codec = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(codec)
    state = ElementTree.fromstring(xml).findtext('PRESET/INSTRUMENT_STATE')
    outer = codec.decode(state)
    component = ElementTree.fromstring(codec.xml_bytes(outer)).findtext('IComponent')
    body = codec.decode(component)
    assert body.count(b'portamentoCtrl" value="1.0"') == 1
    old = body.replace(b'portamentoCtrl" value="1.0"',b'portamentoCtrl" value="0.0"')
    restored = codec.encode(outer.replace(component.encode(),codec.encode(old).encode()))
    assert xml.count(b'portamentocontrol" value="1.0"') == 1
    return xml.replace(state.encode(),restored.encode()).replace(b'portamentocontrol" value="1.0"',b'portamentocontrol" value="0.0"')

def historical_xml(source):
    xml = source.read('tone.xml')
    if b'portamentocontrol" value="1.0"' in xml and hashlib.sha256(Path(source.filename).read_bytes()).hexdigest() in MANUAL_GLIDE:
        return before_glide(xml)
    return xml

def legacy_sha(data):
    digest = lambda b: hashlib.sha256(b).hexdigest()
    with zipfile.ZipFile(io.BytesIO(data)) as source:
        xml = source.read('tone.xml')
        if digest(data) in MANUAL_GLIDE:
            prior, prior_xml = MANUAL_GLIDE[digest(data)]
            assert digest(before_glide(xml)) == prior_xml
            return prior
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

# Explicitly map reviewed 1.4.3 replacements to their preserved historical files.
from pathlib import Path
REVISED_143 = json.loads(Path(__file__).with_name("release143.json").read_text(encoding="utf-8"))
def original_asset(asset):
    return next((old for old, change in REVISED_143.items() if change['asset']==asset), asset)
