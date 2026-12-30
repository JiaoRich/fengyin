#include "Playout.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <limits.h>
static int cmp(const void *a,const void *b){return *(const int*)a-*(const int*)b;}
static void run(unsigned rate,unsigned burst,unsigned packet,int jitter){
 Playout p={0};configure(&p,rate,burst);
 atomic_store(&p.r,UINT_MAX-800);atomic_store(&p.w,UINT_MAX-800);
 int16_t in[480],out[4096];
 unsigned sent=0,read=0,idx=0,nq=0;
 int received[65536],delay[65536],started=0;
 for(unsigned t=0;t<rate*15;t+=burst){
  while(sent+packet+(jitter?(idx*37%100)*rate/100000:0)<=t){
   for(unsigned i=0;i<packet;i++){in[2*i]=(int)((sent+i)%20000)-10000;in[2*i+1]=-in[2*i];}
   received[idx+1]=sent+packet+(jitter?(idx*37%100)*rate/100000:0);idx++;
   assert(enqueue(&p,in,packet,idx));sent+=packet;
  }
  pull(&p,out,burst,t,t);
  if(p.playing){
   started=1;
   for(unsigned i=0;i<burst;i++,read++){
    if(read>=p.fade)assert(out[2*i]==(int)(read%20000)-10000);
    assert(out[2*i+1]==-out[2*i]);
   }
  }
  while(p.taken!=p.posted){
   Receipt a=p.done[p.taken++&(DONE-1)];
   assert(a.id==nq+1);delay[nq++]=(a.at-received[a.id])*1000000LL/rate;
  }
 }
 assert(started&&p.gaps==0&&p.trim==0&&nq>500);
 qsort(delay,nq,sizeof(int),cmp);
 printf("%u Hz burst %u packet %u jitter %d queue(us from packet arrival) %d/%d gaps %u trim %u\n",rate,burst,packet,jitter,delay[nq/2],delay[nq*95/100],(unsigned)p.gaps,(unsigned)p.trim);
}
int main(){
 unsigned sizes[]={48,64,96,128,192,240,256,480,512,960};
 for(int i=0;i<10;i++)for(int r=0;r<2;r++)for(int j=0;j<2;j++)for(int a=0;a<3;a++)
  run(r?44100:48000,sizes[i],(unsigned[]){64,128,240}[a],j);
 Playout p={0};configure(&p,48000,96);
 int16_t in[480],out[192];
 for(int i=0;i<480;i++)in[i]=25000;
 for(int i=0;i<3;i++)assert(enqueue(&p,in,128,i+1));
 int prev=0;
 for(int j=0;j<10;j++){
  if(j==5)for(int i=0;i<5;i++)assert(enqueue(&p,in,128,i+3));
  pull(&p,out,96,j,j*96);
  for(int i=0;i<96;i++){assert(abs(out[2*i]-prev)<600);prev=out[2*i];}
 }
 assert(p.gaps==1&&prev==25000&&p.readyFrames==368);
 for(int i=0;i<30;i++)assert(enqueue(&p,in,240,i+20));
 pull(&p,out,96,1,1);assert(p.trim>0);
 Playout z={0};configure(&z,48000,96);
 for(int j=1;j<=5;j++)if(j!=3){
  for(int i=0;i<256;i++)in[i]=j<3?25000:-25000;
  assert(pushPacket(&z,in,128,j,j));
 }
 prev=0;
 for(int j=0;j<4;j++){
  pull(&z,out,96,j,j*96);
  for(int i=0;i<96;i++){assert(abs(out[2*i]-prev)<1200);prev=out[2*i];}
 }
 assert(prev==-25000);
 puts("PASS 120 combinations, stereo identity after fade, wrap, starvation recovery and backlog.");
}
