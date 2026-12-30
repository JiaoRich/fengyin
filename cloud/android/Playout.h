#pragma once
#include <stdint.h>
#include <stdatomic.h>
#include <string.h>
#define CAP 8192u
#define MASK (CAP-1)
#define DONE 256u
typedef struct { unsigned id; int64_t at,frame; } Receipt;
typedef struct {
 _Atomic unsigned w,r,posted,taken,gaps,trim,readyFrames,callbacks,packet;
 int16_t pcm[CAP][2],last[2],anchor[2];
 unsigned mark[CAP],lastSeq,hasSeq;
 uint8_t seam[CAP];
 unsigned low,span,steady,minGoal,prevBlock,used;
 int adjust;
 Receipt done[DONE];
 unsigned guard,rate,goal,limit,fade,remaining,playing,idle;
} Playout;
static void configure(Playout *p,unsigned rate,unsigned burst){
 p->rate=rate;p->fade=rate/1000;
 p->goal=(rate*5+999)/1000;
 if(p->goal<burst)p->goal=burst;
 p->limit=rate*12/1000;
 // Large, non-interactive outputs may ask for several callbacks together.
 if(burst>rate/100){
  p->goal=burst*3;
  p->limit=burst*5;
  if(p->goal>5000)p->goal=5000;
  if(p->limit>6144)p->limit=6144;
 }
 if(p->limit<p->goal)p->limit=p->goal;
 p->low=CAP;p->minGoal=p->goal;atomic_store(&p->readyFrames,p->goal);
}
static int pushPacket(Playout *p,const int16_t *pcm,unsigned n,unsigned id,unsigned seq){
 unsigned w=atomic_load_explicit(&p->w,memory_order_relaxed);
 unsigned r=atomic_load_explicit(&p->r,memory_order_acquire);
 if(!n||n>240||w-r>CAP-n)return 0;
 for(unsigned i=0;i<n;i++){
  unsigned k=(w+i)&MASK;
  p->pcm[k][0]=pcm[i*2];p->pcm[k][1]=pcm[i*2+1];
  p->mark[k]=i?0:id;
  p->seam[k]=!i&&p->hasSeq&&seq!=p->lastSeq+1u;
 }
 p->hasSeq=1;p->lastSeq=seq;
 atomic_store_explicit(&p->packet,n,memory_order_relaxed);
 atomic_store_explicit(&p->w,w+n,memory_order_release);return 1;
}
static inline int enqueue(Playout *p,const int16_t *pcm,unsigned n,unsigned id){
 return pushPacket(p,pcm,n,id,id);
}
static void ramp(Playout *p){
 p->remaining=p->fade;
 for(int c=0;c<2;c++)p->anchor[c]=p->last[c];
}
// One consumer, no allocations, JNI, waits, logs or shared mutexes.
static void pull(Playout *p,int16_t *out,unsigned n,int64_t now,int64_t frame){
 unsigned r=atomic_load_explicit(&p->r,memory_order_relaxed);
 unsigned w=atomic_load_explicit(&p->w,memory_order_acquire);
 unsigned avail=w-r;
 unsigned packet=atomic_load_explicit(&p->packet,memory_order_relaxed);
 unsigned safe=n+packet+p->rate/1000;
 if(safe<n+p->rate/200)safe=n+p->rate/200;
 if(p->prevBlock!=n){
  p->prevBlock=n;p->low=CAP;p->span=p->used=0;p->adjust=0;
 }
 // Observe the lowest fill over a full second, not momentary packet bursts.
 if(p->playing){
  if(avail<p->low)p->low=avail;
  p->span+=n;p->steady+=n;
  if(p->span>=p->rate){
   unsigned unit=n,b=packet;while(b){unsigned rem=unit%b;unit=b;b=rem;}
   unsigned floor=n+unit+p->rate/1000;
   if(n>=p->rate/200)floor+=p->rate/1000;
   if(n>p->rate/100)floor=n+n/2;
   unsigned target=p->goal>safe?p->goal:safe;
   unsigned high=target+n+p->rate/500;
   if(p->low<floor+p->rate/500)p->guard=8;else if(p->guard)p->guard--;
   if(!p->guard&&p->steady>p->rate*6&&p->goal>p->minGoal&&p->low>floor+p->rate/500){
    p->goal-=p->rate/1000;
    if(p->goal<p->minGoal)p->goal=p->minGoal;
    p->steady=0;
    atomic_store(&p->readyFrames,p->goal>safe?p->goal:safe);
   }
   p->adjust=p->low<floor?-1:(!p->guard&&p->low>high?1:0);
   p->span=0;p->low=CAP;
  }
 }
 unsigned goal=p->goal<safe?safe:p->goal;
 if(!p->playing)atomic_store(&p->readyFrames,goal);
 if(avail>goal+n+p->rate*12/1000+(n>p->rate/100?n*2:0)){
  unsigned skip=avail-goal;
  atomic_fetch_add(&p->trim,skip);r+=skip;avail-=skip;ramp(p);
 }
 if(p->playing && avail<n){
  atomic_fetch_add(&p->gaps,1);
  p->playing=0;p->adjust=0;p->low=CAP;p->span=p->used=p->steady=0;ramp(p);
  if(p->goal<safe)p->goal=safe;
  if(p->goal<p->limit){
   p->goal+=n>p->rate/100?n:p->rate/250;
   if(p->goal>p->limit)p->goal=p->limit;
   atomic_store(&p->readyFrames,p->goal>safe?p->goal:safe);
  }
 }
 if(!p->playing && avail<goal){
  if(avail)p->idle+=n;else p->idle=0;
  if(p->idle>p->rate/40+goal && avail){
   atomic_fetch_add(&p->trim,avail);r+=avail;avail=0;p->idle=0;
  }
 }
 if(!p->playing && avail>=goal && avail>=p->goal){
  p->idle=0;
  p->playing=1;ramp(p);
 }
 // Correct clock drift by at most one sample per 20 ms; blend both channels together.
 int step=0;
 if(p->playing&&p->adjust&&n>=16&&!p->remaining){
  p->used+=n;
  if(p->used>=p->rate/50 && (p->adjust<0||avail>n)){
   step=p->adjust;p->used=0;
  }
 }
 unsigned posted=atomic_load_explicit(&p->posted,memory_order_relaxed);
 unsigned taken=atomic_load_explicit(&p->taken,memory_order_acquire);
 for(unsigned i=0;i<n;i++){
  unsigned k=r&MASK;
  if(p->playing && p->seam[k])ramp(p);
  if(p->playing && p->mark[k] && posted-taken<DONE){
   p->done[posted++&(DONE-1)]=(Receipt){p->mark[k],now,frame+i};
  }
  for(int c=0;c<2;c++){
   int v=p->playing?p->pcm[k][c]:0;
   if(step&&i){
    int next=p->pcm[(r+step)&MASK][c];
    v=(v*(int)(n-1-i)+next*(int)i)/(int)(n-1);
   }
   if(p->remaining)v=(v*(int)(p->fade-p->remaining)+p->anchor[c]*(int)p->remaining)/(int)p->fade;
   out[2*i+c]=p->last[c]=(int16_t)v;
  }
  if(p->remaining)p->remaining--;
  if(p->playing)r++;
 }
 if(step)r+=step;
 atomic_store_explicit(&p->posted,posted,memory_order_release);
 atomic_store_explicit(&p->r,r,memory_order_release);
 atomic_fetch_add(&p->callbacks,1);
}
