const {chromium}=require(process.env.PLAYWRIGHT_MODULE || 'playwright');
const assert=require('node:assert/strict');
const {pathToFileURL}=require('node:url');
const path=require('node:path');
(async()=>{
 const b=await chromium.launch({headless:true,executablePath:process.env.CHROME_PATH || '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome'});
 try {
 for(const dpi of [1,2]) {
 const p=await b.newPage({deviceScaleFactor:dpi});const errors=[];p.on('pageerror',e=>errors.push(e.message));
 await p.addInitScript(()=>{localStorage.setItem('fy-guide-seen','yes');window.listeners={};window.sent=[];window.__JUCE__={backend:{addEventListener:(n,f)=>(listeners[n]??=[]).push(f),emitEvent:(n,v)=>sent.push([n,v])}}});
 await p.goto(pathToFileURL(path.resolve('prototype/index.html')).href);
 await p.evaluate(()=>{for(const f of listeners.backendState)f({activated:true,featuresUnlocked:true,
   instruments:[{brand:'kontakt',pluginId:'k'}],publishedTones:[{id:'kontakt-kensa',name:'肯萨',instrumentKey:'kontakt-kensa',kind:'kontakt'},{id:'long',name:'经典爵士次中萨',instrumentKey:'tenor-sax',kind:'package'}],
   presets:[{id:'own',name:'用户自建最长十字音色',published:true,pluginId:'missing'}]});});
 for(const size of [[1920,1080],[1366,768],[1024,600],[800,600],[560,760],[390,760]]) {
  await p.setViewportSize({width:size[0],height:size[1]});
  await p.locator('[data-page="play"]').click();
  const entry=p.locator('.nav-item[data-page=sounds]');
  await entry.hover();await p.waitForTimeout(350);
  assert.equal(await p.locator('#quick-tones').evaluate(e=>e.classList.contains('open')),false,'hover must not open a popup');
  assert.equal(await p.locator('#page-play').evaluate(e=>e.classList.contains('active')),true,'hover must not navigate');
  await entry.click();
  assert.equal(await p.locator('#page-sounds').evaluate(e=>e.classList.contains('active')),true,'ordinary click navigates');
  await p.waitForTimeout(100);
  const bounds=await p.locator('#preset-grid > section').evaluateAll(nodes=>nodes.map(n=>{
   const r=n.getBoundingClientRect(),h=n.querySelector('h3'),t=h.getBoundingClientRect();
   return {height:r.height,clipped:t.bottom>r.bottom+1||t.top<r.top-1,overflow:n.scrollHeight>n.clientHeight+1};
  }));
  assert.equal(bounds.length,3);for(const r of bounds){assert(Math.abs(r.height-62.4)<.1,JSON.stringify({size,dpi,r}));assert(!r.clipped&&!r.overflow,JSON.stringify({size,dpi,r}));}
  if(process.env.FENGYIN_UI_EVIDENCE && dpi===1 && [1366,390].includes(size[0])) {
   await p.screenshot({path:path.join(process.env.FENGYIN_UI_EVIDENCE,'cards-'+size[0]+'.png')});
  }
  console.log('PASS hover off, click navigation, 65% card bounds',size,dpi);
 }
 await p.locator('[data-page="play"]').click();
 assert.equal(await p.locator('#music-tempo>span').textContent(),'颤音速度');
 assert.equal(await p.locator('#music-tempo').getAttribute('aria-label'),'颤音速度');
 for(const mode of [0,1,2]) {
  await p.locator('#music-tempo [data-tempo="'+mode+'"]').click();
  assert.deepEqual(await p.evaluate(()=>sent.filter(x=>x[0]==='setMusicTempo').at(-1)),['setMusicTempo',{mode}]);
 }
 assert.deepEqual(errors,[]);await p.close();
 }
 } finally {await b.close();}
})().catch(e=>{console.error(e);process.exit(1)});
