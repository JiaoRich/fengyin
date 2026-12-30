#include <aaudio/AAudio.h>
#include <jni.h>
#include <time.h>
#include <stdint.h>
#define METHOD(x) Java_cn_fengyin_lanpilot9_Session_##x
#define STREAM AAudioStream *s=(AAudioStream *)(intptr_t)ptr
JNIEXPORT jlong JNICALL METHOD(openNative)(JNIEnv* env,jclass cls,jint rate,jint bursts,jintArray info){
 for(int pass=0;pass<2;pass++){
  AAudioStreamBuilder* b=NULL;
  AAudioStream* s=NULL;
  if(AAudio_createStreamBuilder(&b)!=AAUDIO_OK)return 0;
  AAudioStreamBuilder_setDirection(b,AAUDIO_DIRECTION_OUTPUT);
  AAudioStreamBuilder_setUsage(b,AAUDIO_USAGE_GAME);
  AAudioStreamBuilder_setContentType(b,AAUDIO_CONTENT_TYPE_MUSIC);
  AAudioStreamBuilder_setPerformanceMode(b,AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
  AAudioStreamBuilder_setSharingMode(b,pass?AAUDIO_SHARING_MODE_SHARED:AAUDIO_SHARING_MODE_EXCLUSIVE);
  AAudioStreamBuilder_setFormat(b,AAUDIO_FORMAT_PCM_I16);
  AAudioStreamBuilder_setSampleRate(b,rate);
  AAudioStreamBuilder_setChannelCount(b,2);
  aaudio_result_t r=AAudioStreamBuilder_openStream(b,&s);
  AAudioStreamBuilder_delete(b);
  if(r!=AAUDIO_OK)continue;
  int burst=AAudioStream_getFramesPerBurst(s);
  int frames=AAudioStream_setBufferSizeInFrames(s,bursts*burst);
  if(frames<=0||AAudioStream_getSampleRate(s)!=rate||AAudioStream_requestStart(s)!=AAUDIO_OK){
   AAudioStream_close(s);continue;
  }
  jint out[4]={frames,burst,AAudioStream_getSharingMode(s)==AAUDIO_SHARING_MODE_EXCLUSIVE,AAudioStream_getPerformanceMode(s)==AAUDIO_PERFORMANCE_MODE_LOW_LATENCY};
  (*env)->SetIntArrayRegion(env,info,0,4,out);
  return (jlong)(intptr_t)s;
 }
 return 0;
}
JNIEXPORT jint JNICALL METHOD(writeNative)(JNIEnv* env,jclass cls,jlong ptr,jbyteArray data,jint frames,jlongArray result){
 STREAM;
 int16_t pcm[480];
 if(frames<1||frames>240)return -1;
 (*env)->GetByteArrayRegion(env,data,16,frames*4,(jbyte*)pcm);
 int64_t start=AAudioStream_getFramesWritten(s);
 int sent=0;
 while(sent<frames){
  int n=AAudioStream_write(s,pcm+2*sent,frames-sent,50000000);
  if(n<=0)return -1;
  sent+=n;
 }
 int64_t pos=0,t=0,expected=0;
 if(AAudioStream_getTimestamp(s,CLOCK_MONOTONIC,&pos,&t)==AAUDIO_OK && pos>=0 && t>0 && start>=0)
  expected=t+(start-pos)*1000000000LL/AAudioStream_getSampleRate(s);
 jlong report[2]={expected,AAudioStream_getXRunCount(s)};
 (*env)->SetLongArrayRegion(env,result,0,2,report);
 return sent;
}
JNIEXPORT void JNICALL METHOD(closeNative)(JNIEnv* env,jclass cls,jlong ptr){
 STREAM;AAudioStream_requestStop(s);AAudioStream_close(s);
}

JNIEXPORT jint JNICALL METHOD(growNative)(JNIEnv* env,jclass cls,jlong ptr,jint current){
 STREAM;
 int burst=AAudioStream_getFramesPerBurst(s);
 return burst>0 && current<3*burst ? AAudioStream_setBufferSizeInFrames(s,current+burst) : -1;
}
#include <stdlib.h>
#include "Playout.h"
typedef struct { Playout q; AAudioStream *stream; } Output;
static aaudio_data_callback_result_t onAudio(AAudioStream *s,void *user,void *buf,int32_t n){
 struct timespec ts;clock_gettime(CLOCK_MONOTONIC,&ts);
 pull(&((Output*)user)->q,buf,n,ts.tv_sec*1000000000LL+ts.tv_nsec,AAudioStream_getFramesWritten(s));
 return AAUDIO_CALLBACK_RESULT_CONTINUE;
}
JNIEXPORT jlong JNICALL METHOD(openPull)(JNIEnv* e,jclass cls,jint rate,jintArray info){
 for(int pass=0;pass<2;pass++){
  AAudioStreamBuilder *b=NULL;
  if(AAudio_createStreamBuilder(&b)!=AAUDIO_OK)return 0;
  Output *o=calloc(1,sizeof(Output));
  if(!o){AAudioStreamBuilder_delete(b);return 0;}
  AAudioStreamBuilder_setDirection(b,AAUDIO_DIRECTION_OUTPUT);
  AAudioStreamBuilder_setUsage(b,AAUDIO_USAGE_GAME);
  AAudioStreamBuilder_setContentType(b,AAUDIO_CONTENT_TYPE_MUSIC);
  AAudioStreamBuilder_setPerformanceMode(b,AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
  AAudioStreamBuilder_setSharingMode(b,pass?AAUDIO_SHARING_MODE_SHARED:AAUDIO_SHARING_MODE_EXCLUSIVE);
  AAudioStreamBuilder_setFormat(b,AAUDIO_FORMAT_PCM_I16);
  AAudioStreamBuilder_setSampleRate(b,rate);
  AAudioStreamBuilder_setChannelCount(b,2);
  AAudioStreamBuilder_setDataCallback(b,onAudio,o);
  aaudio_result_t result=AAudioStreamBuilder_openStream(b,&o->stream);
  AAudioStreamBuilder_delete(b);
  if(result!=AAUDIO_OK){free(o);continue;}
  AAudioStream *s=o->stream;
  int burst=AAudioStream_getFramesPerBurst(s);
  int frames=AAudioStream_setBufferSizeInFrames(s,2*burst);
  if(burst<=0||burst>2048||frames<=0||AAudioStream_getSampleRate(s)!=rate||
     AAudioStream_getChannelCount(s)!=2||AAudioStream_getFormat(s)!=AAUDIO_FORMAT_PCM_I16){
   AAudioStream_close(s);free(o);continue;
  }
  configure(&o->q,rate,burst);
  if(AAudioStream_requestStart(s)!=AAUDIO_OK){AAudioStream_close(s);free(o);continue;}
  jint a[4]={frames,burst,AAudioStream_getSharingMode(s)==AAUDIO_SHARING_MODE_EXCLUSIVE,AAudioStream_getPerformanceMode(s)==AAUDIO_PERFORMANCE_MODE_LOW_LATENCY};
  (*e)->SetIntArrayRegion(e,info,0,4,a);return (jlong)(intptr_t)o;
 }
 return 0;
}
JNIEXPORT void JNICALL METHOD(closePull)(JNIEnv* e,jclass cls,jlong ptr){
 Output *o=(Output*)(intptr_t)ptr;
 AAudioStream_requestStop(o->stream);AAudioStream_close(o->stream);free(o);
}
JNIEXPORT jint JNICALL METHOD(feedPull)(JNIEnv* e,jclass cls,jlong ptr,jbyteArray b,jint n,jint id,jlongArray stats){
 Output *o=(Output*)(intptr_t)ptr;Playout *p=&o->q;
 AAudioStream *s=o->stream;
 if(AAudioStream_getState(s)==AAUDIO_STREAM_STATE_DISCONNECTED||n<=0||n>240)return -1;
 int16_t pcm[480];(*e)->GetByteArrayRegion(e,b,16,n*4,(jbyte*)pcm);
 uint8_t seq[4];(*e)->GetByteArrayRegion(e,b,12,4,(jbyte*)seq);
 int ok=pushPacket(p,pcm,n,(unsigned)id,seq[0]|((unsigned)seq[1]<<8)|((unsigned)seq[2]<<16)|((unsigned)seq[3]<<24));
 int64_t pos=0,t=0;
 int valid=AAudioStream_getTimestamp(s,CLOCK_MONOTONIC,&pos,&t)==AAUDIO_OK&&pos>=0&&t>0;
 jlong report[6+3*32]={AAudioStream_getXRunCount(s),atomic_load(&p->gaps),atomic_load(&p->trim),atomic_load(&p->readyFrames),atomic_load(&p->callbacks),0};
 unsigned i=atomic_load_explicit(&p->taken,memory_order_relaxed);
 unsigned end=atomic_load_explicit(&p->posted,memory_order_acquire);
 int k=6;
 while(i!=end&&k<102){
  Receipt a=p->done[i++&(DONE-1)];
  report[k++]=a.id;report[k++]=a.at;
  report[k++]=valid?t+(a.frame-pos)*1000000000LL/p->rate:0;
  report[5]++;
 }
 atomic_store_explicit(&p->taken,i,memory_order_release);
 (*e)->SetLongArrayRegion(e,stats,0,k,report);return ok;
}
