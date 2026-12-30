package cn.fengyin.lanpilot9;
import android.media.*;
import android.os.SystemClock;
import java.net.*;
import java.util.concurrent.*;
import java.util.*;
final class Session implements AutoCloseable {
 static boolean nativeOK;
 static {try{System.loadLibrary("fyout");nativeOK=true;}catch(UnsatisfiedLinkError ignored){}}
 static native long openNative(int rate,int bursts,int[] info);
 static native int writeNative(long ptr,byte[] data,int frames,long[] result);
 static native void closeNative(long ptr);
 static native long openPull(int rate,int[] info);
 static native int feedPull(long ptr,byte[] b,int n,int id,long[] stats);
 static native void closePull(long ptr);
 volatile String pullStatus="";
 final Timing timing=new Timing();
 volatile String comparison="";
 volatile String engine="等待音频";
 final boolean adaptive;
 volatile int repaired,late;
 final int pin;
 final String ip;
 final Wire.History history;
 final ScheduledThreadPoolExecutor tx=new ScheduledThreadPoolExecutor(1,r->new Thread(()->{android.os.Process.setThreadPriority(-16);r.run();},"Pilot MIDI"));
 final ArrayBlockingQueue<byte[]> free=new ArrayBlockingQueue<>(40), play=new ArrayBlockingQueue<>(32);
 volatile boolean active=true;
 volatile DatagramSocket socket;
 volatile String error="";
 volatile int rtt=-1,p95=-1,breath=2,frames,rate,loss,skips,under,peak,packets;
 volatile long lastAck,lastPcm;
 static native int growNative(long ptr,int current);
 volatile String protection="";
 volatile int targetMs;
 final Wire.Guard guard=new Wire.Guard();
 int priorUnder;
 byte[] recent;
 int repeats;
 final android.net.ConnectivityManager cm;
 volatile String route="正在检查网络",lastFailure="";
 volatile int sent,failed,denied,invalid;
 String diagnosis(){
  return route+" · 已发 "+sent+" 次"+(failed>0?" · 失败 "+failed+" "+lastFailure:"")+(denied>0?" · 端口不可达 "+denied:"")+(invalid>0?" · 回包不匹配 "+invalid:"")+" · 等待回复";
 }
 Session(android.net.ConnectivityManager manager,String ip,int code,int ms){
  cm=manager;adaptive=ms==0;
  this.ip=ip;pin=code;targetMs=ms;history=new Wire.History(pin);
  for(int i=0;i<40;i++)free.add(new byte[1024]);
  new Thread(this::receive,"Pilot input").start();
  new Thread(this::render,"Pilot audio").start();
 }
 boolean online(){return active && lastAck>0 && SystemClock.elapsedRealtime()-lastAck<600;}
 void send(byte[] b){
  try {if(socket!=null){socket.send(new DatagramPacket(b,b.length));if(b[8]==1)sent++;}}
  catch(Exception ex){if(active){failed++;lastFailure=ex.toString();}}
 }
 void midi(int s,int a,int b){midi(s,a,b,System.nanoTime());}
 synchronized void midi(int s,int a,int b,long time){
  if(!online()||tx.isShutdown())return;
  tx.execute(()->{recent=history.add(s,a,b);repeats=3;timing.mark(Wire.get(recent,12),time,System.nanoTime());send(recent);});
 }
 void receive(){
  android.os.Process.setThreadPriority(android.os.Process.THREAD_PRIORITY_AUDIO);
  try(DatagramSocket ds=new DatagramSocket()){
   android.net.Network n=cm.getActiveNetwork();
   android.net.NetworkCapabilities c=n==null?null:cm.getNetworkCapabilities(n);
   boolean wifi=c!=null&&c.hasTransport(android.net.NetworkCapabilities.TRANSPORT_WIFI);
   boolean vpn=c!=null&&c.hasTransport(android.net.NetworkCapabilities.TRANSPORT_VPN);
   if(wifi&&!vpn)n.bindSocket(ds);
   ds.connect(InetAddress.getByName(ip),39871);socket=ds;ds.setSoTimeout(250);
   route=(vpn?"VPN ":wifi?"WLAN ":"系统网络 ")+ds.getLocalAddress().getHostAddress();
   if(!active)return;
   tx.scheduleAtFixedRate(()->{if(active){byte[] ping=Wire.header(pin,1,(int)(System.nanoTime()/1000),16);ping[10]=42;send(ping);}},0,100,TimeUnit.MILLISECONDS);
   tx.scheduleAtFixedRate(()->{if(active && repeats>0){send(recent);repeats--; }},10,10,TimeUnit.MILLISECONDS);
   Wire.Order order=new Wire.Order();
   int last=0,index=0;int[] delays=new int[100];
   DatagramPacket p=new DatagramPacket(new byte[0],0);
   while(active){
    byte[] b=free.take();p.setData(b);
    try{ds.receive(p);}catch(PortUnreachableException ex){denied++;free.offer(b);continue;}catch(SocketTimeoutException timeout){free.offer(b);continue;}
    long rx=System.nanoTime();
    if(!Wire.valid(b,p.getLength(),pin)){invalid++;free.offer(b);continue;}
    int seq=Wire.get(b,12);
    long now=SystemClock.elapsedRealtime();
    if(b[8]==4){
     int us=(int)(System.nanoTime()/1000)-seq;int d=us<0?-1:us/1000;
     if(d>=0&&d<1000){
      timing.rtt.add(us*1000L);lastAck=now;rtt=d;breath=b[9]&127;
      delays[index++%100]=d;int[] tmp=Arrays.copyOf(delays,Math.min(index,100));
      Arrays.sort(tmp);p95=tmp[(tmp.length*95-1)/100];
     }
     free.offer(b);continue;
    }
    Wire.put(b,1000,(int)rx);Wire.put(b,1004,(int)(rx>>>32));Wire.put(b,1008,p.getLength());
    if(adaptive){
     if(now-lastPcm>500){if(order.pending!=null)free.offer(order.pending);order.reset();}
     int action=order.take(b);
     if(action<0){late++;free.offer(b);continue;}
     if(action==0)continue;
     lastPcm=now;
     if(action==2){queueAudio(b);queueAudio(order.pop());repaired++;}
     else{if(order.pending!=null)queueAudio(order.pop());queueAudio(b);}
    }else{
     if(now-lastPcm>500)last=0;
     if(last!=0 && seq-last<=0){free.offer(b);continue;}
     if(last!=0)loss+=seq-last-1;
     last=seq;lastPcm=now;queueAudio(b);
    }
    if(adaptive)loss=order.loss;
   }
  }catch(Exception e){if(active)error="网络异常，请重新连接";}
 }
 void queueAudio(byte[] b){
    packets++;
    int cap=adaptive?28:targetMs==1?8:targetMs==2?12:24;
    if(play.size()>cap){while(play.size()>3){byte[] old=play.poll();if(old!=null){free.offer(old);skips++;}}}
    if(!play.offer(b)){free.offer(b);skips++;}
   }
  }catch(Exception e){if(active)error="网络异常 "+e.toString();}
 }
 void render(){
  android.os.Process.setThreadPriority(android.os.Process.THREAD_PRIORITY_AUDIO);
  boolean pull=targetMs==0;
  long maxAge=16000000L;
  long callback=0,opened=0,latest=0;
  int tag=0,lastCalls=0;
  long[] report=pull?new long[102]:null;
  byte[][] metadata=pull?new byte[256][36]:null;
  int[] ids=pull?new int[256]:null;
  long[] arrival=pull?new long[256]:null;
  if(pull){targetMs=2;guard.grow=false;}
  AudioTrack track=null;long ptr=0;long[] stats=new long[2];
  AudioTimestamp stamp=new AudioTimestamp();long written=0;boolean failed=false;
  try{
   while(active){
    byte[] b=play.poll(150,TimeUnit.MILLISECONDS);
    if(b==null)continue;
    int hz=(b[10]&255)|((b[11]&255)<<8);
    if(hz!=44100 && hz!=48000){error="请将电脑采样率设成 48000 Hz";free.offer(b);continue;}
    long rx=(Wire.get(b,1000)&0xffffffffL)|((long)Wire.get(b,1004)<<32);
    if(pull){
     if(callback!=0&&rate!=hz){closePull(callback);callback=0;priorUnder=under;guard.base=-1;timing.resetOutput();}
     if(callback==0&&nativeOK){
      int[] fmt=new int[4];callback=openPull(hz,fmt);
      if(callback!=0){
       opened=latest=SystemClock.elapsedRealtime();lastCalls=0;
       rate=hz;frames=fmt[0];timing.callback=true;
       maxAge=fmt[1]>rate/100?Math.min(100000000L,fmt[1]*3000000000L/rate):16000000L;
       engine="AAudio "+(fmt[2]!=0?"独占":"共享")+(fmt[3]!=0?" 低延迟":" 普通")+" · 每组 "+fmt[1]+" 帧";
       protection=fmt[1]>rate/100?"回调 · 大帧保护":"";
       error="";
      }
     }
     if(callback!=0){
      if(System.nanoTime()-rx>maxAge && !play.isEmpty()){skips++;free.offer(b);continue;}
      int n=b[9]&255,len=4*n,max=0;
      for(int i=16;i<16+len;i+=2)max=Math.max(max,Math.abs((b[i+1]<<8)|(b[i]&255)));
      peak=Math.max(max,(int)(peak*.97));
      int k=++tag&255;arrival[k]=rx;ids[k]=tag;
      if(Wire.get(b,1008)==36+len)System.arraycopy(b,16+len,metadata[k],16,20);
      else Wire.put(metadata[k],16,0);
      int ok=feedPull(callback,b,n,tag,report);
      long now=SystemClock.elapsedRealtime();
      if(ok>=0){
       under=priorUnder+(int)Math.max(0,report[0]);
       if(report[4]!=lastCalls){lastCalls=(int)report[4];latest=now;}
       if((tag&31)==1)pullStatus="\n队列断流 "+report[1]+" 次 · 裁减 "+report[2]+" 帧 · 预存 "+report[3]+" 帧 · 回调 "+report[4]+" 次";
       for(int i=6;i<6+report[5]*3;i+=3){
        int index=(int)report[i]&255;
        if(ids[index]==(int)report[i])timing.record(metadata[index],16,arrival[index],report[i+1],report[i+1],report[i+2]);
       }
       if(ok==0)skips++;
       if(now-latest<750 && (now-opened<1500||guard.update(now,under)!=2)){
        free.offer(b);continue;
       }
      }
      closePull(callback);callback=0;priorUnder=under;
     }
     pull=false;timing.resetOutput();timing.callback=false;protection="回调不可用 · 转稳健";guard.base=-1;guard.grow=true;
    }
    if(targetMs<=2 && System.nanoTime()-rx> (targetMs==1?9000000:16000000) && !play.isEmpty()){skips++;free.offer(b);continue;}
    if((track==null && ptr==0) || rate!=hz){
     if(ptr!=0){closeNative(ptr);ptr=0;}
     if(track!=null){track.release();track=null;}written=0;
     rate=hz;
     if(nativeOK&&!failed&&targetMs<=2){
      int[] format=new int[4];ptr=openNative(rate,targetMs,format);
      if(ptr!=0){
       frames=format[0];engine="AAudio "+(format[2]!=0?"独占":"共享")+(format[3]!=0?" 低延迟":" 普通")+" · 每组 "+format[1]+" 帧";
       error="";
      }
     }
     comparison="";
     if(ptr==0 || frames>hz*6*targetMs/1000){
      try{
       AudioFormat f=new AudioFormat.Builder().setEncoding(AudioFormat.ENCODING_PCM_16BIT).setChannelMask(AudioFormat.CHANNEL_OUT_STEREO).setSampleRate(hz).build();
       track=new AudioTrack.Builder().setAudioAttributes(new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_MEDIA).setContentType(AudioAttributes.CONTENT_TYPE_MUSIC).build()).setAudioFormat(f).setBufferSizeInBytes(4*Math.max(hz/20,AudioTrack.getMinBufferSize(hz,12,2))).setPerformanceMode(AudioTrack.PERFORMANCE_MODE_LOW_LATENCY).build();
       int requested=targetMs<=2?targetMs*4:targetMs;
       track.setBufferSizeInFrames(hz*requested/1000);
       int actual=track.getBufferSizeInFrames();
       if(ptr!=0)comparison="\n缓冲比较  AAudio "+frames+" / AudioTrack "+actual+" 帧";
       if(ptr!=0 && (actual<=0||actual>=frames)){track.release();track=null;}
       else{
        track.play();
        if(ptr!=0){closeNative(ptr);ptr=0;}
        frames=actual;engine="AudioTrack"+(targetMs<=2?" 自动":" 对照");
        error="";
       }
      }catch(RuntimeException ex){
       if(ptr==0)throw ex;
       if(track!=null){track.release();track=null;}
      }
     }
    }
    int len=4*(b[9]&255),max=0;
    for(int i=16;i<16+len;i+=2)max=Math.max(max,Math.abs((b[i+1]<<8)|(b[i]&255)));
    peak=Math.max(max,(int)(peak*.97));
    long before=System.nanoTime(),presentation=0;
    if(ptr!=0){
     if(writeNative(ptr,b,len/4,stats)<0){
      closeNative(ptr);ptr=0;priorUnder=under;timing.resetOutput();failed=true;skips++;free.offer(b);continue;
     }
     presentation=stats[0];under=priorUnder+(int)Math.max(0,stats[1]);
     int action=guard.update(SystemClock.elapsedRealtime(),(int)stats[1]);
     if(action==1){
      int next=growNative(ptr,frames);
      targetMs=2;
      if(next>frames){frames=next;protection="自动加缓冲 "+next+" 帧";}
      else guard.grow=false;
     }else if(action==2){priorUnder=under;closeNative(ptr);ptr=0;failed=true;timing.resetOutput();protection="自动切换兼容输出";written=0;
     }
    }else{
     int n=track.write(b,16,len,AudioTrack.WRITE_BLOCKING);
     if(n<0){track.release();track=null;skips++;priorUnder=under;timing.resetOutput();free.offer(b);continue;}
     if(n!=len)skips++;
     if(track.getTimestamp(stamp))presentation=stamp.nanoTime+(written-stamp.framePosition)*1000000000L/hz;
     written+=Math.max(0,n)/4;under=priorUnder+track.getUnderrunCount();
    }
    timing.record(b,Wire.get(b,1008)==36+len?16+len:0,rx,before,System.nanoTime(),presentation);
    free.offer(b);
   }
  }catch(Exception e){if(active)error="手机音频输出异常，请重新连接";}
  finally{if(callback!=0)closePull(callback);if(ptr!=0)closeNative(ptr);if(track!=null){track.pause();track.flush();track.release();}}
 }
 public synchronized void close(){
  if(!active)return;active=false;
  tx.shutdownNow();
  new Thread(()->{DatagramSocket d=socket;if(d!=null){send(Wire.header(pin,3,0,16));d.close();}}).start();
 }
}
