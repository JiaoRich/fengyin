#pragma once
#include <algorithm>
#include <cstdint>
#include <stdexcept>

namespace fengyin::screen {
constexpr int fps=30, bitrate=10000000, audioRate=48000, audioChannels=2;
constexpr int compatibilityFps=20, compatibilityBitrate=3000000;
constexpr std::int64_t second=10000000;
struct AudioSampleRange {
    std::int64_t first, count;
    std::int64_t end() const { return first + count; }
};
inline AudioSampleRange alignedAudioRange(std::int64_t trim, std::int64_t duration) {
    if(trim<0 || trim>864000000000LL || duration<=0 || duration>216000000000LL)
        throw std::runtime_error("Invalid audio/video alignment");
    return {(trim*audioRate+second/2)/second, duration*audioRate/second};
}
inline std::int64_t coveredRecordingDuration(std::int64_t trim, std::int64_t duration,
                                             std::int64_t recordedFrames) {
    const auto range=alignedAudioRange(trim,duration);
    const auto available=recordedFrames-range.first;
    if(available<=0 || range.count<=0)throw std::runtime_error("No audio covers the start of the recording");
    if(available>=range.count)return duration;
    // Use the first timestamp that maps back to exactly this many samples.
    return (available*second+audioRate-1)/audioRate;
}
struct Size { int width,height; };
inline Size canvas(int w,int h,int maxWidth=1920,int maxHeight=1080) {
    if(w<2||h<2)throw std::invalid_argument("Invalid display dimensions");
    const double scale=std::min({1.0,double(maxWidth)/w,double(maxHeight)/h});
    return {std::max(2,int(w*scale)/2*2),std::max(2,int(h*scale)/2*2)};
}
// Absolute pacing avoids accumulating scheduler jitter. Skip expired slots,
// rather than burst-encoding old frames and competing with live audio.
inline std::int64_t nextFrameDeadline(std::int64_t origin,std::int64_t now,int rate=fps) {
    auto slot=(now-origin)*rate/second+1;
    if(origin+slot*second/rate<=now)++slot;
    return origin+slot*second/rate;
}
// Submission timestamps measure delivered pacing, not Windows capture latency.
struct FrameHealth {
    explicit FrameHealth(int frameRate=fps):rate(frameRate){}
    const int rate;
    std::int64_t previous=-1;
    std::uint64_t frames=0,late=0,maxGap=0;
    void observe(std::int64_t time) {
        if(time<0 || (previous>=0 && time<=previous))throw std::runtime_error("Non-monotonic video timestamp");
        if(previous>=0) {
            const auto gap=static_cast<std::uint64_t>(time-previous);
            maxGap=std::max(maxGap,gap);
            if(gap>std::uint64_t(second/rate*3/2))++late;
        }
        previous=time;++frames;
    }
    bool degraded() const {return maxGap>second/5 || (frames>=300 && late*100>frames);}
};
}
