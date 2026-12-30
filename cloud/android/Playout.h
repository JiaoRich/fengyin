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
 unsigned mark[CAP];
 Receipt done[DONE];
 unsigned rate,goal,limit,fade,remaining,playing,idle;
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
 atomic_store(&p->readyFrames,p->goal);
}
static int enqueue(Playout *p,const int16_t *pcm,unsigned n,unsigned id){
 unsigned w=atomic_load_explicit(&p->w,memory_order_relaxed);
 unsigned r=atomic_load_explicit(&p->r,memory_order_acquire);
 if(!n||n>240||w-r>CAP-n)return 0;
 for(unsigned i=0;i<n;i++){
  unsigned k=(w+i)&MASK;
  p->pcm[k][0]=pcm[i*2];p->pcm[k][1]=pcm[i*2+1];
  p->mark[k]=i?0:id;
 }
 atomic_store_explicit(&p->packet,n,memory_order_relaxed);
 atomic_store_explicit(&p->w,w+n,memory_order_release);return 1;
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
 unsigned safe=n+atomic_load_explicit(&p->packet,memory_order_relaxed)+p->rate/1000;
 unsigned goal=p->goal<safe?safe:p->goal;
 if(!p->playing)atomic_store(&p->readyFrames,goal);
 if(avail>goal+n+p->rate*8/1000){
  unsigned skip=avail-goal;
  atomic_fetch_add(&p->trim,skip);r+=skip;avail-=skip;ramp(p);
 }
 if(p->playing && avail<n){
  atomic_fetch_add(&p->gaps,1);
  p->playing=0;ramp(p);
  if(p->goal<safe)p->goal=safe;
  if(p->goal<p->limit){
   p->goal+=n>p->rate/100?n:p->rate/500;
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
 unsigned posted=atomic_load_explicit(&p->posted,memory_order_relaxed);
 unsigned taken=atomic_load_explicit(&p->taken,memory_order_acquire);
 for(unsigned i=0;i<n;i++){
  unsigned k=r&MASK;
  if(p->playing && p->mark[k] && posted-taken<DONE){
   p->done[posted++&(DONE-1)]=(Receipt){p->mark[k],now,frame+i};
  }
  for(int c=0;c<2;c++){
   int v=p->playing?p->pcm[k][c]:0;
   if(p->remaining)v=(v*(int)(p->fade-p->remaining)+p->anchor[c]*(int)p->remaining)/(int)p->fade;
   out[2*i+c]=p->last[c]=(int16_t)v;
  }
  if(p->remaining)p->remaining--;
  if(p->playing)r++;
 }
 atomic_store_explicit(&p->posted,posted,memory_order_release);
 atomic_store_explicit(&p->r,r,memory_order_release);
 atomic_fetch_add(&p->callbacks,1);
}
