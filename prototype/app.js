const $ = (selector) => document.querySelector(selector);
const $$ = (selector) => [...document.querySelectorAll(selector)];
function setTextIfChanged(element, value) {
  if (element && element.textContent !== String(value)) element.textContent = String(value);
}
let backendRefreshTimer=0;
const meterOnlyNativeEvents=new Set(['requestBackendState','webReady','nativeVideoViewport',
  'windowDragRegion','windowAction','syncVideoPlayback','onlineScoreViewport']);
// A new document must not inherit a native video window's stale visibility.
const videoWebSession = `${Date.now()}-${Math.random().toString(36).slice(2)}`;
let nativeViewportFrame=0,nativeViewportLast='',nativeViewportEpoch=0,nativeViewportRevision=0;
let studioUnlocked = false, studioSavedId = '', studioExportAfterSave = false;
let compactMode = false;
let touchWindowGesture = null;
let windowGestureMoveTimer=null;
function flushWindowGestureMove() {
  if(windowGestureMoveTimer!==null)clearTimeout(windowGestureMoveTimer);
  windowGestureMoveTimer=null;
  if(!touchWindowGesture?.delta)return;
  const [x,y]=touchWindowGesture.delta;touchWindowGesture.delta=null;
  nativeEvent('windowAction',{action:`pointer-move:${x}:${y}`});
}
function beginTouchWindowGesture(e, action) {
  if (e.isPrimary === false || touchWindowGesture) return true;
  // Mouse movement belongs to the native desktop, not WebView IPC. A moving
  // WebView must not own mouse capture or feed CSS screen deltas back to itself.
  if(e.pointerType==='mouse') {
    nativeEvent('windowAction',{action});
    return true;
  }
  touchWindowGesture = {id:e.pointerId,x:e.screenX,y:e.screenY,target:e.currentTarget};
  try { e.currentTarget.setPointerCapture(e.pointerId); }
  catch { touchWindowGesture=null; return true; }
  nativeEvent('windowAction',{action:`pointer-begin:${action}`});
  return true;
}
document.addEventListener('pointermove',e=>{
  if (!touchWindowGesture || e.pointerId!==touchWindowGesture.id) return;
  e.preventDefault();
  touchWindowGesture.delta=[Math.round(e.screenX-touchWindowGesture.x),Math.round(e.screenY-touchWindowGesture.y)];
  if(windowGestureMoveTimer===null)windowGestureMoveTimer=setTimeout(flushWindowGestureMove,1000/60);
},{passive:false});
for(const event of ['pointerup','pointercancel','lostpointercapture']) window.addEventListener(event,e=>{
  if (!touchWindowGesture || e.pointerId!==touchWindowGesture.id) return;
  if(event==='pointerup')flushWindowGestureMove();
  cancelWindowGesture();
},true);
function cancelWindowGesture() {
  const gesture=touchWindowGesture;
  if(!gesture)return;
  if(windowGestureMoveTimer!==null)clearTimeout(windowGestureMoveTimer);
  windowGestureMoveTimer=null;
  touchWindowGesture=null;
  if(gesture.target.hasPointerCapture?.(gesture.id))gesture.target.releasePointerCapture(gesture.id);
  nativeEvent('windowAction',{action:'pointer-end'});
}
window.addEventListener('blur',cancelWindowGesture);
document.addEventListener('visibilitychange',()=>{if(document.hidden)cancelWindowGesture();});
// Keep page scale fixed, not window size. Ordinary one-finger scrolling and
// sliders remain usable; compact resizing remains available at the edges.
document.addEventListener('touchstart',e=>{if(e.touches.length>1){cancelWindowGesture();e.preventDefault();}},{passive:false});
for(const type of ['gesturestart','gesturechange'])document.addEventListener(type,e=>e.preventDefault(),{passive:false});
document.addEventListener('wheel',e=>{if(e.ctrlKey)e.preventDefault();},{passive:false});
const windowControls = document.createElement('div');
windowControls.className = 'compact-window-controls';
windowControls.innerHTML = '<button type="button" aria-label="最小化" data-action="minimise">−</button><button type="button" aria-label="关闭" data-action="close">×</button>';
$('.window-mode-bar').appendChild(windowControls);
windowControls.addEventListener('click', e => {
  const action = e.target.closest('[data-action]')?.dataset.action;
  if (action) nativeEvent('windowAction', {action});
});
$('.window-mode-bar').addEventListener('pointerdown', e => {
  if (!compactMode || e.button !== 0 || e.target.closest('button,input,select,a')) return;
  e.preventDefault();
  if (beginTouchWindowGesture(e,'drag')) return;
  nativeEvent('windowAction', {action:'drag'});
});
// Capture resize gestures inside the WebView without recreating its native peer.
for (const edge of ['n','s','e','w','ne','nw','se','sw']) {
  const handle = document.createElement('div');
  handle.className = `compact-resize-handle resize-${edge}`;
  handle.setAttribute('aria-hidden', 'true');
  handle.addEventListener('pointerdown', e => {
    if (!compactMode || e.button !== 0) return;
    e.preventDefault(); e.stopPropagation();
    if (beginTouchWindowGesture(e,`resize-${edge}`)) return;
    nativeEvent('windowAction', {action:`resize-${edge}`});
  });
  document.body.appendChild(handle);
}
function applyWindowMode(compact) {
  cancelWindowGesture();
  if(compact) setNativeVideoExpanded(false);
  compactMode = !!compact;
  document.body.classList.toggle('compact-mode', compactMode);
  (compactMode ? $('.window-mode-bar') : $('#mode-slot')).appendChild($('#stage-modes'));
  window.stageUi?.windowMode(compactMode);
  (compactMode ? $('.window-mode-bar') : $('.system-pills')).appendChild(windowControls);
  closeQuickTones();
  if (compactMode) showPage('play');
  updateVideoPresentation();
  requestVisualFrame();
  requestAnimationFrame(reportNativeDragRegion);
}
function reportNativeDragRegion() {
  const bar=$('.window-mode-bar'),r=bar.getBoundingClientRect();
  const buttons=[...bar.querySelectorAll('button')].map(b=>b.getBoundingClientRect()).filter(b=>b.width>0);
  const right=Math.min(r.right,...buttons.map(b=>b.left))-4;
  nativeEvent('windowDragRegion',{x:Math.ceil(r.left),y:Math.ceil(r.top),width:compactMode?Math.max(0,Math.floor(right-r.left)):0,height:Math.floor(r.height)});
}
new ResizeObserver(reportNativeDragRegion).observe($('.window-mode-bar'));
$('#window-mode-toggle').onclick = () => nativeEvent('setCompactMode', {compact:!compactMode});

$('.system-pills').appendChild(windowControls);
window.__JUCE__?.backend?.addEventListener('windowModeChanged', applyWindowMode);
document.addEventListener('keydown', e => {
  if (document.querySelector('#exit-confirmation[open]')) return;
  if(e.key==='Escape' && document.body.classList.contains('video-expanded')) {
    e.preventDefault();setNativeVideoExpanded(false);return;
  }
  if (e.key === 'Escape' && !compactMode && !document.querySelector('[role="dialog"]:not([hidden])'))
    nativeEvent('setCompactMode', {compact:true});
});

const titles = {play:'开始演奏',sounds:'音色方案',chain:'调音师工作台',wind:'智能适配',audio:'高级设置',settings:'高级设置'};
const presets = [
  ['高音萨克斯','SWAM Soprano Sax 3','自然原声、丝滑抒情、明亮舞台'],
  ['中音萨克斯','SWAM Alto Sax 3','自然原声、温暖爵士、流行穿透'],
  ['次中音萨克斯','SWAM Tenor Sax 3','自然原声、烟熏爵士、深情抒情'],
  ['上低音萨克斯','SWAM Baritone Sax 3','自然原声、厚重爵士、流行低音'],
  ['小号','SWAM Trumpet','自然原声、明亮流行、柔和抒情'],
  ['C调小号','SWAM Trumpet (C)','自然原声、明亮舞台、交响铜管'],
  ['高音小号','SWAM Piccolo Trumpet','自然原声、巴洛克、明亮庆典'],
  ['柔音号','SWAM Flugelhorn','自然原声、温暖爵士、柔和抒情'],
  ['降E调柔音号','SWAM Flugelhorn Eb','自然原声、圆润铜管、电影抒情'],
  ['次中音长号','SWAM Tenor Trombone','自然原声、爵士铜管、雄壮舞台'],
  ['低音长号','SWAM Bass Trombone','自然原声、厚重交响、电影史诗'],
  ['中音长号','SWAM Alto Trombone','自然原声、古典铜管、温暖抒情'],
  ['上低音号','SWAM Euphonium','自然原声、温暖歌唱、铜管乐团'],
  ['F调圆号','SWAM French Horn','自然原声、温暖交响、电影史诗'],
  ['低音大号','SWAM Bass Tuba','自然原声、深沉交响、宏大电影'],
  ['长笛','SWAM Flute','自然原声、通透明亮、空灵抒情'],
  ['短笛','SWAM Piccolo','自然原声、轻快明亮、交响高音'],
  ['中音长笛','SWAM Alto Flute','自然原声、温暖抒情、空灵氛围'],
  ['低音长笛','SWAM Bass Flute','自然原声、深沉气息、电影氛围'],
  ['单簧管','SWAM Clarinet','自然原声、温暖爵士、古典抒情'],
  ['低音单簧管','SWAM Bass Clarinet','自然原声、烟熏低沉、电影悬疑'],
  ['双簧管','SWAM Oboe','自然原声、古典抒情、电影叙事'],
  ['英国管','SWAM English Horn','自然原声、温暖忧郁、电影叙事'],
  ['巴松管','SWAM Bassoon','自然原声、古典温暖、轻松谐谑'],
  ['倍低音巴松','SWAM Contrabassoon','自然原声、深沉交响、电影暗色'],
  ['小提琴独奏','SWAM Violin','自然独奏、温暖抒情、电影叙事']
  ,['中提琴独奏','SWAM Viola','自然独奏、温暖抒情、室内乐叙事']
  ,['大提琴独奏','SWAM Cello','自然独奏、深情抒情、电影史诗']
  ,['低音提琴独奏','SWAM Double Bass','自然独奏、温暖低音、电影厚重']
];

const kongPresets = [
  ['竹笛','kong-dizi','笛','自然原声、清亮丝竹、空灵山水'],
  ['洞箫','kong-xiao','箫','深沉自然、空灵山水、古风叙事'],
  ['葫芦丝','kong-hulusi','丝','自然甜美、柔和抒情、明亮民歌'],
  ['巴乌','kong-bawu','乌','自然原声、温暖抒情、深情民歌'],
  ['唢呐','kong-suona','呐','自然原声、喜庆明亮、厚重史诗'],
  ['管子','kong-guanzi','管','自然原声、苍凉叙事、高亢舞台'],
  ['笙','kong-sheng','笙','自然原声、古雅和鸣、空灵氛围'],
  ['埙','kong-xun','埙','自然原声、苍茫叙事、远古氛围'],
  ['二胡','kong-erhu','胡','自然原声、温暖抒情、苍凉叙事'],
  ['高胡','kong-gaohu','高','自然原声、岭南明亮、流行抒情'],
  ['京胡','kong-jinghu','京','自然原声、京剧高亢、戏曲舞台'],
  ['马头琴','kong-matouqin','马','自然原声、草原宽广、苍凉叙事'],
  ['琵琶','kong-pipa','琵','自然原声、清脆独奏、战场叙事'],
  ['古筝','kong-guzheng','筝','自然原声、古风清雅、电影叙事'],
  ['古琴','kong-guqin','琴','自然原声、幽远古雅、静谧山水'],
  ['中阮','kong-ruan','阮','自然原声、温润弹拨、民乐合奏']
];

let simulating = false;
let recording = false;
let screenRecordingBusy=false;
let animationFrame;
let visualTimer = null;
let videoUrl;
let selectedVideoFile;
let videoGeneration = 0;
let videoLoading = false;
let videoWantsPlaying = false;
let videoPlayRequest = 0;
let triedVideoDataFallback = false;
let nativeAccompanimentReady = false;
let nativeVideoEngine = false;
let scorePreviewBrowserAudio = false;
let nativeVideoDuration = 0, nativeVideoPosition = 0, nativeVideoLastError = '';
let lastVideoSyncAt = 0;
let videoSeekDragging = false;
let pendingVideoSeek = null;
let videoSeekRevision=0;
let nativeVideoFinished=false;
let preparedVideoSource=null;
let restoringVideoPosition=null;
let originalVideoSource='';
let usingPreparedVideo=false;
let videoMetricsBaseline=null;
let videoClockCorrections=0;
let availableInstruments = [];
let availableEffects = [];
let pluginListSignature = '';
let savedPresets = [];
let presetListSignature = '';
let hardwareBreath = null;
let compactRimBreath = 0;
let currentArtworkKey = '';
let currentInstrument = null;
let bendState = {pluginLoaded:false}, bendDialogKey = '', bendSelection = 0, bendBusy = false;
let bendHintTimer = null, lastBendKey = '';
let currentPluginLoaded = false;
let pendingPresetNavigation = null;
let publishedTones = [];
let toneLoadInFlight=false, queuedToneLoad=null;
let customToneMode = 'idle';
let customSourceReady = false;
let editingPresetName = '';
let techniqueMappings = [];
let techniquePlan = [];
let globalTechniqueMode = 'breath';
let latestBackendState = {};
let appFocused = document.hasFocus();
let unfocusedFrame = 0;
let selectedTargetKey = 0;
let techniqueSensitivity = 'standard';
let lastDrawAt = 0;
let currentToneStyleIndex = 0;
let currentToneStyleInstrument = '';
let currentInstrumentModelIndex = 0;
let currentInstrumentModelKey = '';
let activeLibraryTab = 'swam';
const presetCardToneIndex = new Map();
let kongLibraryPrompted = false;
let guidedMatch = null, guidedMatchSerial = 0;
let adapterMode = 'hardware';
let adapterAutoOpenedFor = '';
let adapterMatchPhase = 'idle';
let expertSettings = null;
let expertDirty = false;
let reverbDragging = false;
let techniqueRenderSignature = '';
let adapterRenderSignature = '';

const toneStyleLibrary = {
  "soprano-sax": [
    {
      "id": "kenny",
      "name": "原声",
      "description": "",
      "eq": 0.0,
      "reverb": 34.4393998384476,
      "warmth": 62.6179993152618
    },
    {
      "id": "pop-high",
      "name": "明亮",
      "description": "",
      "eq": 21.814000606536872,
      "reverb": 38.95620107650757,
      "warmth": 62.61799931526184
    }
  ],
  "alto-sax": [
    {
      "id": "jazz",
      "name": "爵士",
      "description": "",
      "eq": 0.0,
      "reverb": 18.0,
      "warmth": 10.0
    },
    {
      "id": "deep",
      "name": "深情",
      "description": "",
      "eq": 20.0,
      "reverb": 32.0,
      "warmth": 10.0
    },
    {
      "id": "pop",
      "name": "流行",
      "description": "",
      "eq": 40.0,
      "reverb": 32.0,
      "warmth": 10.0
    }
  ],
  "tenor-sax": [
    {
      "id": "mellow",
      "name": "醇厚",
      "description": "",
      "eq": -50.0,
      "reverb": 22.0,
      "warmth": 32.0
    },
    {
      "id": "warm",
      "name": "温暖",
      "description": "",
      "eq": 5.0,
      "reverb": 12.0,
      "warmth": 16.0
    }
  ]
};

const instrumentArtwork = {
  'soprano-sax':'instrument_soprano_sax.png', 'alto-sax':'instrument_alto_sax.png',
  'tenor-sax':'instrument_tenor_sax.png', 'baritone-sax':'instrument_baritone_sax.png',
  'flugelhorn-eb':'instrument_flugelhorn.png', 'flugelhorn':'instrument_flugelhorn.png',
  'trumpet':'instrument_trumpet.png', 'trumpet-c':'instrument_trumpet.png',
  'piccolo-trumpet':'instrument_piccolo_trumpet.png',
  'double-bass-trombone':'instrument_bass_trombone.png', 'bass-trombone':'instrument_bass_trombone.png',
  'tenor-bass-trombone':'instrument_tenor_trombone.png', 'tenor-trombone':'instrument_tenor_trombone.png',
  'alto-trombone':'instrument_tenor_trombone.png', 'bass-tuba':'instrument_tuba.png',
  'tuba-eb':'instrument_tuba.png', 'euphonium':'instrument_euphonium.png',
  'horn-f':'instrument_horn.png', 'horn-bb':'instrument_horn.png',
  'piccolo':'instrument_piccolo.png', 'flute':'instrument_flute.png',
  'alto-flute':'instrument_alto_flute.png', 'bass-flute':'instrument_bass_flute.png',
  'clarinet':'instrument_clarinet.png', 'bass-clarinet':'instrument_bass_clarinet.png',
  'oboe':'instrument_oboe.png', 'english-horn':'instrument_english_horn.png',
  'bassoon':'instrument_bassoon.png', 'contrabassoon':'instrument_contrabassoon.png',
  'violin':'instrument_violin.png', 'violin-section':'instrument_violin.png',
  'viola':'instrument_viola.png', 'viola-section':'instrument_viola.png',
  'cello':'instrument_cello.png', 'cello-section':'instrument_cello.png',
  'double-bass':'instrument_double_bass.png', 'double-bass-section':'instrument_double_bass.png'
};

const kongInstrumentArtwork = {
  'kong-banhu':'instrument_kong_banhu.png', 'kong-erhu':'instrument_kong_erhu.png',
  'kong-erhu-2':'instrument_kong_erhu.png', 'kong-gaohu':'instrument_kong_erhu.png',
  'kong-jinghu':'instrument_kong_banhu.png', 'kong-zhonghu':'instrument_kong_erhu.png',
  'kong-matouqin':'instrument_kong_erhu.png', 'kong-guzheng':'instrument_kong_guzheng.png',
  'kong-guzheng-2':'instrument_kong_guzheng.png', 'kong-dizi':'instrument_kong_dizi.png',
  'kong-dizi-2':'instrument_kong_dizi.png', 'kong-xiao':'instrument_kong_xiao.png',
  'kong-nanxiao':'instrument_kong_xiao.png', 'kong-pipa':'instrument_kong_pipa.png',
  'kong-suona':'instrument_kong_suona.png', 'kong-suona-2':'instrument_kong_suona.png',
  'kong-hulusi':'instrument_kong_hulusi.png', 'kong-hulusi-2':'instrument_kong_hulusi.png',
  'kong-bawu':'instrument_kong_dizi.png', 'kong-guanzi':'instrument_kong_dizi.png',
  'kong-yangqin':'instrument_kong_yangqin.png', 'kong-guqin':'instrument_kong_guqin.png',
  'kong-sheng':'instrument_kong_sheng.png', 'kong-ruan':'instrument_kong_ruan.png',
  'kong-ruan-2':'instrument_kong_ruan.png', 'kong-liuqin':'instrument_kong_liuqin.png',
  'kong-sanxian':'instrument_kong_sanxian.png', 'kong-xun':'instrument_kong_xun.png'
};

const techniqueLibrary = {
  saxophone: [
    ['vibrato','颤音','≈','让长音自然起伏','auto','自动：控制器或自然延迟渐入',62,true],
    ['portamento','滑音与连奏','⌁','根据换音速度和音符衔接自动判断','auto','自动：音符关系智能',48,true],
    ['growl','嘶吼音','≋','强吹后继续加气，嘶吼逐渐加入','breath','气息智能：强吹渐入',42,true],
    ['flutter','花舌','✦','适合强调句和特殊音色','hardware','推荐：按键允许，气息控制深浅',35,true],
    ['fall','下滑音与收尾','↘','根据句尾收气动作辅助触发','breath','气息动作：句尾快速收气',40,false],
    ['overblow','泛音与超吹','△','强奏时增加泛音色彩','breath','气息智能：仅在强奏区加入',32,false],
    ['breathNoise','气声','◌','弱吹时增加空气质感','breath','气息智能：弱吹区自然加入',28,false]
  ],
  flute: [
    ['vibrato','颤音','≈','长音自然渐入，不影响快速乐句','auto','自动：控制器或自然渐入',58,true],
    ['flutter','花舌','✦','适合强调音和现代演奏效果','hardware','推荐：按键允许，气息控制深浅',36,true],
    ['breathNoise','气声','◌','随气息增加真实空气质感','breath','气息智能：连续跟随',34,true],
    ['overblow','超吹','△','强吹时进入明亮泛音区','breath','气息动作：强奏区渐入',38,true],
    ['portamento','滑音','⌁','根据连奏关系平滑换音','auto','自动：音符关系智能',42,false],
    ['altFingering','替代指法音色','◇','增加同音异色变化','hardware','推荐：功能键切换',35,false]
  ],
  woodwind: [
    ['vibrato','颤音','≈','长音自然起伏','auto','自动：控制器或自然渐入',55,true],
    ['portamento','滑音与连奏','⌁','自动识别连奏和音程','auto','自动：音符关系智能',42,true],
    ['breathNoise','气声与噪声','◌','根据乐器特性补充真实细节','breath','气息智能：连续跟随',28,true],
    ['growl','特殊共鸣','≋','仅在音源支持时显示','hybrid','组合：硬件允许＋气息深度',30,false],
    ['altFingering','替代指法音色','◇','增加同音异色变化','hardware','推荐：功能键切换',30,false]
  ],
  brass: [
    ['vibrato','唇颤音','≈','适合长音和抒情乐句','auto','自动：控制器或自然渐入',52,true],
    ['growl','咆哮音','≋','强奏时增加粗粝感','breath','气息智能：强吹渐入',40,true],
    ['flutter','花舌','✦','用于强调和特殊效果','hybrid','组合：硬件允许＋气息深度',34,true],
    ['fall','Doit／Fall','↗','识别句尾动作或由按键触发','auto','自动：句尾动作识别',40,true],
    ['mute','弱音器','●','在开放音色与弱音器之间切换','hardware','推荐：功能键切换',50,false],
    ['halfValve','半按阀效果','◒','模拟铜管半按阀音色','hardware','推荐：连续控制器',32,false],
    ['portamento','滑音','⌁','适合长号及特殊铜管乐句','auto','自动：音符关系智能',44,false]
  ],
  strings: [
    ['vibrato','揉弦','≈','长音自动渐入，也可由控制器连续控制','auto','自动：长音渐入',56,true],
    ['legato','连奏','⌒','根据音符衔接自动选择弓法','auto','自动：音符关系智能',60,true],
    ['portamento','滑音','⌁','按音程和换音速度智能判断','auto','自动：连奏与速度识别',44,true],
    ['bowPressure','弓压','╱','气息越强，弓压与力度越明显','breath','气息智能：连续跟随',48,true],
    ['pizzicato','拨奏','•','在拉弓和拨奏之间切换','hardware','推荐：功能键切换',50,false],
    ['tremolo','颤弓','≡','切换或连续控制颤弓强度','hybrid','组合：硬件允许＋气息强度',38,false]
  ]
};

function instrumentFamily(key = '') {
  if (key.startsWith('kong-') || key.startsWith('container:kong-v3:')) {
    if (key.startsWith('kong-suona')) return 'brass';
    if (['kong-dizi','kong-dizi-2','kong-xiao','kong-nanxiao','kong-xun','kong-guanzi','kong-hulusi','kong-hulusi-2','kong-bawu','kong-sheng'].includes(key)) return 'woodwind';
    if (key !== 'kong-misc') return 'strings';
    return 'woodwind';
  }
  if (key.includes('sax')) return 'saxophone';
  if (key.includes('flute') || key === 'piccolo') return 'flute';
  if (['clarinet','bass-clarinet','oboe','english-horn','bassoon','contrabassoon'].includes(key)) return 'woodwind';
  if (['violin','viola','cello','double-bass'].includes(key)) return 'strings';
  return 'brass';
}

function buildTechniquePlan(key = '') {
  const kong = key.startsWith('kong-') || key.startsWith('container:kong-v3:');
  const other = {violin:'抖弓',cello:'抖弓',flute:'花舌',piccolo:'花舌'}[key];
  const folkVibrato = ['kong-erhu','kong-erhu-2','kong-matouqin','kong-hulusi','kong-hulusi-2','kong-xun','kong-nanxiao','kong-xiao','kong-dizi','kong-dizi-2','kong-suona','kong-suona-2','kong-jinghu'].includes(key);
  return [
    {id:'vibrato',name:/violin|viola|cello|double-bass|kong-erhu|kong-matouqin|kong-jinghu/.test(key)?'揉弦':'颤音',icon:'≈',index:1,pluginSupported:key==='kontakt-kensa' || folkVibrato || /sax|violin|viola|cello|double-bass|flute|piccolo|clarinet|oboe|english-horn|bassoon|trumpet|trombone|flugelhorn|tuba|euphonium|horn-f|horn-bb/.test(key)},
    {id:'growl',name:'嘶吼音',icon:'≋',index:0,pluginSupported:['alto-sax','tenor-sax','baritone-sax'].includes(key)},
    {id:'mute',name:kong?'技巧音色':other?`其他技巧：${other}`:'其他技巧',icon:'✦',index:8,pluginSupported:kong || !!other}
  ].map(item=>({...item,description:item.id==='mute'?(kong?'按住切换到技巧音色，松开恢复主奏':'按住触发，松开恢复'):item.id==='vibrato'?'咬嘴控制，或按乐曲速度在长音中渐入':'按键触发，或气息控制',mode:'off',strength:100,featured:true}));
}

function buildAdaptiveTechniquePlan(key = '', state = {}) {
  return mergeBackendTechniquePlan(key,state,state.techniqueMappings || techniqueMappings);
  const plan = buildTechniquePlan(key);
  const connected = !!state.deviceConnected;
  const hasButtons = !!state.hasAssignableButtons;
  const hasBite = !!state.hasBiteSensor;
  const hasThumb = !!state.hasThumbController;
  plan.forEach(item => {
    if (!connected && ['hardware','hybrid'].includes(item.mode)) {
      item.mode = 'auto';
      item.recommendation = '连接电吹管后自动选择最佳方式';
    } else if (connected && item.id === 'vibrato' && hasBite) {
      item.mode = 'hardware'; item.recommendation = '吹嘴咬合：连续控制深度';
    } else if (connected && item.id === 'growl' && (hasThumb || hasButtons)) {
      item.mode = 'hybrid'; item.recommendation = `${hasThumb ? '拇指控制器' : '功能键'}允许，气息控制深浅`;
    } else if (connected && ['flutter','mute','pizzicato','altFingering'].includes(item.id)) {
      if (hasButtons) {
        item.mode = 'hardware'; item.recommendation = '功能键：按下触发，松开恢复';
      } else if (['mute','pizzicato','altFingering'].includes(item.id)) {
        item.mode = 'off'; item.recommendation = '当前设备没有合适的独立控制器';
      } else {
        item.mode = 'breath'; item.recommendation = '气息动作：明显的快速强吹触发';
      }
    }
  });
  return plan;
}

function mergeBackendTechniquePlan(key, state, mappings) {
  const roles = buildTechniquePlan(key || currentInstrument?.instrumentKey || state.instrumentKey || '');
  if (!Array.isArray(mappings)) return roles;
  const modes = ['breath','breath','hardware','hardware','off'];
  return roles.map(item => {
    const backend = mappings.find(entry => entry.id === item.id);
    if (!backend) return {...item,mode:item.id==='vibrato'?'breath':'off',featured:true};
    return {
      ...item,
      index:Number(backend.technique ?? item.index),
      mode:modes[Number(backend.mode)] || item.mode,
      strength:Number.isFinite(Number(backend.strength)) ? Math.round(Number(backend.strength) * 100) : item.strength,
      recommendation:backend.recommendationReason || backend.recommendedSource || item.recommendation,
      featured:true,
      sourceType:Number(backend.sourceType || 0),
      sourceNumber:Number(backend.sourceNumber ?? -1),
      toggle:!!backend.toggle,
      pluginSupported:item.pluginSupported && backend.pluginSupported !== false,
      presetBreathControl:backend.presetBreathControl === true
    };
  });
}

function inferInstrumentKey(name = '') {
  const text = String(name).toLowerCase();
  const rules = [
    ['倍低音长号|double bass trombone','double-bass-trombone'],['次中低音长号|tenor bass trombone','tenor-bass-trombone'],
    ['低音长号|bass trombone','bass-trombone'],['中音长号|alto trombone','alto-trombone'],['长号|trombone','tenor-trombone'],
    ['降e调柔音号|flugelhorn.*eb','flugelhorn-eb'],['柔音号|flugelhorn','flugelhorn'],
    ['高音小号|piccolo trumpet','piccolo-trumpet'],['c调小号|trumpet.*\(c\)|trumpet c','trumpet-c'],['小号|trumpet','trumpet'],
    ['低音大号|bass tuba','bass-tuba'],['降e调大号|tuba.*eb','tuba-eb'],['上低音号|euphonium','euphonium'],
    ['降b调圆号|french horn.*bb','horn-bb'],['圆号|french horn|horn','horn-f'],
    ['高音萨克斯|soprano sax','soprano-sax'],['中音萨克斯|alto sax','alto-sax'],
    ['次中音萨克斯|tenor sax','tenor-sax'],['上低音萨克斯|baritone sax','baritone-sax'],
    ['低音长笛|bass flute','bass-flute'],['中音长笛|alto flute','alto-flute'],['短笛|piccolo','piccolo'],['长笛|flute','flute'],
    ['低音单簧管|bass clarinet','bass-clarinet'],['单簧管|clarinet','clarinet'],
    ['英国管|english horn|cor anglais','english-horn'],['双簧管|oboe','oboe'],
    ['倍低音巴松管|contrabassoon','contrabassoon'],['巴松管|bassoon','bassoon'],
    ['低音提琴重奏|double bass.*(?:section|ensemble)','double-bass-section'],
    ['小提琴重奏|violin.*(?:section|ensemble)','violin-section'],
    ['中提琴重奏|viola.*(?:section|ensemble)','viola-section'],
    ['大提琴重奏|cello.*(?:section|ensemble)','cello-section'],
    ['低音提琴|double bass','double-bass'],['小提琴|violin','violin'],['中提琴|viola','viola'],['大提琴|cello','cello']
  ];
  return rules.find(([pattern]) => new RegExp(pattern).test(text))?.[1] || 'alto-sax';
}

function isSupportedInstrument(item = {}) {
  if (item.supported === false) return false;
  return /swam|kong|qin|kontakt/i.test(`${item.name || ''} ${item.label || ''} ${item.brand || ''}`)
    || item.isSwam === true || item.brand === 'kong' || item.brand === 'sf2' || item.brand === 'ifw';
}

function instrumentDisplayName(item = {}) {
  if (item.brand === 'ifw') return 'IFW 电吹管合成器';
  if (item.brand === 'sf2') return 'sf2格式音源';
  if (item.brand === 'kong' || /qin|kong/i.test(item.name || '')) return '民乐引擎';
  if (item.brand === 'swam' || item.isSwam === true || /swam/i.test(item.name || '')) {
    const translated = item.chineseName || presets.find(row => row[1] === item.name)?.[0];
    return translated && !/swam/i.test(translated) ? translated : '西洋乐器';
  }
  return item.label || item.chineseName || item.name || '音源';
}

window.FENGYIN_TONE_MEDIA = {
  "kontakt-kensa": {
    "name": "肯萨",
    "artwork": "instrument_soprano_sax.png",
    "voiceId": "TONE_149_KONTAKT_KENSA"
  },
  "soprano-kenny": {
    "name": "原声高萨",
    "artwork": "instrument_soprano_sax.png",
    "voiceId": "TONE_149_SOPRANO_KENNY"
  },
  "soprano-pop": {
    "name": "明亮高萨",
    "artwork": "instrument_soprano_sax.png",
    "voiceId": "TONE_149_SOPRANO_POP"
  },
  "dj-source-02": {
    "name": "清韵高萨",
    "artwork": "instrument_soprano_sax.png",
    "voiceId": "TONE_149_DJ_SOURCE_02"
  },
  "dj-source-03": {
    "name": "悠扬高萨",
    "artwork": "instrument_soprano_sax.png",
    "voiceId": "TONE_149_DJ_SOURCE_03"
  },
  "alto-jazz": {
    "name": "爵士中萨",
    "artwork": "instrument_alto_sax.png",
    "voiceId": "TONE_149_ALTO_JAZZ"
  },
  "alto-deep": {
    "name": "深情中萨",
    "artwork": "instrument_alto_sax.png",
    "voiceId": "TONE_149_ALTO_DEEP"
  },
  "alto-pop": {
    "name": "流行中萨",
    "artwork": "instrument_alto_sax.png",
    "voiceId": "TONE_149_ALTO_POP"
  },
  "alto-silky": {
    "name": "浪漫中萨",
    "artwork": "instrument_alto_sax.png",
    "voiceId": "TONE_149_ALTO_SILKY"
  },
  "alto-breath-growl": {
    "name": "嘶吼中萨",
    "artwork": "instrument_alto_sax.png",
    "voiceId": "TONE_149_ALTO_BREATH_GROWL"
  },
  "alto-breathy": {
    "name": "气声中萨",
    "artwork": "instrument_alto_sax.png",
    "voiceId": "TONE_149_ALTO_BREATHY"
  },
  "dj-source-05": {
    "name": "明亮中萨",
    "artwork": "instrument_alto_sax.png",
    "voiceId": "TONE_149_DJ_SOURCE_05"
  },
  "dj-source-06": {
    "name": "温润中萨",
    "artwork": "instrument_alto_sax.png",
    "voiceId": "TONE_149_DJ_SOURCE_06"
  },
  "dj-source-07": {
    "name": "丝滑中萨",
    "artwork": "instrument_alto_sax.png",
    "voiceId": "TONE_149_DJ_SOURCE_07"
  },
  "dj-source-08": {
    "name": "都市中萨",
    "artwork": "instrument_alto_sax.png",
    "voiceId": "TONE_TEST_08"
  },
  "tenor-mellow": {
    "name": "醇厚次中萨",
    "artwork": "instrument_tenor_sax.png",
    "voiceId": "TONE_149_TENOR_MELLOW"
  },
  "tenor-warm": {
    "name": "温暖次中萨",
    "artwork": "instrument_tenor_sax.png",
    "voiceId": "TONE_149_TENOR_WARM"
  },
  "tenor-silky": {
    "name": "浪漫次中萨",
    "artwork": "instrument_tenor_sax.png",
    "voiceId": "TONE_149_TENOR_SILKY"
  },
  "tenor-breath-growl": {
    "name": "嘶吼次中萨",
    "artwork": "instrument_tenor_sax.png",
    "voiceId": "TONE_149_TENOR_BREATH_GROWL"
  },
  "dj-source-10": {
    "name": "原声次中萨",
    "artwork": "instrument_tenor_sax.png",
    "voiceId": "TONE_149_DJ_SOURCE_10"
  },
  "dj-source-13": {
    "name": "丝滑次中萨",
    "artwork": "instrument_tenor_sax.png",
    "voiceId": "TONE_149_DJ_SOURCE_13"
  },
  "dj-source-14": {
    "name": "醇韵次中萨",
    "artwork": "instrument_tenor_sax.png",
    "voiceId": "TONE_149_DJ_SOURCE_14"
  },
  "dj-source-15": {
    "name": "经典爵士次中萨",
    "artwork": "instrument_tenor_sax.png",
    "voiceId": "TONE_149_DJ_SOURCE_15"
  },
  "tenor-air-pocket": {
    "name": "经典气包次中萨",
    "artwork": "instrument_tenor_sax.png",
    "voiceId": "TONE_149_TENOR_AIR_POCKET"
  },
  "dj-source-16": {
    "name": "柔和气包次中萨",
    "artwork": "instrument_tenor_sax.png",
    "voiceId": "TONE_149_DJ_SOURCE_16"
  },
  "dj-source-18": {
    "name": "浓郁气包次中萨",
    "artwork": "instrument_tenor_sax.png",
    "voiceId": "TONE_149_DJ_SOURCE_18"
  },
  "dj-source-19": {
    "name": "浑厚低萨",
    "artwork": "instrument_tenor_sax.png",
    "voiceId": "TONE_149_DJ_SOURCE_19"
  },
  "dj-source-20": {
    "name": "丝滑低萨",
    "artwork": "instrument_tenor_sax.png",
    "voiceId": "TONE_149_DJ_SOURCE_20"
  },
  "trumpet": {
    "name": "小号1",
    "artwork": "instrument_trumpet.png",
    "voiceId": "TONE_149_TRUMPET"
  },
  "trumpet-2": {
    "name": "小号2",
    "artwork": "instrument_trumpet.png",
    "voiceId": "TONE_149_TRUMPET_2"
  },
  "piccolo-trumpet": {
    "name": "高音小号",
    "artwork": "instrument_piccolo_trumpet.png",
    "voiceId": "TONE_149_PICCOLO_TRUMPET"
  },
  "alto-trombone": {
    "name": "中音长号",
    "artwork": "instrument_tenor_trombone.png",
    "voiceId": "TONE_149_ALTO_TROMBONE"
  },
  "bass-trombone": {
    "name": "低音长号",
    "artwork": "instrument_bass_trombone.png",
    "voiceId": "TONE_149_BASS_TROMBONE"
  },
  "sf2-trombone": {
    "name": "长号2",
    "artwork": "instrument_tenor_trombone.png",
    "voiceId": "TONE_149_SF2_TROMBONE"
  },
  "flute": {
    "name": "长笛",
    "artwork": "instrument_flute.png",
    "voiceId": "TONE_149_FLUTE"
  },
  "piccolo": {
    "name": "短笛",
    "artwork": "instrument_piccolo.png",
    "voiceId": "TONE_149_PICCOLO"
  },
  "sf2-whistle": {
    "name": "哨笛",
    "artwork": "instrument_sf2_whistle.png",
    "voiceId": "TONE_149_SF2_WHISTLE"
  },
  "sf2-ocarina": {
    "name": "陶笛",
    "artwork": "instrument_sf2_ocarina.png",
    "voiceId": "TONE_149_SF2_OCARINA"
  },
  "kong-qudi-straight": {
    "name": "曲笛1",
    "artwork": "instrument_kong_dizi.png",
    "voiceId": "TONE_149_KONG_QUDI_STRAIGHT"
  },
  "kong-qudi": {
    "name": "曲笛2*",
    "artwork": "instrument_kong_dizi.png",
    "voiceId": "TONE_149_KONG_QUDI"
  },
  "kong-bangdi": {
    "name": "梆笛*",
    "artwork": "instrument_kong_dizi.png",
    "voiceId": "TONE_149_KONG_BANGDI"
  },
  "sf2-panflute": {
    "name": "排箫",
    "artwork": "instrument_sf2_panflute.png",
    "voiceId": "TONE_149_SF2_PANFLUTE"
  },
  "kong-nanxiao": {
    "name": "南箫",
    "artwork": "instrument_kong_xiao.png",
    "voiceId": "TONE_149_KONG_NANXIAO"
  },
  "kong-dongxiao": {
    "name": "洞箫",
    "artwork": "instrument_kong_xiao.png",
    "voiceId": "TONE_149_KONG_DONGXIAO"
  },
  "sf2-beixiao": {
    "name": "北箫",
    "artwork": "instrument_kong_xiao.png",
    "voiceId": "TONE_149_SF2_BEIXIAO"
  },
  "clarinet": {
    "name": "单簧管1",
    "artwork": "instrument_clarinet.png",
    "voiceId": "TONE_149_CLARINET"
  },
  "kong-clarinet-2": {
    "name": "单簧管2",
    "artwork": "instrument_clarinet.png",
    "voiceId": "TONE_149_KONG_CLARINET_2"
  },
  "oboe": {
    "name": "双簧管1",
    "artwork": "instrument_oboe.png",
    "voiceId": "TONE_149_OBOE"
  },
  "kong-oboe-2": {
    "name": "双簧管2",
    "artwork": "instrument_oboe.png",
    "voiceId": "TONE_149_KONG_OBOE_2"
  },
  "violin-soft": {
    "name": "小提琴1",
    "artwork": "instrument_violin.png",
    "voiceId": "TONE_149_VIOLIN_SOFT"
  },
  "kong-violin-2": {
    "name": "小提琴2",
    "artwork": "instrument_violin.png",
    "voiceId": "TONE_149_KONG_VIOLIN_2"
  },
  "dj-source-27": {
    "name": "小提琴3",
    "artwork": "instrument_violin.png",
    "voiceId": "TONE_149_DJ_SOURCE_27"
  },
  "cello": {
    "name": "大提琴1",
    "artwork": "instrument_cello.png",
    "voiceId": "TONE_149_CELLO"
  },
  "dj-source-28": {
    "name": "大提琴2",
    "artwork": "instrument_cello.png",
    "voiceId": "TONE_149_DJ_SOURCE_28"
  },
  "sf2-accordion": {
    "name": "手风琴",
    "artwork": "instrument_sf2_accordion.png",
    "voiceId": "TONE_149_SF2_ACCORDION"
  },
  "sf2-electronic-1": {
    "name": "电音1",
    "artwork": "instrument_sf2_synth.png",
    "voiceId": "TONE_149_SF2_ELECTRONIC_1"
  },
  "sf2-electronic-2": {
    "name": "电音2",
    "artwork": "instrument_sf2_synth.png",
    "voiceId": "TONE_149_SF2_ELECTRONIC_2"
  },
  "sf2-harmonica": {
    "name": "口琴",
    "artwork": "instrument_sf2_harmonica.png",
    "voiceId": "TONE_149_SF2_HARMONICA"
  },
  "dj-source-35": {
    "name": "马头琴",
    "artwork": "instrument_cello.png",
    "voiceId": "TONE_149_DJ_SOURCE_35"
  },
  "kong-erhu": {
    "name": "二胡1",
    "artwork": "instrument_kong_erhu.png",
    "voiceId": "TONE_149_KONG_ERHU"
  },
  "kong-erhu-new-2": {
    "name": "二胡2",
    "artwork": "instrument_kong_erhu.png",
    "voiceId": "TONE_149_KONG_ERHU_NEW_2"
  },
  "kong-jinghu": {
    "name": "京胡",
    "artwork": "instrument_kong_banhu.png",
    "voiceId": "TONE_149_KONG_JINGHU"
  },
  "kong-hulusi-straight": {
    "name": "葫芦丝-直音",
    "artwork": "instrument_kong_hulusi.png",
    "voiceId": "TONE_149_KONG_HULUSI_STRAIGHT"
  },
  "kong-hulusi-vibrato": {
    "name": "葫芦丝-颤音",
    "artwork": "instrument_kong_hulusi.png",
    "voiceId": "TONE_149_KONG_HULUSI_VIBRATO"
  },
  "kong-xun": {
    "name": "埙",
    "artwork": "instrument_kong_xun.png",
    "voiceId": "TONE_149_KONG_XUN"
  },
  "kong-suona-vibrato": {
    "name": "唢呐1",
    "artwork": "instrument_kong_suona.png",
    "voiceId": "TONE_149_KONG_SUONA_VIBRATO"
  },
  "kong-suona": {
    "name": "唢呐2*",
    "artwork": "instrument_kong_suona.png",
    "voiceId": "TONE_149_KONG_SUONA"
  },
  "kong-liuqin": {
    "name": "柳琴",
    "artwork": "instrument_kong_liuqin.png",
    "voiceId": "TONE_149_KONG_LIUQIN"
  },
  "kong-sanxian": {
    "name": "三弦",
    "artwork": "instrument_kong_sanxian.png",
    "voiceId": "TONE_149_KONG_SANXIAN"
  },
  "kong-pipa": {
    "name": "琵琶",
    "artwork": "instrument_kong_pipa.png",
    "voiceId": "TONE_149_KONG_PIPA"
  }
};

function showInstrumentArtwork(key, chineseName = '', activeToneId = '') {
  const toneMedia = window.FENGYIN_TONE_MEDIA[activeToneId.replace(/^builtin:/,'')]
    || Object.values(window.FENGYIN_TONE_MEDIA).find(t=>t.name===chineseName);
  if (toneMedia) {
    const picture=$('#instrument-picture');
    const artwork=toneMedia.artwork;
    picture.alt=`当前乐器：${toneMedia.name}`;
    if(currentArtworkKey!==artwork) {picture.src=`../assets/instruments/${artwork}`;currentArtworkKey=artwork;}
    picture.hidden=false;
    $('#instrument-art').classList.remove('empty','folk');
    $('.breath-track').classList.remove('inactive');
    return;
  }
  if(key==='kontakt-kensa')key='soprano-sax';
  const picture = $('#instrument-picture');
  if (key.startsWith('kong-') || key.startsWith('container:kong-v3:')) {
    currentArtworkKey = key;
    const name = String(chineseName || '').toLowerCase();
    const artwork = kongInstrumentArtwork[key]
      || (/单簧管/.test(name) ? 'instrument_clarinet.png'
        : /双簧管/.test(name) ? 'instrument_oboe.png'
        : /小提琴/.test(name) ? 'instrument_violin.png'
        : /二胡|高胡|中胡|马头琴/.test(name) ? 'instrument_kong_erhu.png'
        : /板胡|京胡/.test(name) ? 'instrument_kong_banhu.png'
        : /古筝/.test(name) ? 'instrument_kong_guzheng.png'
        : /古琴/.test(name) ? 'instrument_kong_guqin.png'
        : /琵琶/.test(name) ? 'instrument_kong_pipa.png'
        : /扬琴/.test(name) ? 'instrument_kong_yangqin.png'
        : /柳琴/.test(name) ? 'instrument_kong_liuqin.png'
        : /三弦/.test(name) ? 'instrument_kong_sanxian.png'
        : /埙/.test(name) ? 'instrument_kong_xun.png'
        : /中阮|阮/.test(name) ? 'instrument_kong_ruan.png'
        : /唢呐/.test(name) ? 'instrument_kong_suona.png'
        : /葫芦丝/.test(name) ? 'instrument_kong_hulusi.png'
        : /笙/.test(name) ? 'instrument_kong_sheng.png'
        : /箫/.test(name) ? 'instrument_kong_xiao.png'
        : /笛|巴乌|管子/.test(name) ? 'instrument_kong_dizi.png' : null);
    picture.hidden = !artwork;
    if (artwork) {
      picture.src = `../assets/instruments/${artwork}`;
      picture.alt = `当前乐器：${chineseName || '空音民乐'}`;
    } else picture.removeAttribute('src');
    $('#instrument-art').classList.remove('empty');
    $('#instrument-art').classList.toggle('folk', !artwork);
    $('#instrument-empty').querySelector('span').textContent = kongPresets.find(item => item[1] === key)?.[2] || chineseName?.slice(0,1) || '乐';
    $('#instrument-empty').querySelector('strong').textContent = chineseName;
    $('#instrument-empty').querySelector('small').textContent = '空音 Qin Engine V3 · 气息与技巧已适配';
    $('.breath-track').classList.remove('inactive');
    return;
  }
  const artwork = instrumentArtwork[key] || instrumentArtwork['alto-sax'];
  $('#instrument-art').classList.remove('folk');
  $('#instrument-empty').querySelector('span').textContent = '♫';
  $('#instrument-empty').querySelector('strong').textContent = '尚未加载乐器';
  $('#instrument-empty').querySelector('small').textContent = '选择音色方案后，这里才会显示对应乐器';
  picture.alt = `当前乐器：${chineseName || 'SWAM 乐器'}`;
  picture.hidden = false;
  $('#instrument-art').classList.remove('empty');
  $('.breath-track').classList.remove('inactive');
  if (currentArtworkKey === key) return;
  currentArtworkKey = key;
  picture.classList.add('changing');
  picture.src = `../assets/instruments/${artwork}`;
  window.setTimeout(() => picture.classList.remove('changing'), 130);
}

function clearInstrumentArtwork() {
  currentArtworkKey = '';
  const picture = $('#instrument-picture');
  picture.hidden = true;
  picture.removeAttribute('src');
  $('#instrument-art').classList.add('empty');
  $('#instrument-art').classList.remove('folk');
  $('.breath-track').classList.add('inactive');
  $('#breath-value').textContent = '—';
}

function applyPrototypeInstrument(key, chineseName, pluginName) {
  currentPluginLoaded = true;
  currentInstrument = {name:pluginName, chineseName, instrumentKey:key};
  const recommended = /qin|kong/i.test(pluginName) ? 3 : 1;
  renderBendRange({pluginLoaded:true,instrumentChineseName:chineseName,bendPreferenceKey:`preview:${key}`,
    bendRecommended:recommended,bendRange:recommended,bendRangeApplied:true});
  techniquePlan = buildAdaptiveTechniquePlan(key, latestBackendState);
  $('#sound-name').textContent = chineseName;
  $('#source-plugin-name').textContent = pluginName;
  showInstrumentArtwork(key, chineseName);
  renderSmartAdapter({deviceConnected:false,pluginLoaded:true,pluginName,instrumentChineseName:chineseName,instrumentKey:key});
  renderTechniqueMappings();
  renderInstrumentModelSwitcher(true);
  renderToneStyleSwitcher(true);
}

const deviceTechniqueEvents = new Set(['setTechniqueConfiguration','setGrowlSensitivity','beginTechniqueLearn','removeTechniqueMapping']);

function nativeEvent(name, payload = {}) {
  const backend=window.__JUCE__?.backend;
  if (!backend?.emitEvent)return;
  if (deviceTechniqueEvents.has(name)) {
    const {deviceIdentifier, connectionGeneration} = latestBackendState;
    payload = {...payload, deviceIdentifier, connectionGeneration};
  }
  backend.emitEvent(name,payload);
  // Coalesce explicit user changes; do not make viewport/clock/drag traffic
  // wake the entire plugin catalogue at the meter or mouse-move frequency.
  if(!meterOnlyNativeEvents.has(name)&&!backendRefreshTimer)
    backendRefreshTimer=setTimeout(()=>{backendRefreshTimer=0;backend.emitEvent('requestBackendState',{});},100);
}

function toast(message) {
  const el = $('#toast');
  el.textContent = message;
  el.classList.add('show');
  clearTimeout(el.timer);
  el.timer = setTimeout(() => el.classList.remove('show'), 2200);
}

function showPage(page) {
  if(page==='audio')page='settings';
  if(page!=='plans'&&page!=='sounds'&&window.stageUi?.finishEditor?.(()=>showPage(page))===false)return;
  if(page==='settings' && $('#page-settings').classList.contains('active'))page=window.settingsReturnPage||'play';
  else if(page==='settings')window.settingsReturnPage=document.querySelector('.page.active')?.id.slice(5)||'play';
  if(page==='sounds' && window.stageUi?.inShow())page='plans';
  closeRecordingMenu();
  if(page!=='play')$('#record-success').hidden=true;
  if (compactMode) page = 'play';
  if (page === 'chain' && !studioUnlocked) return openStudioLogin();
  if (page !== 'sounds') cancelToneCardDrag();
  // Hide synchronously in the same bridge turn, not in a later animation
  // frame. This also works before a lost selection event has been recovered.
  if(page!=='play') {setNativeVideoExpanded(false);hideNativeVideoViewport();}
  if($('#bend-range-dialog'))$('#bend-range-dialog').hidden=true;
  $$('.nav-item,.page').forEach(el => el.classList.remove('active'));
  const button = $(`.nav-item[data-page="${page}"]`);
  button?.classList.add('active');
  $(`#page-${page}`).classList.add('active');
  $('#page-title').textContent = window.stageUi?.title(page) || titles[page];
  document.body.dataset.currentPage=page;
  if(page==='plans')document.querySelector('[data-page=sounds]')?.classList.add('active');
  if(page==='chain')document.querySelector('[data-page=settings]')?.classList.add('active');
  if (page === 'settings') nativeEvent('requestAudioSettings');
  if (page === 'sounds') promptForKongLibraryIfNeeded();
  updateVideoPresentation();
  requestVisualFrame();
}

function promptForKongLibraryIfNeeded() {
  if (kongLibraryPrompted || activeLibraryTab !== 'kong') return;
  const hasKong = availableInstruments.some(item => item.brand === 'kong' || /kong|qin/i.test(`${item.name || ''} ${item.label || ''}`));
  if (!hasKong || latestBackendState.scanning || latestBackendState.kongLibrary?.ready) return;
  kongLibraryPrompted = true;
  nativeEvent('chooseKongLibrary');
}

function updateTimeGreeting(now = new Date()) {
  const hour = now.getHours();
  const greeting = hour < 5 ? '夜深了' : hour < 11 ? '早上好' : hour < 14 ? '中午好' : hour < 18 ? '下午好' : '晚上好';
  $('#time-greeting').textContent = greeting;
}
updateTimeGreeting();
window.setInterval(updateTimeGreeting,60 * 1000);

$$('.nav-item').forEach(button => button.addEventListener('click', () => showPage(button.dataset.page)));
$('#choose-sound-from-empty').addEventListener('click', () => showPage('sounds'));

function escapeHtml(value) {
  return String(value ?? '').replace(/[&<>"']/g, character => ({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[character]));
}

function toneStylesForInstrument(key = '') {
 if (!key) return [{id:'none',name:'请先加载音色',eq:0,reverb:20,warmth:20}];
 return toneStyleLibrary[key] || [{id:'natural',name:'自然原声',description:'',eq:0,reverb:20,warmth:20}];
}

function toneVariantsForCurrentInstrument() {
  if (!currentInstrument) return toneStylesForInstrument('');
  const builtins = toneStylesForInstrument(currentInstrument.instrumentKey).map(style=>({...style,custom:false}));
  const customs = savedPresets.map((preset,index)=>({preset,index}))
    .filter(({preset})=>preset.brand==='kong' && !preset.studioDraft && preset.instrumentKey===currentInstrument.instrumentKey)
    .map(({preset,index})=>({id:`custom:${preset.id}`,name:preset.name,description:'我的音色方案',custom:true,presetIndex:index,
      eq:0,reverb:Math.round(Number(latestBackendState.reverbMix||.2)*100),warmth:20}));
  return [...customs,...builtins];
}

function applyToneStyle(style, announce = true) {
  if (!style) return;
  $('#tone-style-name').textContent = style.name;
  $('#tone-style-select').value = style.id;
  if ($('#chain-style-select')) $('#chain-style-select').value = style.id;
  if ($('#eq-tone')) {
    $('#eq-tone').value = String(style.eq);
    $('#eq-label').textContent = style.eq === 0 ? '自然' : `${style.eq > 0 ? '明亮度 +' : '温暖度 +'}${Math.abs(style.eq)}`;
  }
  if ($('#reverb-mix')) {
    $('#reverb-mix').value = String(style.reverb);
    $('#reverb-label').textContent = `强度 ${style.reverb}%`;
  }
  if ($('#tone-warmth')) {
    $('#tone-warmth').value = String(style.warmth);
    $('#tone-warmth-label').textContent = `${style.warmth}%`;
  }
  document.body.classList.remove('tone-style-changing');
  requestAnimationFrame(() => document.body.classList.add('tone-style-changing'));
  window.setTimeout(() => document.body.classList.remove('tone-style-changing'), 420);
  if (announce) {
    if (style.custom) {
      pendingPresetNavigation={kind:'preset',name:style.name};
      nativeEvent('loadPreset',{index:style.presetIndex});
      return toast(`正在载入：${style.name}`);
    }
    nativeEvent('setToneStyle', {id:style.id});
    toast(`已切换：${currentInstrument?.chineseName || '当前乐器'} · ${style.name}`);
  }
}

function renderToneStyleSwitcher(reset = false) {
  const enabled = !!currentPluginLoaded && !!currentInstrument;
  const key = currentInstrument?.instrumentKey || '';
  const styles = toneVariantsForCurrentInstrument();
  const instrumentChanged = currentToneStyleInstrument !== key;
  if (reset || instrumentChanged) {
    currentToneStyleInstrument = key;
    currentToneStyleIndex = 0;
  }
  currentToneStyleIndex = Math.max(0, Math.min(styles.length - 1, currentToneStyleIndex));
  const selector = $('#tone-style-select');
  // Meter snapshots must not destroy a live select (including an open native
  // popup on a touch device). Rebuild only when the actual catalogue changes.
  const options = styles.map(style => `<option value="${style.id}">${style.name}</option>`).join('');
  if (selector.dataset.optionsSignature !== options) {
    selector.innerHTML = options;
    selector.dataset.optionsSignature = options;
  }
  selector.disabled = !enabled;
  $('#tone-style-prev').disabled = !enabled || styles.length < 2;
  $('#tone-style-next').disabled = !enabled || styles.length < 2;
  $('#tone-style-switcher').classList.toggle('disabled', !enabled);
  if ($('#chain-style-select')) {
    if ($('#chain-style-select').dataset.optionsSignature !== options) {
      $('#chain-style-select').innerHTML = options;
      $('#chain-style-select').dataset.optionsSignature = options;
    }
    $('#chain-style-select').disabled = !enabled;
  }
  if (!enabled) {
    $('#tone-style-name').textContent = '尚未选择风格';
    return;
  }
  if (reset || instrumentChanged) applyToneStyle(styles[currentToneStyleIndex], false);
  else {
    selector.value = styles[currentToneStyleIndex]?.id || styles[0]?.id || '';
    if ($('#chain-style-select')) $('#chain-style-select').value = selector.value;
  }
}

function selectToneStyle(index) {
  if (!currentPluginLoaded || !currentInstrument) return toast('请先选择并加载一个音色方案');
  const styles = toneVariantsForCurrentInstrument();
  currentToneStyleIndex = (index + styles.length) % styles.length;
  applyToneStyle(styles[currentToneStyleIndex]);
}

$('#tone-style-prev').addEventListener('click', () => selectToneStyle(currentToneStyleIndex - 1));
$('#tone-style-next').addEventListener('click', () => selectToneStyle(currentToneStyleIndex + 1));
$('#tone-style-select').addEventListener('change', event => {
  const styles = toneVariantsForCurrentInstrument();
  selectToneStyle(Math.max(0, styles.findIndex(style => style.id === event.target.value)));
});

function instrumentModelsForCurrentInstrument() {
  if (!currentInstrument) return [];
  const supplied = latestBackendState?.instrumentModels;
  if (Array.isArray(supplied) && supplied.length) return supplied.map((item,index) => ({id:String(item.id ?? index),name:String(item.name || item.label || `型号 ${index + 1}`)}));
  if (window.__JUCE__?.backend?.emitEvent) return [];
  const pluginName = String(currentInstrument.name || currentInstrument.chineseName || '当前乐器');
  if (/sax/i.test(pluginName)) {
    const familyName = String(currentInstrument.chineseName || '萨克斯');
    return ['A','B','C'].map((suffix,index) => ({id:String(index),name:`${familyName} ${suffix}`}));
  }
  return [{id:'default',name:latestBackendState?.instrumentModelName || pluginName}];
}

function renderInstrumentModelSwitcher(reset = false) {
  const models = instrumentModelsForCurrentInstrument();
  const key = currentInstrument?.instrumentKey || '';
  const isKong = latestBackendState?.pluginBrand === 'kong' || currentInstrument?.brand === 'kong'
    || key.startsWith('kong-') || key.startsWith('container:kong-v3:');
  const modelSwitcher = $('#instrument-model-switcher');
  modelSwitcher.hidden = true;
  const enabled = false;
  const backendName = latestBackendState?.instrumentModelName;
  const backendIndex = models.findIndex(model => model.name === backendName || model.id === String(latestBackendState?.instrumentModelId ?? ''));
  if (reset || currentInstrumentModelKey !== key) {
    currentInstrumentModelKey = key;
    currentInstrumentModelIndex = backendIndex >= 0 ? backendIndex : Math.max(0, models.findIndex(model => model.name === currentInstrument?.name));
  }
  else if (backendIndex >= 0) currentInstrumentModelIndex = backendIndex;
  currentInstrumentModelIndex = Math.max(0, Math.min(models.length - 1, currentInstrumentModelIndex));
  const selector = $('#instrument-model-select');
  selector.innerHTML = models.map(model => `<option value="${escapeHtml(model.id)}">${escapeHtml(model.name)}</option>`).join('');
  selector.disabled = !enabled;
  if (enabled) selector.value = models[currentInstrumentModelIndex].id;
  $('#instrument-model-name').textContent = enabled ? models[currentInstrumentModelIndex].name
    : currentPluginLoaded ? '当前音源未开放型号' : '尚未加载乐器';
  $('#instrument-model-prev').disabled = !enabled || models.length < 2;
  $('#instrument-model-next').disabled = !enabled || models.length < 2;
  modelSwitcher.classList.toggle('disabled', !enabled);
}

function selectInstrumentModel(index) {
  const models = instrumentModelsForCurrentInstrument();
  if (!currentPluginLoaded || models.length < 2) return;
  currentInstrumentModelIndex = (index + models.length) % models.length;
  const model = models[currentInstrumentModelIndex];
  $('#instrument-model-name').textContent = model.name;
  nativeEvent('setInstrumentModel', {id:model.id,name:model.name,index:currentInstrumentModelIndex});
  toast(`已切换乐器：${model.name}`);
}

$('#instrument-model-prev').addEventListener('click', () => selectInstrumentModel(currentInstrumentModelIndex - 1));
$('#instrument-model-next').addEventListener('click', () => selectInstrumentModel(currentInstrumentModelIndex + 1));
$('#instrument-model-select').addEventListener('change', event => {
  const models = instrumentModelsForCurrentInstrument();
  selectInstrumentModel(Math.max(0,models.findIndex(model => model.id === event.target.value)));
});
$('#chain-style-select')?.addEventListener('change', event => {
  const styles = toneStylesForInstrument(currentInstrument?.instrumentKey);
  selectToneStyle(Math.max(0, styles.findIndex(style => style.id === event.target.value)));
});
$('#tone-warmth')?.addEventListener('input', event => {
  $('#tone-warmth-label').textContent = `${event.target.value}%`;
  updateBuiltinEffects();
});
const expertControls = [
  ['bass','低频 EQ · 180 Hz / ±12 dB',50],['brightness','高频色彩 · EQ',50],
  ['air','空气感 · Air',0],
  ['warmth','温暖度 · Warmth',20],['saturation','饱和度 · Saturation',12],
  ['compression','压缩阈值 · Threshold',35],['ratio','压缩比 · Ratio',25],
  ['harsh','去刺耳 · Harsh Control',25],['reverb','混响强度 · Reverb Mix',18],
  ['room','空间大小 · Room Size',42],['damping','高频阻尼 · Damping',54],
  ['width','立体声宽度 · Width',88],['output','输出音量 · Output Gain',50]
];
function toneStyleToExpert() {
  const style = toneStylesForInstrument(currentInstrument?.instrumentKey)[currentToneStyleIndex] || {};
  if (latestBackendState?.toneSettings && window.__JUCE__?.backend?.emitEvent)
    return Object.fromEntries(expertControls.map(([id,,fallback]) => [id,Number(latestBackendState.toneSettings[id] ?? fallback)]));
  return {bass:50,air:0,brightness:Math.round((Number(style.eq || 0)+100)/2),warmth:Number(style.warmth ?? 20),compression:35,harsh:25,reverb:Number(style.reverb ?? 18),room:42,output:50};
}
function expertControlEnabled(kind,state=latestBackendState) {
  if(!state.pluginLoaded || state.pluginLoading || state.effectLoading)return false;
  if(kind==='reverb' && state.externalReverb)return state.reverbAvailable!==false;
  return !state.djSourceChain && !(state.externalReverb && ['room','damping','width'].includes(kind));
}
function renderExpertControls() {
  $('#expert-grid').innerHTML = expertControls.map(([id,label,fallback]) => `<div class="expert-control"><label for="expert-${id}"><span>${label}</span><b id="expert-${id}-value">${expertDisplay(id,expertSettings?.[id] ?? fallback)}</b></label><input id="expert-${id}" data-expert="${id}" type="range" min="0" max="100" step="0.001" value="${expertSettings?.[id] ?? fallback}" ${expertControlEnabled(id) ? '' : 'disabled'}></div>`).join('');
  $$('[data-expert]').forEach(input => input.addEventListener('input', () => {
    expertSettings[input.dataset.expert] = Number(input.value);
    $(`#expert-${input.dataset.expert}-value`).textContent = expertDisplay(input.dataset.expert,Number(input.value));
    expertDirty = true;
    nativeEvent('previewCustomTone', expertSettings);
  }));
}
function closeExpert(restore = true) {
  if (restore && expertDirty) nativeEvent('cancelCustomTone');
  $('#expert-dialog').hidden = true;
  expertDirty = false;
}
$('#tone-expert')?.addEventListener('click', () => {
  if (!currentPluginLoaded) return toast('请先加载一个乐器音源');
  showPage('chain');
  refreshInlineExpert();
});
function expertDisplay(id,value) {
  if (id === 'bass') return `${((value/50-1)*12).toFixed(1)} dB`;
  if (id === 'ratio') return `${(1+value/100*3).toFixed(2)}:1`;
  if (id === 'compression') return `${(20*Math.log10(.85-value/100*.55)).toFixed(1)} dB`;
  if (id === 'output') return value<=0?'−∞ dB':`${(20*Math.log10(value/50)).toFixed(1)} dB`;
  return `${value.toFixed(1)}%`;
}
// The custom-tone editor lives directly in the second step.
$('#custom-effects-step').append(document.querySelector('#expert-dialog .expert-inline'));
function enterCustomToneCreate() {
  if (!studioUnlocked) return;
  studioSavedId='';
  if ($('#studio-instrument-name')) $('#studio-instrument-name').value='';
  if ($('#studio-style-name')) $('#studio-style-name').value='';
  nativeEvent('beginCustomTone');
  customSourceReady=false;
  customToneMode='create'; editingPresetName=''; expertDirty=false;
  $('#custom-tone-empty').hidden=true; $('#custom-tone-editor').hidden=false; $('#custom-effects-step').hidden=true;
  $('#instrument-select').disabled=false; $('#instrument-select').value=''; $('#open-instrument').disabled=true;
  $('#instrument-load-state').textContent='请选择一个乐器音源';
  $('#save-expert').textContent='保存草稿'; $('#save-as-expert').hidden=true; $('#reset-expert').hidden=true;
  $('#cancel-expert').textContent='取消定制';
}
function enterCustomToneEdit(name) {
  customSourceReady=true;
  customToneMode='edit'; editingPresetName=name; expertDirty=false;
  $('#custom-tone-empty').hidden=true; $('#custom-tone-editor').hidden=false; $('#custom-effects-step').hidden=false;
  $('#instrument-select').disabled=true; $('#open-instrument').disabled=false;
  $('#save-expert').textContent='保存草稿'; $('#save-as-expert').hidden=true; $('#reset-expert').hidden=true;
  $('#cancel-expert').textContent='取消修改'; refreshInlineExpert();
}
$('#start-custom-tone').addEventListener('click', enterCustomToneCreate);
function refreshInlineExpert() {
  if (customToneMode === 'idle' || !customSourceReady) return;
  if (expertDirty || $('#expert-grid').contains(document.activeElement)) return;
  expertSettings = toneStyleToExpert();
  renderExpertControls();
  $('#save-expert').textContent = '保存草稿';
  $('#save-expert').disabled = !currentPluginLoaded;
  $('#save-as-expert').disabled = !currentPluginLoaded;
}
$('#save-as-expert').addEventListener('click', () => {
  editingPresetName = '';
  nativeEvent('cancelPresetEdit');
  $('#preset-name-input').value = '';
  $('#preset-name-dialog').hidden = false;
  $('#preset-name-input').focus();
});
refreshInlineExpert();
$('#cancel-expert-open')?.addEventListener('click', () => { $('#expert-confirm-dialog').hidden = true; });
$('#confirm-expert-open')?.addEventListener('click', () => {
  $('#expert-confirm-dialog').hidden = true;
  expertSettings = toneStyleToExpert();
  expertDirty = false;
  $('#expert-base-style').textContent = `基于：${toneStylesForInstrument(currentInstrument?.instrumentKey)[currentToneStyleIndex]?.name || '自然原声'}`;
  renderExpertControls();
  $('#save-expert').textContent = editingPresetName ? '保存修改' : '保存为我的方案';
  showPage('chain');
});
$('#reset-expert')?.addEventListener('click', () => {
  expertSettings = toneStyleToExpert(); expertDirty = false; renderExpertControls(); nativeEvent('cancelCustomTone');
});
$('#cancel-expert')?.addEventListener('click', () => {
  if (expertDirty) nativeEvent('cancelCustomTone');
  nativeEvent('cancelPresetEdit');
  customToneMode='idle'; editingPresetName=''; expertDirty=false;
  $('#custom-tone-editor').hidden=true; $('#custom-tone-empty').hidden=false; showPage('sounds');
});
$('#save-expert')?.addEventListener('click', () => {
  saveStudioDraft(false);
});
$('#cancel-preset-name')?.addEventListener('click', () => { $('#preset-name-dialog').hidden = true; });
$('#confirm-preset-name')?.addEventListener('click', () => {
  const name = $('#preset-name-input').value.trim();
  if (!name) return toast('请输入方案名称');
  const isIfw = currentInstrument?.brand === 'ifw' || currentInstrument?.instrumentKey === 'ifw-engine';
  const duplicate = savedPresets.some(item => String(item.name || '').toLowerCase() === name.toLowerCase()
    && (item.brand || 'swam') === (isIfw ? 'ifw' : (currentInstrument?.brand === 'kong'
      || currentInstrument?.instrumentKey?.startsWith('kong-')
      || currentInstrument?.instrumentKey?.startsWith('container:kong-v3:')) ? 'kong' : 'swam'));
  if (duplicate && !window.confirm(`已有名为“${name}”的方案。\n\n点击“确定”覆盖，点击“取消”返回改名。`)) return;
  nativeEvent('saveCustomPreset', {name,settings:expertSettings,baseStyleId:toneStylesForInstrument(currentInstrument?.instrumentKey)[currentToneStyleIndex]?.id || 'natural'});
  if (!window.__JUCE__?.backend?.emitEvent) {
    savedPresets.unshift({name,brand:isIfw ? 'ifw' : (currentInstrument?.brand === 'kong'
      || currentInstrument?.instrumentKey?.startsWith('kong-')
      || currentInstrument?.instrumentKey?.startsWith('container:kong-v3:'))?'kong':'swam',instrumentChineseName:currentInstrument?.chineseName});
    renderPresets();
  }
  $('#preset-name-dialog').hidden = true;
  expertDirty=false; customToneMode='idle'; showPage('sounds');
  toast(`已保存：${name}`);
});
renderToneStyleSwitcher();

const toneCardOrderKey = 'fengyin-card-order-swam';
let toneCardDrag = null;

function readToneCardOrder() {
  try {
    const saved = JSON.parse(localStorage.getItem(toneCardOrderKey));
    if (Array.isArray(saved)) return saved.filter(id => typeof id === 'string');
  } catch {}
  return [];
}

function cancelToneCardDrag() {
  const drag = toneCardDrag;
  if (!drag) return;
  toneCardDrag = null;
  cancelAnimationFrame(drag.frame);
  drag.ghost?.remove();
  if (toneCardGrid.hasPointerCapture(drag.pointer)) toneCardGrid.releasePointerCapture(drag.pointer);
  renderPresets();
}

const toneCardGrid = $('#preset-grid');
function moveToneCard() {
  const drag = toneCardDrag;
  if (!drag || !drag.ghost) return;
  const bounds = toneCardGrid.getBoundingClientRect();
  const {x,y,source} = drag;
  drag.ghost.style.transform = `translate(${x-1.2*drag.dx}px,${y-1.2*drag.dy}px) scale(1.2)`;
  if (x>=bounds.left && x<bounds.right && y>=bounds.top && y<bounds.bottom) {
    const edge=Math.min(50,bounds.height/4);
    toneCardGrid.scrollTop += Math.min(0,y-bounds.top-edge)/4 + Math.max(0,y-bounds.bottom+edge)/4;
    // offset positions represent destination cells even while neighbours animate.
    const cards=[...toneCardGrid.querySelectorAll(':scope > [data-card-key]')];
    const slot=cards.find(card=>{
      const r=card.getBoundingClientRect(), matrix=getComputedStyle(card).transform;
      const t=matrix==='none'?{m41:0,m42:0}:new DOMMatrixReadOnly(matrix);
      return x>=r.left-t.m41 && x<r.right-t.m41 && y>=r.top-t.m42 && y<r.bottom-t.m42;
    });
    if(slot && slot!==source){
      const previous=cards.map(card=>card.getBoundingClientRect());
      const forward=cards.indexOf(source)<cards.indexOf(slot);
      toneCardGrid.insertBefore(source,forward?slot.nextSibling:slot);
      for(const [i,card] of cards.entries()){
        if(card===source)continue;
        card.getAnimations().forEach(animation=>animation.cancel());
        const r=card.getBoundingClientRect(), dx=previous[i].left-r.left, dy=previous[i].top-r.top;
        if((dx||dy)&&!matchMedia('(prefers-reduced-motion: reduce)').matches)
          card.animate([{transform:'translate('+dx+'px,'+dy+'px)'},{transform:'none'}],{duration:165,easing:'ease-out'});
      }
    }
  }
  drag.frame=requestAnimationFrame(moveToneCard);
}
toneCardGrid.addEventListener('pointerdown',event=>{
  const handle=event.target.closest('.card-drag-handle');
  if(!handle||toneCardDrag||!event.isPrimary||event.button!==0)return;
  const source=handle.closest('[data-card-key]'), rect=source.getBoundingClientRect();
  toneCardDrag={source,pointer:event.pointerId,x:event.clientX,y:event.clientY,startX:event.clientX,startY:event.clientY,dx:event.clientX-rect.left,dy:event.clientY-rect.top};
  toneCardGrid.setPointerCapture(event.pointerId);event.preventDefault();
});
toneCardGrid.addEventListener('pointermove',event=>{
  const drag=toneCardDrag;
  if(!drag||event.pointerId!==drag.pointer)return;
  drag.x=event.clientX;drag.y=event.clientY;
  if(!drag.ghost && Math.hypot(drag.x-drag.startX,drag.y-drag.startY)>=4){
    const r=drag.source.getBoundingClientRect(), ghost=drag.source.cloneNode(true);
    ghost.classList.add('tone-drag-ghost');ghost.setAttribute('aria-hidden','true');
    ghost.style.width=r.width+'px';ghost.style.height=r.height+'px';
    ghost.inert=true;delete ghost.dataset.cardKey;
    toneCardGrid.append(ghost);drag.ghost=ghost;drag.source.classList.add('tone-drag-slot');
    moveToneCard();
  }
});
toneCardGrid.addEventListener('pointerup',event=>{
  const drag=toneCardDrag;
  if(!drag||event.pointerId!==drag.pointer)return;
  if(drag.ghost && toneCardGrid.contains(document.elementFromPoint(event.clientX,event.clientY))){
    cancelAnimationFrame(drag.frame);drag.x=event.clientX;drag.y=event.clientY;moveToneCard();
    try{localStorage.setItem(toneCardOrderKey,JSON.stringify([...toneCardGrid.querySelectorAll(':scope > [data-card-key]')].map(card=>card.dataset.cardKey)));}
    catch{toast('顺序保存失败，请重试');}
  }
  cancelToneCardDrag();
});
for(const name of ['pointercancel','lostpointercapture'])toneCardGrid.addEventListener(name,event=>{
  if(event.pointerId===toneCardDrag?.pointer)cancelToneCardDrag();
});
window.addEventListener('blur', cancelToneCardDrag);
document.addEventListener('visibilitychange', () => {
  if (document.hidden) cancelToneCardDrag();
});

// Use the actual available content width, including Windows display scaling.
new ResizeObserver(entries => {
  const width = entries[0].contentRect.width;
  const columns = Math.max(1, Math.min(5, Math.floor((width + 9) / 170)));
  entries[0].target.style.setProperty('--preset-columns', columns);
  entries[0].target.style.setProperty('--scan-span', Math.max(1, columns - 1));
}).observe($('#preset-grid'));

// Favorites refer to stable catalogue/preset IDs, independently of card order.
const toneFavoriteKey = 'fengyin-tone-favorites-v1';
const favoriteLimit = 20;
const favoriteStar = '<svg class="favorite-icon" viewBox="0 0 24 24" aria-hidden="true"><path d="M11.1 3.8Q12 2 12.9 3.8L15.1 8.2 20 8.9Q22 9.2 20.6 10.6L17 14.1 17.8 19.1Q18.1 21.1 16.3 20.1L12 17.8 7.7 20.1Q5.9 21.1 6.2 19.1L7 14.1 3.4 10.6Q2 9.2 4 8.9L8.9 8.2Z"/></svg>';
let favoriteIds=[], favoriteNames={}, favoriteCards=new Map(), favoriteLoad=null;
let favoriteAnchor=null, favoriteFadeFrame=0, favoriteCurrent='', favoriteRequestedId='';
const nativeFavoriteStore = window.__JUCE__?.initialisationData?.hasFavoriteStore?.[0] === true;
let favoriteStoreReady = !nativeFavoriteStore;
function applyToneFavorites(saved) {
  const ids=Array.isArray(saved)?saved:saved?.ids;
  favoriteIds=[...new Set((Array.isArray(ids)?ids:[]).filter(id=>typeof id==='string'&&/^(builtin|custom):.{1,200}$/.test(id)))].slice(0,favoriteLimit);
  favoriteNames={};
  for(const id of favoriteIds) if(typeof saved?.names?.[id]==='string') favoriteNames[id]=saved.names[id].slice(0,200);
}
function readToneFavorites() {
  try {applyToneFavorites(JSON.parse(localStorage.getItem(toneFavoriteKey)));} catch {}
}
readToneFavorites();
window.__JUCE__?.backend?.addEventListener('toneFavoritesLoaded', result => {
  if (favoriteStoreReady) return;
  favoriteStoreReady=true;
  if (result?.favorites) applyToneFavorites(result.favorites);
  else if (!result?.stored && favoriteIds.length) saveToneFavorites();
  renderPresets();
});
function saveToneFavorites() {
  const value={version:1,ids:favoriteIds,names:favoriteNames};
  if (nativeFavoriteStore) window.__JUCE__.backend.emitEvent('saveToneFavorites',value);
  try {localStorage.setItem(toneFavoriteKey,JSON.stringify(value));return true;}
  catch {return nativeFavoriteStore;}
}
function updateFavoriteFade() {
  const list=$('#favorite-slots'),max=Math.max(0,list.scrollHeight-list.clientHeight),top=Math.max(0,Math.min(list.scrollTop,max));
  list.style.setProperty('--fade-top',`${Math.min(33,top)}px`);
  list.style.setProperty('--fade-bottom',`${Math.min(33,max-top)}px`);
}
function scheduleFavoriteFade(){cancelAnimationFrame(favoriteFadeFrame);favoriteFadeFrame=requestAnimationFrame(updateFavoriteFade);}
function revealFavorite(id) {
  const list=$('#favorite-slots'),row=list.querySelector(`[data-favorite-id="${CSS.escape(id)}"]`);
  if(!row)return;
  const margin=38,top=row.offsetTop,bottom=top+row.offsetHeight,max=Math.max(0,list.scrollHeight-list.clientHeight);
  if(top<list.scrollTop+(list.scrollTop>0?margin:0))list.scrollTop=Math.max(0,top-margin);
  else if(bottom>list.scrollTop+list.clientHeight-(list.scrollTop<max?margin:0))list.scrollTop=Math.min(max,bottom-list.clientHeight+margin);
  updateFavoriteFade();
}
function toggleToneFavorite(id) {
  if (!favoriteStoreReady) return toast('正在读取收藏，请稍候');
  const card=favoriteCards.get(id);
  if(!card&&!favoriteIds.includes(id))return;
  const index=favoriteIds.indexOf(id),current=latestBackendState.activeToneVariantId;
  if(index>=0) {
    if(id===current)favoriteAnchor={id,position:index,previous:favoriteIds[(index-1+favoriteIds.length)%favoriteIds.length],next:favoriteIds[(index+1)%favoriteIds.length]};
    else if(favoriteAnchor&&index<favoriteAnchor.position)favoriteAnchor.position--;
    favoriteIds.splice(index,1);delete favoriteNames[id];
  } else {
    if(favoriteIds.length>=favoriteLimit)return toast('已收藏满20个，请先取消一个收藏');
    favoriteIds.push(id);favoriteNames[id]=card.name;
    if(id===current)favoriteAnchor=null;
  }
  const persisted=saveToneFavorites();renderPresets();
  if(index<0)revealFavorite(id);
  toast(persisted?(index>=0?'已取消收藏，当前音色保持不变':'已加入收藏'):'收藏暂时无法保存，关闭风吟后可能丢失，请检查磁盘空间');
}
function cycleToneFavorite(direction) {
  if(toneLoadInFlight||latestBackendState.pluginLoading||latestBackendState.effectLoading)return;
  const current=latestBackendState.activeToneVariantId,index=favoriteIds.indexOf(current);
  let target;
  if(index>=0) {
    if(favoriteIds.length<2)return;
    target=favoriteIds[(index+direction+favoriteIds.length)%favoriteIds.length];
  } else {
    if(!favoriteIds.length||favoriteAnchor?.id!==current)return;
    const remembered=direction<0?favoriteAnchor.previous:favoriteAnchor.next;
    const position=direction<0?favoriteAnchor.position-1:favoriteAnchor.position;
    target=favoriteIds.includes(remembered)?remembered:favoriteIds[((position%favoriteIds.length)+favoriteIds.length)%favoriteIds.length];
  }
  const card=favoriteCards.get(target);
  if(!card)return toast('此收藏音色已不可用，可取消收藏后重新添加');
  favoriteLoad?.(card);
}
function renderToneFavorites(cards,load) {
  favoriteCards=new Map(cards.map(c=>[c.id,c]));favoriteLoad=load;
  const current=latestBackendState.activeToneVariantId||'',loaded=!!latestBackendState.pluginLoaded;
  if(loaded&&current===favoriteRequestedId)favoriteRequestedId='';
  // Only a committed new loaded ID retires the cancelled-current anchor.
  // A failed request or an intermediate loading/unloaded state does not.
  if(loaded&&current&&favoriteAnchor&&favoriteAnchor.id!==current)favoriteAnchor=null;
  const list=$('#favorite-slots'),scroll=list.scrollTop;
  $('#favorite-count').textContent=`${favoriteIds.length} / ${favoriteLimit}`;
  list.innerHTML=favoriteIds.map(id=>{
    const card=favoriteCards.get(id),name=card?.name||favoriteNames[id]||'已移除的音色';
    return `<div class="favorite-slot ${current===id?'active':''} ${card?'':'unavailable'}" data-favorite-id="${escapeHtml(id)}"><button type="button" class="favorite-load" title="${escapeHtml(name)}${card?'':'（已不可用）'}" ${current===id?'aria-current="true"':''}>${escapeHtml(name)}</button><button type="button" class="favorite-remove" title="取消收藏" aria-label="取消收藏${escapeHtml(name)}">×</button></div>`;
  }).join('')+(favoriteIds.length<favoriteLimit?'<div class="favorite-slot empty"><button type="button" class="favorite-add">＋ 添加收藏</button></div>':'');
  list.scrollTop=scroll;
  const star=$('#performance-favorite'),index=favoriteIds.indexOf(current),card=favoriteCards.get(current);
  star.innerHTML=favoriteStar;star.hidden=!loaded||!card;
  star.setAttribute('aria-pressed',String(index>=0));star.title=index>=0?'取消收藏':'收藏当前音色';
  star.setAttribute('aria-label',`${index>=0?'取消收藏':'收藏'}${card?.name||'当前音色'}`);
  const retained=index<0&&favoriteAnchor?.id===current;
  for(const selector of ['#favorite-prev','#favorite-next']){
    const arrow=$(selector);arrow.hidden=!loaded||(index<0&&!retained);
    arrow.disabled=!!favoriteRequestedId||toneLoadInFlight||!!latestBackendState.pluginLoading||!!latestBackendState.effectLoading||(retained?favoriteIds.length===0:favoriteIds.length<2);
    arrow.title=arrow.disabled?'暂无其他可切换的收藏音色':selector.endsWith('prev')?'上一个收藏音色':'下一个收藏音色';
  }
  if(loaded&&current!==favoriteCurrent){favoriteCurrent=current;revealFavorite(current);}
  updateFavoriteFade();scheduleFavoriteFade();
}
$('#performance-favorite').addEventListener('click',()=>toggleToneFavorite(latestBackendState.activeToneVariantId));
$('#favorite-prev').addEventListener('click',()=>cycleToneFavorite(-1));
$('#favorite-next').addEventListener('click',()=>cycleToneFavorite(1));
$('#favorite-slots').addEventListener('click',event=>{
  const row=event.target.closest('[data-favorite-id]'),id=row?.dataset.favoriteId;
  if(event.target.closest('.favorite-remove')){
    const position=favoriteIds.indexOf(id);toggleToneFavorite(id);
    const next=favoriteIds[Math.min(position,favoriteIds.length-1)];
    $('#favorite-slots').querySelector(next?`[data-favorite-id="${CSS.escape(next)}"] .favorite-load`:'.favorite-add')?.focus({preventScroll:true});
  } else if(event.target.closest('.favorite-load')) {
    const card=favoriteCards.get(id);
    if(card)favoriteLoad?.(card);else toast('此音色已不可用，可取消收藏后重新添加');
  } else if(event.target.closest('.favorite-add')){
    showPage('sounds');toast('点击音色卡片右下角的星标添加收藏');
  }
});
$('#favorite-slots').addEventListener('scroll',scheduleFavoriteFade,{passive:true});
$('#favorite-slots').addEventListener('focusin',event=>{const id=event.target.closest('[data-favorite-id]')?.dataset.favoriteId;if(id)revealFavorite(id);});
new ResizeObserver(scheduleFavoriteFade).observe($('#favorite-slots'));
window.addEventListener('storage',event=>{if(!nativeFavoriteStore && event.key===toneFavoriteKey){readToneFavorites();renderPresets();}});

function renderPresets() {
  if (toneCardDrag) return;
  $('#library-tabs').hidden=true; $('#library-context').hidden=true;
  const cards=[];
  // Publisher order is the default. After a user reorder, new cards append in default order.
  const ranks=new Map(Object.keys(globalThis.FENGYIN_TONE_MEDIA||{}).map((id,index)=>[id,index]));
  const orderedTones=[...publishedTones].sort((a,b)=>(ranks.get(a.id)??1e9)-(ranks.get(b.id)??1e9));
  for (const tone of orderedTones) {
    const pluginIndex=availableInstruments.findIndex(p=>tone.kind==='kong' ? p.brand==='kong' : tone.kind==='kontakt' ? p.brand==='kontakt' : tone.kind==='sf2' ? p.brand==='sf2' : p.instrumentKey===tone.instrumentKey);
    cards.push({id:`builtin:${tone.id}`,catalogId:tone.id,name:tone.name,
      pluginIndex,styleId:tone.styleId,instrumentKey:tone.instrumentKey,kind:tone.kind,index:-1,missing:pluginIndex<0});
  }
  savedPresets.forEach((p,index)=>{
    if(p.studioDraft || !p.published) return;
    cards.push({id:`custom:${p.id}`,presetId:p.id,name:p.name,index,djSource:p.djSourceChain===true,
      missing:!availableInstruments.some(i=>i.pluginId===p.pluginId)});
  });
  const ids = new Set(cards.map(card => card.id));
  const savedRanks = new Map();
  for (const key of readToneCardOrder()) {
    // Older versions saved instrument/style pairs before catalogue IDs were introduced.
    const matches = ids.has(key) ? [key] : orderedTones
      .filter(tone => `builtin:${tone.instrumentKey}:${tone.styleId}` === key)
      .map(tone => `builtin:${tone.id}`);
    for (const id of matches) if (!savedRanks.has(id)) savedRanks.set(id, savedRanks.size);
  }
  if (savedRanks.size) cards.sort((a,b)=>(savedRanks.get(a.id)??cards.length)-(savedRanks.get(b.id)??cards.length));
  $('#preset-grid').innerHTML=cards.map(c=>`<section class="instrument-preset-card compact ${(c.djSource || c.catalogId?.startsWith('dj-source-'))?'dj-source-card':''} ${latestBackendState.activeToneVariantId===c.id?'active':''}" data-card-key="${escapeHtml(c.id)}" tabindex="0" role="button">
    <h3 title="${escapeHtml(c.name)}">${escapeHtml(c.name)}</h3><span class="card-drag-handle" title="拖动排序" aria-label="拖动排序">⠿</span>
    <button class="tone-favorite" type="button" aria-pressed="${favoriteIds.includes(c.id)}" aria-label="${favoriteIds.includes(c.id)?'取消收藏':'收藏'}${escapeHtml(c.name)}" title="${favoriteIds.includes(c.id)?'取消收藏':'收藏'}">${favoriteStar}</button>
    ${c.index>=0?'<button class="delete-tone" type="button">删除</button>':''}
    ${c.missing?'<small>缺少音源</small>':toneLoadInFlight&&pendingPresetNavigation?.name===c.name?'<small>正在加载…</small>':''}</section>`).join('');
  function load(c, fromCatalogue=false) {
    if(c.missing)return toast('缺少此方案所需音源，请先安装对应音源');
    if(toneLoadInFlight){queuedToneLoad=()=>load(c,fromCatalogue);return;}
    if(latestBackendState.pluginLoading||latestBackendState.effectLoading)return toast('正在加载，请稍候');
    favoriteRequestedId=c.id;
    toneLoadInFlight=true;
    pendingPresetNavigation=c.index>=0?{kind:'preset',name:c.name}
      :{kind:c.kind==='swam'?'plugin':'published',name:c.name,styleId:c.styleId};
    pendingPresetNavigation.fromCatalogue=fromCatalogue;
    if(c.index>=0) nativeEvent('loadPreset',{index:c.index});
    else if(c.kind==='swam') nativeEvent('loadPlugin',{index:c.pluginIndex});
    else nativeEvent('loadPublishedTone',{id:c.catalogId});
    toast(`正在载入：${c.name}`);
    renderPresets();
  }
  $$('#preset-grid .instrument-preset-card').forEach((el,i)=>{
    el.onclick=e=>{
      if(e.target.closest('.tone-favorite')){toggleToneFavorite(cards[i].id);$('#preset-grid').querySelector(`[data-card-key="${CSS.escape(cards[i].id)}"] .tone-favorite`)?.focus({preventScroll:true});return;}
      if(e.target.closest('.card-drag-handle')) return;
      if(e.target.closest('.delete-tone')){nativeEvent('deletePreset',{id:cards[i].presetId});return;} load(cards[i],true);};
    el.onkeydown=e=>{if(e.target===el&&(e.key==='Enter'||e.key===' ')){e.preventDefault();load(cards[i],true);}};
  });
  renderToneFavorites(cards,load);
  let quick=$('#quick-tones');
  if(!quick){quick=document.createElement('div');quick.id='quick-tones';document.body.appendChild(quick);}
  quick.innerHTML=cards.map((c,i)=>`<button class="${latestBackendState.activeToneVariantId===c.id?'active':''}" data-tone="${i}">${escapeHtml(c.name)}${c.missing?' · 缺少音源':''}</button>`).join('');
  quick.querySelectorAll('button').forEach(b=>b.onclick=()=>load(cards[Number(b.dataset.tone)]));
  const compactList = $('#compact-tones');
  if (compactList) {
    compactList.innerHTML = '<h3>音色方案</h3>' + cards.map((c,i)=>`<button type="button" title="${escapeHtml(c.name)}" class="${latestBackendState.activeToneVariantId===c.id?'active':''}" aria-pressed="${latestBackendState.activeToneVariantId===c.id}" data-tone="${i}"><span>${escapeHtml(c.name)}</span>${c.missing?'<small>缺少音源</small>':''}</button>`).join('');
    compactList.querySelectorAll('button').forEach(b=>{
      b.onclick=()=>load(cards[Number(b.dataset.tone)]);
      const label=b.querySelector('span');
      const startScroll=()=>{
        label.classList.remove('scrolling');
        label.style.removeProperty('--tone-scroll-distance');
        label.style.removeProperty('--tone-scroll-duration');
        const distance=Math.max(0,label.scrollWidth-label.clientWidth);
        if(distance<2) return;
        label.style.setProperty('--tone-scroll-distance',`${distance}px`);
        label.style.setProperty('--tone-scroll-duration',`${Math.max(2.4,distance/24).toFixed(2)}s`);
        label.classList.add('scrolling');
      };
      const stopScroll=()=>label.classList.remove('scrolling');
      b.addEventListener('mouseenter',startScroll);
      b.addEventListener('mouseleave',stopScroll);
      b.addEventListener('focus',startScroll);
      b.addEventListener('blur',stopScroll);
    });
    window.stageUi?.compactList();
  }
}
renderPresets();
function closeQuickTones() {
  $('#quick-tones')?.classList.remove('open');
  document.body.classList.remove('quick-tones-open');
}
// Tone selection stays on the ordinary page; pointer hover must not open an overlay.
document.querySelector('.nav-item[data-page="sounds"]').addEventListener('click',closeQuickTones);

function updateLibraryContext() {
  const isKong = activeLibraryTab === 'kong';
  $('#library-context-title').textContent = isKong ? '已识别空音 Qin Engine V3' : '已识别 SWAM 音源';
  $('#library-context-status').textContent = '本地音源';
}

$$('.library-tab').forEach(button => button.addEventListener('click', () => {
  activeLibraryTab = button.dataset.library;
  $$('.library-tab').forEach(tab => {
    const selected = tab === button;
    tab.classList.toggle('active', selected);
    tab.setAttribute('aria-selected', String(selected));
  });
  updateLibraryContext();
  renderPresets();
  promptForKongLibraryIfNeeded();
}));
updateLibraryContext();
const previewParams = new URLSearchParams(window.location.search);
if (previewParams.get('library') === 'kong') $('.library-tab[data-library="kong"]')?.click();
if (previewParams.get('preview') === 'sounds') showPage('sounds');

const video = $('#video');
const videoFileInput = $('#video-file');
function updateVideoPresentation() {
  if(nativeVideoEngine){scheduleNativeVideoViewport();return;}
  const element=document.querySelector('#video'),card=document.querySelector('.video-card');
  if(!element || !nativeAccompanimentReady || !videoWantsPlaying || $('#score-local')?.hidden)return;
  const visible=!document.hidden && !document.body.classList.contains('presentation-hidden')
    && document.querySelector('#page-play')?.classList.contains('active') && card?.getClientRects().length>0;
  if(!visible) element.pause(); // Audio continues in the native transport.
  else nativeEvent('syncVideoPlayback',{generation:videoGeneration,position:element.currentTime});
}
function chooseVideoFile() {
  videoWantsPlaying = false;
  video.pause();
  if(nativeVideoEngine)nativeEvent('setVideoPlaybackState',{generation:videoGeneration,playing:false});
  if (window.__JUCE__?.backend?.emitEvent) {
    nativeEvent('chooseVideo');
  } else {
    videoFileInput.click();
  }
}
$('#choose-video').addEventListener('click', chooseVideoFile);
$('#change-video').addEventListener('click', chooseVideoFile);
videoFileInput.addEventListener('change', event => {
  const file = event.target.files[0];
  if (!file) return;
  selectedVideoFile = file;
  scorePreviewBrowserAudio = false;
  videoLoading = true;
  videoWantsPlaying = false;
  ++videoPlayRequest;
  videoGeneration += 1;
  videoSeekRevision=0;
  nativeVideoFinished=false;
  preparedVideoSource=null;restoringVideoPosition=null;usingPreparedVideo=false;
  lastVideoSyncAt = 0;
  videoSeekDragging=false;pendingVideoSeek=null;
  $('#seek').value = 0;
  $('#current-time').textContent = '00:00';
  $('#duration').textContent = '00:00';
  nativeAccompanimentReady = false;
  video.muted = false;
  triedVideoDataFallback = false;
  video.pause();
  video.style.display = 'none';
  $('#video-empty').style.display = 'grid';
  if (videoUrl) URL.revokeObjectURL(videoUrl);
  videoUrl = URL.createObjectURL(file);
  originalVideoSource=videoUrl;
  video.src = videoUrl;
  video.load();
  $('#video-name').textContent = file.name;
  $('#change-video').textContent = '更换视频';
  event.target.value = '';
  toast('正在载入视频…');
});
video.addEventListener('loadedmetadata', () => {
  if(nativeVideoEngine)return;
  videoLoading = false;
  if(restoringVideoPosition!==null)video.currentTime=restoringVideoPosition;
  else video.currentTime = 0;
  restoringVideoPosition=null;
  video.style.display = 'block';
  $('#video-empty').style.display = 'none';
  $('#duration').textContent = formatTime(video.duration);
  toast('视频已载入，可以播放');
});
video.addEventListener('error', () => {
  if(nativeVideoEngine)return;
  if(usingPreparedVideo && originalVideoSource) {
    usingPreparedVideo=false;restoringVideoPosition=restoringVideoPosition??(Number.isFinite(video.currentTime)?video.currentTime:0);
    videoLoading=true;video.src=originalVideoSource;video.load();return;
  }
  if (!triedVideoDataFallback && selectedVideoFile && selectedVideoFile.size <= 300 * 1024 * 1024) {
    triedVideoDataFallback = true;
    const reader = new FileReader();
    reader.onload = () => { video.src = reader.result; video.load(); };
    reader.onerror = () => toast('无法读取这个视频文件，请确认文件没有损坏');
    reader.readAsDataURL(selectedVideoFile);
    return;
  }
  const reason = video.error?.message || `浏览器错误代码 ${video.error?.code || '未知'}`;
  toast(`视频无法播放：${reason}`);
  window.fengyinVoice?.say('V037');
  $('#video-name').textContent = '视频编码不受支持，请转换为 H.264 + AAC';
});

function toggleVideo() {
  if(nativeVideoEngine) {
    if(!originalVideoSource)return toast('请先选择一个本地视频');
    if(!nativeAccompanimentReady)return toast('视频正在准备，请稍候');
    videoWantsPlaying=!videoWantsPlaying;
    if(videoWantsPlaying && nativeVideoFinished) {
      nativeVideoFinished=false;nativeVideoPosition=0;
      nativeEvent('seekVideo',{generation:videoGeneration,position:0,seekRevision:++videoSeekRevision});
    }
    nativeEvent('setVideoPlaybackState',{generation:videoGeneration,playing:videoWantsPlaying});
    $('#play-button').textContent=videoWantsPlaying?'Ⅱ':'▶';
    return;
  }
  if (!video.src) { window.fengyinVoice?.say('V038'); return toast('请先选择一个本地视频'); }
  if (videoLoading || (window.__JUCE__?.backend?.emitEvent && !nativeAccompanimentReady && !scorePreviewBrowserAudio))
    return toast('视频正在准备，请稍候');
  videoWantsPlaying = !videoWantsPlaying;
  const request = ++videoPlayRequest;
  if (!videoWantsPlaying) {
    video.pause();
    nativeEvent('setVideoPlaybackState',{generation:videoGeneration,playing:false,position:video.currentTime});
    applyPreparedVideoSource();
  } else {
    if(nativeAccompanimentReady && (nativeVideoFinished || video.ended)) {
      nativeVideoFinished=false;video.currentTime=0;
      nativeEvent('seekVideo',{generation:videoGeneration,position:0,seekRevision:++videoSeekRevision});
    }
    video.play().catch(error => {
    if (request !== videoPlayRequest) return;
    videoWantsPlaying = false;
    if (error.name !== 'AbortError') toast('暂时无法播放，请重新选择视频');
  });
  }
}
$('#play-button').addEventListener('click', toggleVideo);
video.addEventListener('playing', () => { if(nativeVideoEngine)return; if (videoLoading || !videoWantsPlaying) { video.pause(); return; } document.body.classList.add('video-playing'); nativeEvent('setVideoPlaybackState',{generation:videoGeneration,playing:true,position:video.currentTime}); $('#play-button').textContent='Ⅱ';updateVideoPresentation(); });
video.addEventListener('pause', () => { if(nativeVideoEngine)return; document.body.classList.remove('video-playing'); if (!videoLoading && (!nativeAccompanimentReady || !videoWantsPlaying)) nativeEvent('setVideoPlaybackState',{generation:videoGeneration,playing:false,position:video.currentTime}); $('#play-button').textContent=videoWantsPlaying?'Ⅱ':'▶'; });
video.addEventListener('ended', () => {
  if(nativeVideoEngine)return;
  document.body.classList.remove('video-playing');
  if(nativeAccompanimentReady)return; // The picture must not truncate the audio tail.
  videoWantsPlaying = false;nativeEvent('setVideoPlaybackState',{generation:videoGeneration,playing:false,position:video.currentTime});
});
video.addEventListener('timeupdate', () => {
  if(nativeVideoEngine)return;
  $('#current-time').textContent = formatTime(video.currentTime);
  if(!videoSeekDragging) $('#seek').value = video.duration ? video.currentTime / video.duration * 100 : 0;
  const now = performance.now();
  if(latestBackendState.audioTimingEnabled && videoWantsPlaying && !video.paused && video.getVideoPlaybackQuality) {
    const quality=video.getVideoPlaybackQuality();
    if(videoMetricsBaseline?.generation!==videoGeneration)videoMetricsBaseline={generation:videoGeneration,time:now,frames:quality.totalVideoFrames,dropped:quality.droppedVideoFrames};
    if(now-videoMetricsBaseline.time>=5000) {
      const frames=quality.totalVideoFrames-videoMetricsBaseline.frames,dropped=quality.droppedVideoFrames-videoMetricsBaseline.dropped;
      nativeEvent('videoPlaybackMetrics',{generation:videoGeneration,fps:Math.max(0,frames-dropped)*1000/(now-videoMetricsBaseline.time),dropped:Math.max(0,dropped),width:video.videoWidth,height:video.videoHeight,proxy:usingPreparedVideo,clockCorrections:videoClockCorrections});
      videoMetricsBaseline={generation:videoGeneration,time:now,frames:quality.totalVideoFrames,dropped:quality.droppedVideoFrames};
    }
  } else videoMetricsBaseline=null;
  if (!videoLoading && !videoSeekDragging && videoWantsPlaying && nativeAccompanimentReady && now-lastVideoSyncAt > 750) {
    lastVideoSyncAt = now;
    nativeEvent('syncVideoPlayback',{generation:videoGeneration,position:video.currentTime});
  }
});
function applyPreparedVideoSource() {
  if(nativeVideoEngine)return;
  if(!preparedVideoSource || videoWantsPlaying || videoLoading || videoSeekDragging
      || recording || screenRecordingBusy || Number(latestBackendState?.breath||0)>.01) return;
  const source=preparedVideoSource;preparedVideoSource=null;
  if(Number(source.generation)!==videoGeneration)return;
  restoringVideoPosition=Number.isFinite(video.currentTime)?video.currentTime:0;
  usingPreparedVideo=true;videoLoading=true;video.src=source.url;video.load();
}
window.__JUCE__?.backend?.addEventListener('videoPlaybackPrepared',source=>{
  if(Number(source?.generation)!==videoGeneration || !source.url || !nativeAccompanimentReady)return;
  preparedVideoSource=source;applyPreparedVideoSource();
});
$('#seek').addEventListener('input', event => {
  const duration=nativeVideoEngine?nativeVideoDuration:video.duration;
  if(!duration) return;
  pendingVideoSeek = event.target.value / 100 * duration;
  $('#current-time').textContent = formatTime(pendingVideoSeek);
});
function commitVideoSeek() {
  videoSeekDragging = false;
  if(pendingVideoSeek === null || !Number.isFinite(pendingVideoSeek)) return;
  const position=pendingVideoSeek;pendingVideoSeek=null;
  nativeVideoFinished=false;
  if(nativeVideoEngine)nativeVideoPosition=position;
  else video.currentTime=position;
  lastVideoSyncAt=performance.now();
  nativeEvent('seekVideo',{generation:videoGeneration,position,seekRevision:++videoSeekRevision});
}
$('#seek').addEventListener('pointerdown',()=>{videoSeekDragging=true;});
$('#seek').addEventListener('change',commitVideoSeek);
$('#seek').addEventListener('pointerup',commitVideoSeek);
$('#seek').addEventListener('pointercancel',()=>{videoSeekDragging=false;pendingVideoSeek=null;});
function applyVideoPlaybackClock(clock) {
  if(nativeVideoEngine)return;
  if(Number(clock?.generation)!==videoGeneration || videoSeekDragging || pendingVideoSeek!==null
      || Number(clock.seekRevision??0)!==videoSeekRevision
      || videoLoading || !nativeAccompanimentReady) return;
  if(typeof clock.finished==='boolean')nativeVideoFinished=clock.finished;
  if(!videoWantsPlaying)return;
  if(!clock.playing) {
    if(clock.finished) {nativeVideoFinished=true;videoWantsPlaying=false;video.pause();$('#play-button').textContent='▶';}
    return;
  }
  const position=Number(clock.position);
  if(document.hidden || document.body.classList.contains('presentation-hidden')
      || !document.querySelector('#page-play')?.classList.contains('active') || !$('.video-card')?.getClientRects().length)return;
  if(Number.isFinite(position) && !video.seeking && Math.abs(video.currentTime-position)>.35) {
    ++videoClockCorrections;video.currentTime=position;
  }
  if(video.paused && !video.ended)video.play().catch(()=>{});
}
window.__JUCE__?.backend?.addEventListener('videoPlaybackClock',applyVideoPlaybackClock);
// The native player owns the single A/V clock. JS never loads or seeks a
// second decoder, and only sends explicit user commands and viewport changes.
function hideNativeVideoViewport() {
  nativeViewportLast='';
  nativeEvent('nativeVideoViewport',{session:videoWebSession,epoch:nativeViewportEpoch,revision:++nativeViewportRevision,visible:false});
}
function acceptNativeViewportEpoch(epoch) {
  if(!Number.isSafeInteger(epoch) || epoch<nativeViewportEpoch)return;
  if(epoch!==nativeViewportEpoch){nativeViewportEpoch=epoch;nativeViewportLast='';}
  scheduleNativeVideoViewport();
}
window.__JUCE__?.backend?.addEventListener('nativeVideoViewportReset',event=>{
  if(event?.session===videoWebSession)acceptNativeViewportEpoch(Number(event.epoch));
});
let scheduleOnlineScoreViewport = () => {};
function scheduleNativeVideoViewport() {
  scheduleOnlineScoreViewport();
  if(nativeViewportFrame || !nativeVideoEngine)return;
  nativeViewportFrame=requestAnimationFrame(reportNativeVideoViewport);
}
function reportNativeVideoViewport() {
  nativeViewportFrame=0;
  const surface=$('#native-video-surface'),rect=surface.getBoundingClientRect();
  const blocked=document.body.classList.contains('quick-tones-open') || Array.from(document.querySelectorAll('.dialog-backdrop,[role="dialog"],[role="menu"],[aria-modal="true"],.guide-overlay,.onboarding-overlay'))
    .some(e=>e.getClientRects().length>0 && getComputedStyle(e).visibility!=='hidden');
  const visible=nativeVideoEngine && nativeAccompanimentReady && !$('#score-local')?.hidden && !blocked && !document.hidden
    && !document.body.classList.contains('presentation-hidden')
    && $('#page-play').classList.contains('active') && rect.width>0 && rect.height>0;
  const payload={session:videoWebSession,epoch:nativeViewportEpoch,generation:videoGeneration,x:Math.round(rect.x),y:Math.round(rect.y),width:Math.round(rect.width),height:Math.round(rect.height),visible};
  const key=JSON.stringify(payload);
  if(key!==nativeViewportLast){nativeViewportLast=key;nativeEvent('nativeVideoViewport',{...payload,revision:++nativeViewportRevision});}
}
new ResizeObserver(scheduleNativeVideoViewport).observe($('#native-video-surface'));
window.addEventListener('resize',()=>{nativeViewportLast='';scheduleNativeVideoViewport();});
document.addEventListener('scroll',scheduleNativeVideoViewport,true);
const nativeViewportObserver=new MutationObserver(scheduleNativeVideoViewport);
nativeViewportObserver.observe(document.body,{attributes:true,attributeFilter:['class']});
function observeNativeVideoDialogs(root=document) {
  root.querySelectorAll('#license-lock,.dialog-backdrop,[role="dialog"],[role="menu"],[aria-modal="true"],.guide-overlay,.onboarding-overlay').forEach(e=>
    nativeViewportObserver.observe(e,{attributes:true,attributeFilter:['hidden','class','style']}));
}
observeNativeVideoDialogs();
// The guide creates its dialog after app.js has finished loading.
new MutationObserver(records=>{
  if(records.some(r=>Array.from(r.addedNodes).some(n=>n.nodeType===1))){
    observeNativeVideoDialogs();scheduleNativeVideoViewport();
  }
}).observe(document.body,{childList:true});
window.__JUCE__?.backend?.addEventListener('nativeVideoState',state=>{
  acceptNativeViewportEpoch(Number(state?.viewportEpoch));
  // Native playback survives a web document reload. Every authoritative
  // snapshot can repair a missed one-shot videoSelected event without seeking
  // or restarting the native player, or resetting an in-flight user seek.
  if(state?.engine==='vlc' && state.url && Number(state.generation)>=videoGeneration
      && (!nativeVideoEngine || Number(state.generation)!==videoGeneration))
    receiveVideoSelection({...state,restored:true});
  if(!nativeVideoEngine || Number(state?.generation)!==videoGeneration)return;
  if(Number(state.seekRevision)<videoSeekRevision)return;
  videoSeekRevision=Number(state.seekRevision)||0;
  nativeAccompanimentReady=!!state.ready;
  videoLoading=!state.ready && !state.error;
  nativeVideoDuration=Math.max(0,Number(state.duration)||0);
  nativeVideoPosition=Math.max(0,Number(state.position)||0);
  nativeVideoFinished=!!state.finished;
  videoWantsPlaying=!!state.playing;
  document.body.classList.toggle('video-playing',videoWantsPlaying);
  $('#play-button').textContent=videoWantsPlaying?'Ⅱ':'▶';
  $('#duration').textContent=formatTime(nativeVideoDuration);
  if(!videoSeekDragging && pendingVideoSeek===null){
    $('#current-time').textContent=formatTime(nativeVideoPosition);
    $('#seek').value=nativeVideoDuration?nativeVideoPosition/nativeVideoDuration*100:0;
  }
  $('#video-empty').style.display='none';
  if(state.error && state.error!==nativeVideoLastError)toast(state.error);
  nativeVideoLastError=state.error||'';
  scheduleNativeVideoViewport();
});
const videoVolumeControl=$('#video-volume');
video.volume=Number(videoVolumeControl.value)/100;
let videoVolumeGesture=null,videoVolumeSendTimer=0;
function sendVideoVolume() {
  clearTimeout(videoVolumeSendTimer);videoVolumeSendTimer=0;
  nativeEvent('setVideoVolume',{value:Number(videoVolumeControl.value)/100});
}
function updateVideoVolume(send = true) {
  const value=Math.max(0,Math.min(100,Number(videoVolumeControl.value)||0));
  video.volume=value/100;
  $('#video-volume-value').textContent=`${value.toFixed(1).replace(/\.0$/,'')}%`;
  videoVolumeControl.setAttribute('aria-valuetext',`${value.toFixed(1)}%`);
  if(send && !videoVolumeSendTimer)videoVolumeSendTimer=setTimeout(sendVideoVolume,33);
}
videoVolumeControl.addEventListener('input',updateVideoVolume);
videoVolumeControl.addEventListener('change',sendVideoVolume);
// Relative dragging: touching the short track must not jump to its absolute
// position. A full sweep spans >=480 CSS px; arrows retain 0.1% fine steps.
videoVolumeControl.addEventListener('pointerdown',e=>{
  if(e.button!==0 || videoVolumeGesture)return;
  e.preventDefault();videoVolumeControl.focus();
  videoVolumeGesture={id:e.pointerId,x:e.clientX,value:Number(videoVolumeControl.value),
    span:Math.max(480,videoVolumeControl.getBoundingClientRect().width*4)};
  videoVolumeControl.setPointerCapture(e.pointerId);
});
videoVolumeControl.addEventListener('pointermove',e=>{
  if(!videoVolumeGesture || e.pointerId!==videoVolumeGesture.id)return;
  const g=videoVolumeGesture;
  videoVolumeControl.value=String(g.value+(e.clientX-g.x)*100/g.span);
  updateVideoVolume();
});
function endVideoVolumeGesture(e) {
  if(!videoVolumeGesture || (e?.pointerId!==undefined && e.pointerId!==videoVolumeGesture.id))return;
  const id=videoVolumeGesture.id;videoVolumeGesture=null;
  if(videoVolumeControl.hasPointerCapture(id))videoVolumeControl.releasePointerCapture(id);
  sendVideoVolume();
}
for(const type of ['pointerup','pointercancel','lostpointercapture'])videoVolumeControl.addEventListener(type,endVideoVolumeGesture);
window.addEventListener('blur',()=>endVideoVolumeGesture());
const videoCard = $('.video-card');
const fullscreenButton = $('#fullscreen');
function setNativeVideoExpanded(active) {
  hideNativeVideoViewport();
  document.body.classList.toggle('video-expanded',!!active);
  fullscreenButton.textContent=active?'退出全屏':'全屏';
  fullscreenButton.setAttribute('aria-label',active?'退出视频全屏':'视频全屏');
  nativeViewportLast='';scheduleNativeVideoViewport();
}
async function toggleFullscreen() {
  // A native VLC HWND cannot enter WebView2's DOM fullscreen/top layer.
  // FengYin's full layout already fills the display: expand the video inside
  // that same parent window, keeping native render and HTML controls aligned.
  if(nativeVideoEngine) {
    setNativeVideoExpanded(!document.body.classList.contains('video-expanded'));return;
  }
  try {
    if (document.fullscreenElement) await document.exitFullscreen();
    else if (videoCard.requestFullscreen) await videoCard.requestFullscreen();
    else return toast('当前系统不支持视频全屏');
  } catch (error) {
    toast(`无法切换全屏：${error?.message || '请重试'}`);
  }
}
fullscreenButton.addEventListener('click', toggleFullscreen);
document.addEventListener('fullscreenchange', () => {
  nativeViewportLast='';scheduleNativeVideoViewport();
  const active = document.fullscreenElement === videoCard;
  fullscreenButton.textContent = active ? '退出全屏' : '全屏';
  fullscreenButton.setAttribute('aria-label', active ? '退出视频全屏' : '视频全屏');
});

function formatTime(seconds) {
  if(!Number.isFinite(seconds)) return '00:00';
  const minutes = Math.floor(seconds / 60).toString().padStart(2,'0');
  const rest = Math.floor(seconds % 60).toString().padStart(2,'0');
  return `${minutes}:${rest}`;
}

function fitPerformanceHeight() {
  if(compactMode || !$('#page-play').classList.contains('active'))return;
  const page=$('#page-play'),main=page.closest('main');
  const bottom=Number.parseFloat(getComputedStyle(main).paddingBottom)||0;
  page.style.setProperty('--play-available-height',Math.max(0,innerHeight-page.getBoundingClientRect().top-bottom)+'px');
  requestVisualFrame();
}
$('#theme').addEventListener('change', event => { document.body.dataset.theme = event.target.value; updateStaticTheme(); requestVisualFrame(); });
const themeSelect=$('#theme'), themeButton=$('#theme-button');
const themeMenu=document.createElement('div');
themeMenu.id='theme-choice-menu';themeMenu.className='inline-choice';themeMenu.hidden=true;
themeMenu.setAttribute('role','menu');themeMenu.setAttribute('aria-label','切换主题');
document.body.append(themeMenu);
function updateThemeButton() {
  const name = themeSelect.selectedOptions[0]?.textContent;
  themeButton.firstElementChild.textContent = name ? `主题：${name}` : '主题';
  nativeEvent('windowAction',{action:`exit-theme:${themeSelect.value}`});
}
updateThemeButton();
themeSelect.addEventListener('change',updateThemeButton);

const exitConfirmation = $('#exit-confirmation');
window.fengyinShowExitConfirmation = () => {
  if (!exitConfirmation.open) exitConfirmation.showModal();
  scheduleNativeVideoViewport();
  return true;
};
function finishExitConfirmation(confirmed) {
  exitConfirmation.close();
  scheduleNativeVideoViewport();
  nativeEvent('windowAction',{action:confirmed ? 'confirm-exit' : 'cancel-exit'});
}
$('#confirm-exit').addEventListener('click',()=>finishExitConfirmation(true));
$('#cancel-exit').addEventListener('click',()=>finishExitConfirmation(false));
exitConfirmation.addEventListener('cancel',event=>{
  event.preventDefault();
  finishExitConfirmation(false);
});
$('#bend-range-button').setAttribute('aria-haspopup','menu');
function positionChoice(menu,button){const r=button.getBoundingClientRect();menu.style.maxHeight=Math.max(80,r.top-16)+'px';const box=menu.getBoundingClientRect();menu.style.left=Math.max(8,Math.min(innerWidth-box.width-8,r.right-box.width))+'px';menu.style.top=Math.max(8,r.top-box.height-7)+'px';}
function closeThemeMenu(){themeMenu.hidden=true;themeButton.setAttribute('aria-expanded','false');}
themeButton.onclick=()=>{
  if(!themeMenu.hidden)return closeThemeMenu();
  themeMenu.replaceChildren();
  for(const option of themeSelect.options){
    const b=document.createElement('button');b.type='button';b.dataset.theme=option.value;
    b.textContent=option.textContent;b.setAttribute('role','menuitemradio');
    b.setAttribute('aria-checked',String(option.value===themeSelect.value));
    b.onclick=()=>{themeSelect.value=option.value;themeSelect.dispatchEvent(new Event('change'));closeThemeMenu();themeButton.focus();};
    themeMenu.append(b);
  }
  themeMenu.hidden=false;themeButton.setAttribute('aria-expanded','true');
  themeMenu.style.width=themeButton.getBoundingClientRect().width+'px';
  positionChoice(themeMenu,themeButton);themeMenu.querySelector('[aria-checked=true]')?.focus();
};
themeMenu.addEventListener('keydown',event=>{
  const buttons=[...themeMenu.children], i=buttons.indexOf(document.activeElement);
  if(event.key==='Escape'){event.preventDefault();closeThemeMenu();themeButton.focus();}
  if(event.key==='ArrowDown'||event.key==='ArrowUp'){
    event.preventDefault();buttons[(i+buttons.length+(event.key==='ArrowDown'?1:-1))%buttons.length]?.focus();
  }
});
document.addEventListener('pointerdown',e=>{if(!themeMenu.contains(e.target)&&!themeButton.contains(e.target))closeThemeMenu();if(!$('#bend-range-dialog').contains(e.target)&&!$('#bend-range-button').contains(e.target))$('#bend-range-dialog').hidden=true;});
document.addEventListener('keydown',e=>{if(e.key==='Escape'){closeThemeMenu();$('#bend-range-dialog').hidden=true;}});
window.addEventListener('resize',()=>{closeThemeMenu();$('#bend-range-dialog').hidden=true;});
$('#master-volume').addEventListener('input', event => {
  $('#master-volume-value').textContent = `${event.target.value}%`;
  nativeEvent('setMasterVolume', {value:Number(event.target.value)/100});
});
function updateTransposeDisplay(targetKey) {
  selectedTargetKey = ((Math.round(Number(targetKey) || 0) % 12) + 12) % 12;
  $('#performance-key').value = String(selectedTargetKey);
  $('#performance-key').hidden=true;
  const label=$('#transpose-key > span');
  if(label)label.textContent=`演奏调：${['C','降D','D','降E','E','F','升F','G','降A','A','降B','B'][selectedTargetKey]}`;
}
let octaveShift = 0;
function displayOctaveShift(value) {
  octaveShift = Math.min(4,Math.max(-4,Math.trunc(Number(value) || 0)));
  $('#transpose-octave-value').textContent = octaveShift > 0 ? `+${octaveShift}` : String(octaveShift);
  $('[data-octave-step="-1"]').disabled = octaveShift === -4;
  $('[data-octave-step="1"]').disabled = octaveShift === 4;
}
function changePerformanceKey(value) {
  updateTransposeDisplay(value);
  nativeEvent('setKeyTranspose', {targetKey:selectedTargetKey});
  window.fengyinVoice?.say(`V026_${String(selectedTargetKey + 1).padStart(2,'0')}`);
}
$('#performance-key').addEventListener('change', event => changePerformanceKey(event.target.value));
$('#transpose-octave').addEventListener('click',event=>{
  const button = event.target.closest('[data-octave-step]');
  if (!button || button.disabled) return;
  displayOctaveShift(octaveShift + Number(button.dataset.octaveStep));
  nativeEvent('setOctaveShift',{octaves:octaveShift});
});
$('#transpose-key').addEventListener('click',()=>{
  $('#transpose-octave').hidden = Boolean(latestBackendState.stageId);
  $('#transpose-current-name').textContent=['C调','降D调','D调','降E调','E调','F调','升F调','G调','降A调','A调','降B调','B调'][selectedTargetKey];
  $$('#transpose-grid [data-key]').forEach(b=>b.classList.toggle('active',Number(b.dataset.key)===selectedTargetKey));
  $('#transpose-dialog').hidden=false;
});
$('#transpose-grid').addEventListener('click',event=>{
  const button=event.target.closest('[data-key]');if(!button)return;
  changePerformanceKey(button.dataset.key);$('#transpose-dialog').hidden=true;
});
$('#cancel-transpose').addEventListener('click',()=>{$('#transpose-dialog').hidden=true;});
$('#transpose-dialog').addEventListener('click',event=>{if(event.target===$('#transpose-dialog'))$('#transpose-dialog').hidden=true;});
updateTransposeDisplay(0);
$('#music-tempo').addEventListener('click',event=>{
  const button=event.target.closest('[data-tempo]');if(!button)return;
  const mode=Number(button.dataset.tempo);window.__JUCE__?.backend?.emitEvent('setMusicTempo',{mode});
  window.fengyinVoice?.say(['MT_SLOW','MT_MEDIUM','MT_FAST'][mode]);
});
function renderBendRange(state) {
  bendState = state;
  const loaded = !!state.pluginLoaded && !state.pluginLoading;
  const key = state.bendPreferenceKey || '';
  const recommended = Math.max(1,Math.min(4,Number(state.bendRecommended)||1));
  $('#bend-range-button').disabled = !loaded;
  $('#bend-range-value').textContent = !loaded ? '—' : state.bendRangeApplied ? `±${state.bendRange}` : '待设置';
  $('#bend-range-button').title = loaded && !state.bendRangeApplied ? '音源弯音参数尚未确认，请打开设置查看' : '';
  if (key !== lastBendKey) {
    clearTimeout(bendHintTimer);
    $('#bend-hint').textContent = state.bendRangeRemembered && state.bendRangeApplied
      ? `已记住弯音范围±${state.bendRange}，可在此修改` : `推荐弯音范围±${recommended}，可在此修改`;
    $('#bend-hint').hidden = !loaded;
    bendHintTimer = setTimeout(() => { $('#bend-hint').hidden = true; }, 8000);
    lastBendKey = key;
    if (!$('#bend-range-dialog').hidden) {
      $('#bend-range-dialog').hidden = true;
      bendBusy = false;
      toast('乐器已切换，请重新打开弯音设置');
    }
  }
}
function showBendConfirmation() {
  const name = bendState.instrumentChineseName || '当前';
  $('#bend-confirm-message').textContent = `确定将${name}乐器的弯音范围修改为±${bendSelection}？点击确定系统将记住您的选择，下次再演奏${name}乐器时自动切换到您设定的弯音范围。`;
  $$('#bend-range-options button').forEach(button => {
    const selected=Number(button.dataset.bend)===bendSelection;
    button.classList.toggle('active',selected);button.setAttribute('aria-checked',String(selected));
    button.disabled=bendBusy;
  });
  $('#confirm-bend-range').disabled = bendBusy;
}
$('#bend-range-button').addEventListener('click', () => {
  if(!$('#bend-range-dialog').hidden){$('#bend-range-dialog').hidden=true;return;}
  bendDialogKey = bendState.bendPreferenceKey;
  bendSelection = bendState.bendRange || bendState.bendRecommended || 1;
  bendBusy = false;
  $('#bend-result-message').textContent = '';
  $('#reset-bend-range').disabled = false;
  showBendConfirmation();
  $('#bend-range-dialog').hidden = false;
  positionChoice($('#bend-range-dialog'),$('#bend-range-button'));
  $('#bend-range-options button.active')?.focus();
});
$('#bend-range-options').addEventListener('click', event => {
  const button = event.target.closest('[data-bend]');
  if (!button || bendBusy) return;
  bendSelection = Number(button.dataset.bend);
  showBendConfirmation();
  commitBendRange(false);
});
function commitBendRange(reset) {
  if (bendBusy || bendDialogKey !== bendState.bendPreferenceKey) return;
  bendBusy = true;
  showBendConfirmation();
  $('#confirm-bend-range').disabled = true;
  $('#reset-bend-range').disabled = true;
  $('#bend-result-message').textContent = '正在设置…';
  nativeEvent('setBendRange', {key:bendDialogKey, value:bendSelection, reset});
  if (!window.__JUCE__?.backend?.emitEvent) {
    renderBendRange({...bendState,bendRange:reset?bendState.bendRecommended:bendSelection,bendRangeApplied:true,bendRangeRemembered:!reset});
    $('#bend-range-dialog').hidden = true;
    bendBusy = false;
    toast('原型演示：安装版会修改音源并记住选择');
  }
}
$('#confirm-bend-range').addEventListener('click', () => commitBendRange(false));
$('#reset-bend-range').addEventListener('click', () => commitBendRange(true));
$('#close-bend-range').addEventListener('click', () => { $('#bend-range-dialog').hidden = true; $('#bend-range-button').focus(); });
$('#bend-range-dialog').addEventListener('keydown', event => { if (event.key === 'Escape') $('#close-bend-range').click(); });
window.__JUCE__?.backend?.addEventListener('bendRangeResult', result => {
  bendBusy = false;
  showBendConfirmation();
  $('#confirm-bend-range').disabled = false;
  $('#reset-bend-range').disabled = false;
  $('#bend-result-message').textContent = result.message || '';
  if (result.success) { $('#bend-range-dialog').hidden = true; toast(result.message); }
});
const performanceReverb = $('#performance-reverb');
performanceReverb.addEventListener('pointerdown', () => { reverbDragging = true; });
performanceReverb.addEventListener('pointerup', () => { reverbDragging = false; });
performanceReverb.addEventListener('pointercancel', () => { reverbDragging = false; });
performanceReverb.addEventListener('change', () => { reverbDragging = false; });
performanceReverb.addEventListener('input', event => {
  const value = Number(event.target.value);
  $('#performance-reverb-value').textContent = `${value}%`;
  nativeEvent('setPerformanceReverb', {value:value/100});
});

const techniqueDialog = $('#technique-dialog');
const techniqueHint = $('#technique-learn-hint');
function sourceDescription(mapping) {
  if (!mapping || !Number(mapping.sourceType)) return '未设置';
  if (Number(mapping.sourceType) === 1) return `控制器 CC${mapping.sourceNumber}`;
  if (Number(mapping.sourceType) === 2) return '吹嘴/按键压力（Aftertouch）';
  if (Number(mapping.sourceType) === 3) return '弯音摇杆';
  if (Number(mapping.sourceType) === 4) return `功能按键（音符 ${mapping.sourceNumber}）`;
  return '已设置';
}
function renderTechniqueMappings(force = false) {
  if (!techniquePlan.length && currentInstrument) techniquePlan = buildAdaptiveTechniquePlan(currentInstrument.instrumentKey, latestBackendState);
  techniquePlan.forEach(item => { if (!['off','hardware','breath'].includes(item.mode)) item.mode = 'breath'; });
  const list = $('#technique-list');
  const signature = JSON.stringify([techniquePlan, techniqueSensitivity, window.fengyinTechniqueLearning]);
  if (!force && signature === techniqueRenderSignature) return;
  if (!force && list.contains(document.activeElement) && /^(SELECT|INPUT)$/.test(document.activeElement.tagName)) return;
  techniqueRenderSignature = signature;
  if (!techniquePlan.length) {
    list.innerHTML = '<div class="adapter-empty"><b>请先选择音色方案</b><span>风吟只展示当前乐器真正需要的技巧</span></div>';
    $('#technique-more').hidden = true;
    return;
  }
  list.innerHTML = techniquePlan.map(item => {
    const hardware = item.mode === 'hardware';
    const mapped = sourceDescription(item) !== '未设置';
    const modeLabels = item.id === 'mute' ? {off:'关闭',hardware:'按键控制'} : item.id === 'vibrato' ? {off:'关闭',breath:'自动',hardware:'咬嘴控制'} : {off:'关闭',breath:'自动',hardware:'按键控制'};
    const heading = item.id === 'vibrato' ? '颤音' : item.id === 'growl' ? '嘶吼音' : item.name === '技巧音色' ? item.name : '其他技巧';
    return `<article class="technique-card ${item.featured ? '' : 'secondary'}" data-technique-id="${item.id}">
      <div class="technique-card-head"><div class="technique-card-title"><h3>${heading}</h3></div><span class="technique-card-state">${item.mode === 'off' ? '已关闭' : hardware ? (mapped ? '已映射' : '待映射') : '自动控制'}</span></div>
      <div class="technique-control"><div class="technique-mode-buttons" role="group" aria-label="${heading}控制方式">${Object.entries(modeLabels).map(([value,label]) => `<button type="button" data-technique-mode="${value}" aria-pressed="${item.mode === value}">${label}</button>`).join('')}</div><div class="technique-map-actions" aria-label="${item.id === 'vibrato' ? '咬嘴控制' : '按键控制'}的映射设置" ${hardware ? '' : 'hidden'}><button type="button" class="learn-source">${Number(window.fengyinTechniqueLearning) === item.index ? '等待操作…' : mapped ? '重新映射' : '点击映射'}</button><button type="button" class="clear-source" ${mapped?'':'hidden'}>清除映射</button></div></div>
    </article>`;
  }).join('');
  $$('#technique-list .learn-source').forEach(button => button.addEventListener('click', event => {
    event.preventDefault(); event.stopPropagation();
    const item = techniquePlan.find(entry => entry.id === button.closest('.technique-card')?.dataset.techniqueId);
    if (item) startTechniqueLearning(item,false);
  }));
  $('#technique-more').hidden = true;
}
$('#technique-list').addEventListener('click',event=>{
  const button=event.target.closest('.clear-source');if(!button)return;
  const item=techniquePlan.find(entry=>entry.id===button.closest('[data-technique-id]')?.dataset.techniqueId);
  if(!item)return;
  nativeEvent('removeTechniqueMapping',{technique:item.index});
  window.fengyinVoice?.cleared(item.name);
  const saved=techniqueMappings.find(entry=>entry.id===item.id);
  if(saved){saved.sourceType=0;saved.sourceNumber=-1;saved.toggle=false;}
  item.sourceType=0;item.sourceNumber=-1;window.fengyinTechniqueLearning=-1;
  renderTechniqueMappings(true);
});
function startTechniqueLearning(item,inline = false) {
  window.fengyinVoice?.learning(item.name);
  window.fengyinTechniqueLearning = item.index;
  nativeEvent('beginTechniqueLearn', {techniqueId:item.id,toggle:false});
  const ewiSoloGlide = item.id === 'mute' && latestBackendState.ewiSoloGlideLearning;
  const glideInstruction = '先松开滑音条，再触碰一次并松手，等待映射完成。';
  if (inline) {
    $('#adapter-inline-hint').textContent = ewiSoloGlide
      ? glideInstruction : `正在识别“${item.name}”：请操作一次对应按键、摇杆或吹嘴……`;
    renderAdapterTechniqueGrid();
    if (!window.__JUCE__?.backend?.emitEvent) window.setTimeout(() => {
      const target=techniquePlan.find(entry=>entry.id===item.id); if(target){target.sourceType=1;target.sourceNumber=74;}
      window.fengyinTechniqueLearning=-1; $('#adapter-inline-hint').textContent=`✓ “${item.name}”映射成功，切换音源后仍然有效。`; renderAdapterTechniqueGrid();
    },700);
    return;
  }
  techniqueHint.textContent = `正在识别“${item.name}”：请在 10 秒内操作一次吹嘴、摇杆或按键……`;
  $('#learning-dialog-title').textContent = `正在识别“${item.name}”`;
  $('#learning-dialog-message').textContent = ewiSoloGlide
    ? glideInstruction
    : '请操作一次希望用于这项技巧的按键、摇杆或吹嘴。普通音符和气息波动会自动忽略。弯音信号不参与映射；咬嘴若输出弯音，请在电吹管上改为连续CC。同一控制器映射两项技巧会同时触发。';
  $('#technique-learning-dialog').hidden = false;
  renderTechniqueMappings();
}

function adapterTechniqueItems() {
  return mergeBackendTechniquePlan(currentInstrument?.instrumentKey || latestBackendState.instrumentKey || '',latestBackendState,techniqueMappings);
  if (adapterMode === 'hardware') {
    // Hardware roles are device-level mappings and must stay available even
    // before an instrument has been loaded.  Do not derive this panel from
    // the current instrument technique plan: doing so hid function keys 2/3
    // whenever the audio engine temporarily reported no active plug-in.
    return mergeBackendTechniquePlan('', latestBackendState, techniqueMappings)
      .map(item => ({...item,mode:'hardware'}));
  }

  const continuous = new Set(['vibrato','growl','flutter','overblow','breathNoise','bowPressure']);
  const key = currentInstrument?.instrumentKey || latestBackendState.instrumentKey || '';
  return buildTechniquePlan(key)
    .filter(item => continuous.has(item.id))
    .map(item => {
      const saved = techniqueMappings.find(mapping => mapping.id === item.id);
      const mode = saved && [0,1,3].includes(Number(saved.mode)) ? 'breath' : 'off';
      return {...item,mode,enabled:mode !== 'off',
        strength:Number.isFinite(Number(saved?.strength)) ? Math.round(Number(saved.strength) * 100) : item.strength};
    });
}

function updateLocalTechniqueConfiguration(id, mode, strength) {
  let saved = techniqueMappings.find(mapping => mapping.id === id);
  if (!saved) {
    saved = {id,mode:mode === 'off' ? 4 : 1,strength};
    techniqueMappings.push(saved);
  } else {
    saved.mode = mode === 'off' ? 4 : 1;
    saved.strength = strength;
  }
}

function renderAdapterTechniqueGrid() {
  const grid = $('#adapter-technique-grid');
  if (!grid) return;
  techniquePlan = adapterTechniqueItems();
  const list=$('#technique-list');
  if (list.parentElement !== grid) { grid.replaceChildren(list); }
  renderTechniqueMappings();
  return;
  const hardware = adapterMode === 'hardware';
  const items = adapterTechniqueItems();
  const signature = JSON.stringify([items, adapterMode, window.fengyinTechniqueLearning]);
  if (signature === adapterRenderSignature) return;
  if (grid.contains(document.activeElement) && /^(SELECT|INPUT)$/.test(document.activeElement.tagName)) return;
  adapterRenderSignature = signature;
  grid.innerHTML = items.map(item => {
    const mapped = sourceDescription(item) !== '未设置';
    const learning = Number(window.fengyinTechniqueLearning) === Number(item.index);
    return `<article class="adapter-technique-item" data-technique-id="${escapeHtml(item.id)}">
      <header><span>${item.icon}</span><div><h3>${escapeHtml(item.name)}</h3><small>${escapeHtml(item.description)}</small></div></header>
      ${hardware
        ? `<div class="adapter-map-actions"><button class="adapter-map-source ${learning ? 'learning' : ''}" type="button">${learning ? '等待操作…' : mapped ? `✓ ${escapeHtml(sourceDescription(item))}` : '点击映射'}</button>${mapped?'<button class="adapter-clear-source" type="button">清除</button>':''}</div>`
        : `<div class="adapter-breath-controls"><label class="adapter-technique-toggle"><input type="checkbox" ${item.enabled === false ? '' : 'checked'}><span>${item.enabled === false ? '已关闭' : '已开启'}</span></label><small>曲线与深度由音源方案决定</small></div>`}
    </article>`;
  }).join('');
  $$('.adapter-map-source').forEach(button => button.addEventListener('click', event => {
    event.preventDefault();
    event.stopPropagation();
    const item = items.find(candidate => candidate.id === button.closest('[data-technique-id]')?.dataset.techniqueId);
    if (item) startTechniqueLearning(item,true);
  }));
  $$('.adapter-clear-source').forEach(button => button.addEventListener('click', event => {
    event.preventDefault();event.stopPropagation();
    const item=items.find(candidate=>candidate.id===button.closest('[data-technique-id]')?.dataset.techniqueId);
    if(!item)return;
    nativeEvent('removeTechniqueMapping',{technique:item.index});
    window.fengyinVoice?.cleared(item.name);
    item.sourceType=0;item.sourceNumber=-1;renderAdapterTechniqueGrid();
  }));
  $$('#adapter-technique-grid .adapter-technique-toggle input').forEach(input => input.addEventListener('change', event => {
    const id = input.closest('[data-technique-id]')?.dataset.techniqueId;
    const item = items.find(candidate => candidate.id === id);
    if (!item) return;
    item.enabled = event.target.checked;
    item.mode = item.enabled ? 'breath' : 'off';
    updateLocalTechniqueConfiguration(id,item.mode,Number(item.strength || 50)/100);
    nativeEvent('setTechniqueConfiguration',{techniqueId:id,mode:item.mode,strength:Number(item.strength || 50)/100});
    window.fengyinVoice?.speakText(`已${item.enabled?'开启':'关闭'}${item.name}气息控制。`);
    adapterRenderSignature=''; renderAdapterTechniqueGrid();
  }));
  $$('#adapter-technique-grid input[type="range"]').forEach(input => input.addEventListener('input', event => {
    const id = input.closest('[data-technique-id]')?.dataset.techniqueId;
    const item = items.find(candidate => candidate.id === id);
    const value = Number(event.target.value);
    event.target.nextElementSibling.textContent = `${value}%`;
    if (item) item.strength = value;
    updateLocalTechniqueConfiguration(id,'breath',value/100);
    nativeEvent('setTechniqueConfiguration',{techniqueId:id,mode:'breath',strength:value/100});
  }));
}

function setAdapterMatchPhase(phase, state = latestBackendState) {
  adapterMatchPhase = phase;
  const connected = !!state.deviceConnected;
  const guide = $('#adapter-inline-guide');
  const badge = $('#adapter-match-badge');
  const button = $('#adapter-match');
  const progress = $$('.adapter-match-progress span');
  guide.classList.toggle('matching', phase === 'waiting' || phase === 'matching');
  guide.classList.toggle('ready', phase === 'ready');
  $('#adapter-guide-detail').hidden = phase !== 'waiting' && phase !== 'matching';
  progress.forEach((item,index) => item.classList.toggle('active', index <= ({idle:0,waiting:0,matching:1,ready:2}[phase] ?? 0)));
  if (!connected) {
    badge.textContent = '等待连接'; badge.classList.remove('ready'); button.disabled = true; button.textContent = '开始匹配';
    $('#adapter-guide-title').textContent = '请先连接电吹管';
    $('#adapter-guide-detail').textContent = '';
    return;
  }
  button.disabled = false;
  if (phase === 'waiting') {
    badge.textContent = '等待吹气'; badge.classList.remove('ready'); button.textContent = '正在等待…';
    $('#adapter-guide-title').textContent = '请长吹一口气';
    $('#adapter-guide-detail').textContent = '';
  } else if (phase === 'matching') {
    badge.textContent = '正在匹配'; badge.classList.remove('ready'); button.textContent = '正在匹配…';
    $('#adapter-guide-title').textContent = '正在自动匹配呼吸信号';
    $('#adapter-guide-detail').textContent = '';
  } else if (phase === 'ready') {
    badge.textContent = '匹配完成'; badge.classList.add('ready'); button.textContent = '重新匹配';
    $('#adapter-guide-title').textContent = '匹配完成，可以开始吹奏';
    $('#adapter-guide-detail').textContent = '';
  } else {
    badge.textContent = '尚未匹配'; badge.classList.remove('ready'); button.textContent = '开始匹配';
    $('#adapter-guide-title').textContent = '点击“开始匹配”';
    $('#adapter-guide-detail').textContent = '';
  }
}

function setGuidedMatchPhase(phase) {
  if (!guidedMatch || guidedMatch.phase === phase) return;
  guidedMatch.phase = phase;
  const overlay = $('#guided-match');
  overlay.dataset.phase = phase;
  $('#guided-match-title').textContent = phase === 'matched' ? '匹配成功'
    : phase === 'ambiguous' ? '只吹气，别按滑音条、别咬吹嘴'
    : phase === 'disconnected' ? '电吹管连接已变化' : '请长吹一口气';
  $('#guided-match-action').textContent = phase === 'matched' ? '确定' : '取消';
}
function beginGuidedMatch(origin, state = latestBackendState) {
  if (guidedMatch || !state.deviceConnected || !state.deviceIdentifier || !window.__JUCE__?.backend?.emitEvent) return;
  const {deviceIdentifier, connectionGeneration} = state;
  const openFrom = document.activeElement;
  guidedMatch = {origin, openFrom, request: ++guidedMatchSerial, deviceIdentifier, connectionGeneration};
  adapterAutoOpenedFor = `${deviceIdentifier}/${connectionGeneration}`;
  if (!$('#midi-connection-dialog').hidden) closeMidiConnection();
  setGuidedMatchPhase('waiting');
  $('.app-shell').inert = true;
  $('#guided-match').hidden = false;
  $('#guided-match-action').focus();
  nativeEvent('beginBreathMatch',{request:guidedMatch.request,deviceIdentifier,connectionGeneration});
}
function finishGuidedMatch() {
  if (!guidedMatch) return;
  const {origin, openFrom, phase, request} = guidedMatch;
  const completed = phase === 'matched';
  if (!completed) nativeEvent('cancelBreathMatch',{request});
  guidedMatch = null;
  $('#guided-match').hidden = true;
  $('.app-shell').inert = false;
  if (completed && origin !== 'adapter') showPage('sounds');
  else if (!completed && origin !== 'adapter') openMidiConnection();
  else openFrom?.focus();
  refreshMidiMatchButton();
}
function refreshMidiMatchButton() {
  $('#midi-start-match').hidden = !latestBackendState.deviceConnected
    || latestBackendState.deviceMatched === true || latestBackendState.breathMatched === true;
}
$('#adapter-match')?.addEventListener('click', () => beginGuidedMatch('adapter'));
$('#adapter-match-report')?.addEventListener('click', () => nativeEvent('exportBreathMatchReport'));
$('#guided-match-action').addEventListener('click',finishGuidedMatch);
$('#guided-match').addEventListener('keydown',event=>{
  event.stopPropagation();
  if (event.key==='Tab') {event.preventDefault();$('#guided-match-action').focus();}
  if (event.key==='Escape') {event.preventDefault();finishGuidedMatch();}
});
$$('[data-adapter-mode]').forEach(button => button.addEventListener('click', () => {
  adapterMode = button.dataset.adapterMode;
  $$('[data-adapter-mode]').forEach(item => item.classList.toggle('active', item === button));
  globalTechniqueMode = adapterMode;
  $('#adapter-inline-hint').textContent = adapterMode === 'hardware'
    ? '映射一次即可用于所有音源；请选择一项技巧后操作对应按键、摇杆或吹嘴。'
    : '选择需要由气息控制的技巧；曲线与深度在音源插件中调整并保存到方案。';
  renderAdapterTechniqueGrid();
}));
function openTechniqueDialog() {
  if (!currentPluginLoaded || !currentInstrument) return toast('请先选择并加载一个音色方案');
  if (!techniquePlan.length) techniquePlan = buildAdaptiveTechniquePlan(currentInstrument.instrumentKey, latestBackendState);
  $('#technique-dialog-title').textContent = '演奏技巧';
  $('#technique-dialog-subtitle').textContent = `${latestBackendState.deviceName || '当前电吹管'} · 映射一次，切换乐器继续使用`;
  $('#technique-ready').textContent = `已开启 ${techniquePlan.filter(item => item.mode !== 'off' && item.pluginSupported).length} 项`;
  techniqueDialog.hidden = false;
  techniqueHint.textContent = '保留音源方案的技巧曲线；硬件控制请点击“点击映射”。';
  renderTechniqueMappings();
}
$('#close-technique-dialog').addEventListener('click', () => {
  nativeEvent('cancelTechniqueLearn');
  techniqueDialog.hidden = true;
});
$('#close-technique-dialog-top').addEventListener('click', () => {
  nativeEvent('cancelTechniqueLearn');
  techniqueDialog.hidden = true;
});
document.addEventListener('keydown', event => {
  if (event.key === 'Escape' && !techniqueDialog.hidden) {
    nativeEvent('cancelTechniqueLearn');
    techniqueDialog.hidden = true;
  }
});
techniqueDialog.addEventListener('click', event => {
  if (event.target === techniqueDialog) {
    nativeEvent('cancelTechniqueLearn');
    techniqueDialog.hidden = true;
  }
});
$('#technique-list').addEventListener('click',event=>{
  const button=event.target.closest('[data-technique-mode]');
  if(!button || button.disabled)return;
  const item=techniquePlan.find(entry=>entry.id===button.closest('.technique-card')?.dataset.techniqueId);
  if(!item)return;
  item.mode=button.dataset.techniqueMode;
  nativeEvent('setTechniqueConfiguration',{techniqueId:item.id,mode:item.mode,strength:item.strength/100});
  window.fengyinVoice?.say(item.id==='vibrato' ? (item.mode==='off'?'V058_01':item.mode==='hardware'?'NEW_VIB_HARDWARE':'V057_01')
    :item.id==='growl'?(item.mode==='off'?'V058_02':item.mode==='hardware'?'NEW_GROWL_HARDWARE':'V057_02')
    :item.mode==='off'?'NEW_OTHER_OFF':'NEW_OTHER_ON');
  renderTechniqueMappings(true);
});
window.__JUCE__?.backend?.addEventListener('techniqueConfigurationResult',result=>{
  if(result?.success===false)toast(result.message || '技巧配置未生效');
});
$('#technique-list').addEventListener('change', event => {
  const card = event.target.closest('.technique-card');
  if (!card) return;
  const item = techniquePlan.find(entry => entry.id === card.dataset.techniqueId);
  if (!item) return;
  if (event.target.matches('.growl-sensitivity')) {
    techniqueSensitivity = event.target.value;
    techniqueHint.textContent = `嘶吼音灵敏度：${event.target.selectedOptions[0].textContent}`;
    nativeEvent('setGrowlSensitivity', {sensitivity:techniqueSensitivity});
    return;
  }
  if (event.target.matches('.technique-control select')) {
    item.mode = event.target.value;
    const wording = {off:'已关闭此技巧映射',breath:'已改用气息控制，使用音源方案中的曲线',hardware:'请点击“点击映射”'};
    techniqueHint.textContent = wording[item.mode];
    nativeEvent('setTechniqueConfiguration', {techniqueId:item.id,mode:item.mode,strength:item.strength/100});
    renderTechniqueMappings(true);
    if (item.mode === 'hardware' && sourceDescription(item) === '未设置') startTechniqueLearning(item,false);
  }
  if (event.target.matches('input[type="range"]')) {
    item.strength = Number(event.target.value);
    nativeEvent('setTechniqueConfiguration', {techniqueId:item.id,mode:item.mode,strength:item.strength/100});
    const label = event.target.closest('.technique-strength')?.querySelector('b');
    if (label) label.textContent = item.strength < 40 ? '自然' : item.strength < 70 ? '适中' : '明显';
  }
});
$('#technique-more').addEventListener('click', event => {
  const expanded = $('#technique-list').classList.toggle('show-more');
  event.currentTarget.textContent = expanded ? '收起次要技巧⌃' : '显示更多可用技巧⌄';
});
$$('[data-tech-global]').forEach(button => button.addEventListener('click', () => {
  globalTechniqueMode = button.dataset.techGlobal;
  $$('[data-tech-global]').forEach(item => item.classList.toggle('active', item === button));
  techniquePlan.forEach(item => { item.mode = globalTechniqueMode; });
  $('#technique-mode-summary').textContent = globalTechniqueMode === 'hardware' ? '硬件控制' : '气息控制';
  techniquePlan.forEach(item => nativeEvent('setTechniqueConfiguration', {techniqueId:item.id,mode:item.mode,strength:item.strength/100}));
  renderTechniqueMappings();
}));
$('#cancel-technique-learning').addEventListener('click', () => {
  nativeEvent('cancelTechniqueLearn');
  window.fengyinTechniqueLearning = -1;
  $('#technique-learning-dialog').hidden = true;
  techniqueHint.textContent = '已取消识别，原有技巧设置保持不变。';
  renderTechniqueMappings();
});

let recordingRequestPending=false;
const recordControl=$('#record');
function renderRecordControl(state=latestBackendState){
  const saving=!!(state.recordingSaving||state.screenRecordingStopping||state.audioRecordingStopping);
  const preparing=recordingRequestPending||!!state.recordingPreparing;
  const active=!!(state.recording||state.screenRecordingBusy);
  const menuOpen=!$('#record-menu').hidden;
  const next=saving?'saving':preparing?'preparing':active?'recording':menuOpen?'menu':'idle';
  const labels={idle:'开始录制',menu:'开始录制',preparing:'准备中 · 取消',recording:'录制中 · 停止',saving:'正在保存'};
  recordControl.dataset.recordState=next;
  setTextIfChanged(recordControl,labels[next]);
  recordControl.disabled=saving;
  recordControl.setAttribute('aria-busy',String(saving||preparing));
  recordControl.setAttribute('aria-haspopup',active||preparing?'false':'menu');
}
function closeRecordingMenu(){
  $('#record-menu').hidden=true;recordControl.setAttribute('aria-expanded','false');renderRecordControl();
}
function positionRecordingMenu(){
  const menu=$('#record-menu'),anchor=$('#record').getBoundingClientRect();
  menu.style.left=`${Math.max(8,Math.min(innerWidth-menu.offsetWidth-8,anchor.left))}px`;
  menu.style.top=`${Math.max(8,Math.min(innerHeight-menu.offsetHeight-8,anchor.top-menu.offsetHeight-8))}px`;
}
$('#record').addEventListener('click',()=>{
  if(recordControl.disabled)return;
  if(recordingRequestPending||latestBackendState.recordingPreparing){nativeEvent('cancelRecordingPreparation');return;}
  if(recording||screenRecordingBusy){nativeEvent(screenRecordingBusy?'toggleScreenRecording':'toggleRecording');return;}
  const open=$('#record-menu').hidden;$('#record-menu').hidden=!open;$('#record').setAttribute('aria-expanded',String(open));renderRecordControl();if(open){positionRecordingMenu();$('#record-menu button').focus();}
});
$$('[data-record-kind]').forEach(button=>button.addEventListener('click',()=>{
  closeRecordingMenu();$('#record-success').hidden=true;
  if(!window.__JUCE__?.backend)return toast('请在Windows风吟中使用录制功能');
  if(recording||screenRecordingBusy||recordingRequestPending)return;
  recordingRequestPending=true;renderRecordControl();
  // Start native preparation immediately. Native prompt playback runs alongside it.
  nativeEvent(button.dataset.recordKind==='video'?'toggleScreenRecording':'toggleRecording',window.fengyinVoice?.recordingPreferences?.()||{announce:false,volume:.45});
}));
document.addEventListener('pointerdown',event=>{if(!event.target.closest('#record-menu,.record-control'))closeRecordingMenu();});
document.addEventListener('keydown',event=>{if(event.key==='Escape')closeRecordingMenu();});
window.addEventListener('resize',()=>{closeRecordingMenu();$('#record-success').hidden=true;});
window.__JUCE__?.backend?.addEventListener('screenRecordingMessage',message=>toast(String(message)));
$('#recording-manager').addEventListener('click', () => nativeEvent('showRecordings'));
$('#recording-location-change').addEventListener('click', () => nativeEvent('chooseRecordingLocation'));
$('#recording-location-previous').addEventListener('click', () => nativeEvent('openPreviousRecordingLocation'));

function renderRecordingLocation(state) {
  const path = $('#recording-location-path');
  if (state.recordingLocation) path.textContent = state.recordingLocation;
  const previous = $('#recording-location-previous');
  previous.hidden = !state.previousRecordingLocation;
  previous.title = state.previousRecordingLocation || '';
  const change = $('#recording-location-change');
  change.disabled = !!(state.recording || state.screenRecordingBusy || state.checkingRecordingLocation);
  change.textContent = state.checkingRecordingLocation ? '检查中…' : '更改';
}

window.__JUCE__?.backend?.addEventListener('recordingResult',result=>{
  const banner=$('#record-success');banner.hidden=!result?.success&&!result?.canRecover;if(banner.hidden)return;
  $('#record-recover').hidden=!result?.canRecover;
  banner.querySelector('span').textContent=String(result.message||'录制成功！在这里查看录制文件');
  const anchor=$('#recording-manager').getBoundingClientRect(),left=Math.max(8,Math.min(innerWidth-banner.offsetWidth-8,anchor.left));
  banner.style.left=`${left}px`;banner.style.top=`${Math.max(8,anchor.top-banner.offsetHeight-12)}px`;
  banner.querySelector('i').style.left=`${Math.max(12,Math.min(banner.offsetWidth-18,anchor.left+anchor.width/2-left))}px`;
  if(result.cleanupWarning)toast('录制已保存，但部分临时文件未能清理，请在“临时文件”中查看。');
});
$('#record-result-close').addEventListener('click',()=>{$('#record-success').hidden=true;});
$('#record-recover').addEventListener('click',()=>{$('#record-success').hidden=true;nativeEvent('resumeScreenRecording');});

function trialTimeText(seconds) {
  const safe = Math.max(0, Number(seconds) || 0);
  return `${Math.ceil(safe / 60)}分钟`;
}

function renderLicenseState(state = {}) {
  const permanent = !!state.activated;
  const trialActive = !!state.trialActive;
  const trialExpired = !!state.trialExpired;
  const lock = $('#license-lock');
  $('#license-title').classList.toggle('green', permanent || trialActive);
  $('#start-trial').hidden = permanent || trialActive || trialExpired;
  $('#license-code').hidden=permanent;$('#activate').hidden=permanent;
  $('.license-code-label').hidden=permanent;
  if (permanent) {
    $('#license-title').textContent = '已永久激活';
    lock.hidden = true;
    return;
  }
  if (trialActive) {
    $('#license-title').textContent = `完整试用中 · 剩余${trialTimeText(state.trialRemainingSeconds)}`;
    lock.hidden = true;
    return;
  }
  lock.hidden = false;
  $('#license-lock-primary').dataset.action = trialExpired ? 'activate' : 'trial';
  $('#license-lock-primary').textContent = trialExpired ? '输入永久激活码' : '开始1小时完整试用';
  $('#license-lock-kicker').textContent = trialExpired ? '完整试用已结束' : '欢迎使用风吟';
  $('#license-lock-title').textContent = trialExpired ? '激活后继续演奏' : '开始1小时完整试用';
  $('#license-lock-message').textContent = trialExpired
    ? '试用期间保存的设置会继续保留。完成永久激活后，全部功能会立即恢复。'
    : '请准备好电吹管和软音源后再开始。点击后将连续计算1小时，全部功能均可使用。';
  $('#license-title').textContent = trialExpired ? '1小时试用已结束' : '可开始1小时完整试用';
}

function startFullTrial() {
  if (window.__JUCE__?.backend?.emitEvent) {
    nativeEvent('startTrial');
    toast('正在开始1小时完整试用…');
    return;
  }
  const startedAt = Date.now();
  localStorage.setItem('fengyin-prototype-trial-1.1.6-start', String(startedAt));
  renderLicenseState({trialActive:true, trialRemainingSeconds:60*60});
  toast('1小时完整试用已开始');
}

$('#start-trial').addEventListener('click', startFullTrial);
$('#license-lock-primary').addEventListener('click', event => {
  if (event.currentTarget.dataset.action === 'activate') return nativeEvent('showActivation');
  startFullTrial();
});
$('#license-lock-activate').addEventListener('click', () => nativeEvent('showActivation'));
$('#license-lock-copy').addEventListener('click', () => {
  nativeEvent('copyMachineCode');
  toast('机器码已复制');
});

$('#activate').addEventListener('click', () => {
  if (window.__JUCE__?.backend?.emitEvent) {
    const code = $('#license-code').value.trim();
    if (code.length < 8) return toast('请输入完整激活码');
    nativeEvent('activate', {code});
    toast('正在验证激活码…');
    return;
  }
  const code = $('#license-code').value.trim();
  if (code.length < 8) return toast('请输入至少 8 位激活码');
  localStorage.setItem('fengyin-prototype-license','active');
  renderLicenseState({activated:true});
  toast('原型激活成功');
});

$('#scan-swam').addEventListener('click', () => {
  nativeEvent('scanPlugins'); $('#scan-title').textContent='正在扫描…'; $('#scan-label').textContent='请稍候，扫描不会阻塞演奏'; toast('正在扫描 SWAM 与 VST3 音源…');
  if (!window.__JUCE__?.backend?.emitEvent) window.setTimeout(() => {
    availableInstruments = [
      {name:'SWAM Soprano Sax 3',label:'高音萨克斯 · SWAM Soprano Sax 3',chineseName:'高音萨克斯',isSwam:true},
      {name:'SWAM Trumpet',label:'小号 · SWAM Trumpet',chineseName:'小号',isSwam:true},
      {name:'Kontakt 8',label:'Kontakt 8',chineseName:'Kontakt',isSwam:false},
      {name:'三体音源',label:'三体音源',chineseName:'三体音源',isSwam:false}
    ];
    $('#instrument-select').innerHTML = '<optgroup label="可用的 SWAM 音源"><option value="0">高音萨克斯 · SWAM Soprano Sax 3</option><option value="1">小号 · SWAM Trumpet</option></optgroup><optgroup label="暂未支持"><option value="2">Kontakt 8（暂未支持）</option><option value="3">三体音源（暂未支持）</option></optgroup>';
    $('#scan-title').textContent='重新扫描音源'; $('#scan-label').textContent='已分类可用与暂未支持音源'; $('#plugin-status').textContent='找到 2 个可用 SWAM 音源；2 个其他音源已列为暂未支持。';
    renderPresets();
  }, 650);
});
$('#load-instrument').addEventListener('click', () => {
  const index = Number($('#instrument-select').value);
  if (!Number.isInteger(index) || index < 0) return toast('请先扫描并选择一个乐器音源');
  if (!isSupportedInstrument(availableInstruments[index])) return toast('当前版本尚未支持所选音源，请关注后续版本升级。');
  nativeEvent('loadPlugin', {index}); toast('正在加载所选音源…');
});
$('#instrument-select').addEventListener('change', () => {
  if (customToneMode !== 'create') return;
  customSourceReady=false;
  if (!$('#instrument-select').value) {
    $('#open-instrument').disabled=true; $('#custom-effects-step').hidden=true; return;
  }
  const index = Number($('#instrument-select').value);
  if (!Number.isInteger(index) || index < 0) {
    $('#open-instrument').disabled=true; $('#custom-effects-step').hidden=true; return;
  }
  if (!isSupportedInstrument(availableInstruments[index])) {
    $('#instrument-select').value=''; return toast('当前版本尚未支持此音源');
  }
  pendingPresetNavigation={kind:'custom-create',name:availableInstruments[index]?.chineseName||availableInstruments[index]?.name||'乐器音源'};
  $('#instrument-load-state').textContent='正在加载音源…'; $('#open-instrument').disabled=true;
  nativeEvent('loadPlugin',{index});
});
$('#open-instrument').addEventListener('click', () => { toast('正在打开音源界面…'); nativeEvent('openPlugin'); });
$('#load-effect').addEventListener('click', () => {
  if($('#effect-select').value==='')return toast('请先扫描并选择一个外部效果器');
  const index = Number($('#effect-select').value);
  if (!Number.isInteger(index) || index < 0) return toast('请先选择一个外部效果器');
  nativeEvent('loadEffect', {index}); toast('正在加载效果器…');
});
$('#remove-effect').addEventListener('click', () => { if(latestBackendState.djSourceChain || latestBackendState.externalReverb){toast('混响插槽已保留，可在列表中旁通或打开调节');return;} nativeEvent('removeEffect'); toast('已移除外部效果器'); });
$('#open-effect').addEventListener('click', () => { toast('正在打开效果器界面…'); nativeEvent('openEffect'); });

function updateBuiltinEffects() {
  const eq = Number($('#eq-tone').value);
  const reverb = Number($('#reverb-mix').value);
  const warmth = Number($('#tone-warmth')?.value || 20);
  $('#eq-label').textContent = eq === 0 ? '自然' : `${eq > 0 ? '明亮度 +' : '温暖度 +'}${Math.abs(eq)}`;
  $('#reverb-label').textContent = `强度 ${reverb}%`;
  nativeEvent('setBuiltinEffects', {eq:eq/100,warmth:warmth/100,reverb:reverb/100});
}
['#eq-tone','#reverb-mix'].forEach(id => $(id).addEventListener('input', updateBuiltinEffects));
const audioControls = ['#audio-driver-select','#audio-output-select','#audio-rate-select','#audio-buffer-select'].map(id => $(id));
let audioSettingsApplying = false;
let audioSettingsSnapshot;

function setAudioOptions(select, values, selected, label) {
  const items = Array.isArray(values) ? values : [];
  select.replaceChildren(...items.map(value => {
    const option = document.createElement('option');
    option.value = String(value);
    option.textContent = label(value);
    return option;
  }));
  if (items.length && items.map(String).includes(String(selected))) select.value = String(selected);
}

function setAudioControlsBusy(busy) {
  audioSettingsApplying = busy;
  audioControls.forEach(control => { control.disabled = busy; });
  $('#audio-apply-status').classList.toggle('audio-saving', busy);
  if (busy) $('#audio-apply-status').textContent = '正在应用并保存声音设置…';
}

function applyInlineAudioSettings(driverChanged = false) {
  if (audioSettingsApplying || ($('#audio-driver-select').value === 'ASIO' && !$('#audio-output-select').value)) return;
  if (!window.__JUCE__?.backend?.emitEvent) return toast('原型模式：安装版会立即应用并保存');
  setAudioControlsBusy(true);
  nativeEvent('applyAudioSettings', {
    type:$('#audio-driver-select').value,
    output:driverChanged ? '' : $('#audio-output-select').value,
    sampleRate:driverChanged ? 48000 : Number($('#audio-rate-select').value),
    bufferSize:driverChanged ? 128 : Number($('#audio-buffer-select').value)
  });
}

$('#audio-driver-select').addEventListener('change', () => {
  const driver = $('#audio-driver-select').value;
  if (driver === 'ASIO' && audioSettingsSnapshot?.type !== 'ASIO') {
    const output = $('#audio-output-select');
    setAudioOptions(output, ['', ...(audioSettingsSnapshot?.asioOutputs || [])], '', name => name || '请选择 ASIO 驱动');
    $('#audio-rate-select').disabled = true;
    $('#audio-buffer-select').disabled = true;
    return;
  }
  applyInlineAudioSettings(true);
});


['#audio-output-select','#audio-rate-select','#audio-buffer-select'].forEach(id => $(id).addEventListener('change', () => applyInlineAudioSettings(false)));

window.__JUCE__?.backend?.addEventListener('pauseForDriverChange', () => {
  videoWantsPlaying = false;
  ++videoPlayRequest;
  video.pause();
});


function renderSmartAdapter(state) {
  const connected = !!state.deviceConnected;
  const loaded = !!state.pluginLoaded;
  const matched = state.deviceMatched === true || state.breathMatched === true;
  const instrumentKey = state.instrumentKey || currentInstrument?.instrumentKey || inferInstrumentKey(state.pluginName || '');
  if (loaded && (!techniquePlan.length || currentInstrument?.instrumentKey !== instrumentKey)) techniquePlan = buildAdaptiveTechniquePlan(instrumentKey, state);
  $('#adapter-kicker').textContent = !connected ? '等待连接设备'
    : matched ? '已完成设备匹配'
    : state.deviceRecognized ? '已识别型号，等待匹配' : '发现新的电吹管';
  $('#adapter-device-name').textContent = connected ? (state.deviceName || state.deviceProfileName || '电吹管已连接') : '尚未连接电吹管';
  $('#adapter-summary').textContent = '';
  if (!connected) setAdapterMatchPhase('idle',state);
  else if (state.breathMatching) setAdapterMatchPhase('matching',state);
  else if (matched) setAdapterMatchPhase('ready',state);
  else if (adapterMatchPhase === 'idle' || adapterMatchPhase === 'ready') setAdapterMatchPhase('idle',state);
  renderAdapterTechniqueGrid();
}

// Device-scoped input response. The backend owns the curve and the effective
// breath meter; never apply a second mapping in the browser.
const sensitivityInput=$('#breath-sensitivity'),sensitivityValue=$('#breath-sensitivity-value');
let sensitivityGesture='',sensitivityPending=null,sensitivityFrame=0,sensitivityPointer=false,sensitivityLastPreview=0;
const sensitivityDevice=state=>`${state.deviceIdentifier||''}/${state.connectionGeneration??-1}`;
function drawBreathSensitivity(strength){
  strength=Math.max(-100,Math.min(100,Math.round(Number(strength)||0)));
  sensitivityInput.value=100-strength;
  sensitivityValue.textContent=strength>0?`+${strength}`:String(strength);
  const ratio=(100-strength)/200;
  sensitivityValue.style.left=`clamp(24px,calc(${ratio*100}% + ${10-ratio*20}px),calc(100% - 24px))`;
  sensitivityInput.setAttribute('aria-valuetext',`${strength>0?'轻松':strength<0?'困难':'适中'}，${strength}`);
}
function renderBreathSensitivity(state){
  const device=sensitivityDevice(state),connected=!!state.deviceConnected&&!!state.deviceIdentifier;
  if(sensitivityGesture&&sensitivityGesture!==device){sensitivityGesture='';sensitivityPointer=false;sensitivityPending=null;cancelAnimationFrame(sensitivityFrame);sensitivityFrame=0;}
  sensitivityInput.disabled=!connected;
  $('#breath-sensitivity-device').textContent=connected?(state.deviceName||'当前电吹管'):'连接电吹管后可调节';
  if(sensitivityPending&&(sensitivityPending.device!==device||Number(state.breathSensitivity)===sensitivityPending.strength||performance.now()>sensitivityPending.until))sensitivityPending=null;
  if(!sensitivityGesture&&!sensitivityPending)drawBreathSensitivity(connected?state.breathSensitivity:0);
}
function sendBreathSensitivity(commit){
  const state=latestBackendState,device=sensitivityDevice(state);
  if(!state.deviceConnected||!sensitivityGesture||sensitivityGesture!==device)return;
  const strength=100-Number(sensitivityInput.value);
  nativeEvent('setBreathSensitivity',{strength,commit,deviceIdentifier:state.deviceIdentifier,connectionGeneration:state.connectionGeneration});
  if(commit)sensitivityPending={device,strength,until:performance.now()+1800};
}
sensitivityInput.addEventListener('pointerdown',event=>{
  if(sensitivityInput.disabled)return;
  const rect=sensitivityInput.getBoundingClientRect(),thumb=rect.left+10+(rect.width-20)*Number(sensitivityInput.value)/200;
  if(Math.abs(event.clientX-thumb)>24){event.preventDefault();return;}
  sensitivityPointer=true;
  sensitivityGesture=sensitivityDevice(latestBackendState);
});
sensitivityInput.addEventListener('keydown',()=>{sensitivityPointer=false;});
sensitivityInput.addEventListener('input',()=>{
  if(sensitivityInput.disabled)return;
  if(!sensitivityGesture)sensitivityGesture=sensitivityDevice(latestBackendState);
  let position=Number(sensitivityInput.value);
  if(sensitivityPointer)for(const anchor of [0,100,200])if(Math.abs(position-anchor)<=2){position=anchor;break;}
  drawBreathSensitivity(100-position);
  if(!sensitivityFrame)sensitivityFrame=requestAnimationFrame(()=>{
    sensitivityFrame=0;const now=performance.now();
    if(now-sensitivityLastPreview>=32){sensitivityLastPreview=now;sendBreathSensitivity(false);}
  });
});
function commitBreathSensitivity(){
  cancelAnimationFrame(sensitivityFrame);sensitivityFrame=0;
  if(sensitivityGesture)sendBreathSensitivity(true);sensitivityGesture='';sensitivityPointer=false;
}
sensitivityInput.addEventListener('change',commitBreathSensitivity);
sensitivityInput.addEventListener('pointerup',commitBreathSensitivity);
sensitivityInput.addEventListener('pointercancel',commitBreathSensitivity);
sensitivityInput.addEventListener('blur',commitBreathSensitivity);
drawBreathSensitivity(0);

let backendControlSignature = '';
function backendControlsChanged(state) {
  const controls = {...state};
  // These counters/meters have a fast path below. They must not rebuild every
  // hidden settings panel, artwork and style selector at the audio-meter rate.
  for (const key of ['breath','rawBreath','instrumentPeak','outputLeftPeak','outputRightPeak',
    'audioCpu','audioXruns','callbackOverruns','overloadSamples','droppedMidiEvents','note','noteSerial','noteReceived','videoClock']) delete controls[key];
  const signature = JSON.stringify(controls);
  if (signature === backendControlSignature) return false;
  backendControlSignature = signature;
  return true;
}
function updateRealtimePresentation(state) {
  const active = !!(state.pluginLoaded && state.deviceConnected) || !!originalVideoSource || !!state.recording;
  if (document.body.classList.contains('realtime-rendering') !== active)
    document.body.classList.toggle('realtime-rendering', active);
}
function renderBackendMeters(packet,replace=false) {
  const state=replace?packet:{...latestBackendState,...packet};
  const visualSignature = value=>JSON.stringify([Math.round(Number(value.breath||0)*127),Math.round(Number(value.instrumentPeak||0)*200),Math.round(Number(value.outputLeftPeak||0)*200),Math.round(Number(value.outputRightPeak||0)*200),!!value.pluginLoaded]);
  const visualChanged = visualSignature(state) !== visualSignature(latestBackendState);
  acceptStaffNote(state);
  latestBackendState = state || {};
  hardwareBreath = state.deviceConnected ? Math.max(0,Math.min(100,Number(state.breath || 0)*100)) : null;
  if (Number.isFinite(Number(state.audioCpu))) setTextIfChanged($('#cpu'),`${Math.round(Number(state.audioCpu)*100)}%`);
  setTextIfChanged(document.querySelector('.sidebar-status small'),!state.deviceConnected ? '点击连接'
    : state.noteReceived ? '气息与音符信号正常'
    : Number(state.breath || 0) > 0.02 ? '已收到气息，尚未收到音符' : '已连接，等待吹奏信号');
  updateRealtimePresentation(state);
  if (visualChanged) requestVisualFrame();
}
window.__JUCE__?.backend?.addEventListener('backendMeterState',packet=>renderBackendMeters(packet));
window.__JUCE__?.backend?.addEventListener('backendState', state => {
  if(state.videoClock)applyVideoPlaybackClock(state.videoClock);
  renderBackendMeters(state,true);
  renderBreathSensitivity(state);
  if (!backendControlsChanged(state)) return;
  renderRecordingLocation(state);
  renderBendRange(state);
  $$('#music-tempo [data-tempo]').forEach(button=>{const active=Number(button.dataset.tempo)===Number(state.musicTempoMode??1);button.classList.toggle('active',active);button.setAttribute('aria-pressed',String(active));});
  $('#music-tempo').title='调整自动颤音介入和风吟混响预延迟；咬颤保持音色方案设置。';
  if(!localStorage.getItem('fy-music-tempo-v1-guide')){localStorage.setItem('fy-music-tempo-v1-guide','yes');toast('颤音速度默认中速：慢速低于80，中速80至120，快速高于120 BPM。可调整自动颤音和混响预延迟。');window.fengyinVoice?.say('MT_GUIDE');}
  if (!sessionStorage.getItem('fy-performance-key-v3-notice')) {
    sessionStorage.setItem('fy-performance-key-v3-notice','yes');
    toast('演奏调模式：请先将电吹管设置为C调，再选择演奏调。');
  }
  if (state.pitchMappingNeedsRemap && !sessionStorage.getItem('fy-pitch-remap-'+state.deviceIdentifier)) {
    sessionStorage.setItem('fy-pitch-remap-'+state.deviceIdentifier,'yes');
    toast('旧弯音技巧映射已解除。弯音专用，请用CC、压力或按键重新映射技巧。');
  }
  if (typeof state.compactMode === 'boolean' && state.compactMode !== compactMode) applyWindowMode(state.compactMode);
  const connected = !!state.deviceConnected;
  const adapterDeviceKey = `${state.deviceIdentifier}/${state.connectionGeneration}`;
  const needsFirstMatch = connected && !!state.deviceIdentifier && state.deviceMatched === false && state.breathMatched !== true;
  // A successful sibling-port handoff keeps the physical connection generation.
  // A real reconnect increments it and must still invalidate this request.
  if (guidedMatch && connected && state.deviceMatched && state.guidedMatchPhase === 'matched'
      && guidedMatch.request === state.guidedMatchRequest
      && guidedMatch.connectionGeneration === state.connectionGeneration)
    guidedMatch.deviceIdentifier = state.deviceIdentifier;
  if (guidedMatch && (!connected || guidedMatch.deviceIdentifier !== state.deviceIdentifier
      || guidedMatch.connectionGeneration !== state.connectionGeneration))
    setGuidedMatchPhase('disconnected');
  if (guidedMatch && state.guidedMatchPhase) acceptGuidedMatch({request:state.guidedMatchRequest, phase:state.guidedMatchPhase});
  if (needsFirstMatch && !guidedMatch && adapterAutoOpenedFor !== adapterDeviceKey)
    beginGuidedMatch('first',state);
  refreshMidiMatchButton();
  if (Number.isFinite(Number(state.latency))) $('#latency').textContent = Number(state.latency) > 0 ? `${Number(state.latency).toFixed(1)} ms` : '—';
  if (!audioSettingsApplying && Number.isFinite(Number(state.latency))) {
    const value = Number(state.latency);
    $('#audio-latency-value').textContent = value > 0 ? `${value.toFixed(1)} ms · ${value <= 10 ? '优秀' : value <= 20 ? '良好' : '偏高'}` : '音频未运行 · 暂无延迟数据';
    $('#audio-latency-value').classList.toggle('green', value > 0 && value <= 20);
  }
  const targetKey = Number(state.targetKey || 0);
  if (targetKey !== selectedTargetKey) updateTransposeDisplay(targetKey);
  if (typeof state.octaveShift === 'number' && state.octaveShift !== octaveShift)
    displayOctaveShift(state.octaveShift);
  if (state.octaveWarning) toast('超出可用音域，八度已恢复到 0');
  if (Number.isFinite(Number(state.growlSensitivity)))
    techniqueSensitivity = ['easy','standard','hard'][Number(state.growlSensitivity)] || 'standard';
  const sourceEffects = state.djSourceChain === true;
  const externalReverb = state.externalReverb === true;
  const reverbReady = state.pluginLoaded && !state.pluginLoading && !state.effectLoading && state.reverbAvailable !== false;
  for (const id of ['#reverb-mix','#eq-tone','#tone-warmth','#reverb-room','#reverb-damping','#reverb-width']) {
    const control=$(id); if(!control)continue;
    const mix=id==='#reverb-mix';
    const oldRoom=['#reverb-room','#reverb-damping','#reverb-width'].includes(id);
    control.disabled=mix ? (externalReverb?!reverbReady:sourceEffects) : sourceEffects || (externalReverb&&oldRoom);
    control.title=externalReverb&&oldRoom?'请在调音师中打开此方案的混响插件调节':control.disabled?'当前效果尚不可调节':'';
    if(mix)control.max=externalReverb?'100':'60';
  }
  $$('[data-expert]').forEach(control=> {
    const kind=control.dataset.expert;
    control.disabled=!expertControlEnabled(kind,state);
  });
  const backendReverb = Math.round(Math.max(0,Math.min(externalReverb?1:.6,Number(state.reverbMix ?? .28)))*100);
  const savedReverb = Math.round(Number(state.globalReverb ?? .2)*100);
  if (!reverbDragging && document.activeElement !== performanceReverb) {
    performanceReverb.value = String(savedReverb);
    $('#performance-reverb-value').textContent = `${savedReverb}%`;
  }
  const masterVolume = $('#master-volume');
  if (Number.isFinite(state.masterVolume) && document.activeElement !== masterVolume) {
    masterVolume.value = String(Math.round(state.masterVolume*100));
    $('#master-volume-value').textContent = `${masterVolume.value}%`;
  }
  if (Number.isFinite(state.videoVolume) && !videoVolumeGesture && !videoVolumeSendTimer
      && document.activeElement !== videoVolumeControl) {
    const savedVolume = String(Math.round(state.videoVolume*1000)/10);
    if (videoVolumeControl.value !== savedVolume) {
      videoVolumeControl.value = savedVolume;
      updateVideoVolume(false);
    }
  }
  if (document.activeElement !== $('#reverb-mix')) {
    $('#reverb-mix').value = String(backendReverb);
    $('#reverb-label').textContent = `强度 ${backendReverb}%`;
  }
  const backendEq = Math.round(Math.max(-1,Math.min(1,Number(state.eqTone ?? .2)))*100);
  if (document.activeElement !== $('#eq-tone')) {
    $('#eq-tone').value = String(backendEq);
    $('#eq-label').textContent = backendEq === 0 ? '自然' : `${backendEq > 0 ? '明亮度 +' : '温暖度 +'}${Math.abs(backendEq)}`;
  }
  techniqueMappings = Array.isArray(state.techniqueMappings) ? state.techniqueMappings : [];
  window.fengyinTechniqueLearning = Number(state.techniqueLearning ?? -1);
  if (!techniqueDialog.hidden) renderTechniqueMappings();
  const sideTitle = document.querySelector('.sidebar-status b');
  const sideText = document.querySelector('.sidebar-status small');
  if (sideTitle) sideTitle.textContent = connected ? `${state.deviceName || '电吹管'} · ${String(state.deviceIdentifier||'').startsWith('ble:')?'蓝牙':'USB'}` : '尚未连接电吹管';
  if (sideText) sideText.textContent = !connected ? '点击连接'
    : state.noteReceived ? '气息与音符信号正常'
    : Number(state.breath || 0) > 0.02 ? '已收到气息，尚未收到音符' : '已连接，等待吹奏信号';
  currentPluginLoaded = !!state.pluginLoaded;
  const sound = $('#sound-name');
  if (sound) sound.textContent = currentPluginLoaded
    ? (state.instrumentChineseName || state.pluginName)
    : '尚未选择音色';
  $('#source-plugin-name').textContent = currentPluginLoaded ? (state.pluginName || '') : '请先到“音色方案”选择并加载';
  currentInstrument = currentPluginLoaded ? {
    name:state.pluginName,
    chineseName:state.instrumentChineseName || state.pluginName,
    instrumentKey:state.instrumentKey || inferInstrumentKey(state.pluginName),
    brand:state.pluginBrand
  } : null;
  if (currentPluginLoaded)
    techniquePlan = mergeBackendTechniquePlan(currentInstrument.instrumentKey, state, techniqueMappings);
  if (currentPluginLoaded && (state.instrumentKey || state.pluginName))
    showInstrumentArtwork(state.instrumentKey || inferInstrumentKey(state.pluginName), state.instrumentChineseName || state.pluginName, state.activeToneVariantId || '');
  else if (!currentPluginLoaded) {
    currentInstrument = null;
    techniquePlan = mergeBackendTechniquePlan('', state, techniqueMappings);
    clearInstrumentArtwork();
  }
  renderInstrumentModelSwitcher();
  refreshInlineExpert();
  renderSmartAdapter(state);
  const progress = Math.round((Number(state.scanProgress) || 0) * 100);
  $('#scan-title').textContent = state.scanning ? `正在扫描 ${progress}%` : '重新扫描音源';
  $('#scan-label').textContent = state.scanning ? '请稍候，找到后自动分类' : '点击查找 SWAM / VST3';
  $('#scan-swam').disabled = !!state.scanning;
  if (state.pluginStatus) $('#plugin-status').textContent = state.pluginStatus;
  const instrumentState = currentPluginLoaded ? `已加载：${state.instrumentChineseName || state.pluginName}` : (state.pluginLoading ? '正在加载乐器音源…' : '当前未加载乐器音源');
  $('#instrument-load-state').textContent = instrumentState;
  $('#instrument-load-state').classList.toggle('loaded', currentPluginLoaded);
  $('#load-instrument').classList.toggle('loaded', currentPluginLoaded);
  $('#load-instrument').textContent = state.pluginLoading ? '正在加载…' : (currentPluginLoaded ? '✓ 更换音源' : '加载音源');
  const effectLoaded = !!state.effectLoaded;
  $('#load-effect').classList.toggle('loaded', effectLoaded);
  $('#load-effect').textContent = state.effectLoading ? '正在加载…' : '添加效果器';
  $('#load-effect').disabled = !!state.effectLoading || !!state.pluginLoading || !state.pluginLoaded;
  availableInstruments = Array.isArray(state.instruments) ? state.instruments : [];
  publishedTones = Array.isArray(state.publishedTones) ? state.publishedTones : [];
  availableEffects = Array.isArray(state.effects) ? state.effects : [];
  savedPresets = Array.isArray(state.presets) ? state.presets : [];
  if (!state.presetEditing && editingPresetName) {
    editingPresetName = '';
  }
  const signature = JSON.stringify([availableInstruments,availableEffects]);
  if (signature !== pluginListSignature) {
    pluginListSignature = signature;
    if (availableInstruments.length) {
      // QinEngine is a container, not an individual playable instrument. Its
      // instruments enter this editor through their saved instrument cards.
      const supported = availableInstruments.map((item,index) => ({item,index}))
        .filter(({item}) => isSupportedInstrument(item));
      const swam = supported.filter(({item}) => item.brand === 'swam' || item.isSwam === true);
      const kong = supported.filter(({item}) => item.brand === 'kong');
      const sf2 = supported.filter(({item}) => item.brand === 'sf2' || item.brand === 'ifw');
      const kontakt = supported.filter(({item}) => item.brand === 'kontakt' || /kontakt/i.test(item.name || item.label || ''));
      const unsupported = availableInstruments.map((item,index) => ({item,index})).filter(({item}) => !isSupportedInstrument(item));
      $('#instrument-select').innerHTML = `<option value="">请选择音源</option>${swam.length ? `<optgroup label="西洋乐器">${swam.map(({item,index}) => `<option value="${index}">${escapeHtml(instrumentDisplayName(item))}</option>`).join('')}</optgroup>` : ''}${kong.length ? `<optgroup label="民乐引擎">${kong.map(({item,index}) => `<option value="${index}">${escapeHtml(instrumentDisplayName(item))}</option>`).join('')}</optgroup>` : ''}${sf2.length ? `<optgroup label="其他音源">${sf2.map(({item,index}) => `<option value="${index}">${escapeHtml(instrumentDisplayName(item))}</option>`).join('')}</optgroup>` : ''}${unsupported.length ? `<optgroup label="暂未支持">${unsupported.map(({item,index}) => `<option class="unsupported-plugin" value="${index}">${escapeHtml(instrumentDisplayName(item))}（暂未支持）</option>`).join('')}</optgroup>` : ''}`;
      if (kontakt.length) {
        const group = document.createElement('optgroup'); group.label = '采样音源 · Kontakt';
        for (const {item,index} of kontakt) {
          const option = document.createElement('option'); option.value = String(index);
          option.textContent = item.label || item.name; group.appendChild(option);
        }
        $('#instrument-select').appendChild(group);
      }
    } else $('#instrument-select').innerHTML = '<option value="">未找到乐器音源</option>';
    $('#effect-select').innerHTML = availableEffects.length
      ? availableEffects.map((name,index) => `<option value="${index}">${escapeHtml(name)}</option>`).join('')
      : '<option value="">未找到外部效果器（可不选）</option>';
  }
  renderToneStyleSwitcher();
  if (currentPluginLoaded && (state.activeToneVariantId || state.toneStyleId)) {
    const failedStyle = state.swamToneIncomplete ? `${state.toneStyleId}|${state.instrumentModelName}` : '';
    if (failedStyle && window.lastFailedSwamStyle !== failedStyle)
      toast('音色参数或型号未完全匹配，请确认使用 SWAM 3.9.4，并导出当前音色参数供检查。');
    window.lastFailedSwamStyle = failedStyle;
    const styles = toneVariantsForCurrentInstrument();
    const wantedVariant = state.activeToneVariantId || state.toneStyleId;
    const backendStyleIndex = styles.findIndex(style => style.id === wantedVariant || style.id === state.toneStyleId);
    if (backendStyleIndex >= 0 && backendStyleIndex !== currentToneStyleIndex) {
      currentToneStyleIndex = backendStyleIndex;
      renderToneStyleSwitcher();
    }
  }
  const nextPresetSignature = JSON.stringify([publishedTones,savedPresets, availableInstruments, state.kongInstruments, state.kongLibrary, !!state.scanning,state.activeToneVariantId,!!state.pluginLoading,!!state.pluginLoaded,!!state.effectLoading]);
  if (nextPresetSignature !== presetListSignature) {
    presetListSignature = nextPresetSignature;
    renderPresets();
  }
  if(state.pluginLoaded) $('#sound-name').textContent=state.activePresetName || `${state.instrumentChineseName || ''}-${toneStylesForInstrument(state.instrumentKey).find(s=>s.id===state.toneStyleId)?.name || ''}`;
  renderLicenseState(state);
  if (state.machineCode) $('#machine-code').textContent = `本机识别码：${state.machineCode}`;
  if (state.appVersion) {
    const versionNode = document.querySelector('.prototype-note');
    if (versionNode) {
      const revision = /^[0-9a-f]{7,40}$/i.test(state.appBuild || '') ? ` · 构建 ${state.appBuild.slice(0,7)}` : '';
      versionNode.textContent = `风吟 ${state.appVersion}${revision} · 本地运行，不会保存或上传个人资料。`;
    }
  }
  recording = !!state.recording;
  recordingRequestPending=false;
  screenRecordingBusy=!!state.screenRecordingBusy;
  applyPreparedVideoSource();
  renderRecordControl(state);
});

$('#copy-machine-code').addEventListener('click', () => {
  if (!latestBackendState.machineCode) return toast('尚未取得本机识别码');
  nativeEvent('copyMachineCode');
  toast('机器码已复制，请发送给安装人员');
});
window.__JUCE__?.backend?.addEventListener('kongLibraryResult', result => toast(result?.message || '音色库位置已更新'));
$('#cancel-container-instrument')?.addEventListener('click', () => {
  nativeEvent('cancelContainerInstrument');
  $('#container-instrument-dialog').hidden=true;
});
$('#open-container-instrument')?.addEventListener('click', () => {
  $('#open-container-instrument').disabled=true;
  $('#confirm-container-instrument').disabled=true;
  $('#container-instrument-status').textContent='正在打开 QinEngineV3……';
  nativeEvent('beginContainerInstrument',{adapter:'kong-v3'});
});
$('#confirm-container-instrument')?.addEventListener('click', () => {
  const naming=!$('#container-instrument-name').hidden;
  const name=naming?$('#container-instrument-name').value.trim():'';
  if (naming && !name) return toast('请填写音色名称');
  $('#confirm-container-instrument').disabled=true;
  $('#container-instrument-status').textContent=naming?'正在保存音色……':'正在保存当前乐器和奏法……';
  nativeEvent('commitContainerInstrument',{name});
});
window.__JUCE__?.backend?.addEventListener('containerInstrumentResult', result => {
  const status=$('#container-instrument-status');
  if (status) status.textContent=result?.message || '';
  if (result?.stage === 'ready') {
    $('#confirm-container-instrument').disabled=false;
    $('#container-instrument-status').textContent='请在空音窗口选择并试听；选好后关闭原厂窗口，再返回创建乐器。';
  } else if (result?.stage === 'captured' && result?.success) {
    $('#container-instrument-name').hidden=false;
    $('#container-instrument-name').focus();
    $('#open-container-instrument').hidden=true;
    $('#confirm-container-instrument').disabled=false;
    $('#confirm-container-instrument').textContent='保存音色';
  } else if (result?.stage === 'saved' && result?.success) {
    $('#container-instrument-dialog').hidden=true;
    toast(result.message || '空音乐器已添加');
  } else if (!result?.success) {
    $('#open-container-instrument').disabled=false;
    $('#confirm-container-instrument').disabled=false;
    toast(result?.message || '空音乐器添加失败');
  }
});
function completeToneLoad(success){
  toneLoadInFlight=false;
  if(!success)favoriteRequestedId='';
  queueMicrotask(renderPresets);
  const next=queuedToneLoad;queuedToneLoad=null;
  if(next)setTimeout(next,100);
}
window.__JUCE__?.backend?.addEventListener('pluginLoadResult', result => {
  completeToneLoad(result?.success===true);
  if (result?.success) expertDirty = false;
  if (!pendingPresetNavigation || !['plugin','published','custom-create'].includes(pendingPresetNavigation.kind)) return;
  const pending = pendingPresetNavigation;
  pendingPresetNavigation = null;
  if (!result.success) return toast(result.message || '音色载入失败');
  if (pending.kind === 'custom-create') {
    customSourceReady=true;
    $('#open-instrument').disabled=false; $('#custom-effects-step').hidden=false;
    $('#instrument-load-state').textContent='';
    if($('#studio-instrument-name')) $('#studio-instrument-name').value=/空音|Qin/i.test(pending.name)?'':pending.name;
    refreshInlineExpert();
    return toast('音源已加载，可以边吹边调整');
  }
  if (pending.kind === 'plugin' && pending.styleId) nativeEvent('setToneStyle', {id:pending.styleId});
  closeQuickTones();
  if (!pending.fromCatalogue) showPage('play');
  toast(`已应用：${pending.name}`);
  window.fengyinVoice?.tone(pending.name);
});
window.__JUCE__?.backend?.addEventListener('presetLoadResult', result => {
  completeToneLoad(result?.success===true);
  if (result?.success) expertDirty = false;
  if (!pendingPresetNavigation || !['preset','edit'].includes(pendingPresetNavigation.kind)) return;
  const pending = pendingPresetNavigation;
  pendingPresetNavigation = null;
  if (!result.success) return toast(result.message || '音色方案载入失败');
  if (pending.kind === 'edit') {
    enterCustomToneEdit(pending.name);
    showPage('chain');
    toast(`可以修改“${pending.name}”，完成后点击保存修改`);
  } else {
    closeQuickTones();
    if (!pending.fromCatalogue) showPage('play');
    toast(`已载入：${pending.name}`);
    window.fengyinVoice?.tone(pending.name);
  }
});
window.__JUCE__?.backend?.addEventListener('licenseStateResult', result => {
  renderLicenseState(result);
  if (result.activated) $('#license-code').value = '';
  toast(result.message || (result.featuresUnlocked ? '可以开始使用' : '无法继续'));
});
window.__JUCE__?.backend?.addEventListener('editorResult', message => toast(String(message || '')));
function receiveVideoSelection(result) {
  if (!result?.url) return;
  if(Number(result.generation)<videoGeneration)return;
  if(nativeVideoEngine && result.engine==='vlc' && Number(result.generation)===videoGeneration
      && originalVideoSource===result.url)return;
  videoLoading = true;
  videoWantsPlaying = false;
  ++videoPlayRequest;
  videoGeneration = Number(result.generation);
  videoSeekRevision=0;
  nativeVideoFinished=false;
  preparedVideoSource=null;restoringVideoPosition=null;usingPreparedVideo=false;
  originalVideoSource=result.url;
  updateRealtimePresentation(latestBackendState);
  lastVideoSyncAt = 0;
  videoSeekDragging=false;pendingVideoSeek=null;
  $('#seek').value = 0;
  $('#current-time').textContent = '00:00';
  $('#duration').textContent = '00:00';
  selectedVideoFile = null;
  triedVideoDataFallback = true;
  nativeAccompanimentReady = false;
  video.pause();
  scorePreviewBrowserAudio = !!result.browserAudioPreview;
  video.muted = !scorePreviewBrowserAudio;
  video.style.display = 'none';
  $('#video-empty').style.display = 'grid';
  if (videoUrl) URL.revokeObjectURL(videoUrl);
  videoUrl = '';
  nativeVideoEngine=result.engine==='vlc';
  nativeVideoDuration=0;nativeVideoPosition=0;nativeVideoLastError='';
  $('.video-card').classList.toggle('native-vlc',nativeVideoEngine);
  $('#native-video-surface').hidden=!nativeVideoEngine;
  if(nativeVideoEngine){
    video.removeAttribute('src');video.load();
    $('#video-name').textContent=result.name||'伴奏视频';
    $('#change-video').textContent='更换视频';
    document.body.classList.remove('video-playing');
    nativeViewportLast='';scheduleNativeVideoViewport();
    if(!result.restored)toast('视频已选择，正在读取播放信息…');
    return;
  }
  video.src = result.url;
  video.load();
  $('#video-name').textContent = result.name || '伴奏视频';
  $('#change-video').textContent = '更换视频';
  toast(scorePreviewBrowserAudio ? '正在载入视频…' : '正在载入视频并准备伴奏音轨…');
}
window.__JUCE__?.backend?.addEventListener('videoSelected',receiveVideoSelection);
window.__JUCE__?.backend?.addEventListener('videoAudioState', result => {
  if (Number(result?.generation) !== videoGeneration || scorePreviewBrowserAudio) return;
  nativeAccompanimentReady = !!result?.ready;
  if(nativeVideoEngine){
    videoLoading=false;
    if(result?.message)toast(result.message);
    scheduleNativeVideoViewport();return;
  }
  // 后台音轨准备成功后，网页只负责画面，声音统一由风吟输出并进入录音。
  video.muted = true;
  if (result?.message) toast(result.message);
});
window.__JUCE__?.backend?.addEventListener('audioSettingsState', state => {
  audioSettingsSnapshot = state;
  setAudioControlsBusy(false);
  setAudioOptions($('#audio-driver-select'), state?.types, state?.type, value => {
    const name = String(value);
    if (name === 'ASIO') return 'ASIO';
    if (name === 'Windows Audio (RAW Test Mode)') return 'Windows 低延迟（RAW 共享）';
    if (name === 'Windows Audio (Low Latency Mode)') return 'Windows 低延迟（推荐·共享）';
    if (name === 'Windows Audio') return 'Windows 音频（兼容·共享）';
    return `${name}（共享）`;
  });
  setAudioOptions($('#audio-output-select'), state?.outputs, state?.output, value => String(value));
  setAudioOptions($('#audio-rate-select'), state?.sampleRates, Number(state?.sampleRate), value => `${Math.round(Number(value))} Hz${Number(value) === 48000 ? '（推荐）' : ''}`);
  setAudioOptions($('#audio-buffer-select'), state?.bufferSizes, Number(state?.bufferSize), value => `${Number(value)}${Number(value) === 128 ? '（推荐）' : Number(value) === 256 ? '（更稳定）' : ''}`);
  const actual = Number(state?.actualEnginePeriod);
  const previousActual = $('#audio-actual-period');
  previousActual.hidden = !(actual > 0);
  previousActual.textContent = actual > 0 ? `实际运行 ${actual} 帧` : '';
  const latency = Number(state?.latency);
  const latencyText = Number.isFinite(latency) && latency > 0 ? `${latency.toFixed(1)} ms · ${latency <= 10 ? '优秀' : latency <= 20 ? '良好' : '偏高'}` : '音频未运行 · 暂无延迟数据';
  $('#audio-latency-value').textContent = latencyText;
  $('#audio-latency-value').classList.toggle('green', Number.isFinite(latency) && latency > 0 && latency <= 20);
  const status = $('#audio-apply-status');
  status.textContent = state?.success === false ? (state.message || '声音设置未能应用，请重新选择。') : '';
  status.hidden = state?.success !== false;
  status.classList.toggle('audio-error', state?.success === false);
  if (state?.message) toast(state.message);
});
window.__JUCE__?.backend?.addEventListener('techniqueLearnResult', result => {
  window.fengyinTechniqueLearning = -1;
  $('#technique-learning-dialog').hidden = true;
  techniqueHint.textContent = result.message || (result.success ? '识别成功' : '没有识别到控制信号');
  $('#adapter-inline-hint').textContent = result.message || (result.success ? '✓ 映射成功，切换音源后仍然有效。' : '没有识别到控制信号，请重新操作一次。');
  toast(techniqueHint.textContent);
  renderTechniqueMappings();
  renderAdapterTechniqueGrid();
});
function acceptGuidedMatch(result) {
  if (!guidedMatch || guidedMatch.request !== result?.request || guidedMatch.phase === 'disconnected') return;
  setGuidedMatchPhase(result.phase);
  if (result.phase === 'matched') {
    latestBackendState.deviceMatched = true;
    latestBackendState.breathMatched = true;
    setAdapterMatchPhase('ready',latestBackendState);
    refreshMidiMatchButton();
  }
}
window.__JUCE__?.backend?.addEventListener('guidedBreathMatch', acceptGuidedMatch);
window.__JUCE__?.backend?.addEventListener('breathMatchReportResult', message => {
  if (message) toast(message);
});
nativeEvent('webReady',{videoSession:videoWebSession});
renderSmartAdapter({});
renderTechniqueMappings();
clearInstrumentArtwork();
$('.prototype-note').textContent = '风吟 1.4.3 · 本地运行，不会上传个人资料。';
if (!window.__JUCE__?.backend?.emitEvent) {
  availableInstruments = [
    {name:'SWAM Violin',label:'SWAM Violin',chineseName:'小提琴',instrumentKey:'violin',brand:'swam',isSwam:true},
    {name:'SWAM Soprano Sax 3',label:'SWAM Soprano Sax 3',chineseName:'高音萨克斯',instrumentKey:'soprano-sax',brand:'swam',isSwam:true}
  ];
  savedPresets = [
    {id:'review-custom-1',name:'我的抒情小提琴',instrumentKey:'violin',instrumentChineseName:'小提琴',brand:'swam'},
    {id:'review-custom-2',name:'现场独奏',instrumentKey:'soprano-sax',instrumentChineseName:'高音萨克斯',brand:'swam'}
  ];
  currentPluginLoaded = true;
  currentInstrument = {name:'SWAM Violin',chineseName:'小提琴',instrumentKey:'violin'};
  techniquePlan = mergeBackendTechniquePlan('violin',{},[]).map(item => ({...item,mode:'hardware'}));
  latestBackendState = {
    deviceConnected:true,deviceName:'Yamaha YDS-150',deviceIdentifier:'review-yds150',deviceRecognized:false,deviceMatched:false,
    pluginLoaded:true,pluginName:'SWAM Violin',instrumentChineseName:'小提琴',instrumentKey:'violin',
    instrumentModels:[{id:'violin-a',name:'小提琴 A'},{id:'violin-b',name:'小提琴 B'},{id:'violin-c',name:'小提琴 C'}],
    activeToneVariantId:'builtin:violin:natural',techniqueMappings:[]
  };
  $('#sound-name').textContent = '小提琴';
  showInstrumentArtwork('violin','小提琴');
  renderInstrumentModelSwitcher(true);
  renderToneStyleSwitcher(true);
  renderPresets();
  renderSmartAdapter(latestBackendState);
}
// 浏览器原型使用 localStorage 模拟试用；正式软件等待本地授权服务回传状态。
// 这样已永久激活的用户启动时不会短暂看到“开始试用”遮罩。
if (!window.__JUCE__?.backend?.emitEvent) {
  if(new URLSearchParams(location.search).has('review')) renderLicenseState({activated:true});
  else if(localStorage.getItem('fengyin-prototype-license') === 'active') renderLicenseState({activated:true});
  else {
    const trialStartedAt = Number(localStorage.getItem('fengyin-prototype-trial-1.1.6-start') || 0);
    const trialRemaining = Math.max(0, 60*60 - Math.floor((Date.now() - trialStartedAt) / 1000));
    renderLicenseState(trialStartedAt > 0 && trialRemaining > 0
      ? {trialActive:true, trialRemainingSeconds:trialRemaining}
      : {trialExpired:trialStartedAt > 0});
  }
}

const canvas = $('#spectrum');
const ctx = canvas.getContext('2d');
const breathWaveCanvas = $('#breath-wave');
const breathWaveContext = breathWaveCanvas.getContext('2d');
const atmosphereCanvas = $('#theme-atmosphere');
const atmosphereContext = atmosphereCanvas.getContext('2d');
const reducedMotion = window.matchMedia('(prefers-reduced-motion: reduce)').matches;
let tick = 0;

function seeded(index, salt = 0) {
  const value = Math.sin((index + 1) * 91.173 + salt * 47.77) * 43758.5453;
  return value - Math.floor(value);
}

function drawPetal(x, y, size, rotation, color) {
  atmosphereContext.save();
  atmosphereContext.translate(x,y);
  atmosphereContext.rotate(rotation);
  atmosphereContext.fillStyle = color;
  atmosphereContext.beginPath();
  atmosphereContext.moveTo(0,-size);
  atmosphereContext.bezierCurveTo(size*.85,-size*.45,size*.72,size*.62,0,size);
  atmosphereContext.bezierCurveTo(-size*.72,size*.62,-size*.85,-size*.45,0,-size);
  atmosphereContext.fill();
  atmosphereContext.restore();
}

function drawLotus(x, baseY, scale, time, accent, accent2) {
  const sway = Math.sin(time*.42+x*.003)*5;
  atmosphereContext.save();
  atmosphereContext.translate(x,baseY);
  atmosphereContext.strokeStyle = accent;
  atmosphereContext.lineWidth = 1.5;
  atmosphereContext.globalAlpha = .24;
  atmosphereContext.beginPath();
  atmosphereContext.moveTo(0,22*scale);
  atmosphereContext.quadraticCurveTo(sway,0,sway*.7,-34*scale);
  atmosphereContext.stroke();
  atmosphereContext.translate(sway*.7,-36*scale);
  atmosphereContext.rotate(sway*.008);
  atmosphereContext.fillStyle = accent2;
  [-1,0,1].forEach(index => {
    atmosphereContext.save();
    atmosphereContext.rotate(index*.55);
    atmosphereContext.beginPath();
    atmosphereContext.ellipse(0,-7*scale,6*scale,13*scale,0,0,Math.PI*2);
    atmosphereContext.fill();
    atmosphereContext.restore();
  });
  atmosphereContext.restore();
}

function drawThemeAtmosphere(ratio, accent, accent2) {
  const bounds = atmosphereCanvas.getBoundingClientRect();
  const pixelWidth = Math.max(1,Math.round(bounds.width*ratio));
  const pixelHeight = Math.max(1,Math.round(bounds.height*ratio));
  if (atmosphereCanvas.width !== pixelWidth || atmosphereCanvas.height !== pixelHeight) {
    atmosphereCanvas.width = pixelWidth;
    atmosphereCanvas.height = pixelHeight;
  }
  atmosphereContext.setTransform(ratio,0,0,ratio,0,0);
  atmosphereContext.clearRect(0,0,bounds.width,bounds.height);
  const theme = document.body.dataset.theme;
  if (theme === 'minimal' || reducedMotion || document.body.classList.contains('low-performance')) return;
  const time = performance.now()/1000;
  const width = bounds.width;
  const height = bounds.height;
  atmosphereContext.lineCap = 'round';
  atmosphereContext.globalCompositeOperation = 'screen';

  if (theme === 'spring') {
    atmosphereContext.setLineDash([38,28]);
    for(let index=0;index<3;index++) {
      const y = height*(.23+index*.22)+Math.sin(time*.28+index)*14;
      atmosphereContext.strokeStyle = accent;
      atmosphereContext.globalAlpha = .16;
      atmosphereContext.lineWidth = 1.7;
      atmosphereContext.beginPath();
      atmosphereContext.moveTo(-40,y);
      atmosphereContext.bezierCurveTo(width*.26,y-36,width*.62,y+35,width+40,y-8);
      atmosphereContext.stroke();
    }
    atmosphereContext.setLineDash([]);
    atmosphereContext.globalAlpha = .34;
    for(let index=0;index<18;index++) {
      const x = (seeded(index,1)*width+time*(5+seeded(index,2)*6))%(width+50)-25;
      const y = (seeded(index,3)*height+time*(8+seeded(index,4)*7))%(height+40)-20;
      drawPetal(x+Math.sin(time*.5+index)*18,y,3+seeded(index,5)*3,time*.25+index,accent2);
    }
  } else if (theme === 'summer') {
    for(let index=0;index<4;index++) {
      const radius = (time*7+index*37)%145;
      atmosphereContext.strokeStyle = index%2 ? accent2 : accent;
      atmosphereContext.globalAlpha = .21*(1-radius/145);
      atmosphereContext.lineWidth = 1.7;
      atmosphereContext.beginPath();
      atmosphereContext.ellipse(width*(.18+index*.21),height*(.32+(index%2)*.38),radius,radius*.32,0,0,Math.PI*2);
      atmosphereContext.stroke();
    }
    drawLotus(width*.17,height*.82,.95,time,accent,accent2);
    drawLotus(width*.87,height*.74,.72,time+1.7,accent,accent2);
  } else if (theme === 'autumn') {
    atmosphereContext.strokeStyle = accent2;
    atmosphereContext.lineWidth = 1.2;
    atmosphereContext.globalAlpha = .25;
    for(let index=0;index<38;index++) {
      const speed = 20+seeded(index,2)*16;
      const y = (seeded(index,3)*height+time*speed)%(height+35)-20;
      const x = (seeded(index,1)*width-time*6+height-y*.1)%(width+40)-20;
      atmosphereContext.beginPath();
      atmosphereContext.moveTo(x,y);
      atmosphereContext.lineTo(x-7,y+18+seeded(index,4)*9);
      atmosphereContext.stroke();
    }
  } else if (theme === 'winter') {
    atmosphereContext.fillStyle = accent;
    atmosphereContext.globalAlpha = .3;
    for(let index=0;index<38;index++) {
      const y = (seeded(index,3)*height+time*(7+seeded(index,4)*8))%(height+24)-12;
      const x = seeded(index,1)*width+Math.sin(time*.3+index)*14;
      atmosphereContext.beginPath();
      atmosphereContext.arc(x,y,1.1+seeded(index,5)*2.2,0,Math.PI*2);
      atmosphereContext.fill();
    }
    const snowX = width-78;
    const snowY = height-28;
    atmosphereContext.globalAlpha = .24;
    atmosphereContext.fillStyle = accent;
    atmosphereContext.beginPath(); atmosphereContext.arc(snowX,snowY-18,25,0,Math.PI*2); atmosphereContext.fill();
    atmosphereContext.beginPath(); atmosphereContext.arc(snowX,snowY-54,17,0,Math.PI*2); atmosphereContext.fill();
    atmosphereContext.fillStyle = accent2;
    atmosphereContext.fillRect(snowX-21,snowY-76,42,6);
    atmosphereContext.fillRect(snowX-14,snowY-91,28,17);
  } else if (theme === 'gold') {
    for(let index=0;index<5;index++) {
      const center = width*(.33+index*.085)+Math.sin(time*.18+index)*16;
      atmosphereContext.fillStyle = accent;
      atmosphereContext.globalAlpha = .055+Math.sin(time*.35+index)*.014;
      atmosphereContext.beginPath();
      atmosphereContext.moveTo(center-16,0);
      atmosphereContext.lineTo(center+18,0);
      atmosphereContext.lineTo(center+190,height);
      atmosphereContext.lineTo(center-150,height);
      atmosphereContext.closePath();
      atmosphereContext.fill();
    }
    atmosphereContext.fillStyle = accent2;
    atmosphereContext.globalAlpha = .25;
    for(let index=0;index<24;index++) {
      const x = seeded(index,1)*width+Math.sin(time*.2+index)*9;
      const y = (seeded(index,2)*height-time*(3+seeded(index,3)*4)+height)%height;
      atmosphereContext.fillRect(x,y,1.5,1.5);
    }
  } else if (theme === 'neon') {
    for(let index=0;index<3;index++) {
      const x = (width*(.2+index*.3)+Math.sin(time*.2+index)*80);
      atmosphereContext.strokeStyle = index%2 ? accent2 : accent;
      atmosphereContext.globalAlpha = .1;
      atmosphereContext.lineWidth = 42;
      atmosphereContext.beginPath();
      atmosphereContext.moveTo(x,-30);
      atmosphereContext.lineTo(x+Math.sin(time*.16+index)*210,height+30);
      atmosphereContext.stroke();
    }
    for(let index=0;index<22;index++) {
      const barWidth = width/22;
      const barHeight = 10+Math.abs(Math.sin(index*.48+time*.72))*42;
      atmosphereContext.fillStyle = index%2 ? accent2 : accent;
      atmosphereContext.globalAlpha = .13;
      atmosphereContext.fillRect(index*barWidth+2,height-barHeight,Math.max(4,barWidth-7),barHeight);
    }
  } else if (theme === 'china-red') {
    atmosphereContext.strokeStyle = accent2;
    atmosphereContext.globalAlpha = .16;
    atmosphereContext.lineWidth = 2;
    for(let index=0;index<2;index++) {
      atmosphereContext.beginPath();
      atmosphereContext.moveTo(-30,height*(.35+index*.32));
      atmosphereContext.bezierCurveTo(width*.28,height*(.22+index*.28),width*.66,height*(.55+index*.18),width+40,height*(.3+index*.28));
      atmosphereContext.stroke();
    }
    atmosphereContext.fillStyle = accent2;
    atmosphereContext.globalAlpha = .27;
    for(let index=0;index<19;index++) {
      const x = seeded(index,2)*width+Math.sin(time*.2+index)*10;
      const y = (seeded(index,4)*height-time*(4+seeded(index,5)*3)+height)%height;
      atmosphereContext.beginPath(); atmosphereContext.arc(x,y,1+seeded(index,1)*1.4,0,Math.PI*2); atmosphereContext.fill();
    }
  }
  atmosphereContext.globalAlpha = 1;
  atmosphereContext.globalCompositeOperation = 'source-over';
}

function drawBreathWave(ratio, breath, accent, accent2) {
  const bounds = breathWaveCanvas.getBoundingClientRect();
  const pixelWidth = Math.max(1,Math.round(bounds.width*ratio));
  const pixelHeight = Math.max(1,Math.round(bounds.height*ratio));
  if (breathWaveCanvas.width !== pixelWidth || breathWaveCanvas.height !== pixelHeight) {
    breathWaveCanvas.width = pixelWidth;
    breathWaveCanvas.height = pixelHeight;
  }
  breathWaveContext.setTransform(ratio,0,0,ratio,0,0);
  breathWaveContext.clearRect(0,0,bounds.width,bounds.height);
  const centerX = bounds.width/2;
  const centerY = bounds.height/2+3;
  const energy = breath/100;
  [[78,accent,.48,0],[97,accent2,.34,1.7],[117,accent,.2,3.4]].forEach(([base,color,alpha,offset],ring) => {
    breathWaveContext.beginPath();
    for(let index=0;index<=120;index++) {
      const angle = index/120*Math.PI*2;
      const wobble = (2+energy*(7+ring*2))*Math.sin(angle*5+tick*2.1+offset) + Math.sin(angle*9-tick*1.25)*energy*3;
      const distance = base+energy*(9+ring*7)+wobble;
      const x = centerX+Math.cos(angle)*distance;
      const y = centerY+Math.sin(angle)*distance*.84;
      if(index===0) breathWaveContext.moveTo(x,y); else breathWaveContext.lineTo(x,y);
    }
    breathWaveContext.closePath();
    breathWaveContext.strokeStyle = color;
    breathWaveContext.globalAlpha = alpha+energy*.22;
    breathWaveContext.lineWidth = 1.2+energy*1.5;
    breathWaveContext.shadowColor = color;
    breathWaveContext.shadowBlur = 8+energy*14;
    breathWaveContext.stroke();
  });
  breathWaveContext.globalAlpha = 1;
  breathWaveContext.shadowBlur = 0;
}

let nativePresentationVisible = true;
window.fengyinSetPresentationVisible = visible => {
  nativePresentationVisible = !!visible;
  document.body.classList.toggle('presentation-hidden', !nativePresentationVisible);
  if(!nativePresentationVisible)hideNativeVideoViewport();
  updateVideoPresentation();
  if (!nativePresentationVisible) { clearTimeout(visualTimer); visualTimer=null; cancelAnimationFrame(animationFrame); }
  else requestVisualFrame();
};
window.__JUCE__?.backend?.addEventListener('presentationVisibility', window.fengyinSetPresentationVisible);
function requestVisualFrame() {
  if (visualTimer !== null || document.hidden || !nativePresentationVisible) return;
  const fps = 24;
  visualTimer = setTimeout(()=>{animationFrame=requestAnimationFrame(draw);},Math.max(0,1000/fps-(performance.now()-lastDrawAt)));
}
function updateStaticTheme() {
  document.body.style.removeProperty('background-image');
}
// Restore the familiar three breath rings. Geometry is prebuilt once; only
// quantised breath changes update transform/opacity on the existing meter clock.
// No independent animation, blur filter, recurring frame loop or audio work.
const breathRing=$('#breath-ring');
const breathRingParts=[...breathRing.querySelectorAll('path')];
const ringRadii=[78,97,117];
for(let ring=0;ring<3;ring++){
  const points=[];
  for(let n=0;n<=96;n++){
    const angle=n/96*Math.PI*2;
    const radius=ringRadii[ring]+2*Math.sin(angle*5+ring*1.7);
    points.push(`${n?'L':'M'}${(170+Math.cos(angle)*radius).toFixed(2)} ${(170+Math.sin(angle)*radius*.84).toFixed(2)}`);
  }
  breathRingParts[ring].setAttribute('d',points.join(' ')+'Z');
}
let lastRingLevel=-1;
function updateBreathRing(breath){
  const energy=currentPluginLoaded?Math.max(0,Math.min(1,breath/100)):0;
  const level=currentPluginLoaded?Math.round(energy*32):-1;
  if(level===lastRingLevel)return;
  lastRingLevel=level;
  breathRing.style.opacity=currentPluginLoaded?String(.24+energy*.54):'0';
  for(let ring=0;ring<3;ring++){
    const scale=1+energy*(.10+ring*.025);
    breathRingParts[ring].setAttribute('transform',`translate(170 170) scale(${scale.toFixed(3)}) translate(-170 -170)`);
  }
}

const staffNotes=[];
let lastStaffSerial=null;
function acceptStaffNote(state){
  if(state.noteSerial===undefined)return;
  const serial=Number(state.noteSerial);
  if(serial!==lastStaffSerial && state.noteReceived && state.deviceConnected && state.note>=0 && state.note<=127){
    staffNotes.push({pitch:Math.round(state.note),time:performance.now()});
    if(staffNotes.length>96)staffNotes.shift();
    requestVisualFrame();
  }
  lastStaffSerial=serial;
}
function drawStaffBackdrop(time,w,h,ink){
  if(!(hardwareBreath>0))return;
  const theme=document.body.dataset.theme;
  ctx.save();ctx.strokeStyle=ctx.fillStyle=ink;
  const t=reducedMotion?0:time*.0003;
  if(theme==='begonia'){
    for(const [i,center] of [.13,.5,.85].entries()){
      const phase=(t*.7+i*.37)%1, cx=w*(center+.025*Math.sin(t+i)), cy=h*(.52+.14*Math.cos(i*2));
      for(let k=0;k<3;k++){
        const r=(phase+k/3)%1;
        ctx.globalAlpha=.28*(1-r);ctx.beginPath();ctx.ellipse(cx,cy,4+42*r,1+7*r,0,.15,5.9);ctx.stroke();
      }
      ctx.globalAlpha=.28;ctx.beginPath();ctx.ellipse(cx-3,cy-3,4,1.7,-.4,0,7);ctx.fill();
    }
  }else if(theme==='dunhuang'){
    for(let i=0;i<13;i++){ctx.globalAlpha=.035+.025*(i%3);ctx.beginPath();ctx.moveTo(0,h*.7+i*.9);
      ctx.bezierCurveTo(w*.3,h*(.86+.04*Math.sin(t))+i,w*.62,h*.3+i,w,h*.59+i);ctx.stroke();}
  }
  ctx.restore();
}
function drawStaff(time,w,h,ink){
  drawStaffBackdrop(time,w,h,ink);
  const lifetime=8500;
  while(staffNotes.length && time-staffNotes[0].time>lifetime)staffNotes.shift();
  const gap=Math.min(9,h/13),bottom=h*.5+gap*2;
  ctx.strokeStyle=ctx.fillStyle=ink;ctx.lineWidth=1;
  ctx.globalAlpha=.18;ctx.beginPath();
  for(let i=0;i<5;i++){const y=bottom-gap*i;ctx.moveTo(18,y);ctx.lineTo(w-14,y);}ctx.stroke();
  ctx.globalAlpha=.72;ctx.font=Math.round(gap*5)+'px serif';ctx.save();ctx.textBaseline='middle';ctx.fillText('𝄞',16,h*.5);ctx.restore();
  const degrees=[0,0,1,1,2,3,3,4,4,5,5,6];
  const newestInk=getComputedStyle(document.body).getPropertyValue('--staff-latest').trim()||ink;
  for(const n of staffNotes){
    ctx.strokeStyle=ctx.fillStyle=n===staffNotes[staffNotes.length-1]?newestInk:ink;
    const x=w-25-(time-n.time)/lifetime*(w-50);
    // Treble staff bottom line is E4 (MIDI 64). Keep ledger lines with the note.
    const step=(Math.floor(n.pitch/12)-5)*7+degrees[n.pitch%12]-2;
    const y=bottom-step*gap/2;
    const stem=step>=4?-1:1;
    ctx.globalAlpha=Math.min(.9,Math.max(0,(x-30)/32));
    ctx.beginPath();ctx.ellipse(x,y,5.6,3.6,-.28,0,Math.PI*2);ctx.fill();
    ctx.beginPath();ctx.moveTo(x+stem*5,y);ctx.lineTo(x+stem*5,y-stem*gap*2.8);
    for(let k=step<0?-2:10;step<0?k>=step:k<=step;k+=step<0?-2:2){
      const ly=bottom-k*gap/2;ctx.moveTo(x-8,ly);ctx.lineTo(x+8,ly);
    }
    ctx.stroke();if([1,3,6,8,10].includes(n.pitch%12)){ctx.font='12px serif';ctx.fillText('♯',x-17,y+3);}
  }
  ctx.globalAlpha=1;
  if(staffNotes.length)requestVisualFrame();
}

function draw(timestamp = performance.now()) {
  visualTimer = null;
  if (document.hidden || !nativePresentationVisible || !$('#page-play').classList.contains('active') || !$('#technique-dialog').hidden) return;
  const realtime = document.body.classList.contains('realtime-rendering');
  const targetInterval = 1000/24;
  if (timestamp - lastDrawAt < targetInterval) {
    requestVisualFrame();
    return;
  }
  lastDrawAt = timestamp;
  if (!appFocused && ++unfocusedFrame % 4 !== 0) {
    return;
  }
  const ratio = window.devicePixelRatio || 1;
  const bounds = canvas.getBoundingClientRect();
  if(canvas.width !== Math.round(bounds.width*ratio) || canvas.height !== Math.round(bounds.height*ratio)) {
    canvas.width = Math.round(bounds.width*ratio); canvas.height = Math.round(bounds.height*ratio);
  }
  ctx.setTransform(ratio,0,0,ratio,0,0);
  ctx.clearRect(0,0,bounds.width,bounds.height);
  tick += simulating ? .045 : .008;
  const breath = hardwareBreath ?? 0;
  const safeBreath = Math.max(0,Math.min(100,breath));
  const rimTarget = safeBreath / 100;
  compactRimBreath += (rimTarget - compactRimBreath) * (rimTarget > compactRimBreath ? .12 : .055);
  if (!realtime) {
    document.body.style.setProperty('--breath-energy', compactRimBreath.toFixed(3));
    document.body.style.setProperty('--breath-speed', `${12-compactRimBreath*6}s`);
  }
  document.body.classList.toggle('staff-breath-active',safeBreath>0);
  updateBreathRing(safeBreath);
  if(!compactMode && bounds.width>0)drawStaff(timestamp,bounds.width,bounds.height,getComputedStyle(document.body).getPropertyValue('--slider').trim());
  setTextIfChanged($('#breath-value'),currentPluginLoaded ? `${Math.round(safeBreath)}%` : '—');
  $('#breath-bar').style.width = currentPluginLoaded ? `${safeBreath}%` : '0%';
  if (!window.__JUCE__?.backend?.emitEvent) $('#cpu').textContent = `${Math.round(14+Math.abs(Math.sin(tick*.3))*9)}%`;
  // No recurring frame loop: new MIDI/meter state, resize or transition wakes us.
  if (!realtime && Math.abs(rimTarget-compactRimBreath)>.001) requestVisualFrame(); // Finish only the active fade.
}
updateStaticTheme(); requestVisualFrame();
window.addEventListener('resize', requestVisualFrame);
document.addEventListener('visibilitychange',()=>{updateVideoPresentation();if(document.hidden){clearTimeout(visualTimer);visualTimer=null;cancelAnimationFrame(animationFrame);}else requestVisualFrame();});

window.addEventListener('focus', () => { appFocused = true; unfocusedFrame = 0; requestVisualFrame(); });
window.addEventListener('blur', () => { appFocused = false; });

window.addEventListener('beforeunload', () => {
  cancelAnimationFrame(animationFrame);
  if(videoUrl) URL.revokeObjectURL(videoUrl);
});

// Tuner workspace uses native authorisation and native save acknowledgements.
// Keeping this separate from performance controls prevents draft state from
// becoming a public style merely because a tuner previews it.
const studioCss=document.createElement('style');
studioCss.textContent=`
.nav-item[data-page="chain"],#page-sounds .library-tabs,#page-sounds .library-context{display:none!important}
#page-sounds .sound-scan-card{grid-column:1/-1}
#page-sounds .instrument-preset-card.compact{grid-template-columns:minmax(0,1fr) 80px;min-height:150px}
#page-sounds .preset-card-actions{justify-content:center}
.studio-toolbar,.studio-names,.studio-fx-add,.studio-fx-row,.studio-draft-row{display:flex;gap:12px;align-items:center;flex-wrap:wrap}
.studio-toolbar{justify-content:space-between;margin-bottom:22px}.studio-names{margin-top:20px}
.studio-toolbar .studio-tools{display:flex;align-items:center;gap:20px;margin-left:auto}
#studio-cc{display:inline-flex;align-items:center;justify-content:center;gap:8px;min-height:44px;padding:0 16px;border-radius:12px;border:1px solid var(--line);background:var(--accent-soft);color:var(--text);font:inherit;font-weight:600;white-space:nowrap;cursor:pointer}
#studio-cc:hover{border-color:var(--accent)}
#studio-cc:focus-visible{outline:2px solid var(--accent);outline-offset:2px}
#page-chain:has(#custom-tone-editor[hidden]) #studio-cc{display:none}
.studio-names label{flex:1;min-width:180px;color:var(--muted)}
.studio-names input,.studio-login input{display:block;width:100%;box-sizing:border-box;margin-top:8px;padding:12px;border:1px solid var(--line);border-radius:12px;background:#102238;color:var(--text)}
.studio-fx-row,.studio-draft-row{padding:14px;margin:10px 0;border:1px solid var(--line);border-radius:14px;background:#13283b}
.studio-fx-row strong,.studio-draft-row strong{flex:1;min-width:140px}.studio-fx-row small{color:var(--muted)}
.studio-fx-row button{padding:8px 12px}.studio-fx-row.is-bypassed{opacity:.55}
.studio-fx-add select{flex:1;min-width:170px;background:#102238;color:var(--text);padding:12px;border-radius:12px;border:1px solid var(--line)}
.studio-login{position:fixed;inset:0;z-index:10000;background:#020915bb;display:grid;place-items:center}
.studio-login[hidden]{display:none}.studio-login>div{width:min(400px,calc(100vw - 60px));padding:28px;background:#102238;border:1px solid var(--line);border-radius:20px}
.studio-login footer{display:flex;justify-content:flex-end;gap:12px;margin-top:24px}.studio-login p{color:var(--muted)}
.studio-login footer button{appearance:none;box-sizing:border-box;min-width:96px;min-height:44px;padding:10px 24px;border:1px solid var(--line);border-radius:12px;background:var(--panel);color:var(--text);font:inherit;font-weight:600;cursor:pointer}
.studio-login footer button.primary-button{background:linear-gradient(135deg,var(--accent),var(--accent-2));border-color:transparent;color:white}
.studio-login footer button:hover{filter:brightness(1.08)}
.studio-login footer button:focus-visible{outline:2px solid var(--accent);outline-offset:3px}
#studio-drafts:empty::before{content:'暂无草稿';color:var(--muted)}
.studio-final-label{margin:28px 0 12px;color:var(--accent,#43d9ff)}
`;
document.head.append(studioCss);
$('#advanced-studio').insertAdjacentHTML('beforeend',`<div class="tone-diagnostic-section"><button id="studio-entry" type="button">调音师入口</button><span id="studio-session-status" role="status"></span></div>`);
document.body.insertAdjacentHTML('beforeend',`<div class="studio-login" id="studio-login" hidden role="dialog" aria-modal="true" aria-labelledby="studio-login-title"><div><h2 id="studio-login-title">调音师入口</h2><label>密码<input id="studio-password" type="password" autocomplete="off"></label><p id="studio-login-status" role="status"></p><footer><button id="studio-login-cancel">取消</button><button id="studio-login-confirm" class="primary-button">进入</button></footer></div></div>`);
$('#page-chain .panel').insertAdjacentHTML('afterbegin',`<div class="studio-toolbar"><div><button id="studio-new">新建音色</button> <button id="studio-import">导入方案包</button> <button id="studio-show-drafts">草稿箱</button></div><div class="studio-tools"><button id="studio-cc" type="button" aria-haspopup="dialog"><svg aria-hidden="true" width="20" height="20" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round"><path d="M3 3v18h18M7 16c6 0 10-3 12-11"/><circle cx="19" cy="5" r="2"/></svg>MIDI化妆</button><button id="studio-exit">退出调音师</button></div></div><p id="studio-import-status" role="status" hidden></p><div id="studio-drafts" hidden></div>`);
const studioToolbar = document.querySelector('#page-chain .studio-toolbar');
const studioForm = document.createElement('div');
studioForm.className = 'studio-form-scroll';
while (studioToolbar.nextSibling) studioForm.append(studioToolbar.nextSibling);
studioToolbar.after(studioForm);
$('#custom-tone-editor .custom-tone-step').insertAdjacentHTML('beforeend',`<div class="studio-names"><input id="studio-instrument-name" type="hidden"><label>音色名称<input id="studio-style-name" placeholder="例如：次中萨-醇厚" aria-describedby="tone-name-limit"><small id="tone-name-limit">最多10个字（含字母、数字、标点）</small></label></div>`);
$('#custom-effects-step').insertAdjacentHTML('afterbegin',`<div id="studio-effects"><h3>第三方效果器</h3><div class="studio-fx-add" id="studio-fx-add"></div><div id="studio-fx-chain"></div><p class="studio-final-label">最后 · 风吟内置效果</p></div>`);
document.querySelector('#custom-effects-step > h3').after($('#studio-effects'));
document.querySelector('#custom-effects-step .expert-inline h3')?.setAttribute('hidden','');
$('#effect-select').hidden=false; $('#load-effect').hidden=false; $('#load-effect').textContent='添加效果器';
$('#studio-fx-add').append($('#effect-select'),$('#load-effect'));
$('#save-expert').insertAdjacentHTML('afterend','<button id="studio-export" type="button">导出方案包</button>');
$('#start-custom-tone').textContent='创建调音草稿';
$('#studio-entry').onclick=()=>studioUnlocked?showPage('chain'):openStudioLogin();
$('#studio-style-name').maxLength=10;
function openStudioLogin(){
  const dialog=$('#studio-login'); if(!dialog)return;
  dialog.hidden=false; $('#studio-password').value=''; $('#studio-login-status').textContent=''; $('#studio-password').focus();
}
$('#studio-login-cancel').onclick=()=>{$('#studio-login').hidden=true;$('#studio-entry').focus();};
$('#studio-login-confirm').onclick=()=>{
  if(!window.__JUCE__?.backend?.emitEvent) return $('#studio-login-status').textContent='请在风吟软件中使用调音师功能';
  nativeEvent('studioLogin',{password:$('#studio-password').value});
  $('#studio-password').value='';
};
$('#studio-password').onkeydown=e=>{if(e.key==='Enter')$('#studio-login-confirm').click();};
window.__JUCE__?.backend?.addEventListener('studioAuthResult',ok=>{
  studioUnlocked=!!ok;
  if(!ok){$('#studio-login-status').textContent='密码不正确，或软件尚未激活';return;}
  $('#studio-login').hidden=true; showPage('chain');
});
$('#studio-new').onclick=()=>{
  if(expertDirty&&!window.confirm('放弃未保存的效果参数修改？'))return;
  $('#studio-drafts').hidden=true; enterCustomToneCreate();
};
$('#studio-show-drafts').onclick=()=>{
  $('#custom-tone-empty').hidden=true;$('#custom-tone-editor').hidden=true;$('#studio-drafts').hidden=false;renderStudioDrafts();
};
$('#studio-import').onclick=()=>{
  if(!studioUnlocked)return;
  if(expertDirty&&!window.confirm('导入会切换到新的调音草稿，放弃当前未保存的修改？'))return;
  nativeEvent('studioImport');
};
window.__JUCE__?.backend?.addEventListener('studioImportResult',result=>{
  const status=$('#studio-import-status');status.hidden=false;status.textContent=result?.message||'导入失败';
  if(!result?.success)return;
  expertDirty=false;studioSavedId=result.id;
  if(!result.loaded){$('#studio-show-drafts').click();return;}
  $('#studio-instrument-name').value=result.instrumentName||'';
  $('#studio-style-name').value=result.name||'';
  $('#studio-drafts').hidden=true;
  enterCustomToneEdit(result.name);showPage('chain');
});
$('#studio-exit').onclick=()=>{
  if(latestBackendState.pluginLoading||latestBackendState.effectLoading)return toast('插件正在加载，请稍候');
  if(expertDirty&&!window.confirm('退出并放弃未保存的修改？'))return;
  nativeEvent('studioLogout');studioUnlocked=false;expertDirty=false;customToneMode='idle';showPage('settings');
};
function saveStudioDraft(exportAfter, publish=false){
  if(!studioUnlocked||!currentPluginLoaded||!customSourceReady)return toast('请先加载并设置一个乐器');
  const name=$('#studio-style-name').value.trim(), instrumentName=$('#studio-instrument-name').value.trim();
  if(!name)return toast('请填写音色名称');
  if([...name].length>10)return toast('音色名称最多10个字，请缩短后保存');
  const duplicate=savedPresets.find(p=>p.name===name&&p.id!==studioSavedId);
  if(duplicate&&!window.confirm('已有同名方案，确定覆盖？取消后可修改名称另存。'))return;
  if(latestBackendState.pluginLoading||latestBackendState.effectLoading)return toast('请等待加载完成');
  studioExportAfterSave=exportAfter; $('#save-expert').disabled=true;$('#studio-export').disabled=true;$('#studio-publish').disabled=true;
  nativeEvent('saveCustomPreset',{name,instrumentName,publish,overwriteId:duplicate?.id||'',settings:expertSettings||toneStyleToExpert(),baseStyleId:'natural'});
}
$('#studio-export').onclick=()=>saveStudioDraft(true);
$('#studio-export').insertAdjacentHTML('afterend','<button id="studio-publish" type="button">添加到音色方案</button>');
$('#studio-publish').onclick=()=>saveStudioDraft(false,true);
window.__JUCE__?.backend?.addEventListener('studioSaveResult',id=>{
  $('#save-expert').disabled=false;$('#studio-export').disabled=false;$('#studio-publish').disabled=false;
  if(!id){studioExportAfterSave=false;return toast('草稿保存失败，请检查磁盘空间');}
  studioSavedId=String(id);editingPresetName=$('#studio-style-name').value.trim();expertDirty=false;
  toast('音色已保存');if(studioExportAfterSave)nativeEvent('studioExport',{id:studioSavedId});studioExportAfterSave=false;
});
window.__JUCE__?.backend?.addEventListener('studioExportResult',message=>toast(String(message)));
function renderStudioDrafts(){
  const root=$('#studio-drafts');if(!root)return;
  root.innerHTML=savedPresets.map((preset,index)=>({preset,index})).filter(({preset})=>preset.customTone).map(({preset,index})=>
    `<div class="studio-draft-row"><strong>${escapeHtml(preset.instrumentChineseName)} · ${escapeHtml(preset.name)}</strong><button data-studio-edit="${index}">继续调音</button><button data-studio-export="${index}">导出</button><button data-studio-delete="${index}">删除</button></div>`).join('');
  root.querySelectorAll('[data-studio-edit]').forEach(button=>button.onclick=()=>{
    const index=Number(button.dataset.studioEdit),preset=savedPresets[index];
    $('#studio-instrument-name').value=preset.instrumentChineseName;$('#studio-style-name').value=preset.name;
    studioSavedId=preset.id;pendingPresetNavigation={kind:'edit',name:preset.name};nativeEvent('editPreset',{index});root.hidden=true;
  });
  root.querySelectorAll('[data-studio-export]').forEach(button=>button.onclick=()=>nativeEvent('studioExport',{id:savedPresets[Number(button.dataset.studioExport)].id}));
  root.querySelectorAll('[data-studio-delete]').forEach(button=>button.onclick=()=>nativeEvent('deletePreset',{index:Number(button.dataset.studioDelete)}));
}
let studioChainSignature='',studioDraftSignature='';
window.__JUCE__?.backend?.addEventListener('backendState',state=>{
  studioUnlocked=!!state.studioUnlocked;
  $('#studio-import').disabled=!!state.pluginLoading||!!state.effectLoading;
  if(customToneMode==='edit'&&state.pluginLoaded&&!state.pluginLoading){
    const sourceIndex=availableInstruments.findIndex(item=>state.pluginIdentifier
      ?item.pluginId===state.pluginIdentifier:item.name===state.pluginName);
    if(sourceIndex>=0)$('#instrument-select').value=String(sourceIndex);
  }
  const rows=state.effectChain||[],signature=JSON.stringify(rows);
  if(signature!==studioChainSignature){
    studioChainSignature=signature;
    $('#studio-fx-chain').innerHTML=rows.map((row,index)=>`<div class="studio-fx-row ${row.bypassed?'is-bypassed':''}"><span>${index+1}</span><strong>${escapeHtml(row.name)} <small>${escapeHtml(row.version||'')}</small></strong><button data-effect-action="open" data-index="${index}">打开界面</button><button data-effect-action="bypass" data-index="${index}">${row.bypassed?'启用':'旁路'}</button><button data-effect-action="up" data-index="${index}" ${index===0||row.fixedBus?'disabled':''}>↑</button><button data-effect-action="down" data-index="${index}" ${index===rows.length-1||rows[index+1]?.fixedBus?'disabled':''}>↓</button><button data-effect-action="remove" data-index="${index}" ${row.fixedBus?'disabled title="原工程混响总线可旁路，保留其位置"':''}>移除</button></div>`).join('');
    $$('#studio-fx-chain [data-effect-action]').forEach(button=>button.onclick=()=>{
      const index=Number(button.dataset.index);expertDirty=true;
      nativeEvent('studioEffectAction',{index,action:button.dataset.effectAction,bypassed:!rows[index].bypassed});
    });
  }
  const drafts=JSON.stringify(state.presets||[]);if(drafts!==studioDraftSignature){studioDraftSignature=drafts;renderStudioDrafts();}
  if(customSourceReady&&!$('#studio-instrument-name').value)$('#studio-instrument-name').value=currentInstrument?.chineseName||'';
});

// Approved connection manager: USB remains plug-and-play and has priority.
document.body.insertAdjacentHTML('beforeend', `<div id="midi-connection-dialog" class="dialog-backdrop" hidden><section class="technique-dialog midi-dialog" role="dialog" aria-modal="true" aria-labelledby="midi-connection-title"><header class="midi-dialog-head"><h2 id="midi-connection-title">连接电吹管</h2><button id="midi-connection-close" class="midi-close" type="button" aria-label="关闭">×</button></header><div class="midi-dialog-content"><div id="midi-current"></div><div class="midi-toolbar"><h3>蓝牙设备</h3><button id="midi-search" class="primary-button" type="button">搜索设备</button></div><div id="midi-device-list" class="midi-device-list"></div><p id="midi-connection-message" role="status"></p><details id="midi-history"><summary id="midi-history-title">历史设备</summary><div id="midi-history-list" class="midi-device-list"></div></details></div><footer class="midi-dialog-foot"><small>USB 数据线插入后自动连接</small><button id="midi-start-match" type="button" hidden>开始匹配</button><button id="midi-connection-done" class="primary-button" type="button">完成</button></footer></section></div><div id="midi-confirm" class="dialog-backdrop" hidden><section class="midi-confirm-card" role="alertdialog" aria-modal="true" aria-labelledby="midi-confirm-title"><h2 id="midi-confirm-title">忘记此设备？</h2><p id="midi-confirm-text"></p><footer><button id="midi-confirm-cancel" type="button">取消</button><button id="midi-confirm-ok" type="button">忘记设备</button></footer></section></div><div id="midi-connection-success" role="status" aria-live="polite" aria-atomic="true" hidden><span aria-hidden="true">✓</span><div><strong>电吹管连接成功</strong><small id="midi-connection-success-name"></small></div></div>`);
let midiReceivedInitialState=false,midiConnectionState={supported:false,devices:[],usbDevices:[]},midiDialogReturnFocus=null,midiConfirmation=null,midiMenu='',midiNotice='',lastMidiSuccess='',midiSuccessTimer=null,midiSuccessAnimation=null;
const usbMidiNotice='当前已通过USB连接电吹管，请拔掉USB数据线再使用蓝牙连接';
function midiCommand(action,id=''){nativeEvent('midiConnection',{action,id});}
function openMidiConnection(){refreshMidiMatchButton();midiDialogReturnFocus=document.activeElement;$('#midi-connection-dialog').hidden=false;midiCommand('state');renderMidiConnection(midiConnectionState);$('#midi-search').focus();}
function closeMidiConnection(){midiCommand('stopScan');$('#midi-connection-dialog').hidden=true;$('#midi-confirm').hidden=true;midiConfirmation=null;midiMenu='';midiDialogReturnFocus?.focus();}
function hideMidiSuccess(){clearTimeout(midiSuccessTimer);midiSuccessAnimation?.cancel();midiSuccessAnimation=null;$('#midi-connection-success').hidden=true;}
function positionMidiSuccess(){const target=!$('#midi-connection-dialog').hidden?$('#midi-connection-dialog .midi-dialog'):$('.app-shell');const r=target?.getBoundingClientRect();const e=$('#midi-connection-success');e.style.left=`${r?r.x+r.width/2:innerWidth/2}px`;e.style.top=`${r?r.y+r.height/2:innerHeight/2}px`;}
function showMidiSuccess(state){hideMidiSuccess();$('#midi-connection-success-name').textContent=`${state.inputName||'电吹管'} · ${state.inputTransport==='bluetooth'?'蓝牙':'USB'}`;const e=$('#midi-connection-success');positionMidiSuccess();e.hidden=false;if(!matchMedia('(prefers-reduced-motion: reduce)').matches)midiSuccessAnimation=e.animate([{opacity:0,transform:'translate(-50%, calc(-50% - 12px)) scale(.97)',offset:0},{opacity:1,transform:'translate(-50%, -50%) scale(1)',offset:.15},{opacity:1,transform:'translate(-50%, -50%) scale(1)',offset:.86},{opacity:0,transform:'translate(-50%, calc(-50% - 5px)) scale(.99)',offset:1}],{duration:2000,easing:'ease-out',fill:'forwards'});midiSuccessTimer=setTimeout(hideMidiSuccess,2000);}
window.addEventListener('resize',()=>{if(!$('#midi-connection-success').hidden)positionMidiSuccess();});
function midiDeviceDisambiguator(id){let hash=2166136261;for(const c of String(id)){hash^=c.codePointAt(0);hash=Math.imul(hash,16777619);}return(hash>>>0).toString(16).padStart(8,'0').toUpperCase();}
function confirmMidiForget(row,connected){midiMenu='';$('#midi-confirm-title').textContent='忘记此设备？';$('#midi-confirm-ok').textContent='忘记设备';$('#midi-confirm-text').textContent=`${row.name||'此设备'} 的连接记录将被清除${connected?'，当前蓝牙连接也会断开':''}。下次使用需要重新连接。`;midiConfirmation=()=>midiCommand('forget',row.id);$('#midi-confirm').hidden=false;$('#midi-confirm-cancel').focus();renderMidiConnection(midiConnectionState);}
function confirmMidiRepair(row){midiMenu='';$('#midi-confirm-title').textContent='重新配对此设备？';$('#midi-confirm-text').textContent='将更新这台电吹管的 Windows 蓝牙配对记录，保留风吟中的设备设置。请在系统提示中允许连接。';$('#midi-confirm-ok').textContent='重新配对';midiConfirmation=()=>{if(midiConnectionState.inputConnected&&midiConnectionState.inputTransport==='usb'){midiNotice=usbMidiNotice;setTextIfChanged($('#midi-connection-message'),midiNotice);return;}midiCommand('repair',row.id);};$('#midi-confirm').hidden=false;$('#midi-confirm-cancel').focus();}
function midiButton(text,action,cls=''){const b=document.createElement('button');b.type='button';b.textContent=text;if(cls)b.className=cls;b.onclick=action;return b;}
function renderMidiConnection(state){
 midiConnectionState=state;const busy=!!state.connectingId,usb=state.inputConnected&&state.inputTransport==='usb';if(!usb)midiNotice='';
 const key=state.inputConnected?`${state.inputId||state.connectedId||state.inputName}:${state.inputGeneration??state.portEpoch??0}`:'';
 if(midiReceivedInitialState&&key&&key!==lastMidiSuccess)showMidiSuccess(state);else if(!key)hideMidiSuccess();lastMidiSuccess=key;midiReceivedInitialState=true;
 $('#midi-search').disabled=!state.supported||busy;$('#midi-search').textContent=state.scanning?'停止搜索':'搜索设备';
 const message=midiNotice||state.notice||(busy?state.message||'正在连接蓝牙 MIDI…':state.operationFailed&&!state.failedId?state.message:state.scanning?'正在查找附近的电吹管…':'');
 setTextIfChanged($('#midi-connection-message'),message||'');
 const signature=JSON.stringify([state.devices,state.connectedId,state.connectingId,state.inputConnected,state.inputName,state.inputTransport,state.inputId,state.operationFailed,state.failedId,state.repairId,state.operationFailed?state.message:'',midiMenu]);
 if($('#midi-device-list').dataset.signature!==signature){
  $('#midi-device-list').dataset.signature=signature;const card=document.createElement('div');card.className='midi-current'+(!state.inputConnected?' offline':'');const icon=document.createElement('span');icon.className='midi-transport-icon';icon.textContent=state.inputConnected?(usb?'USB':'蓝牙'):'○';const label=document.createElement('div');label.className='device-label';const eye=document.createElement('small');eye.textContent='当前连接';const name=document.createElement('b');name.textContent=state.inputConnected?(state.inputName||'电吹管'):'尚未连接电吹管';const detail=document.createElement('small');detail.className='midi-current-status';detail.textContent=state.inputConnected?(usb?'● USB · 已连接':'● 蓝牙 · 已连接'):'插入 USB 数据线，或连接下方蓝牙设备';label.append(eye,name,detail);card.append(icon,label);
  const more=(parent,row,connected)=>{const b=midiButton('⋯',()=>{midiMenu=midiMenu===row.id?'':row.id;renderMidiConnection(midiConnectionState);},'midi-more');b.setAttribute('aria-label',`管理 ${row.name}`);b.disabled=busy;parent.append(b);if(midiMenu===row.id){const menu=document.createElement('div');menu.className='midi-device-menu';menu.append(midiButton('忘记设备',()=>confirmMidiForget(row,connected)));parent.append(menu);}};
  if(state.inputConnected&&!usb){card.append(midiButton('断开',()=>{hideMidiSuccess();midiCommand('disconnect');}));const row=(state.devices||[]).find(d=>d.id===state.connectedId);if(row)more(card,row,true);}
  $('#midi-current').replaceChildren(card);
  const available=(state.devices||[]).filter(d=>d.available&&d.id!==state.connectedId),history=(state.devices||[]).filter(d=>!d.available&&(d.remembered||d.paired)&&d.id!==state.connectedId);
  const buildRow=(row,offline)=>{
   const e=document.createElement('div');e.className='midi-device'+(offline?' unavailable':'');
   const d=document.createElement('div');d.className='device-label';
   const n=document.createElement('b');
   n.textContent=(row.name||'蓝牙电吹管')+((state.devices||[]).filter(v=>v.name===row.name).length>1?` · ${midiDeviceDisambiguator(row.id)}`:'');
   const pending=row.id===state.connectingId,failed=state.operationFailed&&state.failedId===row.id,repair=failed&&state.repairId===row.id;
   const status=document.createElement('small');
   status.textContent=pending?'正在连接…':offline?'当前未发现':'已发现';
   d.append(n,status);
   if(failed){
    const error=document.createElement('small');error.className='midi-row-error';
    error.textContent=state.message||'暂时无法连接，请重试或重新搜索。';
    d.append(error);
   }
   e.append(d);
   const button=midiButton(pending?'取消':repair?'重新配对':failed?'重试':'连接',()=>{
    if(pending){midiCommand('cancel');return;}
    if(usb){midiNotice=usbMidiNotice;setTextIfChanged($('#midi-connection-message'),midiNotice);return;}
    midiNotice='';if(repair){confirmMidiRepair(row);return;}midiCommand('connect',row.id);
   },pending?'':'primary-button');
   button.disabled=(offline&&!pending)||(busy&&!pending);
   e.append(button);
   if(row.remembered||row.paired)more(e,row,false);
   return e;
  };
  const live=$('#midi-device-list');live.replaceChildren();available.forEach(row=>live.append(buildRow(row,false)));if(!available.length){const empty=document.createElement('p');empty.className='midi-empty';empty.textContent=!state.supported?'当前蓝牙不可用，可使用 USB 连接':state.scanning?'正在搜索蓝牙电吹管…':'尚未发现其他蓝牙电吹管';live.append(empty);}
  const h=$('#midi-history-list');h.replaceChildren();history.forEach(row=>h.append(buildRow(row,true)));$('#midi-history').hidden=!history.length;$('#midi-history-title').textContent=`历史设备（${history.length}）`;
 }
 const status=state.inputConnected?`${usb?'USB':'蓝牙'} · ${state.inputName||'电吹管'}`:'连接电吹管';$('#compact-midi-connect').textContent=state.inputConnected?'管理连接':'连接电吹管';$('#compact-midi-connect').title=status;$('.sidebar-status').setAttribute('aria-label',state.inputConnected?`管理连接：${status}`:'点击连接电吹管');
}
$('.sidebar-status')?.addEventListener('click',openMidiConnection);$('.sidebar-status')?.addEventListener('keydown',e=>{if(e.key==='Enter'||e.key===' '){e.preventDefault();openMidiConnection();}});$('#compact-midi-connect').addEventListener('click',openMidiConnection);
$('#midi-start-match').onclick=()=>beginGuidedMatch('connection');
$('#midi-search').onclick=()=>{midiNotice='';midiMenu='';midiCommand(midiConnectionState.scanning?'stopScan':'scan');};$('#midi-connection-close').onclick=closeMidiConnection;$('#midi-connection-done').onclick=closeMidiConnection;
$('#midi-confirm-cancel').onclick=()=>{$('#midi-confirm').hidden=true;midiConfirmation=null;};$('#midi-confirm-ok').onclick=()=>{const action=midiConfirmation;midiConfirmation=null;$('#midi-confirm').hidden=true;hideMidiSuccess();action?.();};
$('#midi-connection-dialog').addEventListener('keydown',e=>{if(e.key==='Escape'){e.stopPropagation();closeMidiConnection();}if(e.key==='Tab'){const controls=[...e.currentTarget.querySelectorAll('button:not([disabled]),summary')].filter(e=>e.offsetParent!==null);const first=controls[0],last=controls.at(-1);if(e.shiftKey&&document.activeElement===first){e.preventDefault();last?.focus();}else if(!e.shiftKey&&document.activeElement===last){e.preventDefault();first?.focus();}}});
window.__JUCE__?.backend?.addEventListener('midiConnectionState',renderMidiConnection);

$('#midi-confirm').addEventListener('keydown',e=>{if(e.key==='Escape'){e.stopPropagation();$('#midi-confirm-cancel').click();}if(e.key==='Tab'){const a=$('#midi-confirm-cancel'),b=$('#midi-confirm-ok');if(e.shiftKey&&document.activeElement===a){e.preventDefault();b.focus();}else if(!e.shiftKey&&document.activeElement===b){e.preventDefault();a.focus();}}});
document.addEventListener('pointerdown',e=>{if(midiMenu&&!e.target.closest('.midi-more,.midi-device-menu')){midiMenu='';renderMidiConnection(midiConnectionState);}});

// Register after canvas and presentation state have been initialised.
new ResizeObserver(()=>{fitPerformanceHeight();requestVisualFrame();}).observe(canvas.parentElement);
window.addEventListener('resize',fitPerformanceHeight);
new MutationObserver(fitPerformanceHeight).observe($('#page-play'),{attributes:true,attributeFilter:['class']});
new MutationObserver(fitPerformanceHeight).observe(document.body,{attributes:true,attributeFilter:['class']});
fitPerformanceHeight();

// Both accompaniment modes share a single search form and title bar.
if (window.__JUCE__?.initialisationData?.onlineScoreDemo?.[0] === true) {
  (() => {
    const backend = window.__JUCE__.backend;
    const title = $('#score-title');
    const onlineTab = $('#score-online-tab');
    const localTab = $('#score-local-tab');
    const searchForm = $('#score-search-form');
    const queryField = $('#score-query');
    const voiceButton = $('#score-voice-button');
    const voiceStatus = $('#score-voice-status');
    const online = $('#score-online');
    const local = $('#score-local');
    const resultsShell = $('#score-results-shell');
    const siteActions = $('#score-site-actions');
    const siteButtons = [...siteActions.querySelectorAll('[data-score-site]')];
    const loginControl = $('#score-login-control');
    const loginButton = $('#score-site-login');
    const loginMenu = $('#score-login-menu');
    const playbackTools = $('#score-playback-tools');
    const sizeControl = $('#score-player-sizes');
    const sizeButtons = [...sizeControl.querySelectorAll('[data-score-size]')];
    const localPlaybackTools = local.querySelector('.video-topline-actions');
    const siteNotice = $('#score-site-notice');
    const siteSurface = $('#score-site-surface');
    const siteStatus = $('#score-site-status');
    const playerShell = $('#score-player-shell');
    const surface = $('#score-web-surface');
    const playerStatus = $('#score-player-status');
    const webExpandButton = $('#score-web-expand');
    const webTools = $('#score-web-tools');
    const webCaption = $('#score-web-caption');
    const libraryPanel = $('#score-library-panel');
    const libraryList = $('#score-library-list');
    const libraryEmpty = $('#score-library-empty');
    const letterPicker = $('#score-letter-picker');
    const keyPicker = $('#score-library-key');
    const videoRate = $('#score-video-rate');
    const platform = {douyin:'抖音',bili:'B站'};
    const activeQuery = {online:'',local:''};
    const draftQuery = {online:'',local:''};
    let mode = 'online';
    let onlineView = 'initial';
    let loginReturn = 'initial';
    let localView = 'initial';
    let localReturn = 'library';
    let selectedSite = 'douyin';
    let playerRequest;
    let playingSite = '';
    let webExpanded = false;
    let verificationActive = false;
    let manualWebExpansion = false;
    let playerSize = 'small';
    let sizeBeforeFullscreen = 'small';
    let viewportFrame = 0;
    let viewportKey = '';
    let library = {status:'unconfigured',revision:0,directory:'',entries:[]};
    let libraryRequested = false;
    let key = '';
    let localVoiceQuery = '';
    let visibleRows = 80;
    let libraryScroll = 0;
    let requestCounter = 0;
    let onlineRequestCounter = 0;
    let onlineWatchdog = 0;
    let pendingLocalPlay = 0;
    let autoplayGeneration = null;
    let manualSelection = false;
    let voiceSession = null;
    let voiceSequence = 0;
    let voiceNoticeTimer = 0;
    let voiceFinishTimer = 0;

    function voiceNotice(text = '', dismiss = false) {
      clearTimeout(voiceNoticeTimer);
      voiceStatus.textContent = text;
      voiceStatus.hidden = !text;
      if (text && dismiss)
        voiceNoticeTimer = setTimeout(()=>voiceNotice(),3500);
    }

    function clearVoice(restore, cancelNative = true) {
      if (!voiceSession) return false;
      const {id, previous} = voiceSession;
      voiceSession = null;
      clearTimeout(voiceFinishTimer);
      voiceButton.removeAttribute('data-active');
      if (restore) queryField.value = previous;
      if (cancelNative) nativeEvent('scoreVoiceInput',{action:'cancel',id});
      voiceNotice();
      return true;
    }

    function beginVoice(control) {
      if (voiceSession?.held) return false;
      clearVoice(false);
      if (document.activeElement === queryField) queryField.blur();
      const id = `${Date.now()}-${++voiceSequence}`;
      voiceSession = {id, control, previous:queryField.value, held:true, text:''};
      queryField.value = '';
      voiceButton.setAttribute('data-active','');
      voiceNotice('正在打开麦克风…');
      nativeEvent('scoreVoiceInput',{action:'start',id});
      return true;
    }

    function releaseVoice(control) {
      if (!voiceSession?.held || voiceSession.control !== control) return;
      voiceSession.held = false;
      voiceButton.removeAttribute('data-active');
      const {id} = voiceSession;
      voiceNotice('正在识别…');
      nativeEvent('scoreVoiceInput',{action:'release',id});
      clearTimeout(voiceFinishTimer);
      voiceFinishTimer = setTimeout(()=>{
        if (voiceSession?.id === id) {
          const hasText = voiceSession.text.length > 0;
          clearVoice(!hasText);
          if (!hasText) voiceNotice('没听清，请再说一次',true);
        }
      },8000);
    }

    if (window.__JUCE__.initialisationData.scoreVoiceInput?.[0] === true) {
      voiceButton.hidden = false;
      let voicePreparationSent = false;
      const prepareVoice = () => {
        if (voicePreparationSent) return;
        voicePreparationSent = true;
        nativeEvent('scoreVoiceInput',{action:'prepare'});
      };
      voiceButton.addEventListener('pointerenter',prepareVoice);
      voiceButton.addEventListener('focus',prepareVoice);
      queryField.parentElement.classList.add('score-query-voice-enabled');
      voiceButton.addEventListener('pointerdown',event=>{
        if (!event.isPrimary || event.button !== 0) return;
        event.preventDefault();
        if (beginVoice(event.pointerId)) voiceButton.setPointerCapture(event.pointerId);
      });
      voiceButton.addEventListener('pointerup',event=>releaseVoice(event.pointerId));
      for (const type of ['pointercancel','lostpointercapture']) {
        voiceButton.addEventListener(type,event=>{
          if (voiceSession?.held && voiceSession.control === event.pointerId) clearVoice(true);
        });
      }
      voiceButton.addEventListener('contextmenu',event=>event.preventDefault());
      voiceButton.addEventListener('keydown',event=>{
        if (event.key !== ' ' && event.key !== 'Enter') return;
        event.preventDefault();
        if (!event.repeat) beginVoice(event.key);
      });
      voiceButton.addEventListener('keyup',event=>{
        if (event.key !== ' ' && event.key !== 'Enter') return;
        event.preventDefault();
        releaseVoice(event.key);
      });
      voiceButton.addEventListener('blur',()=>{
        if (typeof voiceSession?.control === 'string' && voiceSession.held) clearVoice(true);
      });
      window.addEventListener('blur',()=>clearVoice(true));
      document.addEventListener('visibilitychange',()=>{
        if (document.hidden) clearVoice(true);
      });
      queryField.addEventListener('input',()=>clearVoice(false));
      backend.addEventListener('scoreVoiceState',result=>{
        if (!voiceSession || result?.id !== voiceSession.id) return;
        const text = String(result.text || '').trim().slice(0,queryField.maxLength);
        if (result.phase === 'started') {
          if (voiceSession.held) voiceNotice('正在听，松手完成');
        } else if (result.phase === 'partial') {
          if (text) { voiceSession.text = text; queryField.value = text; }
        } else if (result.phase === 'finishing') {
          voiceSession.held = false;
          voiceButton.removeAttribute('data-active');
          voiceNotice('正在识别…');
        } else {
          if (result.phase === 'done' && text) {
            queryField.value = text.replace(/[。！？]+$/u,'').trim() || text;
            localVoiceQuery = mode === 'local' ? queryField.value : '';
            clearVoice(false,false);
          } else {
            clearVoice(true,false);
            if (result.notice) voiceNotice(result.notice,true);
          }
        }
      });
    }

    const collator = new Intl.Collator('zh-Hans-u-co-pinyin',{numeric:true,sensitivity:'base'});
    function titleForPinyin(name) {
      return name.normalize('NFKC').replace(/^\s*\d+[\p{P}\s]+/u,'');
    }

    function initialsFor(name) {
      const title = titleForPinyin(name);
      return (window.pinyinPro?.pinyin(title,{pattern:'first',toneType:'none',type:'array',nonZh:'consecutive'}) || [title])
        .join('').toLowerCase().replace(/[^a-z0-9]/g,'');
    }

    function phoneticTitle(name) {
      if (!window.pinyinPro || !/\p{Script=Han}/u.test(name)) return '';
      const title = normalizeName(titleForPinyin(name));
      return window.pinyinPro.pinyin(title,{toneType:'none',type:'array',nonZh:'consecutive'}).join(' ');
    }

    const keyNote = String.raw`([升降#♯♭]|b(?=[A-G]))?\s*([A-Ga-g])(?:\s*([升降#♯♭bB]))?`;
    const keyQuality = String.raw`((?:自然|和声|旋律)?小调|大调|[mM]in(?:or)?|[mM]aj(?:or)?|m(?:调)?|调(?!音|节|整|试|制))`;
    const keyEnd = String.raw`(?=$|[^A-Za-z0-9#♯♭])`;
    const keyPatterns = [
      new RegExp(String.raw`(?:调号|调性|原调|简谱调|伴奏调|演奏调|[Kk][Ee][Yy]\b)\s*(?:[:=]|为|是)?\s*${keyNote}\s*${keyQuality}?${keyEnd}`, 'u'),
      new RegExp(String.raw`(?:\b1|\b[Dd][Oo])\s*[:=]\s*${keyNote}\s*${keyQuality}?${keyEnd}`, 'u'),
      new RegExp(String.raw`(?<![A-Za-z0-9#♯♭])${keyNote}\s*${keyQuality}${keyEnd}`, 'u'),
      new RegExp(String.raw`[[(【〔]\s*${keyNote}\s*${keyQuality}?\s*[\])】〕]`, 'u'),
    ];

    function keyFor(name) {
      const normalized = name.normalize('NFKC').replace(/\p{Cf}/gu,'');
      for (const pattern of keyPatterns) {
        const match = pattern.exec(normalized);
        if (!match) continue;
        const [,prefix,pitch,suffix,mode=''] = match;
        const signFor = mark => /[降♭bB]/u.test(mark || '') ? '♭' : /[升♯#]/u.test(mark || '') ? '♯' : '';
        const before = signFor(prefix);
        const after = signFor(suffix);
        if (before && after && before !== after) continue;
        return pitch.toUpperCase() + (before || after) + (/小调|^m(?:调|in(?:or)?)?$/i.test(mode) ? 'm' : '');
      }
      return '';
    }

    const normalizeName = name=>name.normalize('NFKC').toLocaleLowerCase('zh').replace(/[\p{P}\s]/gu,'');
    const libraryEvent = (action,extra={})=>nativeEvent('scoreLibrary',{action,...extra});

    function setLoginMenu(open, returnFocus = false) {
      loginMenu.hidden = !open;
      loginButton.setAttribute('aria-expanded', String(open));
      if (open) loginMenu.querySelector('button')?.focus();
      else if (returnFocus) loginButton.focus();
    }

    function setPlayerSize(next) {
      const size = compactMode ? 'small' : next;
      if (size === playerSize) return;
      if (size === 'large') {
        sizeBeforeFullscreen = playerSize;
        nativeEvent('windowAction',{action:'online-score-screen'});
      }
      playerSize = size;
      document.body.classList.toggle('score-medium', size === 'medium');
      document.body.classList.toggle('score-screen', size === 'large');
      for (const button of sizeButtons)
        button.setAttribute('aria-pressed',String(button.dataset.scoreSize === size));
      nativeEvent('onlineScoreExpansion',{expanded:webExpanded || size !== 'small'});
      nativeViewportLast = '';
      viewportKey = '';
      scheduleNativeVideoViewport();
    }

    function setWebExpanded(expanded) {
      expanded = expanded && !compactMode;
      if (webExpanded === expanded) return;
      webExpanded = expanded;
      webTools.hidden = !expanded;
      document.body.classList.toggle('score-web-expanded',expanded);
      nativeEvent('onlineScoreExpansion',{expanded:expanded || playerSize !== 'small'});
      scheduleViewport();
    }

    function setVerificationActive(active) {
      if (active === verificationActive) return;
      verificationActive = active;
      webCaption.textContent = active ? '请完成抖音安全验证' : '抖音网页';
      setWebExpanded(active || manualWebExpansion);
    }

    function resetWebExpansion() {
      manualWebExpansion = false;
      setVerificationActive(false);
      setWebExpanded(false);
    }

    function closeExpandedWebPage() {
      manualWebExpansion = false;
      setWebExpanded(false);
    }

    function reducePlayerSize() {
      if (webExpanded) closeExpandedWebPage();
      else setPlayerSize(playerSize === 'large' ? sizeBeforeFullscreen : 'small');
    }

    function placePlaybackTools() {
      const onlinePlaying = mode === 'online' && onlineView === 'results' && Boolean(playingSite);
      const localPlaying = mode === 'local' && localView === 'player';
      playbackTools.hidden = !onlinePlaying;
      sizeControl.hidden = !onlinePlaying && !localPlaying;
      const dock = localPlaying ? localPlaybackTools : playbackTools;
      if (sizeControl.parentElement !== dock) dock.append(sizeControl);
    }

    function render() {
      const isOnline = mode === 'online';
      const starting = (isOnline ? onlineView : localView) === 'initial';
      document.body.classList.toggle('score-web-open',isOnline && !starting);
      const anchor = starting ? $('#score-start-search') : $('#score-header-search');
      if (searchForm.parentElement !== anchor) {
        clearVoice(true);
        anchor.append(searchForm);
      }
      onlineTab.setAttribute('aria-pressed',String(isOnline));
      localTab.setAttribute('aria-pressed',String(!isOnline));
      $('#score-start').hidden = !starting;
      $('#score-accounts').hidden = !isOnline;
      $('#score-local-start-actions').hidden = isOnline;
      $('#score-header-search').hidden = starting || (isOnline && onlineView === 'login' && !activeQuery.online);
      siteActions.hidden = !isOnline || onlineView !== 'results';
      loginControl.hidden = !isOnline || onlineView !== 'results';
      webExpandButton.hidden = !isOnline || starting || playerRequest?.source !== 'douyin';
      $('#score-library-actions').hidden = isOnline || starting;
      online.hidden = !isOnline || starting;
      resultsShell.hidden = onlineView !== 'results';
      playerShell.hidden = onlineView !== 'login';
      local.hidden = isOnline || localView !== 'player';
      $('#score-local-back').hidden = local.hidden;
      libraryPanel.hidden = isOnline || starting || localView === 'player';
      placePlaybackTools();
      for (const button of siteButtons)
        button.setAttribute('aria-pressed',String(button.dataset.scoreSite === selectedSite));
      for (const button of $('#score-library-actions').querySelectorAll('[data-library-view]'))
        button.setAttribute('aria-pressed',String(button.dataset.libraryView === (localView === 'player' ? localReturn : localView)));
      scheduleNativeVideoViewport();
      scheduleViewport();
    }

    function stopOnline() {
      clearTimeout(onlineWatchdog);
      resetWebExpansion();
      setPlayerSize('small');
      setLoginMenu(false);
      playingSite = '';
      playerRequest = undefined;
      nativeEvent('onlineScoreRequest',{kind:'stop'});
      viewportKey = '';
      scheduleViewport();
    }

    function pauseLocal() {
      pendingLocalPlay = 0;
      autoplayGeneration = null;
      ++videoPlayRequest;
      videoWantsPlaying = false;
      video.pause();
      nativeEvent('setVideoPlaybackState',{generation:videoGeneration,playing:false});
      $('#play-button').textContent = '▶';
      hideNativeVideoViewport();
    }

    function setMode(nextMode) {
      if (nextMode === mode) return;
      clearVoice(true);
      setPlayerSize('small');
      draftQuery[mode] = queryField.value;
      if (nextMode === 'online') {
        pauseLocal();
        manualSelection = false;
      } else {
        stopOnline();
        if (onlineView === 'login') onlineView = loginReturn;
        if (!libraryRequested) {
          libraryRequested = true;
          libraryEvent('state');
        }
      }
      mode = nextMode;
      queryField.value = draftQuery[mode];
      const placeholder = mode === 'online' ? '输入歌名，搜索动态谱' : '输入歌名或拼音首字母';
      queryField.placeholder = placeholder;
      queryField.setAttribute('aria-label',placeholder);
      render();
      if (mode === 'online' && onlineView === 'results') openSite(selectedSite);
      if (!libraryPanel.hidden) paintLibrary();
    }

    function openLogin(source) {
      if (!platform[source]) return;
      resetWebExpansion();
      setLoginMenu(false);
      setPlayerSize('small');
      playingSite = '';
      loginReturn = onlineView === 'results' ? 'results' : 'initial';
      playerRequest = {kind:'login',source,request:++onlineRequestCounter};
      $('#score-player-source').textContent = platform[source];
      $('#score-player-title').textContent = `登录${platform[source]}`;
      playerStatus.textContent = '正在打开原站…';
      surface.setAttribute('aria-busy','true');
      onlineView = 'login';
      render();
      openOnlineViewport();
    }

    function openSite(source, reload=false) {
      if (!activeQuery.online || !platform[source] || mode !== 'online') return;
      if (!reload && playerRequest?.kind === 'siteSearch' && playerRequest.source === source && !playerRequest.retry) return;
      resetWebExpansion();
      setLoginMenu(false);
      setPlayerSize('small');
      playingSite = '';
      selectedSite = source;
      playerRequest = {kind:'siteSearch',source,query:activeQuery.online,request:++onlineRequestCounter};
      onlineView = 'results';
      siteNotice.hidden = true;
      siteSurface.setAttribute('aria-label',`${platform[source]}搜索结果`);
      siteStatus.textContent = '正在打开站内搜索…';
      siteSurface.setAttribute('aria-busy','true');
      render();
      openOnlineViewport();
    }

    function scheduleViewport() {
      if (!viewportFrame) viewportFrame = requestAnimationFrame(sendViewport);
    }

    function onlineViewport() {
      const readingSite = playerRequest?.kind === 'siteSearch';
      const rect = (readingSite ? siteSurface : surface).getBoundingClientRect();
      const page = $('#page-play');
      const pageRect = page.getBoundingClientRect();
      const fullscreen = webExpanded || document.body.classList.contains('score-screen');
      const x = Math.max(0,rect.left);
      const y = Math.max(0,rect.top,fullscreen ? 0 : pageRect.top);
      const width = Math.max(0,Math.min(innerWidth,rect.right)-x);
      const height = Math.max(0,Math.min(innerHeight,rect.bottom,fullscreen ? innerHeight : pageRect.bottom)-y);
      const covered = [...document.querySelectorAll('.dialog-backdrop,[role="dialog"],[aria-modal="true"],.guide-overlay,.onboarding-overlay')]
        .some(node=>!node.hidden && node.getClientRects().length && getComputedStyle(node).visibility !== 'hidden');
      const visible = mode === 'online' && (readingSite ? onlineView === 'results' : onlineView === 'login')
        && !compactMode && Boolean(playerRequest) && width>0 && height>0
        && page.classList.contains('active') && !covered
        && !document.body.classList.contains('presentation-hidden') && !document.body.classList.contains('quick-tones-open');
      return visible ? {visible,x:Math.round(x),y:Math.round(y),width:Math.round(width),height:Math.round(height),
        fitPage:webExpanded && playerRequest.source === 'douyin'} : {visible:false};
    }

    function openOnlineViewport() {
      const viewport = onlineViewport();
      const request = playerRequest.request;
      viewportKey = JSON.stringify(viewport);
      clearTimeout(onlineWatchdog);
      onlineWatchdog = setTimeout(()=>{
        if (playerRequest?.request !== request) return;
        const message = playerRequest.navigationStarted ? '网站加载超时，请重试。' : '内嵌网页启动超时，请重试。';
        reportOnlinePage({request,ready:false,message});
      },20000);
      nativeEvent('onlineScoreRequest',{...playerRequest,viewport});
    }

    function sendViewport() {
      viewportFrame = 0;
      const payload = onlineViewport();
      const stamp = JSON.stringify(payload);
      if (stamp === viewportKey) return;
      viewportKey = stamp;
      nativeEvent('onlineScoreViewport',payload);
    }

    function searchLocal(query) {
      activeQuery.local = query;
      if (localView === 'initial' || localView === 'player') showLibrary('search',true);
      else {
        if (localView !== 'favorites') {
          const next = query ? 'search' : 'library';
          if (localView !== next) {
            localView = next;
            render();
          }
        }
        paintLibrary(true);
      }
    }

    function buildLetterKeys() {
      // Keep every letter available. A letter can occur anywhere in a song's
      // initials even if there are no titles that start with that letter.
      for (const letter of 'ABCDEFGHIJKLMNOPQRSTUVWXYZ') {
        const button = document.createElement('button');
        button.type = 'button';
        button.textContent = letter;
        button.addEventListener('click',()=>{
          clearVoice(true);
          localVoiceQuery = '';
          const previous = queryField.value.trim();
          const prefix = /^[a-z]+$/i.test(previous) ? previous : '';
          queryField.value = (prefix + letter).slice(0,queryField.maxLength);
          searchLocal(queryField.value);
        });
        letterPicker.append(button);
      }
      const erase = document.createElement('button');
      erase.type = 'button';
      erase.textContent = '⌫';
      erase.setAttribute('aria-label','删除最后一个字母');
      erase.addEventListener('click',()=>{
        clearVoice(true);
        localVoiceQuery = '';
        queryField.value = queryField.value.trim().slice(0,-1);
        searchLocal(queryField.value);
      });
      letterPicker.append(erase);
    }
    buildLetterKeys();

    function drawFilters(entries) {
      const keyValues = [...new Set(entries.map(entry=>entry.key || 'unmarked'))]
        .sort((a,b)=>a === 'unmarked' ? 1 : b === 'unmarked' ? -1 : collator.compare(a,b));
      keyPicker.replaceChildren(new Option('全部',''),...keyValues.map(value=>new Option(value === 'unmarked' ? '未标调' : value,value)));
      keyPicker.value = key;
      $('#score-library-filters').hidden = library.entries.length === 0 || library.status !== 'ready';
    }

    function favoriteLabel(button, entry) {
      button.setAttribute('aria-label',`${entry.favorite ? '取消收藏' : '收藏'}${entry.name}`);
      button.setAttribute('aria-pressed',String(entry.favorite));
      button.title = entry.favorite ? '取消收藏' : '收藏';
    }

    function trackRow(entry) {
      const row = document.createElement('div');
      row.className = 'score-track';
      const play = document.createElement('button');
      play.type = 'button';
      play.className = 'score-track-play';
      play.title = entry.id;
      const symbol = document.createElement('span');
      symbol.textContent = '▶';
      symbol.setAttribute('aria-hidden','true');
      const name = document.createElement('strong');
      name.className = 'score-track-title';
      name.textContent = entry.name;
      play.append(symbol,name);
      if (entry.key) {
        const musicalKey = document.createElement('span');
        musicalKey.className = 'score-track-key';
        musicalKey.textContent = entry.key;
        play.append(musicalKey);
      }
      play.addEventListener('click',()=>{
        localReturn = localView;
        libraryScroll = libraryList.scrollTop;
        pendingLocalPlay = ++requestCounter;
        libraryEvent('play',{id:entry.id,revision:library.revision,request:pendingLocalPlay});
      });
      const favorite = document.createElement('button');
      favorite.type = 'button';
      favorite.className = 'score-track-favorite';
      favorite.dataset.id = entry.id;
      favorite.innerHTML = '<svg viewBox="0 0 24 24" aria-hidden="true"><path d="m12 3 2.8 5.7 6.3.9-4.6 4.4 1.1 6.2-5.6-2.9-5.6 2.9 1.1-6.2L3 9.6l6.2-.9Z"/></svg>';
      favoriteLabel(favorite,entry);
      favorite.addEventListener('click',()=>{
        favorite.disabled = true;
        libraryEvent('favorite',{id:entry.id,revision:library.revision,favorite:!entry.favorite});
      });
      row.append(play,favorite);
      return row;
    }

    function paintLibrary(reset=false) {
      if (libraryPanel.hidden) return;
      if (reset) {
        visibleRows = 80;
        libraryScroll = 0;
      }
      $('#score-library-title').textContent = localView === 'favorites' ? '收藏夹' : localView === 'search' ? '搜索结果' : '本地曲库';
      const path = $('#score-library-path');
      const editPath = $('#score-library-directory');
      path.textContent = library.directory || '设置曲库路径';
      editPath.title = library.directory || '设置曲库路径';
      editPath.setAttribute('aria-label',library.directory ? '修改曲库路径' : '设置曲库路径');
      const query = activeQuery.local;
      const term = normalizeName(query);
      const catalogue = localView === 'favorites' ? library.entries.filter(entry=>entry.favorite) : library.entries;
      drawFilters(catalogue);
      let entries = catalogue;
      if (term) {
        const abbreviation = /^[a-z0-9]+$/.test(term) ? term : '';
        entries = catalogue.filter(entry=>entry.normalized.includes(term)
          || (abbreviation && (abbreviation.length === 1 ? entry.initials.startsWith(abbreviation)
            : entry.initials.includes(abbreviation))));
        // Retain the accepted extra-initial spelling, after a literal match.
        if (entries.length === 0 && /^[a-z]{6,}$/.test(abbreviation))
          entries = catalogue.filter(entry=>entry.initials.startsWith(abbreviation.slice(1)));
        if (entries.length === 0 && query === localVoiceQuery) {
          const spoken = phoneticTitle(query);
          if (spoken) entries = catalogue.filter(entry=>(entry.phonetics ??= phoneticTitle(entry.name)) === spoken);
        }
      }
      const matches = entries.filter(entry=>!key || (entry.key || 'unmarked') === key);
      const content = matches.slice(0,visibleRows).map(trackRow);
      if (matches.length > visibleRows) {
        const more = document.createElement('button');
        more.className = 'score-library-more';
        more.type = 'button';
        more.textContent = '显示更多';
        more.addEventListener('click',()=>{
          libraryScroll = libraryList.scrollTop;
          visibleRows += 80;
          paintLibrary();
        });
        content.push(more);
      }
      libraryList.replaceChildren(...content);
      libraryList.scrollTop = libraryScroll;
      libraryEmpty.hidden = content.length > 0;
      libraryEmpty.textContent = {
        loading:'正在读取本地曲库…',
        unconfigured:'点击「设置曲库路径」选择视频文件夹。',
        missing:'曲库文件夹暂不可用，请重新选择路径。'
      }[library.status] || (entries.length ? '没有符合筛选条件的视频。'
        : localView === 'favorites' ? '还没有收藏的视频。'
        : localView === 'search' ? '本地曲库未找到这首歌。' : '文件夹里没有支持的视频。');
    }

    function showLibrary(nextView, preserve=false) {
      if (localView === 'player') {
        pauseLocal();
        setPlayerSize('small');
      }
      localView = nextView;
      if (!preserve) {
        key = '';
        if (nextView !== 'search') {
          activeQuery.local = '';
          draftQuery.local = '';
          queryField.value = '';
        }
      }
      render();
      if (!libraryRequested || library.status === 'missing') {
        libraryRequested = true;
        libraryEvent('state');
      }
      paintLibrary(!preserve);
    }

    function maybeStartLibraryPlayback() {
      if (mode !== 'local' || localView !== 'player' || autoplayGeneration !== videoGeneration
        || videoLoading || (!nativeAccompanimentReady && !scorePreviewBrowserAudio)) return;
      autoplayGeneration = null;
      if (!videoWantsPlaying) toggleVideo();
    }

    searchForm.addEventListener('submit',event=>{
      event.preventDefault();
      clearVoice(false);
      let query = queryField.value.trim();
      if (mode === 'online')
        query = query.replace(/\s*动态(?:简|曲|伴奏)?谱\s*$/u,'').trim().replace(/^[《「“【]+|[》」”】]+$/gu,'').trim();
      if (!query) return queryField.focus();
      activeQuery[mode] = query;
      if (mode === 'online') openSite(selectedSite,true);
      else searchLocal(query);
    });

    function updateLocalQuery(event) {
      if (event.isComposing || mode !== 'local') return;
      localVoiceQuery = '';
      if (!libraryPanel.hidden) searchLocal(queryField.value.trim());
    }
    queryField.addEventListener('input',updateLocalQuery);
    queryField.addEventListener('compositionend',updateLocalQuery);

    onlineTab.addEventListener('click',()=>setMode('online'));
    localTab.addEventListener('click',()=>setMode('local'));
    for (const button of siteButtons) button.addEventListener('click',()=>openSite(button.dataset.scoreSite));
    for (const button of document.querySelectorAll('[data-score-login]'))
      button.addEventListener('click',()=>openLogin(button.dataset.scoreLogin));
    for (const button of document.querySelectorAll('[data-library-view]'))
      button.addEventListener('click',()=>{
        const next = button.dataset.libraryView;
        const refresh = next === 'library' && localView === 'library' && library.status === 'ready';
        showLibrary(next);
        if (refresh) libraryEvent('refresh');
      });

    loginButton.addEventListener('click',()=>setLoginMenu(loginMenu.hidden));
    document.addEventListener('pointerdown',event=>{
      if (!loginMenu.hidden && !loginControl.contains(event.target)) setLoginMenu(false);
    });
    webExpandButton.addEventListener('click',()=>{
      manualWebExpansion = true;
      setWebExpanded(true);
    });
    $('#score-web-close').addEventListener('click',closeExpandedWebPage);
    function sendPlayerAction(kind) {
      if (!playingSite || playerRequest?.kind !== 'siteSearch') return;
      resetWebExpansion();
      nativeEvent('onlineScoreRequest',{kind,request:playerRequest.request,viewport:onlineViewport()});
    }
    $('#score-site-return').addEventListener('click',()=>{
      if (!playingSite) return;
      setPlayerSize('small');
      sendPlayerAction('returnToResults');
    });
    $('#score-site-retry').addEventListener('click',()=>{
      if (playingSite) sendPlayerAction('retryPlayer');
      else openSite(selectedSite,true);
    });
    for (const button of sizeButtons)
      button.addEventListener('click',()=>setPlayerSize(button.dataset.scoreSize));
    document.addEventListener('keydown',event=>{
      if (event.key !== 'Escape' || exitConfirmation.open) return;
      if (clearVoice(true)) {
        event.preventDefault();
        event.stopImmediatePropagation();
      } else if (!loginMenu.hidden) {
        event.preventDefault();
        event.stopImmediatePropagation();
        setLoginMenu(false,true);
      } else if (webExpanded || playerSize !== 'small') {
        event.preventDefault();
        event.stopImmediatePropagation();
        reducePlayerSize();
      }
    },true);
    backend.addEventListener('onlineScoreEscape',()=>{
      reducePlayerSize();
    });
    $('#score-player-back').addEventListener('click',()=>{
      stopOnline();
      onlineView = loginReturn;
      render();
      if (onlineView === 'results') openSite(selectedSite);
    });
    $('#score-library-directory').addEventListener('click',()=>libraryEvent('chooseDirectory'));
    $('#score-library-file').addEventListener('click',()=>{
      manualSelection = true;
      localReturn = localView;
      libraryScroll = libraryList.scrollTop;
      chooseVideoFile();
    });
    $('#score-local-back').addEventListener('click',()=>showLibrary(localReturn,true));
    videoRate.addEventListener('change',()=>{
      const rate = Number(videoRate.value);
      if (nativeVideoEngine) nativeEvent('setVideoRate',{generation:videoGeneration,rate});
      else if (scorePreviewBrowserAudio) {
        video.preservesPitch = true;
        video.playbackRate = rate;
      }
    });
    keyPicker.addEventListener('change',()=>{
      key = keyPicker.value;
      paintLibrary(true);
    });
    libraryList.addEventListener('scroll',()=>{libraryScroll=libraryList.scrollTop;});

    backend.addEventListener('onlineScoreNavigation',result=>{
      if (playerRequest && result?.request === playerRequest.request) playerRequest.navigationStarted = true;
    });
    function reportOnlinePage(result) {
      if (!playerRequest || mode !== 'online' || result?.request !== playerRequest.request) return;
      clearTimeout(onlineWatchdog);
      if (playerRequest.source === 'douyin') {
        if (!result?.ready) resetWebExpansion();
        else if (result.loading && result.playing) setVerificationActive(false);
        else if (typeof result.verification === 'boolean') setVerificationActive(result.verification);
      }
      if (onlineView === 'results' && playerRequest.kind === 'siteSearch') {
        if (result?.loading) siteSurface.setAttribute('aria-busy','true');
        else siteSurface.removeAttribute('aria-busy');
        siteStatus.textContent = result?.loading ? '正在打开视频…' : '';
        if (result?.playing === true) {
          const video = result.playerUrl || playingSite || 'current';
          if (video !== playingSite) setPlayerSize('small');
          playingSite = video;
        } else if (result?.playing === false || !result?.ready) {
          playingSite = '';
          setPlayerSize('small');
        }
        placePlaybackTools();
        siteNotice.hidden = result?.ready && !result?.verification && !result?.incomplete;
        $('#score-site-notice-text').textContent = !result?.ready
          ? (result?.message || '页面暂时打不开，请重试。')
          : result?.verification ? `${platform[playerRequest.source]}要求安全验证，请在网页内完成后重试。` : '结果暂未加载，可以重试。';
        if (!result?.ready && !playingSite) {
          playerRequest.retry = true;
        } else if (result?.ready && playerRequest.retry) {
          playerRequest.retry = false;
          viewportKey = '';
          scheduleViewport();
        }
        return;
      }
      if (onlineView !== 'login') return;
      surface.removeAttribute('aria-busy');
      playerStatus.textContent = '';
      if (!result?.ready) {
        stopOnline();
        playerStatus.textContent = result?.message || '这个页面暂时打不开，请返回重试。';
      }
    }
    backend.addEventListener('onlineScorePage',reportOnlinePage);

    backend.addEventListener('scoreLibraryState',state=>{
      const previousDirectory = library.directory;
      const entries = (state?.entries || []).map(entry=>{
        const initials = initialsFor(entry.name);
        return {...entry,key:keyFor(entry.name),initials,normalized:normalizeName(entry.name)};
      })
        .sort((a,b)=>collator.compare(a.name,b.name)||collator.compare(a.id,b.id));
      library = {...state,entries};
      const changedDirectory = previousDirectory !== library.directory;
      if (changedDirectory) {
        key = '';
      }
      if (state.message) toast(state.message);
      paintLibrary(changedDirectory);
    });
    backend.addEventListener('scoreLibraryFavorite',state=>{
      if (state.revision !== library.revision) return;
      const entry = library.entries.find(item=>item.id === state.id);
      if (!entry) return;
      entry.favorite = state.favorite;
      if (!state.saved) toast('未能保存收藏，请重试。');
      const buttons = [...libraryList.querySelectorAll('.score-track-favorite')];
      if (localView === 'favorites' && !entry.favorite) {
        const next = buttons.findIndex(button=>button.dataset.id === entry.id);
        paintLibrary();
        const remaining = [...libraryList.querySelectorAll('.score-track-favorite')];
        (remaining[Math.min(next,remaining.length-1)] || $('#score-library-actions [data-library-view="favorites"]'))?.focus();
      } else {
        const button = buttons.find(item=>item.dataset.id === entry.id);
        if (button) {
          button.disabled = false;
          favoriteLabel(button,entry);
        }
      }
    });
    backend.addEventListener('scoreLibraryError',message=>{
      pendingLocalPlay = 0;
      toast(message);
    });
    backend.addEventListener('videoSelected',result=>{
      if (mode !== 'local' || !result?.url) return;
      if (!result.restored) {
        videoRate.value = '1';
        video.playbackRate = 1;
      }
      videoRate.hidden = result.engine !== 'vlc' && !result.browserAudioPreview;
      const request = Number(result?.scorePlayRequest)||0;
      if ((request && request === pendingLocalPlay) || (manualSelection && !request)) {
        setPlayerSize('small');
        pendingLocalPlay = 0;
        manualSelection = false;
        localView = 'player';
        autoplayGeneration = request ? Number(result.generation) : null;
        render();
        maybeStartLibraryPlayback();
      } else if (localView === 'player' && !request && !result.restored) setPlayerSize('small');
    });
    backend.addEventListener('nativeVideoState',maybeStartLibraryPlayback);
    backend.addEventListener('videoAudioState',maybeStartLibraryPlayback);
    video.addEventListener('loadedmetadata',maybeStartLibraryPlayback);
    backend.addEventListener('windowModeChanged',compact=>{
      if (compact) {
        clearVoice(true);
        setWebExpanded(false);
        setPlayerSize('small');
        setLoginMenu(false);
      } else {
        setWebExpanded(verificationActive || manualWebExpansion);
      }
      viewportKey = '';
      sendViewport();
    });
    const resize = new ResizeObserver(scheduleViewport);
    resize.observe(surface);
    resize.observe(siteSurface);
    window.addEventListener('resize',scheduleViewport);
    document.addEventListener('visibilitychange',scheduleViewport);
    document.addEventListener('scroll',scheduleViewport,true);
    scheduleOnlineScoreViewport = scheduleViewport;
    new MutationObserver(()=>{
      if (!$('#page-play').classList.contains('active')) {
        clearVoice(true);
        setWebExpanded(false);
        setPlayerSize('small');
        setLoginMenu(false);
      } else {
        setWebExpanded(verificationActive || manualWebExpansion);
      }
      scheduleViewport();
    }).observe($('#page-play'),{attributes:true,attributeFilter:['class']});
    title.hidden = false;
    title.closest('.video-card').classList.add('score-demo');
    render();
  })();
}

function mountPerformanceMixer(){
  const button = document.createElement('button');
  button.type = 'button';
  button.id = 'mix-open';
  button.setAttribute('aria-controls', 'mix-card');
  button.setAttribute('aria-expanded', 'false');
  button.innerHTML = '<span class="mix-open-icon" aria-hidden="true"><i style="--dot:3px"></i><i style="--dot:9px"></i><i style="--dot:5px"></i></span><span>调音台</span>';
  const oldControl = document.querySelector('#performance-reverb').closest('label');
  oldControl.hidden = true;
  oldControl.before(button);
  const host = document.querySelector('#page-play .performance-card');
  const panel = document.createElement('section');
  panel.id = 'mix-card';
  panel.hidden = true;
  panel.setAttribute('aria-labelledby','mix-title');
  const eqLimitDb = 20;
  const controlSpecs = [
    { key:'high', frequency:'8 kHz', label:'高音', min:-eqLimitDb, max:eqLimitDb, step:1, initial:0 },
    { key:'mid', frequency:'2 kHz', label:'中音', min:-eqLimitDb, max:eqLimitDb, step:1, initial:0 },
    { key:'low', frequency:'150 Hz', label:'低音', min:-eqLimitDb, max:eqLimitDb, step:1, initial:0 },
    { key:'reverb', label:'混响', min:0, max:100, step:1, initial:20 },
  ];
  const tile = ({key,label,min,max,frequency=''})=>`<div class="mix-control" data-key="${key}">
    <h3 id="mix-${key}-label">${label}</h3>
    <div class="mix-dial-area"><div class="mix-dial" role="slider" tabindex="0" aria-orientation="vertical" aria-labelledby="mix-${key}-label" aria-valuemin="${min}" aria-valuemax="${max}">
      <span class="mix-arc" aria-hidden="true"></span><span class="mix-pivot" aria-hidden="true"></span><span class="mix-knob" aria-hidden="true"></span>
    </div></div>
    <small class="mix-frequency"${frequency?'':' aria-hidden="true"'}>${frequency}</small>
    <div class="mix-stepper">
      <button type="button" data-direction="-1" aria-label="降低${label}">−</button><button type="button" class="mix-value" aria-haspopup="dialog" aria-expanded="false" aria-controls="mix-zero-popover" title="点击归零"><span class="mix-value-number"></span><small>${key==='reverb'?'%':'dB'}</small></button><button type="button" data-direction="1" aria-label="提高${label}">+</button>
    </div>
  </div>`;
  panel.innerHTML = `<header class="mix-header"><h2 id="mix-title">调音台</h2><button type="button" id="mix-close" aria-label="收起调音台">×</button></header>
    <div class="mix-grid">${controlSpecs.map(tile).join('')}</div>
    <footer class="mix-footer">
      <div class="mix-preset-slots" role="group" aria-label="预设槽位">${[1,2,3].map(n=>`<div class="mix-slot-holder"><button type="button" class="mix-slot" data-slot="${n-1}"><b>预设${n}</b><small class="mix-slot-status"></small></button></div>`).join('')}</div>
      <button type="button" id="mix-reset" title="高音、中音、低音恢复到 0 dB，混响恢复到 20%">恢复默认</button>
      <span id="mix-feedback" class="mix-live-status" role="status"></span>
    </footer>`;
  host.append(panel);
  const close = panel.querySelector('#mix-close');
  const slotButtons = [...panel.querySelectorAll('.mix-slot')];
  const feedback = panel.querySelector('#mix-feedback');
  const deleteButton = document.createElement('button');
  deleteButton.type='button';
  deleteButton.id='mix-delete';
  deleteButton.textContent='删除';
  let deleteSlot=null;
  const zeroPopover=document.createElement('div');
  zeroPopover.id='mix-zero-popover';
  zeroPopover.setAttribute('role','dialog');
  zeroPopover.setAttribute('aria-labelledby','mix-zero-heading');
  zeroPopover.innerHTML='<span id="mix-zero-heading"></span><button type="button">归零</button>';
  const zeroConfirm=zeroPopover.querySelector('button');
  let zeroTarget=null;


  const storageKey = 'fengyin-mixer-slots-v1';
  const defaults = controlSpecs.map(spec=>spec.initial);
  const toTenth = value=>Math.round(value*10)/10;
  function validValues(values) {
    return Array.isArray(values) && values.length === controlSpecs.length && controlSpecs.every(({min,max},i)=>Number.isFinite(values[i]) && toTenth(values[i])===values[i] && values[i]>=min && values[i]<=max);
  }
  function restore() {
    try {
      const saved = JSON.parse(localStorage.getItem(storageKey));
      if (saved && Array.isArray(saved.slots) && saved.slots.length === 3 && saved.slots.every(values=>values===null || validValues(values)) && validValues(saved.current)) {
        const active = Number.isInteger(saved.active) && saved.slots[saved.active] ? saved.active : null;
        return {slots:saved.slots,current:saved.current,active};
      }
    } catch {}
    return {slots:[null,null,null],current:[...defaults],active:null};
  }
  const state = restore();
  const persist = ()=>{ try { localStorage.setItem(storageKey,JSON.stringify(state)); } catch {} };
  const presetName = slot=>`预设${slot+1}`;
  const matches = slot=>state.slots[slot]?.every((value,index)=>value===state.current[index]);
  function updateSlots() {
    slotButtons.forEach((slotButton,index)=>{
      const saved=state.slots[index]!==null;
      const linked=state.active===index && saved;
      const modified=linked && !matches(index);
      slotButton.dataset.state=modified?'modified':linked?'active':saved?'saved':'empty';
      const status=modified?'修改中':saved?'已保存':'空';
      const action=modified?'点击保存修改':saved?'点击调用':'点击保存当前参数';
      slotButton.querySelector('.mix-slot-status').textContent=status;
      slotButton.setAttribute('aria-label',`${presetName(index)}，${status}，${action}`);
      if (saved) slotButton.title='长按或右键显示删除按钮';
      else slotButton.removeAttribute('title');
    });
  }
  function adjust(index,value) {
    const {min,max}=controlSpecs[index];
    const next=Math.min(max,Math.max(min,toTenth(value)));
    if(next===state.current[index]) return;
    state.current[index]=next;
    controls[index].render();
    updateSlots();
    persist();
    applyCurrent();
  }
  function applyCurrent() {
    const [high,mid,low,reverb]=state.current;
    nativeEvent('setPerformanceEqualizer',{high:Math.round(high*10),mid:Math.round(mid*10),low:Math.round(low*10)});
    nativeEvent('setPerformanceReverb',{value:reverb/100});
  }
  function renderValues() {
    controls.forEach(control=>control.render());
    updateSlots();
    persist();
    applyCurrent();
  }
  function hideDelete(restoreFocus=false) {
    if(deleteSlot===null) return;
    const opener=slotButtons[deleteSlot];
    deleteSlot=null;
    deleteButton.remove();
    if(restoreFocus) opener.focus({preventScroll:true});
  }
  function showDelete(slot) {
    if(!state.slots[slot]) return;
    closeZero();
    hideDelete();
    deleteSlot=slot;
    deleteButton.setAttribute('aria-label',`删除${presetName(slot)}`);
    slotButtons[slot].parentElement.append(deleteButton);
    deleteButton.focus({preventScroll:true});
  }
  deleteButton.addEventListener('click',()=>{
    if(deleteSlot===null) return;
    const slot=deleteSlot;
    state.slots[slot]=null;
    if(state.active===slot) state.active=null;
    hideDelete(true);
    updateSlots();
    persist();
    feedback.textContent=`已删除${presetName(slot)}`;
  });
  function closeZero(restoreFocus=false) {
    if(!zeroTarget) return;
    const {trigger}=zeroTarget;
    zeroTarget=null;
    zeroPopover.remove();
    trigger.setAttribute('aria-expanded','false');
    if(restoreFocus) trigger.focus({preventScroll:true});
  }
  function showZero(index,tile,trigger) {
    if(zeroTarget?.index===index) { closeZero(true); return; }
    closeZero();
    hideDelete();
    zeroTarget={index,trigger};
    zeroPopover.querySelector('#mix-zero-heading').textContent=`${controlSpecs[index].label}归零？`;
    trigger.setAttribute('aria-expanded','true');
    tile.append(zeroPopover);
    zeroConfirm.focus({preventScroll:true});
  }
  zeroConfirm.addEventListener('click',()=>{
    if(!zeroTarget) return;
    const {index}=zeroTarget;
    adjust(index,0);
    closeZero(true);
    feedback.textContent=`${controlSpecs[index].label}已归零`;
  });
  document.addEventListener('pointerdown',event=>{
    if(zeroTarget && !zeroPopover.contains(event.target) && !zeroTarget.trigger.contains(event.target)) closeZero();
    if(deleteSlot!==null && !slotButtons[deleteSlot].parentElement.contains(event.target)) hideDelete();
  });
  function show(open, focus = false) {
    if(!open) { hideDelete(); closeZero(); }
    panel.hidden=!open;
    for(const child of host.children) if(child!==panel) child.inert=open;
    button.setAttribute('aria-expanded',String(open));
    if(focus) (open?close:button).focus();
  }
  button.addEventListener('click',event=>show(panel.hidden,event.detail===0));
  close.addEventListener('click',()=>show(false,true));
  window.addEventListener('keydown',event=>{
    if(panel.hidden || event.key!=='Escape') return;
    event.preventDefault();
    event.stopImmediatePropagation();
    if(zeroTarget) closeZero(true);
    else if(deleteSlot!==null) hideDelete(true);
    else show(false,true);
  },true);
  slotButtons.forEach((slotButton,slot)=>{
    let press=null;
    let suppressClick=false;
    function cancelPress() {
      if(press) clearTimeout(press.timer);
      press=null;
    }
    slotButton.addEventListener('pointerdown',event=>{
      if(!event.isPrimary || event.button!==0) return;
      cancelPress();
      suppressClick=false;
      press={x:event.clientX,y:event.clientY,id:event.pointerId,timer:setTimeout(()=>{
        suppressClick=true;
        showDelete(slot);
        press=null;
      },500)};
    });
    slotButton.addEventListener('pointermove',event=>{
      if(press?.id===event.pointerId && Math.hypot(event.clientX-press.x,event.clientY-press.y)>10) cancelPress();
    });
    for(const type of ['pointerleave','pointercancel','pointerup']) slotButton.addEventListener(type,cancelPress);
    slotButton.addEventListener('contextmenu',event=>{
      event.preventDefault();
      cancelPress();
      if(!state.slots[slot]) return;
      suppressClick=true;
      showDelete(slot);
    });
    slotButton.addEventListener('keydown',event=>{
      if(!state.slots[slot] || (event.key!=='ContextMenu' && !(event.shiftKey && event.key==='F10'))) return;
      event.preventDefault();
      showDelete(slot);
    });
    slotButton.addEventListener('click',event=>{
      if((suppressClick && event.detail>0) || deleteSlot===slot) {
        if(!suppressClick) hideDelete(true);
        suppressClick=false;
        return;
      }
      hideDelete();
      closeZero();
      const saved=state.slots[slot];
      const shouldUpdate=saved && state.active===slot && !matches(slot);
      if(!saved || shouldUpdate) state.slots[slot]=[...state.current];
      else state.current=[...saved];
      state.active=slot;
      renderValues();
      feedback.textContent=shouldUpdate?`已更新${presetName(slot)}`:saved?`已调用${presetName(slot)}`:`已保存到${presetName(slot)}`;
    });
  });
  panel.querySelector('#mix-reset').addEventListener('click',()=>{
    hideDelete();
    closeZero();
    state.current=[...defaults];
    state.active=null;
    renderValues();
    feedback.textContent='已恢复默认';
  });

  const controls=controlSpecs.map(({key,min,max,step},index)=>{
    const control=panel.querySelector(`[data-key="${key}"]`);
    const dial=control.querySelector('.mix-dial');
    const display=control.querySelector('.mix-value');
    const number=display.querySelector('.mix-value-number');
    display.addEventListener('click',()=>showZero(index,control,display));
    const isReverb=key==='reverb';
    function render() {
      const current=state.current[index];
      const angle=270*(current-min)/(max-min);
      const start=isReverb?0:135;
      dial.style.setProperty('--angle',`${angle-135}deg`);
      dial.style.setProperty('--start',`${Math.min(angle,start)}deg`);
      dial.style.setProperty('--end',`${Math.max(angle,start)}deg`);
      const numeric=current.toFixed(1).replace('-','−');
      const text=current>0&&!isReverb?`+${numeric}`:numeric;
      number.textContent=text;
      display.setAttribute('aria-label',`${controlSpecs[index].label} ${current.toFixed(1)} ${isReverb?'%':'dB'}，点击归零`);
      dial.setAttribute('aria-valuenow',String(current));
      dial.setAttribute('aria-valuetext',isReverb?`${current}%`:`${current} dB`);
    }
    control.querySelectorAll('[data-direction]').forEach(stepButton=>stepButton.addEventListener('click',()=>adjust(index,state.current[index]+step*Number(stepButton.dataset.direction))));
    let gesture=null;
    dial.addEventListener('pointerdown',event=>{
      if(!event.isPrimary || event.button!==0) return;
      gesture={y:event.clientY,value:state.current[index],id:event.pointerId};
      dial.setPointerCapture(event.pointerId);
    });
    dial.addEventListener('pointermove',event=>{
      if(gesture?.id!==event.pointerId) return;
      const distance=gesture.y-event.clientY;
      const fineDistance=Math.min(Math.abs(distance),20);
      const coarseDistance=Math.abs(distance)-fineDistance;
      const delta=isReverb?Math.sign(distance)*(fineDistance/10+coarseDistance/1.5):distance/10;
      adjust(index,gesture.value+delta);
    });
    dial.addEventListener('lostpointercapture',()=>{gesture=null;});
    dial.addEventListener('keydown',event=>{
      const current=state.current[index];
      const value={ArrowUp:current+0.1,ArrowRight:current+0.1,ArrowDown:current-0.1,ArrowLeft:current-0.1,Home:min,End:max}[event.key];
      if(value===undefined) return;
      event.preventDefault();
      adjust(index,value);
    });
    return {render};
  });
  controls.forEach(control=>control.render());
  updateSlots();
  let ready=false;
  window.__JUCE__?.backend?.addEventListener('backendState', native=>{
    if(ready || !native?.activated) return;
    ready=true;
    state.current[3]=toTenth(Math.max(0,Math.min(100,Number(native.globalReverb??.2)*100)));
    renderValues();
  });
}

mountPerformanceMixer();
(() => {
  const q=selector=>document.querySelector(selector);
  const themeCard=q('.performance-card');
  const mixer=q('#mix-card');
  const mixerEntry=q('#mix-open');
  const storage='fengyin-metronome-v1';
  const config={bpm:80,meter:'4/4',volume:40};
  const meters=['2/4','3/4','4/4','6/8'];
  try {
    const saved=JSON.parse(localStorage.getItem(storage));
    if(saved){
      if(Number.isInteger(saved.bpm) && saved.bpm>=30 && saved.bpm<=240) config.bpm=saved.bpm;
      if(meters.includes(saved.meter)) config.meter=saved.meter;
      if(Number.isInteger(saved.volume) && saved.volume>=0 && saved.volume<=100) config.volume=saved.volume;
    }
  } catch {}
  const save=()=>{try{localStorage.setItem(storage,JSON.stringify(config));}catch{}};
  const entry=document.createElement('button');
  entry.type='button';
  entry.id='metro-entry';
  entry.setAttribute('aria-controls','metro-card');
  entry.setAttribute('aria-expanded','false');
  mixerEntry.before(entry);
  const panel=document.createElement('section');
  panel.id='metro-card';
  panel.setAttribute('aria-labelledby','metro-title');
  panel.hidden=true;
  panel.innerHTML=`<header><h2 id="metro-title">节拍器</h2><button type="button" id="metro-close" aria-label="收起节拍器">×</button></header>
    <div class="metro-tempo"><button type="button" data-metro-step="-1" aria-label="减慢一拍">−</button><div><b id="metro-bpm"></b><span id="metro-unit">拍/分</span></div><button type="button" data-metro-step="1" aria-label="加快一拍">＋</button></div>
    <button type="button" id="metro-tap" aria-label="跟着点拍，点四下设定速度">跟着点拍</button>
    <div class="metro-meters" role="group" aria-label="拍号">${meters.map(value=>`<button type="button" data-metro-meter="${value}">${value}</button>`).join('')}</div>
    <div id="metro-beats" aria-label="当前小节的拍点"></div>
    <label class="metro-volume" for="metro-volume"><span>节拍音量</span><input type="range" id="metro-volume" min="0" max="100" step="1"><output id="metro-volume-readout"></output></label>
    <button type="button" id="metro-play" class="primary-button">开始</button>`;
  themeCard.append(panel);
  const close=q('#metro-close'), main=q('#metro-play');
  const volume=q('#metro-volume'), beatRow=q('#metro-beats'), tapButton=q('#metro-tap');
  let running=false, latestBeat=0, paintedMeter='', taps=[], tapTimeout;
  function applyCurrent() {
    nativeEvent('setMetronome',{running,bpm:config.bpm,meter:meters.indexOf(config.meter),volume:config.volume});
  }
  window.__JUCE__?.backend?.addEventListener('metronomeBeat', beat=>{
    latestBeat=running ? Number(beat)||0 : 0;
    if(!panel.hidden) paintBeat();
  });
  function paintBeat() {
    if(running && latestBeat) {
      const beat=latestBeat-1;
      paint(meters[Math.floor(beat/8)],beat%8);
    } else paint(config.meter,-1);
  }
  function paint(meter,index) {
    if(paintedMeter!==meter){
      paintedMeter=meter;
      beatRow.classList.toggle('compound',meter==='6/8');
      const count=Number(meter[0]);
      beatRow.replaceChildren(...Array.from({length:count},(_,i)=>{
        const point=document.createElement('i');
        if(i===0 || meter==='6/8' && i===3) point.className='accent';
        point.setAttribute('aria-hidden','true');
        return point;
      }));
    }
    [...beatRow.children].forEach((point,i)=>point.classList.toggle('current',index===i));
  }
  function render() {
    q('#metro-bpm').textContent=config.bpm;
    q('#metro-unit').textContent=config.meter==='6/8'?'大拍/分':'拍/分';
    q('#metro-volume-readout').textContent=`${config.volume}%`;
    volume.value=config.volume;
    entry.textContent=running?String(config.bpm):'节拍器';
    entry.setAttribute('aria-label',running?`节拍器，${config.bpm}${q('#metro-unit').textContent}`:'节拍器');
    main.textContent=running?'停止':'开始';
    panel.querySelectorAll('[data-metro-meter]').forEach(button=>button.setAttribute('aria-pressed',String(button.dataset.metroMeter===config.meter)));
    paintBeat();
  }
  function show(open,focus=false) {
    if(open && !mixer.hidden) q('#mix-close').click();
    panel.hidden=!open;
    if(open) paintBeat();
    entry.setAttribute('aria-expanded',String(open));
    for(const child of themeCard.children) {
      if(child!==panel && child!==mixer) child.inert=open || !mixer.hidden;
    }
    if(focus) (open?main:entry).focus({preventScroll:true});
  }
  entry.addEventListener('click',event=>show(panel.hidden,event.detail===0));
  close.addEventListener('click',()=>show(false,true));
  mixerEntry.addEventListener('click',()=>{if(!panel.hidden) show(false);},true);
  window.addEventListener('keydown',event=>{
    if(event.key==='Escape' && !panel.hidden) {
      event.preventDefault();
      event.stopImmediatePropagation();
      show(false,true);
    }
  },true);
  function setBpm(next) {
    config.bpm=Math.min(240,Math.max(30,Math.round(next)));
    save();
    applyCurrent();
    render();
  }
  for(const button of panel.querySelectorAll('[data-metro-step]')){
    const direction=Number(button.dataset.metroStep);
    let repeat=null, held=false;
    const bump=()=>setBpm(config.bpm+direction);
    function finish(){clearTimeout(repeat);clearInterval(repeat);repeat=null;}
    button.addEventListener('pointerdown',event=>{
      if(event.button!==0 || !event.isPrimary) return;
      held=false;
      button.setPointerCapture(event.pointerId);
      repeat=setTimeout(()=>{held=true;bump();repeat=setInterval(bump,74);},420);
    });
    button.addEventListener('pointerup',finish);
    button.addEventListener('pointercancel',finish);
    button.addEventListener('lostpointercapture',finish);
    button.addEventListener('click',event=>{if(!held || event.detail===0) bump();held=false;});
  }
  tapButton.addEventListener('click',()=>{
    const at=performance.now();
    if(taps.length && (at-taps.at(-1)>2200 || at-taps.at(-1)<180)) taps=[];
    taps.push(at);
    clearTimeout(tapTimeout);
    if(taps.length===4){
      const gaps=taps.slice(1).map((value,i)=>value-taps[i]).sort((a,b)=>a-b);
      setBpm(60000/gaps[1]);
      taps=[];
      tapButton.textContent='已设定速度';
    } else tapButton.textContent=`跟着点拍  ${taps.length}/4`;
    tapTimeout=setTimeout(()=>{taps=[];tapButton.textContent='跟着点拍';},2400);
  });
  panel.querySelectorAll('[data-metro-meter]').forEach(button=>button.addEventListener('click',()=>{
    config.meter=button.dataset.metroMeter;
    save();applyCurrent();render();
  }));
  volume.addEventListener('input',()=>{
    config.volume=Number(volume.value);
    save();applyCurrent();render();
  });
  function setRunning(value){ running=value; latestBeat=0; applyCurrent(); render(); }
  main.addEventListener('click',()=>setRunning(!running));
  render();
})();

// Per-tone editor, mounted only inside the authenticated studio.
;(() => {
const button=document.getElementById('studio-cc')
const dlg=document.createElement('dialog')
dlg.style.cssText='margin:auto;padding:0;border:0;border-radius:24px;background:transparent;width:min(1240px,96vw);max-width:96vw;max-height:92vh;color:inherit;overflow:visible'
document.body.append(dlg)
const host=document.createElement('div')
dlg.append(host)
const root=host.attachShadow({mode:'open'})
root.innerHTML=`<style>
*{box-sizing:border-box}:host{margin:0;color:var(--text,#eff5e9);background:radial-gradient(ellipse at 80% 34%,#688477,#27453f 53%,#102823 100%);display:block;font:16px/1.5 "PingFang SC","Microsoft YaHei",sans-serif;--gold:#f0c597;--mint:#95e0c1;--line:#ffffff25;--dim:#b1c8bf;font-variant-numeric:tabular-nums}
#land{position:fixed;inset:auto 0 0;z-index:-1;width:100%;height:76%;pointer-events:none}main{width:min(1320px,96%);margin:auto;padding:22px 0}header,.row,footer,.tabs,.split,.test{display:flex;align-items:center;gap:12px}.split,header,footer{justify-content:space-between}h1,h2,p{margin:0}h1{font-size:25px}h2{font-size:21px}small,.dim,label{color:var(--dim);font-size:14px}.logo{font: bold 32px STKaiti,KaiTi,serif;letter-spacing:4px;border-right:1px solid var(--line);padding-right:20px;margin-right:6px}.tag{background:#acdfc01a;padding:4px 10px;border-radius:8px;color:var(--mint);font-size:13px}
button,select,input{font:inherit;color:inherit;border:1px solid var(--line);border-radius:11px;background:#ffffff08;padding:0 14px;min-height:43px;cursor:pointer;touch-action:manipulation}button{white-space:nowrap;font-weight:550}button:hover,select:hover{background:#ffffff18;border-color:#aacabe88}button:disabled{opacity:.38;cursor:default}button.on,.primary{background:var(--accent,#916e54);border-color:#cba380;color:#fff8ea}button.on:hover,.primary:hover{background:#a47e60}button.flat{border-color:transparent;background:none;color:var(--dim)}button.flat:hover{color:white;background:#ffffff0c}select{background:#24433d;min-width:0}input[type=number]{width:76px;padding:4px;text-align:center;cursor:text}input[type=range]{width:100%;min-width:50px;padding:0;accent-color:var(--gold);margin:0}input[type=range]::-webkit-slider-thumb{zoom:1.4}
.tabs{margin:21px 0 15px;gap:10px;color:var(--dim)}.tabs button{background:#112e29a3;padding:0 21px}.tabs button.on{background:#926e55;color:white}.tabs b{font-weight:500}.panel,dialog{background:var(--panel,#112e2b);border:1px solid #cadaCC45;border-radius:24px;box-shadow:0 15px 60px #001c1926;overflow:hidden}.top,footer{padding:17px 22px}.top{border-bottom:1px solid var(--line)}.work{display:grid;grid-template-columns:216px minmax(340px,1fr) 304px}aside,.chart,article{padding:20px}aside{background:#10282380;border-right:1px solid var(--line)}article{border-left:1px solid var(--line)}.rule{display:flex;width:100%;align-items:center;text-align:left;padding:13px 11px;gap:10px;margin-top:10px;line-height:1.65}.rule svg{width:43px;height:43px;border-radius:9px;background:#071b193d}.rule.sel{background:#42615780;border-color:#98ceae99}.rule small{display:block}.dot{width:8px;height:8px;background:var(--mint);border-radius:100%;margin-left:auto}.add{width:100%;border-style:dashed;margin-top:12px;color:var(--mint)}.chart{min-width:0}.value{font-size:23px;color:var(--mint)}#vout{color:var(--gold)}#plot{width:100%;display:block;height:clamp(268px,36vh,408px);touch-action:none;cursor:crosshair;margin:10px 0}#plot text{font:13px sans-serif;fill:var(--dim)}.test{border-top:1px solid var(--line);padding-top:10px}.test span{white-space:nowrap}.test button{padding:0 10px}.pair{display:grid;grid-template-columns:1fr 1fr;gap:10px}.pair select{width:100%}label{display:block;margin:12px 0 5px}.shapes{display:grid;grid-template-columns:repeat(4,1fr);gap:5px}.shapes button{padding:6px 1px;font-size:14px}.shapes svg{display:block;width:36px;height:24px;margin:0 auto 3px}.step{display:flex;align-items:center;border:1px solid var(--line);border-radius:10px}.step>*{flex:1;min-width:0;border:none;background:none;padding:0}.step input{appearance:textfield;width:42px}.step input::-webkit-inner-spin-button{appearance:none}.step button{font-size:21px}.switch{padding:0 6px;border:0;background:none;display:flex;align-items:center;gap:8px}.switch:before{content:'';width:40px;height:24px;border-radius:20px;background:radial-gradient(circle at 12px,#fff 8px,transparent 9px),#546561}.switch[aria-pressed=true]:before{background:radial-gradient(circle at 28px,#fff 8px,transparent 9px),#529c80}footer{border-top:1px solid var(--line);background:#0001}.primary{padding:0 28px}.note{margin-top:12px;color:var(--dim);text-align:center;font-size:14px}dialog{color:inherit;width:min(430px,95%);padding:24px}dialog::backdrop{background:#041815ae}dialog p{margin:16px 0}#msg{position:fixed;bottom:25px;left:50%;transform:translateX(-50%);background:#edf6ec;color:#12332a;padding:12px 25px;border-radius:18px;box-shadow:0 6px 20px #0004;z-index:4} [hidden]{display:none!important}
@media(max-width:1030px){.work{grid-template-columns:minmax(320px,1fr) 275px}aside{grid-column:1/-1;display:flex;align-items:center;gap:8px;padding:9px;overflow:auto;border-bottom:1px solid var(--line)}#rules{display:flex;gap:8px}.rule,.add{width:auto;margin:0;padding:6px 12px}.rule svg,aside>small{display:none}.rule small{display:inline;margin-left:6px}.row{gap:7px}.logo{display:none}footer{flex-wrap:wrap}}@media(max-width:730px){.work{display:block}.chart,article{padding:14px}header,.tabs,.split,footer,.row{flex-wrap:wrap}.tabs button,button{padding:0 9px}.tabs{gap:4px}.tabs b,header .tag{display:none}h1{font-size:22px}.top,footer{padding:12px}.value{font-size:19px}.test{gap:5px}article{border-top:1px solid var(--line)}}
@media(min-width:1031px) and (max-height:870px){main{padding:12px 0}.tabs{margin:12px 0}.top,footer{padding:10px 20px}.chart,article{padding:14px 18px}#plot{height:clamp(245px,35vh,303px);margin:5px 0}label{margin-top:7px}.note{margin-top:6px}}aside{max-height:550px;overflow:auto}
:host{background:none}
.panel{background-color:#173530;max-height:90vh;overflow:auto}
.mapping{display:flex;align-items:center;justify-content:center;gap:12px;padding:12px;flex-wrap:wrap;border-bottom:1px solid var(--line);background:#ffffff08}
.mapping label{margin:0}.mapping select{min-width:124px}
#learn{color:var(--mint)}#learn.on{color:white}
#msg{z-index:5}.top,footer{flex-wrap:wrap}
@media(max-width:1120px){.work{grid-template-columns:180px minmax(310px,1fr) 255px}.chart,article,aside{padding:12px}}
@media(max-width:1030px){.work{grid-template-columns:minmax(320px,1fr) 260px}}
@media(max-width:730px){.work{display:block}}
</style><section class="panel"><div class="split top"><div class="row"><h2>MIDI化妆</h2><small id="dirty"></small></div><div class="row"><button id="undo" class="flat">↶ 撤销</button><button id="redo" class="flat">↷ 重做</button><button id="bypass">对比原始</button></div></div>
<div class="mapping"><label for="src">输入 CC</label><select id="src"></select>
<button id="learn">学习 CC</button><span>→</span><label for="dst">输出 CC</label><select id="dst"></select></div>
<div class="work"><aside><small>控制曲线</small><div id="rules"></div><button class="add" id="add">＋ 添加曲线</button></aside>
<div id="empty" style="padding:48px 12px;grid-column:span 2;text-align:center"><p>当前音色未设置控制曲线</p><br><button id="example" class="primary">添加 CC5 滑音曲线</button></div><div class="chart"><div class="split"><strong id="title"></strong><div class="row"><small>输入</small><b class="value" id="vin"></b>→<small>输出</small><b class="value" id="vout"></b></div></div>
<svg id="plot" role="img" aria-label="横轴输入，纵轴输出，可拖动绘制曲线"></svg>
<div class="test"><span>输入预览</span><input id="sim" aria-label="输入预览" type="range" min="0" max="127" value="96"><button id="auto">▷ 自动演示</button></div><small id="hint"></small></div>
<article><div class="split"><strong>曲线设置</strong><button class="switch" id="enabled"></button></div>
<label>曲线形状</label><div class="shapes" id="shapes"></div>
<div class="split" style="margin-top:12px"><small id="param">指数系数 N</small><input id="num" type="number" step=".1" min="-6" max="6" aria-label="曲线系数"><button id="smooth" hidden>平滑曲线</button></div>
<input id="coef" type="range" step=".1" min="-6" max="6" aria-label="调整系数">
<div class="pair" id="limits"></div>
<div class="split" style="margin-top:14px"><button id="reset" class="flat">恢复默认</button><button id="del" class="flat">删除曲线</button></div></article></div>
<footer><small>应用后，请在工作台保存或发布音色。</small><div class="row"><button id="exit">取消</button><button id="apply" class="primary">应用曲线</button></div></footer></section><dialog id="ask"><h2 id="q"></h2><p id="detail"></p><div class="row" style="justify-content:flex-end"><button id="cancel">取消</button><button id="yes" class="primary">确定</button></div></dialog><div id="msg" hidden role="status"></div>
`
const backend=window.__JUCE__?.backend
let session=0,learning=false,learnTimer,pending=false,previewTimer,initial='',lastPreview=''
const send=(cmd,data='')=>nativeEvent('studioCc',{cmd,data,id:session})
button.onclick=()=>{
  if(!studioUnlocked||!customSourceReady||!currentPluginLoaded)return toast('请先加载音源')
  send('open')
}

const $=id=>root.getElementById(id),on=(id,f)=>$(id).onclick=f,seq=Array.from({length:128},(_,i)=>i),clamp=(x,a=0,b=127)=>Math.min(b,Math.max(a,x)),copy=x=>JSON.parse(JSON.stringify(x)),names={1:'颤音',2:'气息',5:'滑音',7:'音量',11:'表情',19:'颤音速度',65:'滑音开关'},modes=['线性','指数','S 形','手绘']
function rule(c){return {src:c,dst:c,enabled:true,mode:c===5?1:0,n:2,min:0,max:c===5?40:127,points:seq.map(i=>i/127)}}
let all=[rule(5)],idx=0,back=[],forward=[],saved='',raw=false,timer,anim,drag=null
const cur=()=>all[idx],pack=()=>JSON.stringify(all),label=c=>names[c]||'控制器',snapshot=()=>({all:copy(all),idx})
function validate(a){let cc=x=>Number.isInteger(x)&&x>=0&&x<120;return Array.isArray(a)&&a.length<=120&&new Set(a.map(r=>r.src)).size===a.length&&a.every(r=>cc(r.src)&&cc(r.dst)&&typeof r.enabled==='boolean'&&Number.isInteger(r.mode)&&modes[r.mode]&&Number.isFinite(r.n)&&Math.abs(r.n)<=6&&Number.isInteger(r.min)&&Number.isInteger(r.max)&&r.min>=0&&r.max<=127&&r.min<=r.max&&Array.isArray(r.points)&&r.points.length===128&&r.points.every(p=>Number.isFinite(p)&&p>=0&&p<=1))}
function notify(s){clearTimeout(timer);$('msg').textContent=s;$('msg').hidden=false;timer=setTimeout(()=>$('msg').hidden=true,2400)}
function confirmDo(q,d,f){$('q').textContent=q;$('detail').textContent=d;$('ask').showModal();on('yes',()=>{$('ask').close();f()})}
on('cancel',()=>$('ask').close())
function mark(){cancelLearn();back.push(snapshot());if(back.length>60)back.shift();forward=[];raw=false}
function edit(f){mark();f(cur());render()}
function historyMove(a,b){if(!a.length)return;cancelLearn();b.push(snapshot());let v=a.pop();all=v.all;idx=v.idx;raw=false;render()}
on('undo',()=>historyMove(back,forward));on('redo',()=>historyMove(forward,back))
function shape(r,i){let x=i/127;return r.mode===3?r.points[i]:r.mode===2?x*x*(3-2*x):r.mode===1&&Math.abs(r.n)>1e-6?Math.expm1(r.n*x)/Math.expm1(r.n):x}
const out=(r,i)=>Math.round(r.min+(r.max-r.min)*shape(r,i))
function mini(r){return '<svg viewBox="0 0 42 32"><path d="M'+seq.map(i=>(3+36*i/127)+','+(29-26*shape(r,i))).join(' L')+'" stroke="currentColor" stroke-width="2" fill="none"/></svg>'}
for(let id of ['src','dst']){$(id).innerHTML=seq.slice(0,120).map(i=>'<option value="'+i+'">'+i+' '+(names[i]||'')+'</option>').join('');$(id).onchange=e=>{let v=+e.target.value;if(id==='src'&&all.some(r=>r.src===v)){notify('已有这条输入曲线');render();return}edit(r=>{if(id==='src'&&r.src===r.dst)r.dst=v;r[id]=v})}}
for(let k of ['min','max']){let l=k==='min'?'最小输出':'最大输出';$('limits').insertAdjacentHTML('beforeend','<div><label for="'+k+'">'+l+'</label><div class="step"><button id="'+k+'d">−</button><input type="number" min="0" max="127" id="'+k+'"><button id="'+k+'u">＋</button></div></div>');let change=v=>edit(r=>r[k]=clamp(Math.round(v),k==='min'?0:r.min,k==='max'?127:r.max));$(k).onchange=e=>change(+e.target.value);on(k+'d',()=>change(cur()[k]-1));on(k+'u',()=>change(cur()[k]+1))}
function draw(){if(!cur()||!dlg.open)return;let r=cur(),svg=$('plot'),w=svg.clientWidth,h=svg.clientHeight,x=i=>39+(w-57)*i/127,y=i=>h-28-(h-49)*i/127,v=+$('sim').value,off=raw||!r.enabled,z=off?v:out(r,v),color=off?'#a5bdb6':'#f0c597'
$('vin').textContent=v;$('vout').textContent=z
let d='M'+seq.map(i=>x(i)+','+y(r.min+(r.max-r.min)*shape(r,i))).join(' L')
let s='<defs><linearGradient id="wash" x2="0" y2="1"><stop stop-color="#edae72" stop-opacity=".27"/><stop offset="1" stop-color="#edae72" stop-opacity=".025"/></linearGradient></defs>'
for(let i of [0,32,64,96,127])s+='<path stroke="#ffffff20" d="M'+x(0)+' '+y(i)+'H'+x(127)+' M'+x(i)+' '+y(0)+'V'+y(127)+'"/><text text-anchor="end" x="30" y="'+(y(i)+4)+'">'+i+'</text><text text-anchor="middle" x="'+x(i)+'" y="'+(h-6)+'">'+i+'</text>'
s+='<path d="M'+x(0)+' '+y(0)+'L'+x(127)+' '+y(127)+'" stroke="#b5d2c1" stroke-width="'+(off?3:1.4)+'" stroke-dasharray="'+(off?'none':'6 6')+'"/>'
if(!off){s+='<path d="'+d+' V'+y(0)+' H39Z" fill="url(#wash)"/><path d="'+d+'" fill="none" stroke="'+color+'" stroke-width="3.5" stroke-linejoin="round"/>'
if(r.max<120&&r.max>10)s+='<path d="M39 '+y(r.max)+'H'+x(127)+'" stroke="#efc19088" stroke-dasharray="4 5"/><text x="47" y="'+(y(r.max)-7)+'" style="fill:#f0c597">上限 '+r.max+'</text>'}
svg.innerHTML=s+'<path d="M39 '+y(z)+'H'+x(v)+' V'+y(0)+'" fill="none" stroke="#93e6c6" stroke-dasharray="3 4"/><circle cx="'+x(v)+'" cy="'+y(z)+'" r="12" fill="#9dedca35"/><circle cx="'+x(v)+'" cy="'+y(z)+'" r="6" fill="#a0efce" stroke="#14342d" stroke-width="2"/>'
}
function render(){
preview();let empty=!all.length;
root.querySelector('.mapping').hidden=empty;
root.querySelector('article').hidden=empty;
root.querySelector('.chart').hidden=empty;
$('empty').hidden=!empty;
$('bypass').disabled=empty;
let r=cur()||rule(5);$('dirty').textContent=saved===pack()?'':'修改中';$('undo').disabled=!back.length;$('redo').disabled=!forward.length;$('del').disabled=!all.length;$('bypass').className=raw?'on':'';$('bypass').textContent=raw?'返回曲线':'对比原始';$('title').textContent=label(r.src)+' · CC'+r.src+' → CC'+r.dst
$('rules').innerHTML=all.map((a,i)=>'<button class="rule '+(idx===i?'sel':'')+'" data-i="'+i+'">'+mini(a)+'<span>'+label(a.src)+'<small>CC'+a.src+' → CC'+a.dst+'</small></span><i class="dot" style="opacity:'+(a.enabled?1:.15)+'"></i></button>').join('')
for(let k of ['src','dst','min','max'])$(k).value=r[k]
$('enabled').setAttribute('aria-pressed',r.enabled);$('enabled').textContent=r.enabled?'启用':'关闭'
$('shapes').innerHTML=modes.map((m,i)=>'<button data-m="'+i+'" class="'+(r.mode===i?'on':'')+'">'+mini({...r,mode:i,n:3})+m+'</button>').join('')
$('coef').value=r.n;$('num').value=r.n.toFixed(2);$('coef').disabled=r.mode!==1;$('num').hidden=r.mode!==1;$('smooth').hidden=r.mode!==3;$('param').textContent=['等比例映射','指数系数 N','平滑起止','直接在图中绘制'][r.mode]
$('hint').textContent=raw||!r.enabled?'当前直通原始信号':r.mode===3?'拖动绘制，超出输出范围的部分自动限制。':'拖动图中绿点模拟输入，虚线为原始信号。';draw()}
on('rules',e=>{let b=e.target.closest('button');if(b){cancelLearn();idx=+b.dataset.i;raw=false;render()}})
on('shapes',e=>{let b=e.target.closest('button');if(b)edit(r=>{if(+b.dataset.m===3)r.points=seq.map(i=>shape(r,i));r.mode=+b.dataset.m})})
on('smooth',()=>edit(r=>r.points=r.points.map((p,i,a)=>i&&i<127?(a[i-1]+2*p+a[i+1])/4:p)))
on('enabled',()=>edit(r=>r.enabled=!r.enabled));on('bypass',()=>{raw=!raw;render()})
on('reset',()=>edit(r=>all[idx]={...rule(r.src),dst:r.dst,enabled:r.enabled}));on('del',()=>confirmDo('删除这条曲线？','将移除 CC'+cur().src+' 的设置，可撤销。',()=>edit(()=>{all.splice(idx,1);idx=Math.max(0,idx-1)})))
on('add',()=>{let c=[2,11,1,19,...seq.slice(0,120)].find(v=>!all.some(a=>a.src===v));if(c===undefined)return notify('已添加全部控制器');edit(()=>{all.push({...rule(c),mode:0,max:127});idx=all.length-1});$('rules').lastChild.scrollIntoView({block:'nearest',inline:'nearest'});$('src').focus()})
$('num').onchange=e=>edit(r=>r.n=clamp(+e.target.value,-6,6));let moving=false
$('coef').oninput=e=>{if(!moving)mark();moving=true;cur().n=+e.target.value;render()};$('coef').onchange=()=>moving=false
function stop(){cancelAnimationFrame(anim);anim=0;$('auto').textContent='▷ 自动演示'}
on('auto',()=>{if(anim)return stop();let start=performance.now();$('auto').textContent='Ⅱ 暂停演示';function tick(t){$('sim').value=Math.round(63.5*(1-Math.cos((t-start)/900)));draw();anim=requestAnimationFrame(tick)}anim=requestAnimationFrame(tick)})
$('sim').oninput=()=>{stop();draw()}
function point(e){let b=$('plot').getBoundingClientRect(),i=clamp(Math.round((e.clientX-b.left-39)*127/(b.width-57))),r=cur();$('sim').value=i;if(drag.paint){let p=clamp(((b.bottom-e.clientY-28)*127/(b.height-49)-r.min)/Math.max(1,r.max-r.min),0,1);if(drag.i!==undefined&&i!==drag.i)for(let j=Math.min(i,drag.i);j<=Math.max(i,drag.i);j++)r.points[j]=drag.p+(p-drag.p)*(j-drag.i)/(i-drag.i);r.points[i]=p;drag.i=i;drag.p=p}draw()}
$('plot').onpointerdown=e=>{stop();$('plot').setPointerCapture(e.pointerId);drag={paint:cur().mode===3&&cur().enabled&&!raw};if(drag.paint)mark();point(e)};$('plot').onpointermove=e=>{if(drag)point(e)};$('plot').onlostpointercapture=()=>{drag=null;render()}

function preview(){
  if(!dlg.open||pending)return
  const data=pack(), signature=(raw?'raw':'edit')+data
  if(signature===lastPreview)return
  lastPreview=signature
  clearTimeout(previewTimer)
  previewTimer=setTimeout(()=>{if(dlg.open&&!pending)send('preview',raw?JSON.stringify(all.map(r=>({...r,mode:0,min:0,max:127}))):data)},60)
}
function cancelLearn(){
  if(learning)send('cancelLearn')
  learning=false;clearTimeout(learnTimer)
  $('learn').classList.remove('on');$('learn').textContent='学习 CC'
}
on('learn',()=>{
  if(learning)return cancelLearn()
  stop();learning=true;$('learn').classList.add('on');$('learn').textContent='请操作控制器 · 取消'
  send('learn')
  learnTimer=setTimeout(()=>{cancelLearn();notify('未收到 CC，请重新学习')},10000)
})
backend?.addEventListener('studioCcLearned',value=>{
  if(!dlg.open||!learning||!Number.isInteger(value)||value<0||value>=120)return
  cancelLearn()
  if(all.some((r,i)=>i!==idx&&r.src===value))return notify('CC'+value+' 已有曲线，请选择该曲线')
  edit(r=>{r.src=value})
  notify('已学习输入 CC'+value+'，输出保持 CC'+cur().dst)
})
on('example',()=>edit(()=>{all=[rule(5)];idx=0}))
on('exit',()=>{if(!pending)dlg.close()})
dlg.oncancel=e=>{if(pending)e.preventDefault()}
dlg.onclose=()=>{
  clearTimeout(previewTimer);cancelLearn();stop();drag=null
  if(initial!==null)send('preview',initial)
  send('stop')
}
on('apply',()=>{
  if(pending)return
  if(!validate(all))return notify('请检查输入及输出范围')
  cancelLearn();pending=true;$('apply').disabled=true
  send('apply',pack())
})
backend?.addEventListener('studioCcOpen',msg=>{
  if(!studioUnlocked || dlg.open)return
  let rows
  try{rows=JSON.parse(msg.data||'[]')}catch{}
  if(!validate(rows))return toast('当前音色曲线格式异常')
  session=msg.id;initial=msg.data||'[]';lastPreview='edit'+JSON.stringify(rows);all=rows;saved=pack();back=[];forward=[];idx=0;raw=false;pending=false;moving=false
  $('apply').disabled=false;$('msg').hidden=true
  dlg.showModal();render()
})
backend?.addEventListener('studioCcApplied',()=>{
  if(!pending)return
  initial=null;pending=false;expertDirty=true;dlg.close();toast('已应用曲线，请保存音色')
})
backend?.addEventListener('studioCcError',()=>{
  pending=false;$('apply').disabled=false;cancelLearn()
  if(dlg.open)notify('曲线未应用，请检查音源和参数')
  else toast('请等待音源加载完成')
})
backend?.addEventListener('studioCcMeter',v=>{
  if(dlg.open && cur() && !drag && !anim && (v>>8)===cur().src){
    $('sim').value=v&127;draw()
  }
})
new ResizeObserver(draw).observe($('plot'))
})()
