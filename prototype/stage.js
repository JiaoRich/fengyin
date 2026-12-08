(function(){
'use strict';
const q=(s,r=document)=>r.querySelector(s), qa=(s,r=document)=>[...r.querySelectorAll(s)];
const esc=escapeHtml, backend=window.__JUCE__?.backend;
const keyNames=['C','降D','D','降E','E','F','升F','G','降A','A','降B','B'];
const octaveOptions=Array.from({length:9},(_,index)=>{
 const octaves=index-4;
 return [octaves*12,octaves>0 ? `+${octaves}` : String(octaves)];
});
const makeLayer=()=>({tone:'',octave:0,gain:100,delay:0});
const makeGroup=()=>({id:crypto.randomUUID(),key:0,layers:[makeLayer()]});
let store={version:1,nextName:1,theme:document.body.dataset.theme,plans:[]}, ready=!backend;
let mode='normal',compactTab='tones',currentId='',currentGroup=0,editGroup=0,loadingId='',timer=0;
let desiredFull='',pedals=[],pedalTarget=0;
const editor=document.createElement('dialog');editor.id='stage-editor';editor.setAttribute('aria-label','编辑演出方案');q('#page-plans').append(editor);
const confirmation=document.createElement('dialog');confirmation.id='stage-delete';document.body.append(confirmation);
const detail=document.createElement('div');detail.id='stage-aux-bubbles';q('#instrument-art').append(detail);
const live=document.createElement('div');live.id='stage-load-state';live.setAttribute('role','status');q('#page-plans .tone-library-heading').append(live);
const planBy=id=>store.plans.find(p=>p.id===id);
let draft=null, originalDraft='', previousPlayback=null, previewActive=false;
const selected=()=>draft;
const chooseOpts=(names,val)=>names.map(([v,t])=>`<option value="${esc(String(v))}" ${String(val)===String(v)?'selected':''}>${esc(t)}</option>`).join('');
function tones(){
 const built=Object.entries(window.FENGYIN_TONE_MEDIA||{}).map(([k,v])=>['builtin:'+k,v.name]);
 const user=savedPresets.filter(p=>p.published&&!p.studioDraft).map(p=>['custom:'+p.id,p.name]);
 return built.concat(user);
}
const nameOf=id=>tones().find(([i])=>i===id)?.[1]||'';
const persist=()=>{if(ready)nativeEvent('stageStoreWrite',store);};
function renderList(){
 const list=q('#stage-list');list.replaceChildren();
 for(const p of store.plans){
  const card=document.createElement('article');card.className='instrument-preset-card compact stage-plan-card';card.dataset.id=p.id;
  card.classList.toggle('active',p.id===currentId);card.tabIndex=0;card.setAttribute('role','group');
  card.innerHTML=`<button class="stage-select" data-load aria-pressed="${p.id===currentId}" aria-label="加载${esc(p.name)}"><strong>${esc(p.name)}</strong></button><button data-grip aria-label="拖动排序" title="拖动排序">⠿</button><div class="stage-card-tools"><button data-edit>编辑</button><button data-delete>删除</button></div>`;
  const status=document.createElement('small');
  status.setAttribute('role','status');
  status.textContent=loadingId===p.id?'正在加载…':currentId===p.id?'已加载，可以开始演奏':'加载';
  q('[data-load]',card).append(status);
  q('[data-load]',card).onclick=()=>load(p,0);q('[data-edit]',card).onclick=()=>openEditor(p);q('[data-delete]',card).onclick=()=>confirmDelete(p);
  const grip=q('[data-grip]',card);
  grip.onpointerdown=e=>{
   if(e.button!==0)return;e.preventDefault();grip.setPointerCapture(e.pointerId);
   const from=p.id;let target='',over;
   const move=ev=>{over?.classList.remove('drop-target');over=document.elementFromPoint(ev.clientX,ev.clientY)?.closest('.stage-plan-card');target=over?.dataset.id;over?.classList.add('drop-target');};
   const end=ev=>{grip.onpointermove=grip.onpointerup=grip.onpointercancel=null;over?.classList.remove('drop-target');
    if(ev.type==='pointerup' && target && from!==target){const at=store.plans.findIndex(x=>x.id===target);
     store.plans.splice(store.plans.indexOf(p),1);store.plans.splice(at,0,p);persist();renderList();compactList();}};
   grip.onpointermove=move;grip.onpointerup=end;grip.onpointercancel=end;
  };
  list.append(card);
 }
 q('#stage-new').disabled=!ready;
}
function confirmDelete(plan){
 confirmation.innerHTML=`<h2>删除「${esc(plan.name)}」？</h2><div><button data-cancel>取消</button><button data-confirm>删除</button></div>`;
 q('[data-cancel]',confirmation).onclick=()=>confirmation.close();
 q('[data-confirm]',confirmation).onclick=()=>{
  if(plan.id===currentId||plan.id===loadingId){nativeEvent('stageLeave');currentId=loadingId='';refreshPlayer();}
  store.plans=store.plans.filter(p=>p.id!==plan.id);persist();confirmation.close();renderList();compactList();
 };confirmation.showModal();
}
function addPlan(){
 if(!ready)return;
 let number=store.nextName, name;
 do{name='演出方案'+number++;}while(store.plans.some(p=>p.name===name));
 openEditor({id:crypto.randomUUID(),name,defaultName:name,groups:[makeGroup()],volume:90,reverb:20,switchMode:'channel'});
}
function load(p,group,preview=false){
 clearTimeout(timer);
 if(!p || !p.groups[group]?.layers[0]?.tone){
  if(preview && previewActive){
   nativeEvent('stageLeave');currentId=loadingId='';refreshPlayer();
  }
  return;
 }
 const complete=g=>g.layers[0]?.tone;
 if(!preview && !p.groups.every(complete)){toast('请先为每个音色组选择主音色');return;}
 // A newly added empty slot is a draft and has no audio voice.
 const groups=p.groups.map(g=>({...g,layers:g.layers.filter(l=>l.tone)}));
 const partial=preview;
 const audible={...p,switchMode:store.controlMode||'channel',groups:partial?[groups[group]]:groups};
 if(partial)audible.id=p.id+'@'+group;
 if(preview)previewActive=true;
 else{loadingId=p.id;renderList();live.textContent='正在加载…';}
 if(editor.open)q('[data-status]',editor).textContent='正在加载…';
 nativeEvent('stageLoad',{plan:audible,group:partial?0:group});
}
function changed(rebuild=true){
 const p=selected();if(!p)return;
 q('[data-done]',editor).disabled=!p.groups.some(g=>g.layers[0]?.tone);
 if(!rebuild)return;
 clearTimeout(timer);
 const g=editGroup;
 timer=setTimeout(()=>load(p,g,true),160);
}
function closeEditor(){
 clearTimeout(timer);
 draft=null;
 editor.close();
 q('#page-plans').classList.remove('editing');
 q('#page-title').textContent='演出方案';
 renderList();compactList();updateVideoPresentation();
}
function finishEditor(){
 const p=selected();
 const groups=p.groups.filter(g=>g.layers[0]?.tone).map(g=>({...g,layers:g.layers.filter(l=>l.tone)}));
 if(!groups.length)return;
 const full={...p,groups,name:p.name.trim()||p.defaultName||'演出方案'};
 const index=store.plans.findIndex(item=>item.id===p.id);
 if(index<0){
  store.plans.push(full);
  store.nextName=Math.max(store.nextName,Number(p.defaultName.slice('演出方案'.length))+1);
 }else store.plans[index]=full;
 const selectedGroup=Math.max(0,groups.findIndex(g=>g.id===p.groups[editGroup].id));
 previousPlayback=null;previewActive=false;
 persist();closeEditor();load(full,selectedGroup);
}
function cancelEditor(){
 const restore=previousPlayback;
 const needsRestore=previewActive||restore?.interrupted;
 if(needsRestore){nativeEvent('stageLeave');currentId=loadingId='';refreshPlayer();}
 previousPlayback=null;previewActive=false;closeEditor();
 if(needsRestore && restore?.plan)load(restore.plan,restore.group);
}
function requestCancelEditor(afterDiscard){
 if(!editor.open)return true;
 if(JSON.stringify(draft)===originalDraft){cancelEditor();return true;}
 confirmation.innerHTML='<h2>放弃这次修改？</h2><div><button data-cancel>继续编辑</button><button data-confirm>放弃</button></div>';
 q('[data-cancel]',confirmation).onclick=()=>confirmation.close();
 q('[data-confirm]',confirmation).onclick=()=>{confirmation.close();cancelEditor();if(typeof afterDiscard==='function')afterDiscard();};
 if(!confirmation.open)confirmation.showModal();
 return false;
}
function openEditor(p){
 previousPlayback={plan:planBy(currentId)||planBy(loadingId),group:currentId?currentGroup:0,interrupted:!!loadingId};
 if(loadingId){nativeEvent('stageLeave');currentId=loadingId='';}
 draft=structuredClone(p);originalDraft=JSON.stringify(draft);
 editGroup=p.id===currentId?Math.min(currentGroup,p.groups.length-1):0;
 hideNativeVideoViewport();editor.show();q('#page-plans').classList.add('editing');q('#page-title').textContent='编辑演出方案';
 drawEditor();if(p.groups[editGroup].layers[0].tone)load(draft,editGroup,true);
}
editor.addEventListener('cancel',event=>{event.preventDefault();requestCancelEditor();});
function removeGroup(index){
 const p=selected();if(!p)return;
 p.groups.splice(index,1);if(!p.groups.length)p.groups.push(makeGroup());
 editGroup=Math.max(0,Math.min(editGroup-(index<editGroup?1:0),p.groups.length-1));
 changed(false);drawEditor();load(p,editGroup,true);
}
const iconClose='<span aria-hidden="true">×</span>';
function layerCard(layer,i,g){
 const label=i?'辅助音色'+i:'主音色';
 if(!layer)return `<button type="button" class="stage-add-layer" data-add-layer="${i}"><span aria-hidden="true">＋</span>添加${label}</button>`;
 const rows=chooseOpts([['','选择音色'],...tones()],layer.tone);
 const control=(key,title,choices,value)=>`<label>${title}<select data-field="${key}">${chooseOpts(choices,value)}</select></label>`;
 const trim=(key,label,unit,max,value)=>`<label class="stage-fader">${label}<output>${value}${unit}</output><input data-field="${key}" data-unit="${unit}" type="range" min="0" max="${max}" value="${value}"></label>`;
 return `<section class="stage-layer" data-layer="${i}"><header><h3>${label}</h3>${i?`<button data-remove="${i}" aria-label="删除${label}">${iconClose}</button>`:''}</header>
 <label>音色<select data-field="tone" aria-label="${label}">${rows}</select></label>${!i?control('key','演奏调',keyNames.map((t,k)=>[k,t+'调']),g.key):''}${control('octave','八度',octaveOptions,layer.octave??0)}${i?trim('gain','相对音量','%',100,layer.gain)+trim('delay','延迟',' ms',50,layer.delay):''}</section>`;
}
function pedalRow(p){
 if(p.switchMode!=='pedal')return '';
 return `<label>设备 <select id="stage-pedal-device" aria-label="MIDI脚踏设备">${chooseOpts([['','选择 MIDI 脚踏'],...pedals.map(d=>[d.id,d.name])],store.pedal||'')}</select></label>`+(store.pedal?`<label>关联按键 <button data-learn="-1">${pedalTarget===-1?'请踩下脚踏':'上一组'}</button><button data-learn="1">${pedalTarget===1?'请踩下脚踏':'下一组'}</button></label>`:'');
}
function drawEditor(){
 const p=selected();if(!p)return;const g=p.groups[editGroup];const scroll=q('.stage-groups',editor)?.scrollLeft||0;
 editor.innerHTML=`<div class="stage-edit-shell"><header class="stage-edit-head"><input id="stage-name" readonly tabindex="-1" maxlength="32" aria-label="演出方案名称" value="${esc(p.name)}"><button type="button" data-rename aria-label="修改方案名称">✎</button><span data-status role="status"></span><button data-exit>取消</button><button data-done ${p.groups.some(group=>group.layers[0]?.tone)?'':'disabled'}>完成</button></header>
 <div class="stage-groups" role="tablist">${p.groups.map((_,i)=>`<div class="stage-group-slot"><button role="tab" aria-selected="${i===editGroup}" data-group="${i}">音色组${i+1}</button><button data-remove-group="${i}" aria-label="删除音色组${i+1}">×</button></div>`).join('')}${p.groups.length<16?'<button data-add-group aria-label="添加音色组">＋</button>':''}</div>
 <div class="stage-layers">${g.layers.map((l,i)=>layerCard(l,i,g)).join('')}${g.layers.length<3?layerCard(null,g.layers.length,g):''}</div>
 </div>`;
 q('.stage-groups',editor).scrollLeft=scroll;q('[role=tab][aria-selected=true]',editor)?.scrollIntoView({block:'nearest',inline:'nearest'});
 q('#stage-name',editor).oninput=e=>{p.name=e.target.value;changed(false);};
 q('#stage-name',editor).onblur=e=>{e.target.readOnly=true;};
 q('[data-done]',editor).onclick=finishEditor;
 q('[data-exit]',editor).onclick=()=>requestCancelEditor();
 q('[data-rename]',editor).onclick=()=>{q('#stage-name',editor).readOnly=false;q('#stage-name',editor).focus();q('#stage-name',editor).select();};
 for(const b of qa('[data-remove-group]',editor))b.onclick=()=>removeGroup(+b.dataset.removeGroup);
 for(const btn of qa('[data-group]',editor))btn.onclick=()=>{editGroup=+btn.dataset.group;drawEditor();load(p,editGroup,true);};
 const add=q('[data-add-group]',editor);if(add)add.onclick=()=>{p.groups.push(makeGroup());editGroup=p.groups.length-1;changed(false);drawEditor();load(p,editGroup,true);};
 const aux=q('[data-add-layer]',editor);if(aux)aux.onclick=()=>{g.layers.push(makeLayer());changed(false);drawEditor();q(`[data-layer="${g.layers.length-1}"] select`,editor)?.focus();};
 for(const b of qa('[data-remove]',editor))b.onclick=()=>{g.layers.splice(+b.dataset.remove,1);changed();drawEditor();};
 for(const input of qa('[data-field]',editor))input.oninput=e=>{
  const node=e.target,idx=+node.closest('[data-layer]').dataset.layer,key=node.dataset.field;
  if(key==='key')g.key=+node.value;else g.layers[idx][key]=key==='tone'?node.value:+node.value;
  if(node.type==='range')node.previousElementSibling.textContent=node.value+node.dataset.unit;changed();
 };

}
const switches=document.createElement('footer');switches.className='stage-switches';q('#page-plans').append(switches);
let keyLearn=0;
function switchSettings(){
 const mode=store.controlMode||'channel';
 switches.innerHTML='<label>秒切方式 <select id="stage-switch">'+chooseOpts([['manual','手动切换'],['channel','CH 通道'],['pedal','MIDI 脚踏'],['keyboard','键盘']],mode)+'</select></label>';
 if(mode==='pedal')switches.insertAdjacentHTML('beforeend',pedalRow({switchMode:mode}));
 if(mode==='keyboard')switches.insertAdjacentHTML('beforeend','<span>关联按键</span>');
 if(mode==='keyboard')for(const [dir,label,key] of [[-1,'上一组','prevKey'],[1,'下一组','nextKey']]){
  const button=document.createElement('button');button.textContent=keyLearn===dir?'请按键':label+' · '+({'ArrowLeft':'←','ArrowRight':'→','ArrowUp':'↑','ArrowDown':'↓','Space':'空格'}[store[key]]||store[key]?.replace(/^Key|^Digit/,'')||(dir<0?'←':'→'));button.onclick=()=>{keyLearn=dir;switchSettings()};switches.append(button);
 }
 q('#stage-switch',switches).onchange=e=>{keyLearn=0;store.controlMode=e.target.value;persist();applyControlMode();switchSettings();refreshPlayer()};
 const device=q('#stage-pedal-device',switches);if(device)device.onchange=e=>{store.pedal=e.target.value;pedalTarget=0;persist();applyControlMode();switchSettings()};
 for(const b of qa('[data-learn]',switches))b.onclick=()=>{if(!store.pedal)return toast('请先选择 MIDI 脚踏');pedalTarget=+b.dataset.learn;nativeEvent('stagePedalLearn',{direction:pedalTarget});switchSettings()};
}
function applyControlMode(){
 const mode=store.controlMode||'channel';
 nativeEvent('stageControlMode',{mode});
 nativeEvent('stagePedalSetup',{device:mode==='pedal'?(store.pedal||''):'',prev:store.prev??-1,next:store.next??-1});
 if(mode==='pedal')nativeEvent('stagePedalDevices');
}
document.addEventListener('keydown',e=>{
 if(store.controlMode!=='keyboard'||e.repeat||e.ctrlKey||e.metaKey||e.altKey||e.isComposing)return;
 if(keyLearn&&switches.offsetParent){
  e.preventDefault();if(e.code!=='Escape'){const other=keyLearn<0?(store.nextKey||'ArrowRight'):(store.prevKey||'ArrowLeft');if(other===e.code){toast('两个方向请使用不同按键');return;}store[keyLearn<0?'prevKey':'nextKey']=e.code;persist();}keyLearn=0;switchSettings();return;
 }
 if(!currentId||editor.open||qa('dialog[open],[role=dialog]:not([hidden]):not(.page)').some(el=>el.getClientRects().length)||e.target.closest('input,select,textarea,[contenteditable=true]'))return;
 const dir=e.code===(store.prevKey||'ArrowLeft')?-1:e.code===(store.nextKey||'ArrowRight')?1:0;
 if(dir){e.preventDefault();nativeEvent('stageStep',{direction:dir});}
});
function compactList(){
 const node=q('#compact-tones');if(!node)return;
 let bar=q('h3',node);if(!bar){bar=document.createElement('h3');node.prepend(bar);}
 bar.className='stage-compact-tabs';bar.setAttribute('role','tablist');
 bar.innerHTML=`<button role="tab" data-tab="tones" aria-selected="${compactTab==='tones'}">音色方案</button><button role="tab" data-tab="plans" aria-selected="${compactTab==='plans'}">演出方案</button>`;
 for(const b of qa('[data-tab]',bar))b.onclick=()=>{compactTab=b.dataset.tab;node.scrollTop=0;compactList();};
 for(const b of qa(':scope > [data-tone]',node))b.hidden=compactTab==='plans';
 for(const b of qa(':scope > [data-stage-plan]',node))b.remove();
 if(compactTab==='plans')for(const p of store.plans){
  const b=document.createElement('button');b.dataset.stagePlan=p.id;b.textContent=p.name;b.className=p.id===currentId?'active':'';b.onclick=()=>load(p,0);node.append(b);
 }
}
function controls(){
 for(const b of qa('#stage-modes button'))b.setAttribute('aria-pressed',String(b.dataset.mode===(compactMode?'compact':mode)));
 const play=q('[data-page=play]'),library=q('[data-page=sounds]');
 play.lastChild.textContent=mode==='show'?'开始演出':'开始演奏';library.lastChild.textContent=mode==='show'?'演出方案':'音色方案';
}
function setMode(next){
 if(editor.open&&requestCancelEditor(()=>setMode(next))===false)return;
 if(next==='compact'){nativeEvent('setCompactMode',{compact:true});return;}
 if(next==='normal' && (currentId||loadingId)){
  clearTimeout(timer);nativeEvent('stageLeave');currentId=loadingId='';refreshPlayer();
 }
 mode=next;
 nativeEvent('stageVoiceMode',{muted:next==='show'});
 if(next==='show')window.fengyinVoice?.stop();
 document.body.classList.toggle('show-mode',next==='show');desiredFull=next;controls();
 if(compactMode){nativeEvent('setCompactMode',{compact:false});return;}
 showPage(mode==='show'?'plans':'play');
}
function windowMode(compact){controls();if(!compact && desiredFull){const next=desiredFull;desiredFull='';queueMicrotask(()=>showPage(next==='show'?'plans':'play'));}compactList();}
const mainArtFit={
 "instrument_tenor_trombone.png": [
  1.0,
  -2.69
 ],
 "instrument_bass_trombone.png": [
  1.0,
  -2.69
 ],
 "instrument_flute.png": [
  1.0,
  -1.8
 ],
 "instrument_sf2_whistle.png": [
  1.0,
  -10.77
 ],
 "instrument_sf2_panflute.png": [
  1.0,
  -3.59
 ],
 "instrument_violin.png": [
  0.94,
  -7.18
 ],
 "instrument_cello.png": [
  1.0,
  -2.69
 ],
 "instrument_sf2_accordion.png": [
  1.0,
  -6.29
 ],
 "instrument_kong_erhu.png": [
  0.9,
  -14.37
 ],
 "instrument_kong_banhu.png": [
  1.0,
  -7.18
 ],
 "instrument_kong_hulusi.png": [
  0.7,
  -12.57
 ],
 "instrument_kong_dizi.png": [
  1.0,
  -5.39
 ],
 "instrument_kong_suona.png": [
  1.0,
  -5.39
 ],
 "instrument_kong_liuqin.png": [
  0.94,
  -7.18
 ],
 "instrument_kong_pipa.png": [
  0.97,
  -13.47
 ]
};
function refreshPlayer(){
 const p=planBy(currentId),g=p?.groups[currentGroup];
 const wasStageLoaded=document.body.classList.contains('stage-loaded');
 document.body.classList.toggle('stage-loaded',!!g);
 q('.instrument-heading > div > p').textContent=g?'当前音色组':'当前音色';
 if(!g){
  if(detail.childElementCount)detail.replaceChildren();
  delete detail.dataset.signature;
  if(wasStageLoaded){
   q('#favorite-prev').setAttribute('aria-label','上一个收藏音色');q('#favorite-next').setAttribute('aria-label','下一个收藏音色');
   renderPresets();
  }
  return;
 }
 q('#sound-name').textContent=`音色组${currentGroup+1} · ${nameOf(g.layers[0].tone)}`;
 const media=tones().find(([i])=>i===g.layers[0].tone);
 showInstrumentArtwork('',media?.[1]||'',g.layers[0].tone);
 const file=q('#instrument-picture').getAttribute('src')?.split('/').pop();
 const [scale,offset]=mainArtFit[file]||[1,0];
 detail.parentElement.style.setProperty('--main-size',scale);
 detail.parentElement.style.setProperty('--main-offset',offset+'%');
 const signature=JSON.stringify(g.layers.slice(1).map(layer=>[layer.tone,nameOf(layer.tone)]));
 if(detail.dataset.signature!==signature){
 detail.dataset.signature=signature;detail.replaceChildren();
 for(const [index,layer] of g.layers.slice(1).entries()){
  if(!layer.tone)continue;
  const orb=document.createElement('figure');orb.className='aux-orb aux-orb-'+index;
  const art=window.FENGYIN_TONE_MEDIA[layer.tone.replace(/^builtin:/,'')]?.artwork;
  if(art){const img=new Image();img.src='../assets/instruments/'+art;img.alt='';orb.append(img);}
  const label=document.createElement('figcaption');label.textContent=nameOf(layer.tone);orb.append(label);detail.append(orb);
 }
 }
 for(const [id,d] of [['#favorite-prev',-1],['#favorite-next',1]]){
  const b=q(id);b.hidden=store.controlMode!=='manual';b.disabled=b.hidden||p.groups.length<2;b.setAttribute('aria-label',d<0?'上一个音色组':'下一个音色组');
 }
 q('#performance-favorite').hidden=true;updateTransposeDisplay(g.key);
}
for(const [id,d] of [['#favorite-prev',-1],['#favorite-next',1]])q(id).addEventListener('click',e=>{
 const p=planBy(currentId);if(!p)return;e.stopImmediatePropagation();if(store.controlMode!=='manual')return;const next=(currentGroup+d+p.groups.length)%p.groups.length;
 if(p.groups[next].layers[0]?.tone)nativeEvent('stageGroup',{group:next});
},true);
function groupState(id,index){
 const [base,partial]=String(id||'').split('@');currentId=base;currentGroup=partial===undefined?Number(index)||0:Number(partial);
}
backend?.addEventListener('bendRangeResult',r=>{
 if(!r.ok&&!r.success)return;
 if(!r.stageId)return;
 const [id,previewGroup]=r.stageId.split('@');
 const p=previewGroup===undefined?planBy(id):draft?.id===id?draft:null;
 const group=p?.groups[Number(previewGroup??r.stageGroup)];
 if(group){group.bendSemitones=r.value;if(p!==draft)persist();}
});
backend?.addEventListener('stageProgress',r=>{
 const card=qa('#stage-list .stage-plan-card').find(el=>el.dataset.id===loadingId);
 const label=card?.querySelector('[data-load] small');
 if(label){
  label.textContent='正在加载 '+r.done+' / '+r.total;
  const bar=card.querySelector('progress')||document.createElement('progress');
  bar.max=Math.max(1,r.total);bar.value=r.done;bar.setAttribute('aria-label','加载进度');label.after(bar);
 }
});
backend?.addEventListener('stageResult',r=>{
 live.textContent=r.ok?'':r.message;const field=q('[data-status]',editor);if(field)field.textContent=r.ok?'当前音色组可试听':r.message;
 loadingId='';if(!r.ok){renderList();toast(r.message);return;}
 groupState(r.id,r.group);renderList();compactList();refreshPlayer();
});
backend?.addEventListener('backendState',s=>{
 const prev=currentId,old=currentGroup;
 groupState(s.stageId,s.stageGroup);const p=s.stageId?.includes('@')?(draft?.id===currentId?draft:null):planBy(currentId);
 if(p&&Number.isInteger(s.stageRangeWarning)&&s.stageRangeWarning>=0){
  const idx=s.stageRangeWarning%3,g=p.groups[s.stageId.includes('@')?currentGroup:Math.floor(s.stageRangeWarning/3)];
  if(g?.layers[idx]){g.layers[idx].octave=0;if(p!==draft)persist();if(editor.open)drawEditor();toast(`${idx?'辅助音色'+idx:'主音色'}超出可用音域，八度已恢复到 0`);}
 }
 if(prev!==currentId||old!==currentGroup){renderList();compactList();}
 refreshPlayer();
});
q('#stage-new').onclick=addPlan;
for(const b of qa('#stage-modes button'))b.onclick=()=>setMode(b.dataset.mode);
q('#theme').addEventListener('change',()=>{store.theme=q('#theme').value;persist();});
q('#transpose-grid').addEventListener('click',e=>{
 const b=e.target.closest('[data-key]'),p=planBy(currentId);if(b&&p){p.groups[currentGroup].key=+b.dataset.key;persist();}
});
q('#performance-key').addEventListener('change',e=>{const p=planBy(currentId);if(p){p.groups[currentGroup].key=Number(e.target.value);persist();}});
backend?.addEventListener('stageStored',v=>{
 if(v?.version===1 && Array.isArray(v.plans))store=v;
 ready=true;
 const theme=q('#theme');if([...theme.options].some(o=>o.value===store.theme)){theme.value=store.theme;document.body.dataset.theme=store.theme;updateStaticTheme();updateThemeButton();requestVisualFrame();}
 applyControlMode();switchSettings();
 renderList();compactList();
});
backend?.addEventListener('stagePedals',devices=>{pedals=devices||[];switchSettings();});
backend?.addEventListener('stagePedalResult',r=>{if(!r.ok)toast(r.message);if(r.code>=0 && r.direction){store[r.direction<0?'prev':'next']=r.code;persist();}pedalTarget=0;switchSettings();});
window.stageUi={finishEditor:requestCancelEditor,inShow:()=>mode==='show',title:page=>page==='plans'?'演出方案':page==='play'&&mode==='show'?'开始演出':'',compactList,windowMode};
controls();renderList();compactList();nativeEvent('stageStoreRead');
})();
