package cn.fengyin.lanpilot4;
import java.util.*;
class WireTest {
 public static void main(String[] args){
  Wire.Guard g=new Wire.Guard();
  for(int i=0;i<100;i++)assert !g.boost(500L*i,i);
  assert !g.boost(51000,0);
  for(int i=1;i<=4;i++)assert !g.boost(51000+i,i);
  assert g.boost(51005,5);
  for(int i=0;i<500;i++)g.boost(52000+i,i);
  assert g.steps==3;
  List<Integer> events=new ArrayList<>();
  Wire.Sink sink=(s,a,b)->events.add(s<<16|a<<8|b);
  Wire.Ble ble=new Wire.Ble();
  ble.parse(new byte[]{-128,-128,-80,2,10,-127,2,30,-126,-112,60,100},sink);
  ble.parse(new byte[]{-128,-125,-32,0,64,-124,-128,60,0},sink);
  assert events.equals(Arrays.asList(0xb0020a,0xb0021e,0x903c64,0xe00040,0x803c00)):events;
  Wire.History h=new Wire.History(34567890);
  for(int i=0;i<2000;i++){
   byte[] b=h.add(176,2,i%128);
   assert Wire.get(b,12)==i+1 && Wire.get(b,4)==34567890 && b[9]==Math.min(24,i+1);
   assert b[b.length-1]==i%128 && b[18]==Math.max(0,i-23)%128;
  }
  byte[] a=Wire.header(1,5,100,976);a[9]=(byte)240;
  assert Wire.valid(a,976,1)&&!Wire.valid(a,975,1)&&!Wire.valid(a,976,2);
  Timing t=new Timing();
  byte[] extended=Wire.header(1,5,100,996);extended[9]=(byte)240;
  assert Wire.valid(extended,996,1)&&!Wire.valid(extended,995,1);
  t.mark(42,1000000,1200000);
  for(int i=0;i<5;i++) Wire.put(extended,976+i*4,new int[]{42,1000,500,200,128}[i]);
  for(int i=0;i<2;i++) t.record(extended,976,4900000,5000000,5300000,11000000);
  assert t.blocks==1 && t.blockFrames==128 && t.network.show().equals("2.00 / 2.00");
  assert t.total.show().equals("10.00 / 10.00")&&t.back.show().equals("3.90 / 3.90");
  t.record(extended,0,4900000,5000000,5300000,0);
  assert t.blocks==1;
  System.out.println("BLE timestamps, running status, note-off, bend, history and packet checks passed");
 }
}
