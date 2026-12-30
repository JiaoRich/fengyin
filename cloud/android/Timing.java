package cn.fengyin.lanpilot9;
import java.util.Arrays;
import java.util.Locale;
final class Timing {
 static final class Series {
  final int[] data=new int[256];
  int count;
  synchronized void add(long ns){
   if(ns>=0 && ns<1000000000L)data[count++ & 255]=(int)(ns/1000);
  }
  synchronized void reset(){count=0;}
  synchronized String show(){
   int n=Math.min(count,256);
   if(n==0)return "—";
   int[] a=Arrays.copyOf(data,n);
   Arrays.sort(a);
   return String.format(Locale.ROOT,"%.2f / %.2f",a[(n-1)/2]/1000.,a[(95*n-1)/100]/1000.);
  }
 }
 final Series radioGap=new Series(),uplink=new Series(),rtt=new Series(),wait=new Series(),render=new Series(),send=new Series(),network=new Series(),back=new Series(),queue=new Series(),write=new Series(),speaker=new Series(),total=new Series();
 final int[] ids=new int[512];
 final long[] starts=new long[512],sent=new long[512];
 volatile int blocks,blockFrames;
 volatile boolean callback;
 synchronized void resetOutput(){queue.reset();write.reset();speaker.reset();total.reset();}
 int last;
 long previous;
 synchronized void ble(long t){
  if(previous!=0&&t-previous<100000000)radioGap.add(t-previous);
  previous=t;
 }
 synchronized void mark(int id,long t,long now){
  int k=id&511;ids[k]=id;starts[k]=t;sent[k]=now;uplink.add(now-t);
 }
 synchronized void record(byte[] b,int p,long rx,long before,long after,long presentation){
  queue.add(before-rx);write.add(after-before);
  boolean valid=presentation>before && presentation-before<500000000L;
  if(valid)speaker.add(presentation-before);
  if(p==0)return;
  blockFrames=Wire.get(b,p+16);
  int id=Wire.get(b,p),k=id&511;
  if(id<=last||id!=ids[k]||rx<sent[k])return;
  last=id;
  long w=Wire.get(b,p+4)*1000L,r=Wire.get(b,p+8)*1000L,s=Wire.get(b,p+12)*1000L;
  if(w<0||r<0||s<0||w+r+s>rx-sent[k])return;
  wait.add(w);render.add(r);send.add(s);network.add(rx-sent[k]-w-r-s);
  back.add(rx-starts[k]);blocks++;
  if(valid)total.add(presentation-starts[k]);
 }
 String report(){
  return "\n分段  中位 / P95 毫秒 · 近256样本"+
   "\n蓝牙通知间隔（连续段） "+radioGap.show()+
   "\n手机处理至发包 "+uplink.show()+
   "\n心跳往返 "+rtt.show()+
   "\n演奏网络往返估计 "+network.show()+
   "\n电脑收包至处理 "+wait.show()+
   "\n电脑渲染 "+render.show()+
   "\n电脑打包及等发送 "+send.show()+
    (callback?"\n手机收包至音频回调 ":"\n手机收包至写入 ")+queue.show()+
   (callback?"":"\n写入耗时 "+write.show())+
   (callback?"\n音频回调至呈现估计 ":"\n写入起至呈现估计 ")+speaker.show()+
   "\nMIDI回调至回包 "+back.show()+
   "\nMIDI回调至呈现估计 "+total.show()+
   "\n匹配 "+blocks+" 块 · 电脑 "+blockFrames+" 帧"+
   "\n不含吹气至蓝牙回调、音色起音和实际外放。写入耗时与呈现估计有重叠。";
 }
}
