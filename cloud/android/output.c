#include <aaudio/AAudio.h>
#include <jni.h>
#include <time.h>
#include <stdint.h>
#define METHOD(x) Java_cn_fengyin_lanpilot7_Session_##x
#define STREAM AAudioStream *s=(AAudioStream *)(intptr_t)ptr
JNIEXPORT jlong JNICALL METHOD(openNative)(JNIEnv* env,jclass cls,jint rate,jint requested,jintArray info){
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
  int frames=AAudioStream_setBufferSizeInFrames(s,requested>0?requested:2*burst);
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
