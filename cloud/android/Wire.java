package cn.fengyin.lanpilot9;
import java.util.Arrays;
final class Wire {
 // Hold only a single out-of-order packet; in-order data has no extra wait.
 static final class Order {
  int last,loss;
  boolean seen;
  byte[] pending;
  void reset(){seen=false;pending=null;}
  byte[] pop(){byte[] v=pending;pending=null;return v;}
  int take(byte[] b){
   int seq=get(b,12);
   if(!seen){seen=true;last=seq;return 1;}
   int d=seq-last;
   if(d<=0)return -1;
   if(pending!=null){
    if(d==2)return -1;
    if(d==1){last+=2;return 2;}
    loss+=d-2;last=seq;return 1;
   }
   if(d==2){pending=b;return 0;}
   loss+=d-1;last=seq;return 1;
  }
 }
 static final class Guard {
  long window;
  int base=-1,hits,writes,bad,severe;
  boolean grow=true;
  int update(long now,int count){
   if(count<0)return 0;
   if(base<0||count<base||now-window>=1000){
    base=count;window=now;hits=writes=bad=severe=0;return 0;
   }
   writes++;
   if(count>base){hits++;base=count;}
   if(now-window<500)return 0;
   bad=hits>=12?bad+1:0;
   severe=hits>=30 && hits*2>=writes?severe+1:0;
   window=now;hits=writes=0;
   if(grow&&bad>=2){bad=severe=0;return 1;}
   return severe>=3?2:0;
  }
 }
 static final int MAGIC=0x31305946;
 static void put(byte[] b,int i,int x){for(int j=0;j<4;j++)b[i+j]=(byte)(x>>>(j*8));}
 static int get(byte[] b,int i){return (b[i]&255)|(b[i+1]&255)<<8|(b[i+2]&255)<<16|b[i+3]<<24;}
 static byte[] header(int pin,int kind,int seq,int len){
  byte[] b=new byte[len]; put(b,0,MAGIC);put(b,4,pin);b[8]=(byte)kind;put(b,12,seq);return b;
 }
 static boolean valid(byte[] b,int len,int pin){
  return len>=16 && get(b,0)==MAGIC && get(b,4)==pin &&
  ((b[8]==4 && len==16)||(b[8]==5 && (b[9]&255)>0 && (b[9]&255)<=240 && (len==16+4*(b[9]&255)||len==36+4*(b[9]&255))));
 }
 static class History {
  private final byte[] packet;
  private int seq;
  History(int pin){packet=header(pin,2,0,88);}
  synchronized byte[] add(int status,int a,int b){
   if(seq>=24)System.arraycopy(packet,19,packet,16,69);
   int i=16+3*Math.min(23,seq);
   packet[i]=(byte)status;packet[i+1]=(byte)a;packet[i+2]=(byte)b;
   put(packet,12,++seq);packet[9]=(byte)Math.min(24,seq);
   return Arrays.copyOf(packet,i+3);
  }
 }
 interface Sink {void event(int s,int a,int b);}
 // BLE MIDI header, timestamp low bytes, running status and realtime interleaving.
 static class Ble {
  int status,first=-1;
  boolean sysex;
  void parse(byte[] d,Sink sink){
   if(d.length<2 || (d[0]&128)==0)return;
   boolean timestamp=!sysex;
   for(int i=1;i<d.length;i++){
    int x=d[i]&255;
    if(timestamp && x>=128){timestamp=false;continue;}
    if(x>=248){timestamp=true;continue;}
    if(x>=128){
     if(x==247){sysex=false;timestamp=true;continue;}
     if(x==240)sysex=true;
     if(sysex)continue;
     first=-1;status=x<240?x:0;timestamp=false;continue;
    }
    if(status==0||sysex)continue;
    int kind=status>>4;
    if(kind==12||kind==13){if(kind==13)sink.event(status,x,0);timestamp=true;}
    else if(first<0){first=x;timestamp=false;}
    else {sink.event(status,first,x);first=-1;timestamp=true;}
   }
  }
 }
}
