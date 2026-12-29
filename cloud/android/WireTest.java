package cn.fengyin.lanpilot;
import java.util.*;
class WireTest {
 public static void main(String[] args){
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
  System.out.println("BLE timestamps, running status, note-off, bend, history and packet checks passed");
 }
}
