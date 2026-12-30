package cn.fengyin.lanpilot9;

import android.app.*;
import android.os.*;
import android.bluetooth.*;
import android.bluetooth.le.*;
import android.widget.*;
import android.view.*;
import android.graphics.*;
import android.graphics.drawable.GradientDrawable;
import android.text.*;
import java.util.*;
import static android.Manifest.permission.*;

public class Pilot extends Activity {
 static final UUID SERVICE=UUID.fromString("03b80e5a-ede8-4b33-a751-6ce34ec4c700"),
 MIDI=UUID.fromString("7772e5db-3868-4112-a1a9-f2669d106bf3"),
 CCC=UUID.fromString("00002902-0000-1000-8000-00805f9b34fb");
 static final int FG=0xfff6f4e9, MUTED=0xffafcbc3, GOLD=0xfff0c597, DARK=0xff102e2a;
 final Handler ui=new Handler(Looper.getMainLooper());
 LinearLayout col,devices;
 TextView net,ble,notes,info,volume;
 EditText addr,code;
 Button connect,scan,play,mode;
 volatile Session session;
 android.net.wifi.WifiManager.WifiLock lock;
 void wifi(boolean on){
  try{
   if(lock==null && on)lock=getApplicationContext().getSystemService(android.net.wifi.WifiManager.class).createWifiLock(android.net.wifi.WifiManager.WIFI_MODE_FULL_LOW_LATENCY,"FY02");
   if(on && !lock.isHeld())lock.acquire();
   if(!on && lock!=null && lock.isHeld())lock.release();
  }catch(RuntimeException ignored){}
 }
 BluetoothLeScanner scanner;
 volatile BluetoothGatt gatt;
 ScanCallback scanning;
 String deviceName="";
 volatile int cc=-1,value,note=-1,events,level,ms=0;
 boolean ready,held;
 int dp(int i){return Math.round(i*getResources().getDisplayMetrics().density);}
 GradientDrawable shape(int bg){GradientDrawable s=new GradientDrawable();s.setColor(bg);s.setCornerRadius(dp(15));return s;}
 <T extends View>T add(LinearLayout l,T v,int height){
  LinearLayout.LayoutParams p=new LinearLayout.LayoutParams(-1,height<0?-2:dp(height));p.topMargin=dp(9);l.addView(v,p);return v;
 }
 TextView label(String s,int size,int color){
  TextView v=new TextView(this);v.setText(s);v.setTextSize(size);v.setTextColor(color);v.setLineSpacing(dp(2),1);return add(col,v,-1);
 }
 EditText input(String placeholder,int max){
  EditText e=new EditText(this);e.setTextColor(FG);e.setHintTextColor(MUTED);e.setHint(placeholder);
  e.setTextSize(19);e.setSingleLine();e.setFilters(new InputFilter[]{new InputFilter.LengthFilter(max)});
  e.setInputType(max==8?2:InputType.TYPE_CLASS_NUMBER|InputType.TYPE_NUMBER_FLAG_DECIMAL);
  if(max!=8)e.setKeyListener(android.text.method.DigitsKeyListener.getInstance("0123456789."));
  e.setBackground(shape(0xff20413b));e.setPadding(dp(16),0,dp(16),0);return add(col,e,52);
 }
 Button button(LinearLayout l,String s,boolean hot,View.OnClickListener f){
  Button b=new Button(this);b.setText(s);b.setAllCaps(false);b.setTextSize(18);b.setTypeface(Typeface.DEFAULT_BOLD);
  b.setTextColor(hot?DARK:FG);b.setBackground(shape(hot?GOLD:0xff30554c));b.setOnClickListener(f);return add(l,b,54);
 }
 void toast(String s){Toast.makeText(this,s,Toast.LENGTH_SHORT).show();}
 public void onCreate(Bundle saved){
  super.onCreate(saved);
  getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
  ScrollView scroll=new ScrollView(this);scroll.setBackgroundColor(DARK);
  col=new LinearLayout(this);col.setOrientation(LinearLayout.VERTICAL);scroll.addView(col);
  scroll.setOnApplyWindowInsetsListener((v,w)->{Insets p=w.getInsets(WindowInsets.Type.systemBars()|WindowInsets.Type.displayCutout());col.setPadding(dp(22)+p.left,p.top+dp(14),dp(22)+p.right,p.bottom+dp(32));return w;});
  setContentView(scroll);
  label("风吟   /   手机演奏  0.2.7",27,FG).setTypeface(Typeface.DEFAULT_BOLD);
  label("01    连接电脑",17,GOLD);
  addr=input("电脑 IPv4 地址",15);addr.setText(getPreferences(0).getString("ip",""));
  code=input("八位配对码",8);
  connect=button(col,"连接风吟",true,v->toggle());
  net=label("手机和电脑请接入同一路由器",16,MUTED);
  play=button(col,"按住试音",false,v->{});
  play.setEnabled(false);
  play.setOnTouchListener((v,e)->{
   if(e.getActionMasked()==0 && session!=null && session.online()){
    v.getParent().requestDisallowInterceptTouchEvent(true);held=true;v.setAlpha(.6f);
    session.midi(176,session.breath,95);session.midi(144,60,90);
    ui.postDelayed(safety,3000);
   }else if(e.getActionMasked()==1||e.getActionMasked()==3)release();
   return true;
  });
  label("02    连接电吹管",17,GOLD);
  scan=button(col,"搜索蓝牙电吹管",false,v->{
   if(gatt!=null){disconnect();return;}
   if(checkSelfPermission(BLUETOOTH_SCAN)!=0||checkSelfPermission(BLUETOOTH_CONNECT)!=0)
    requestPermissions(new String[]{BLUETOOTH_SCAN,BLUETOOTH_CONNECT},2);
   else search();
  });
  ble=label("请先将媒体音量调低，再试音",16,MUTED);
  devices=add(col,new LinearLayout(this),-1);devices.setOrientation(LinearLayout.VERTICAL);
  notes=label("等待吹奏",18,FG);volume=label("回传音量   —",16,MUTED);
  button(col,"紧急停音",false,v->{silence();toast("已发送停音");});
  label("03    测试数据",17,GOLD);
  info=label("连接后显示网络和音频状态",16,MUTED);
  mode=button(col,"回调 · 点击切换",false,v->{
   ms=ms==0?2:ms==2?6:ms==6?12:0;mode.setText((ms==0?"回调":ms==2?"稳健":"对照 "+ms+" ms")+" · 点击切换");
   if(session!=null){
    int token=++generation;
    toggle();mode.setEnabled(false);connect.setEnabled(false);
    ui.postDelayed(()->{
     mode.setEnabled(true);connect.setEnabled(true);
     if(token==generation&&!isFinishing()&&!isDestroyed()&&session==null)toggle();
    },450);
   }
  });
  button(col,"复制诊断结果",false,v->{
   String s="风吟 LAN 0.2.7 / "+Build.MODEL+" / Android "+Build.VERSION.RELEASE+"\n"+net.getText()+"\n"+ble.getText()+"\n"+notes.getText()+"\n"+volume.getText()+"\n"+info.getText()+(session==null?"":session.comparison+"\n乱序恢复 "+session.repaired+" · 过晚或重复 "+session.late+session.timing.report());
   getSystemService(android.content.ClipboardManager.class).setPrimaryClip(android.content.ClipData.newPlainText("风吟",s));toast("已复制，不含配对码");
  });
  label("仅限可信家庭网络 · 请保持前台运行\n网络往返不含蓝牙和扬声器延迟",14,MUTED);
  ui.post(tick);
 }
 final Runnable safety=this::release;
 void release(){
  ui.removeCallbacks(safety);play.setAlpha(1);
  if(held&&session!=null){session.midi(128,60,0);session.midi(176,session.breath,0);}
  held=false;
 }
 void silence(){release();if(session!=null){for(int i=0;i<16;i++)session.midi(176+i,120,0);session.midi(176,session.breath,0);session.midi(224,0,64);}}
 void toggle(){
  if(session!=null){release();session.close();session=null;}
  else{
   String host=addr.getText().toString().trim(),pin=code.getText().toString();
   if(!host.matches("(10|192[.]168|172[.](1[6-9]|2[0-9]|3[01]))[.].+")||!android.util.Patterns.IP_ADDRESS.matcher(host).matches()||!pin.matches("[0-9]{8}")){toast("请检查电脑内网地址和八位配对码");return;}
   getPreferences(0).edit().putString("ip",host).apply();
   session=new Session(getSystemService(android.net.ConnectivityManager.class),host,Integer.parseInt(pin),ms);
   getSystemService(android.view.inputmethod.InputMethodManager.class).hideSoftInputFromWindow(code.getWindowToken(),0);
  }
  wifi(session!=null);
  addr.setEnabled(session==null);code.setEnabled(session==null);connect.setText(session==null?"连接风吟":"断开电脑");
 }
 final Runnable tick=new Runnable(){public void run(){
  Session s=session;boolean ok=s!=null&&s.online();
  play.setEnabled(ok);play.setAlpha(held?.6f:ok?1f:.45f);
  if(!ok&&held)release();
  if(s==null){net.setText("未连接电脑");info.setText("连接后显示网络和音频状态");volume.setText("回传音量   —");}
  else {
   boolean sound=SystemClock.elapsedRealtime()-s.lastPcm<450;
   net.setText(!s.error.isEmpty()?s.error:!ok?s.diagnosis():sound?"已连接   ·   音频回传中":"已连接   ·   请在电脑普通模式选择音色");
   info.setText("网络往返  "+s.rtt+" ms    P95  "+s.p95+" ms\n采样率  "+s.rate+" Hz    缓冲  "+s.frames+" 帧\n收到  "+s.packets+" 包    缺包  "+s.loss+"\n手机欠载  "+s.under+" 次    丢弃  "+s.skips+" 包" + "\n"+s.engine+" · "+(s.protection.isEmpty()?mode.getText().toString().split(" · ")[0]:s.protection)+s.pullStatus+"\n回调至呈现估计  "+s.timing.total.show()+" ms");
   volume.setText("回传峰值   "+(sound&&s.peak>0?Math.round(20*Math.log10(s.peak/32768.))+" dBFS":"—")+"    电脑气息 CC"+s.breath);
  }
  notes.setText("MIDI  "+events+" 条     音符 "+(note<0?"—":note)+"\n"+(cc<0?"等待控制信号":"最近 CC"+cc+" = "+value)+"    气息 "+level);
  ui.postDelayed(this,300);
 }};
 public void onRequestPermissionsResult(int id,String[] perms,int[] results){
  super.onRequestPermissionsResult(id,perms,results);
  if(checkSelfPermission(BLUETOOTH_SCAN)==0&&checkSelfPermission(BLUETOOTH_CONNECT)==0)search();
  else ble.setText("请在应用设置中允许“附近的设备”");
 }
 void stopScan(){
  if(scanner!=null && scanning!=null)try{scanner.stopScan(scanning);}catch(Exception ignored){}
  scanning=null;
 }
 void search(){
  if(scanning!=null)return;
  stopScan();devices.removeAllViews();
  try{
   scanner=getSystemService(BluetoothManager.class).getAdapter().getBluetoothLeScanner();
   if(scanner==null){ble.setText("请先开启手机蓝牙");return;}
   HashSet<String> found=new HashSet<>();ble.setText("搜索中，请点击自己的电吹管");
   scanning=new ScanCallback(){
    public void onScanFailed(int e){if(scanning==this){scanning=null;ble.setText(e==2?"蓝牙忙，请稍等或重开蓝牙后再搜":"搜索失败 "+e+"，请稍后重试");}}
    public void onScanResult(int type,ScanResult r){
     if(scanning!=this)return;
     BluetoothDevice d=r.getDevice();ScanRecord record=r.getScanRecord();
     String n=record!=null?record.getDeviceName():null;if(n==null)n=d.getName();
     boolean midi=record!=null&&record.getServiceUuids()!=null&&record.getServiceUuids().contains(new ParcelUuid(SERVICE));
     if(n==null&&!midi)return;
     String name=n!=null?n:"MIDI "+d.getAddress().substring(12);
     if(!found.add(d.getAddress()))return;
     boolean likely=midi||name.toLowerCase(Locale.ROOT).matches(".*(c2|midi|wind|无笛).*");
     Button b=button(devices,name,likely,v->pair(d,name));
     if(likely){devices.removeView(b);devices.addView(b,0);}
    }
   };
   scanner.startScan(null,new ScanSettings.Builder().setScanMode(ScanSettings.SCAN_MODE_LOW_LATENCY).build(),scanning);
   ScanCallback current=scanning;
   ui.postDelayed(()->{if(scanning==current){stopScan();ble.setText("选择电吹管的 MIDI 端口 · 如未找到请断开其他手机再搜索");}},10000);
  }catch(Exception e){ble.setText("蓝牙不可用，请检查附近设备权限");}
 }
 void disconnect(){
  stopScan();ready=false;BluetoothGatt old=gatt;gatt=null;
  if(old!=null){silence();try{old.disconnect();old.close();}catch(Exception ignored){}}
  scan.setText("搜索蓝牙电吹管");ble.setText("电吹管已断开");level=0;note=-1;
 }
 void fail(BluetoothGatt g,String reason){ui.post(()->{if(gatt==g){disconnect();ble.setText(reason);}});}
 void pair(BluetoothDevice d,String name){
  stopScan();devices.removeAllViews();deviceName=name;ble.setText("正在连接 "+name);scan.setText("断开电吹管");
  final Wire.Ble parser=new Wire.Ble();
  gatt=d.connectGatt(this,false,new BluetoothGattCallback(){
   public void onConnectionStateChange(BluetoothGatt g,int status,int state){
    if(status!=0||state==BluetoothProfile.STATE_DISCONNECTED){fail(g,"已断开，请重新连接 "+name);return;}
    if(state==BluetoothProfile.STATE_CONNECTED){g.requestConnectionPriority(BluetoothGatt.CONNECTION_PRIORITY_HIGH);g.discoverServices();}
   }
   public void onServicesDiscovered(BluetoothGatt g,int status){
    BluetoothGattService srv=g.getService(SERVICE);
    BluetoothGattCharacteristic c=srv==null?null:srv.getCharacteristic(MIDI);
    BluetoothGattDescriptor desc=c==null?null:c.getDescriptor(CCC);
    if(status!=0||desc==null||!g.setCharacteristicNotification(c,true)){fail(g,"未发现标准蓝牙 MIDI，请确认选择了 C2 的 MIDI 端口");return;}
    desc.setValue((c.getProperties()&16)!=0?BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE:BluetoothGattDescriptor.ENABLE_INDICATION_VALUE);
    if(!g.writeDescriptor(desc))fail(g,"无法订阅 MIDI，请重连");
   }
   public void onDescriptorWrite(BluetoothGatt g,BluetoothGattDescriptor d,int status){
    if(status!=0){fail(g,"订阅失败，请重连");return;}
    ui.post(()->{if(gatt==g){ready=true;ble.setText(name+" 已连接，请吹奏");}});
   }
   public void onCharacteristicChanged(BluetoothGatt g,BluetoothGattCharacteristic c){receive(g,c,c.getValue());}
   public void onCharacteristicChanged(BluetoothGatt g,BluetoothGattCharacteristic c,byte[] b){receive(g,c,b);}
   void receive(BluetoothGatt g,BluetoothGattCharacteristic c,byte[] b){
    if(!MIDI.equals(c.getUuid())||b==null)return;
    if(gatt!=g)return;
    long t=System.nanoTime();Session ss=session;if(ss!=null)ss.timing.ble(t);
    parser.parse(b,(s,a,v)->{
     events++;
     if((s>>4)==11){cc=a;value=v;if(a==2||a==11)level=v;}
     if((s>>4)==9&&v!=0)note=a;
     if(((s>>4)==8||((s>>4)==9&&v==0))&&note==a)note=-1;
     Session current=session;if(current!=null)current.midi(s,a,v,t);
    });
   }
  },BluetoothDevice.TRANSPORT_LE);
  BluetoothGatt current=gatt;
  ui.postDelayed(()->{if(current==gatt&&!ready)fail(current,"连接超时，请确认电吹管未被其他设备占用");},12000);
 }
 int generation;
 public void onStop(){generation++;super.onStop();disconnect();if(session!=null)toggle();}
 public void onDestroy(){ui.removeCallbacksAndMessages(null);super.onDestroy();}
}
