const {chromium}=require(process.env.PLAYWRIGHT_MODULE||'playwright');
const assert=require('node:assert/strict'),fs=require('node:fs'),path=require('node:path');
const {pathToFileURL}=require('node:url');
const tones=[...fs.readFileSync('native/Source/PublishedToneCatalog.h','utf8').matchAll(/\{ "([^"]+)", "([^"]+)", "([^"]+)", "([^"]+)", PublishedToneKind::(\w+),/g)].map(([,id,name,instrumentKey,styleId,kind])=>({id,name,instrumentKey,styleId,kind:kind.startsWith('sf2')?'sf2':kind.startsWith('kong')?'kong':kind.startsWith('kontakt')?'kontakt':'package'}));
const key='fengyin-tone-favorites-v1',ids=tones.map(t=>'builtin:'+t.id);
(async()=>{
 const browser=await chromium.launch({headless:true,executablePath:process.env.CHROME_PATH||'/Applications/Google Chrome.app/Contents/MacOS/Google Chrome'});
 try{
  const page=await browser.newPage({viewport:{width:1440,height:900}}),errors=[];
  page.on('pageerror',e=>errors.push(e.message));
  await page.addInitScript(()=>{localStorage.setItem('fy-guide-seen','yes');window.listeners={};window.sent=[];window.__JUCE__={backend:{addEventListener(n,f){const old=window.listeners[n];window.listeners[n]=s=>{old?.(s);f(s)}},emitEvent(name,payload){window.sent.push({name,payload})}}};});
  await page.goto(pathToFileURL(path.resolve('prototype/index.html')).href);
  let state={activated:true,featuresUnlocked:true,deviceConnected:false,pluginLoaded:true,activeToneVariantId:ids[0],activePresetName:tones[0].name,pluginName:'Kontakt 8',instrumentKey:'kontakt-kensa',instrumentChineseName:'肯萨',instruments:[{brand:'sf2',pluginId:'sf2'},{brand:'kontakt',pluginId:'kontakt'},{brand:'kong',pluginId:'kong'},...tones.map(t=>({brand:'swam',pluginId:t.id,instrumentKey:t.instrumentKey}))],publishedTones:tones,presets:[]};
  const emit=async(patch={})=>{state={...state,...patch};await page.evaluate(s=>window.listeners.backendState(s),state);};
  const saved=()=>page.evaluate(k=>JSON.parse(localStorage.getItem(k))?.ids||[],key);
  const loads=()=>page.evaluate(()=>window.sent.filter(e=>/^load(Preset|Plugin|PublishedTone)$/.test(e.name)));
  const star=id=>page.locator(`[data-card-key="${id}"] .tone-favorite`);
  const show=()=>page.locator('[data-page="sounds"]').click();
  const play=()=>page.locator('[data-page="play"]').click();
  const loaded=async(id)=>{await page.evaluate(()=>window.listeners.pluginLoadResult({success:true}));await emit({activeToneVariantId:id,activePresetName:tones.find(t=>'builtin:'+t.id===id)?.name||'自建'});};
  await emit();assert.equal(await page.locator('.favorite-add').count(),1);assert.equal(await page.locator('.favorite-slot:not(.empty)').count(),0);
  assert.equal(await page.locator('#favorite-next').isVisible(),false);
  await page.locator('#performance-favorite').click();assert.deepEqual(await saved(),[ids[0]]);assert.equal((await loads()).length,0);
  assert.equal(await page.locator('#favorite-next').isEnabled(),false);
  await show();for(const id of ids.slice(1,20))await star(id).click();assert.equal((await saved()).length,20);
  await star(ids[20]).click();assert.equal((await saved()).length,20);assert.equal(await page.locator('.favorite-add').count(),0);assert.equal((await loads()).length,0);
  const geometry=await page.locator('#favorite-slots').evaluate(e=>({height:e.clientHeight,scroll:e.scrollHeight,width:getComputedStyle(e).scrollbarWidth}));assert(geometry.height<=185&&geometry.scroll>geometry.height);assert.equal(geometry.width,'none');
  await page.locator('#favorite-slots').hover();await page.mouse.wheel(0,280);await page.waitForTimeout(120);
  assert(await page.locator('#favorite-slots').evaluate(e=>e.scrollTop>0));
  await page.locator('#favorite-slots').evaluate(e=>{e.scrollTop=e.scrollHeight;e.dispatchEvent(new Event('scroll'));});await page.waitForTimeout(50);
  assert.equal(await page.locator('#favorite-slots').evaluate(e=>getComputedStyle(e).getPropertyValue('--fade-bottom')),'0px');
  // Cancel current: sound/ID stay loaded and the arrow chooses the next survivor.
  await star(ids[0]).click();assert.deepEqual(await saved(),ids.slice(1,20));assert.equal((await loads()).length,0);
  await play();assert.equal(await page.locator('#favorite-next').isVisible(),true);assert.equal(await page.locator('#performance-favorite').getAttribute('aria-pressed'),'false');
  await page.locator('#favorite-next').click();assert.equal((await loads()).at(-1).payload.id,tones[1].id);
  assert.equal(await page.locator('#favorite-next').isEnabled(),false,'loading cannot enqueue duplicate arrow selections');
  // Failure keeps the cancelled-current anchor, so retry targets the same neighbor.
  await page.evaluate(()=>window.listeners.pluginLoadResult({success:false,message:'测试失败'}));await page.waitForTimeout(30);
  assert.equal(await page.locator('#favorite-next').isEnabled(),true);await page.locator('#favorite-next').click();
  assert.equal((await loads()).at(-1).payload.id,tones[1].id);
  await page.evaluate(()=>window.listeners.pluginLoadResult({success:true}));await page.waitForTimeout(30);
  assert.equal(await page.locator('#favorite-next').isEnabled(),false,'success acknowledgement before committed backend ID must not enable another load against stale selection');
  await emit({activeToneVariantId:ids[1],activePresetName:tones[1].name});
  await page.locator('#favorite-prev').click();assert.equal((await loads()).at(-1).payload.id,tones[19].id);await loaded(ids[19]);
  // Persist/reload does not change the independent drag ordering preference.
  await page.reload();await emit();await show();assert.deepEqual(await saved(),ids.slice(1,20));
  assert.equal(await page.evaluate(()=>localStorage.getItem('fengyin-card-order-swam')),null);
  const storedCurrent=ids[19];
  for(const id of ids.slice(1,19))await star(id).click();assert.deepEqual(await saved(),[storedCurrent]);
  await play();await page.locator('#performance-favorite').click();assert.deepEqual(await saved(),[]);assert.equal(await page.locator('#favorite-next').isVisible(),true);assert.equal(await page.locator('#favorite-next').isEnabled(),false);
  await show();await star(ids[2]).click();await play();assert.equal(await page.locator('#favorite-next').isEnabled(),true);await page.locator('#favorite-next').click();await loaded(ids[2]);assert.equal(await page.locator('#favorite-next').isEnabled(),false);
  // Unavailable/deleted favorites remain removable, without trying a wrong index.
  await emit({publishedTones:tones.filter(t=>t.id!==tones[2].id)});assert.equal(await page.locator('.favorite-slot.unavailable').count(),1);const before=(await loads()).length;
  await page.locator('.favorite-load').click();assert.equal((await loads()).length,before);await page.locator('.favorite-remove').focus();await page.keyboard.press('Enter');assert.deepEqual(await saved(),[]);
  await emit({publishedTones:tones});await show();for(const id of ids.slice(0,8))await star(id).click();await play();
  // Match each actual published ID to its decoded artwork, including all nine
  // SF2 entries which share one engine identity but represent different instruments.
  for(const tone of tones){
   await emit({activeToneVariantId:'builtin:'+tone.id,instrumentKey:tone.instrumentKey,activePresetName:tone.name});
   const picture=await page.locator('#instrument-picture').evaluate(async e=>{await e.decode();return{width:e.naturalWidth,alt:e.alt,source:e.getAttribute('src')}});
   assert(picture.width>100&&picture.alt.includes(tone.name),tone.name+' exact artwork');
  }
  await emit({activeToneVariantId:ids[2],instrumentKey:tones[2].instrumentKey,activePresetName:tones[2].name});
  for(const theme of ['neon','spring','summer','autumn','winter','china-red','gold','minimal']){
   await page.evaluate(t=>{const select=document.querySelector('#theme');select.value=t;select.dispatchEvent(new Event('change',{bubbles:true}));},theme);
   const colors=await page.locator('#performance-favorite').evaluate(e=>({pressed:e.getAttribute('aria-pressed'),color:getComputedStyle(e).color,accent:getComputedStyle(document.body).getPropertyValue('--accent').trim()}));
   assert.equal(colors.pressed,'true');assert(colors.color!=='rgb(255, 255, 0)');
  }
  await page.evaluate(()=>{const select=document.querySelector('#theme');select.value='neon';select.dispatchEvent(new Event('change',{bubbles:true}));});
  const realtime=await page.evaluate(s=>{
   const list=document.querySelector('#favorite-slots'),first=list.firstElementChild;
   const start=performance.now();
   for(let i=0;i<500;i++)window.listeners.backendState({...s,breath:(i%101)/100});
   return{sameRows:first===list.firstElementChild,msPerState:(performance.now()-start)/500};
  },state);
  assert(realtime.sameRows,'breath-only updates must not rebuild the favorites list');
  console.log('Breath-only backend-state updates keep favorite DOM unchanged:',realtime);
  for(const [width,height] of [[1120,700],[1280,720],[1366,768],[1440,900],[1600,1000],[1920,1080]]){
   await page.setViewportSize({width,height});
   const boxes=await page.locator('.sidebar-modules').evaluate(e=>[...e.children].map(n=>{const r=n.getBoundingClientRect();return{top:r.top,bottom:r.bottom}}));
   const a=boxes[1].top-boxes[0].bottom,b=boxes[2].top-boxes[1].bottom;assert(Math.abs(a-b)<2&&a>=19,`${width} sidebar equal gaps ${a}/${b}`);
   assert(boxes[2].bottom<=height,'connection remains in the window');
  }
  if(process.env.FENGYIN_UI_EVIDENCE){fs.mkdirSync(process.env.FENGYIN_UI_EVIDENCE,{recursive:true});await page.setViewportSize({width:1440,height:900});await page.evaluate(()=>document.fonts.ready);await page.waitForTimeout(250);await page.screenshot({path:path.join(process.env.FENGYIN_UI_EVIDENCE,'favorites-play.png'),animations:'disabled'});await show();await page.screenshot({path:path.join(process.env.FENGYIN_UI_EVIDENCE,'favorites-cards.png'),animations:'disabled'});}
  await show();
  await page.locator(`[data-card-key="${ids[0]}"] h3`).click();
  await loaded(ids[0]);
  assert(await page.locator('#page-sounds').evaluate(el=>el.classList.contains('active')), 'Catalogue selection stays on the list after completion');
  assert(await page.locator('.favorite-load').first().evaluate(el=>parseFloat(getComputedStyle(el).fontSize)>=16));
  assert.deepEqual(errors,[]);console.log('Favorites production UI: 20 limit, dense removal, cancelled current/0/1, async failure/retry, cyclic load, unavailable IDs, persistence, scroll fade, six window sizes passed.');
 }finally{await browser.close();}
})().catch(e=>{console.error(e);process.exit(1)});
