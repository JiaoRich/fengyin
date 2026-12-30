#include "Playout.h"
#include <stdio.h>
#include <assert.h>
#include <stdlib.h>
static void drift(int ppm,unsigned rate,unsigned n){
 Playout p={0};configure(&p,rate,n);
 int16_t pcm[256]={0},out[2048];
 int64_t sent=0;
 for(int64_t t=0;t<rate*1800;t+=n){
  while((sent+128+((sent/128*17)%48)+(sent/128%341==58?rate/250:0))*1000000<=t*(1000000+ppm)){
   sent+=128;assert(enqueue(&p,pcm,128,sent/128));
  }
  pull(&p,out,n,t,t);
  p.taken=p.posted;
 }
 printf("%dppm %u/%u: gaps %u trim %u tail %u\n",ppm,rate,n,(unsigned)p.gaps,(unsigned)p.trim,p.w-p.r);
 assert(!p.gaps&&!p.trim);
 
}
int main(){
 for(int i=0;i<2;i++)for(int j=0;j<5;j++)for(int k=0;k<2;k++)
  drift(i?250:-250,k?48000:44100,(unsigned[]){64,96,128,192,240}[j]);
}
