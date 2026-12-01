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
   if(k==='stageLoad')queueMicrotask(()=>window.listeners.stageResult({id:v.plan.id,group:v.group,ok:true}));
   if(k==='setCompactMode')queueMicrotask(()=>window.listeners.windowModeChanged(v.compact));
  }}};
 });
 await page.goto(pathToFileURL(path.resolve('prototype/index.html')).href);
 const play=page.locator('[data-page=play]'),library=page.locator('[data-page=sounds]');
 async function setup(){await page.evaluate(()=>window.listeners.backendState({activated:true,featuresUnlocked:true,pluginLoaded:false,
  publishedTones:Object.entries(window.FENGYIN_TONE_MEDIA).map(([id,info])=>({id,name:info.name,instrumentKey:id,kind:'package'})),presets:[],instruments:[]}));}
 await setup();
 await library.click();
 const cards=page.locator('#preset-grid [data-card-key]');
 const order=()=>cards.evaluateAll(ns=>ns.map(n=>n.dataset.cardKey));
 const original=await order();
 assert.equal(original.length,69);
 const cdp=await page.context().newCDPSession(page);
 for(const method of ['touch','mouse']){
  const previous=await order();
  const grip=await cards.nth(0).locator('.card-drag-handle').boundingBox(), destination=await cards.nth(2).boundingBox();
  const start={x:grip.x+grip.width/2,y:grip.y+grip.height/2};
  const end={x:destination.x+destination.width/2,y:destination.y+destination.height/2};
  const touch=(type,point)=>cdp.send('Input.dispatchTouchEvent',{type,touchPoints:point?[point]:[]});
  if(method==='touch')await touch('touchStart',start);else{await page.mouse.move(start.x,start.y);await page.mouse.down();}
  for(let i=1;i<=10;i++){
   const point={x:start.x+(end.x-start.x)*i/10,y:start.y+(end.y-start.y)*i/10};
   if(method==='touch')await touch('touchMove',point);else await page.mouse.move(point.x,point.y);
   await page.waitForTimeout(24);
  }
  assert(await page.locator('.tone-drag-slot').count());
  if(method==='touch')await touch('touchEnd');else await page.mouse.up();
  assert.equal((await order())[2],previous[0],method);
  const saved=await order();
  await page.reload();await setup();await library.click();assert.deepEqual(await order(),saved);
 }
 assert.deepEqual(errors,[]);console.log('69 cards: touch and mouse reorder, placeholder and reload passed');
 }finally{await browser.close();}
})().catch(e=>{console.error(e);process.exit(1)});
