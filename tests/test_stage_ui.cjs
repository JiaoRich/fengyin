const {chromium}=require('playwright'),assert=require('node:assert/strict'),path=require('node:path'),{pathToFileURL}=require('node:url');
(async()=>{
 const executable=process.env.CHROME_PATH || '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome';
 const browser=await chromium.launch({headless:true,executablePath:executable});const errors=[];
 try{
 const page=await browser.newPage({viewport:{width:1280,height:720},hasTouch:true});
 page.on('pageerror',e=>errors.push(e.message));
 await page.addInitScript(()=>{
  localStorage.setItem('fy-guide-seen','yes');window.listeners={};window.events=[];
  window.__JUCE__={backend:{addEventListener(k,f){const last=window.listeners[k];window.listeners[k]=v=>{last?.(v);f(v);};},emitEvent(k,v){
   window.events.push([k,v]);if(k==='stageStoreRead')queueMicrotask(()=>window.listeners.stageStored(JSON.parse(localStorage.getItem('stage-fixture')||'null')));
   if(k==='stageStoreWrite')localStorage.setItem('stage-fixture',JSON.stringify(v));
   if(k==='stageGroup')queueMicrotask(()=>window.listeners.stageResult({id:JSON.parse(localStorage.getItem('stage-fixture')).plans[0].id,group:v.group,ok:true}));
   if(['setPerformanceReverb','setMasterVolume','setVideoVolume'].includes(k))localStorage.setItem(k,String(v.value));
   if(k==='stageLoad')queueMicrotask(()=>window.listeners.stageResult({id:v.plan.id,group:v.group,ok:true}));
   if(k==='setCompactMode')queueMicrotask(()=>window.listeners.windowModeChanged(v.compact));
  }}};
 });
 await page.goto(pathToFileURL(path.resolve('prototype/index.html')).href);
 const play=page.locator('[data-page=play]'),library=page.locator('[data-page=sounds]');
 async function setup(overrides={}){await page.evaluate(overrides=>window.listeners.backendState({activated:true,featuresUnlocked:true,pluginLoaded:false,
  globalReverb:Number(localStorage.getItem('setPerformanceReverb')??0.2),
  masterVolume:Number(localStorage.getItem('setMasterVolume')??0.9),
  videoVolume:Number(localStorage.getItem('setVideoVolume')??0.72),...overrides,
  publishedTones:Object.entries(window.FENGYIN_TONE_MEDIA).map(([id,info])=>({id,name:info.name,instrumentKey:id,kind:'package'})),presets:[],instruments:[]}),overrides);}
 await setup();
 for(const theme of ['mountain','dunhuang','midnight','rain','begonia']){
  await page.locator('#theme-button').click();
  await page.locator(`#theme-choice-menu [data-theme="${theme}"]`).click();
  const themeRect=await page.locator('#theme-button').boundingBox(), statusRect=await page.locator('.sidebar-status').boundingBox();
  assert(Math.abs(themeRect.width-statusRect.width)<1);
  assert(Math.abs(themeRect.y+themeRect.height+8-statusRect.y)<1);
  await page.locator('#record').click();
  assert.equal(await page.locator('#record').getAttribute('data-record-state'),'menu');
  await page.locator('[data-record-kind=audio]').click();
  assert.equal(await page.locator('#record').getAttribute('data-record-state'),'preparing');
  await page.locator('#record').click();
  assert(await page.evaluate(()=>window.events.some(([k])=>k==='cancelRecordingPreparation')));
  await setup({recording:true});
  assert.equal(await page.locator('#record').getAttribute('data-record-state'),'recording');
  await setup({recordingSaving:true});
  assert(await page.locator('#record').isDisabled());
  await setup();
  const values=await page.evaluate(()=>{
   const active=document.querySelector('#stage-modes [aria-pressed=true]');
   return [document.body.dataset.theme,getComputedStyle(active).backgroundColor,getComputedStyle(document.querySelector('.sidebar')).backgroundImage];
  });
  assert.equal(values[0],theme);assert(values[2].includes('gradient'));assert.notEqual(values[1],'rgba(0, 0, 0, 0)');
 }
 assert.equal(await page.locator('#performance-reverb').inputValue(),'20');
 await page.locator('#performance-reverb').fill('0');
 await page.locator('#master-volume').fill('64');
 await page.locator('#video-volume').evaluate(el=>{
  el.value='53.2';el.dispatchEvent(new Event('input'));el.dispatchEvent(new Event('change'));
 });
 await page.locator('[data-mode=show]').click();
 await page.evaluate(()=>window.fengyinVoice.say('STAGE_GROUP_01',{tone:true,force:true}));
 assert(await page.evaluate(()=>!window.events.some(([k,v])=>k==='playVoice' && v.id==='STAGE_GROUP_01')));
 assert(await page.locator('#page-plans').isVisible());await page.locator('#stage-new').click();
 const dialog=page.locator('#stage-editor');
 assert(await page.locator('[data-done]').isDisabled());
 await page.locator('[data-exit]').click();
 assert(await dialog.isHidden());assert.equal(await page.locator('.stage-plan-card').count(),0);
 await page.locator('#stage-new').click();
 assert(await dialog.isVisible());assert.equal(await page.locator('#stage-name').inputValue(),'演出方案1');
 await page.locator('[data-layer="0"] [data-field=tone]').selectOption('builtin:sf2-accordion');
 await page.locator('[data-add-layer="1"]').click();await page.locator('[data-layer="1"] [data-field=tone]').selectOption('builtin:sf2-harmonica');
 assert.equal(await page.locator('[data-layer="1"] [data-field=gain]').inputValue(),'100');
 await page.locator('[data-layer="1"] [data-field=octave]').selectOption('12');
 await page.locator('[data-add-layer="2"]').click();await page.locator('[data-layer="2"] [data-field=tone]').selectOption('builtin:sf2-trombone');
 await page.locator('[data-layer="2"] [data-field=delay]').fill('32');
 for(const [width,height] of [[1120,700],[1280,720],[1440,900]]){
  await page.setViewportSize({width,height});const bounds=await dialog.evaluate(d=>[d.scrollHeight,d.clientHeight,...Array.from(d.querySelectorAll('select,input,button')).map(n=>n.getBoundingClientRect().bottom)]);
  assert(bounds[0]<=bounds[1]+1 && Math.max(...bounds.slice(2))<=height+1,JSON.stringify(bounds));
 }
 await page.locator('[data-add-group]').click();
 await page.locator('[data-layer="0"] [data-field=tone]').selectOption('builtin:sf2-ocarina');
 for(let i=2;i<16;i++)await page.locator('[data-add-group]').click();
 const slots=await page.locator('.stage-group-slot').evaluateAll(ns=>ns.map(n=>n.getBoundingClientRect().top));
 assert.equal(slots.length,16);assert.equal(slots[0],slots[7]);assert(slots[8]>slots[7]);assert.equal(slots[8],slots[15]);
 assert.equal(await page.locator('[data-add-group]').count(),0);
 await page.locator('[data-remove-group="15"]').click();
 await page.locator('[data-rename]').click();await page.locator('#stage-name').fill('晚场');
 await page.locator('[data-done]').click();assert.equal(await page.locator('#stage-list .stage-plan-card').count(),1);
 await page.locator('[data-load]').click();
 await page.locator('[data-edit]').click();
 await page.locator('[data-rename]').click();await page.locator('#stage-name').fill('放弃的名字');
 await page.locator('[data-layer="0"] [data-field=tone]').selectOption('builtin:sf2-ocarina');
 await page.locator('[data-exit]').click();await page.locator('#stage-delete [data-confirm]').click();
 assert(await dialog.isHidden());assert.equal(await page.locator('[data-load] strong').textContent(),'晚场');
 assert.equal(await page.evaluate(()=>JSON.parse(localStorage.getItem('stage-fixture')).plans[0].groups[0].layers[0].tone),'builtin:sf2-accordion');
 await page.selectOption('#stage-switch','keyboard');
 await page.locator('.stage-switches button').last().click();await page.keyboard.press('F8');
 await play.click();await page.keyboard.press('F8');
 assert(await page.evaluate(()=>window.events.some(([event,v])=>event==='stageStep' && v.direction===1)));
 assert(await page.locator('#choose-video').isVisible());
 assert.equal(await page.locator('#stage-aux-bubbles figure').count(),2);assert(await page.locator('#favorite-next').isHidden());await library.click();await page.selectOption('#stage-switch','manual');await play.click();await page.locator('#favorite-next').click();await page.waitForFunction(()=>document.querySelector('#sound-name').textContent.includes('陶笛'));
 await page.locator('[data-mode=compact]').click();await page.locator('[data-tab=plans]').click();assert(await page.locator('#compact-tones [data-stage-plan]').isVisible());
 assert.equal(await page.locator('#compact-tones [data-edit]').count(),0);await page.locator('[data-mode=show]').click();await library.click();
 await page.locator('[data-mode=normal]').click();
 assert(await page.locator('#page-play').isVisible());
 assert.equal(await page.locator('#stage-aux-bubbles figure').count(),0);
 assert.equal(await page.locator('#favorite-next').getAttribute('aria-label'),'下一个收藏音色');
 assert.equal(await page.locator('#master-volume').inputValue(),'64');
 assert(await page.evaluate(()=>window.events.some(([event])=>event==='stageLeave')));
 await page.locator('[data-mode=show]').click();
 await page.locator('#stage-new').click();assert.equal(await page.locator('#stage-name').inputValue(),'演出方案2');await page.locator('[data-layer="0"] [data-field=tone]').selectOption('builtin:sf2-ocarina');
 await page.locator('[data-add-group]').click();await page.locator('[data-done]').click();
 assert.equal(await page.evaluate(()=>JSON.parse(localStorage.getItem('stage-fixture')).plans.at(-1).groups.length),1);
 await page.reload();await setup();
 assert.equal(await page.locator('#performance-reverb').inputValue(),'0');
 assert.equal(await page.locator('#master-volume').inputValue(),'64');
 assert.equal(await page.locator('#video-volume').inputValue(),'53.2');
 await page.locator('[data-mode=show]').click();assert.equal(await page.locator('.stage-plan-card').count(),2);
 await page.locator('.stage-plan-card').last().locator('[data-delete]').click();await page.locator('[data-confirm]').click();assert.equal(await page.locator('.stage-plan-card').count(),1);
 await page.locator('[data-page=settings]').click();assert(await page.locator('#page-settings').isVisible());
 await page.locator('[data-page=wind]').click();assert(await page.locator('#page-wind').isVisible());
 await page.locator('[data-mode=normal]').click();await library.click();
 const cards=page.locator('#preset-grid [data-card-key]');
 const initial=await cards.evaluateAll(elements=>elements.map(el=>el.dataset.cardKey));
 const source=cards.nth(1), originalName=await source.locator('h3').textContent(), grip=await source.locator('.card-drag-handle').boundingBox(), normal=await source.boundingBox();
 await page.mouse.move(grip.x+grip.width/2,grip.y+grip.height/2);
 await page.mouse.down();await page.mouse.move(grip.x+grip.width/2+35,grip.y+grip.height/2+15,{steps:8});
 const ghost=page.locator('.tone-drag-ghost'), magnified=await ghost.boundingBox();
 assert(Math.abs(magnified.width-normal.width*1.2)<1,JSON.stringify({magnified,normal}));
 assert(Math.abs(magnified.height-normal.height*1.2)<1,JSON.stringify({magnified,normal}));
 assert.equal(await ghost.evaluate(el=>getComputedStyle(el).opacity),'1');
 assert.equal(await ghost.locator('h3').textContent(),originalName);
 await page.evaluate(()=>window.dispatchEvent(new Event('blur')));await page.mouse.up();
 assert.deepEqual(await cards.evaluateAll(elements=>elements.map(el=>el.dataset.cardKey)),initial);
 const cdp=await page.context().newCDPSession(page);
 const dragGrip=await cards.nth(0).locator('.card-drag-handle').boundingBox(),target=await cards.nth(2).boundingBox();
 await cdp.send('Input.dispatchTouchEvent',{type:'touchStart',touchPoints:[{x:dragGrip.x+dragGrip.width/2,y:dragGrip.y+dragGrip.height/2}]});
 await cdp.send('Input.dispatchTouchEvent',{type:'touchMove',touchPoints:[{x:target.x+target.width/2,y:target.y+target.height/2}]});
 await ghost.waitFor({state:'visible'});
 await cdp.send('Input.dispatchTouchEvent',{type:'touchEnd',touchPoints:[]});
 await ghost.waitFor({state:'detached'});
 assert.notDeepEqual(await cards.evaluateAll(elements=>elements.map(el=>el.dataset.cardKey)),initial);
 assert.deepEqual(errors,[]);console.log('Stage product UI creation, layers, per-layer controls, viewport, shared player, cyclic navigation, compact, reload and deletion passed.');
 }finally{await browser.close();}
})().catch(e=>{console.error(e);process.exit(1);});
