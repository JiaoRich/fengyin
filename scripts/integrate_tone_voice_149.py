"""Integrate a verified complete Lingyuyan tone-name recording batch only."""
from pathlib import Path
import hashlib,json,re,shutil,wave

ROOT=Path(__file__).resolve().parents[1]

def spoken_name(name):
    text=name.lstrip('#').rstrip('*').replace('-', '，')
    for short,full in [('次中萨','次中音萨克斯'),('中萨','中音萨克斯'),('高萨','高音萨克斯'),('低萨','上低音萨克斯')]:
        text=text.replace(short,full)
    return text.translate(str.maketrans('123','一二三'))+'。'

def plan():
    rows=json.loads((ROOT/'assets/tone-packages/release-149-audit.json').read_text(encoding='utf-8'))['rows']
    return [(r['id'],'TONE_149_'+r['id'].replace('-','_').upper(),spoken_name(r['name'])) for r in rows]

def integrate(source):
    source=Path(source)
    records=json.loads((source/'manifest.json').read_text(encoding='utf-8'))
    expected={voice:text for _,voice,text in plan()}
    assert len(records)==len(expected)==69
    assert {r['id']:r['text'] for r in records}==expected
    for r in records:
        assert r['voice']=='x6_lingyuyan_pro' and r['settings']['vcn']==r['voice']
        file=source/(r['id']+'.wav')
        assert hashlib.sha256(file.read_bytes()).hexdigest()==r['sha256']
        with wave.open(str(file)) as w:
            assert (w.getnchannels(),w.getsampwidth(),w.getframerate())==(1,2,24000)
            assert .3<w.getnframes()/24000<12 and any(w.readframes(w.getnframes()))
    path=ROOT/'prototype/voice-catalog.js'
    catalog=json.loads(path.read_text(encoding='utf-8').split('=',1)[1].strip().rstrip(';'))
    by_id={r['id']:r for r in catalog['items']}
    for r in records:
        by_id[r['id']]=dict(id=r['id'],text=r['text'],speechText=r['text'],voice=r['voice'],scene='音色播报',group='风吟音色')
        shutil.copy2(source/(r['id']+'.wav'),ROOT/'assets/voice'/(r['id']+'.wav'))
    catalog['items']=list(by_id.values())
    path.write_text('window.FENGYIN_VOICE_CATALOG = '+json.dumps(catalog,ensure_ascii=False,separators=(',',':'))+';\n',encoding='utf-8')
    path=ROOT/'prototype/app.js';text=path.read_text(encoding='utf-8')
    for ident,voice,_ in plan():
        pattern=r'("'+re.escape(ident)+r'"\s*:\s*\{[^}]*"voiceId"\s*:\s*)"[^"]*"'
        text,count=re.subn(pattern,lambda m:m[1]+json.dumps(voice),text,count=1)
        assert count==1,ident
    path.write_text(text,encoding='utf-8')
    (ROOT/'assets/voice/release-149-audit.json').write_text(json.dumps(records,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    print('Verified and integrated all 69 exact-name Lingyuyan recordings. Other prompt audio retained.')

if __name__=='__main__':
    import sys
    if sys.argv[1]=='--plan':
        target=Path(sys.argv[2]);target.parent.mkdir(parents=True,exist_ok=True)
        target.write_text(json.dumps(dict(voice='x6_lingyuyan_pro',prompts=[[v,t] for _,v,t in plan()]),ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    else:integrate(sys.argv[1])
