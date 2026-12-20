#include "../native/ScreenCapture/CompatibilityPixels.h"
#include <array>
#include <cmath>
#include <utility>
using namespace fengyin::screen;
void require(bool ok){if(!ok)throw std::runtime_error("Screen capture policy regression");}
int main(){
    for(auto [w,h]:{std::pair{1920,1080},std::pair{3840,2160},std::pair{1366,768},std::pair{1080,1920}}){
        const auto s=canvas(w,h);
        require(s.width<=1920 && s.height<=1080 && s.width<=w && s.height<=h);
        require(s.width%2==0 && s.height%2==0);
        require(std::abs(double(s.width)/s.height-double(w)/h)<.005);
    }
    bool rejected=false;try{canvas(0,1080);}catch(const std::invalid_argument&){rejected=true;}require(rejected);
    FrameHealth health;
    for(int n=0;n<900;++n)health.observe(n*second/fps);
    require(health.frames==900 && health.late==0);
    rejected=false;try{health.observe(health.previous);}catch(const std::runtime_error&){rejected=true;}require(rejected);
    health.observe(health.previous+second);require(health.degraded());
    FrameHealth jitter;std::int64_t t=0;
    for(int n=0;n<600;++n){jitter.observe(t);t+=(n%20==0?second/10:second/fps);}
    require(jitter.degraded() && jitter.frames==600); // Preserve a usable recording.
    const std::int64_t origin=123456789;
    for(int n=0;n<900;++n){
        const auto now=origin+n*second/fps+10000; // 1 ms jitter must not accumulate.
        const auto deadline=nextFrameDeadline(origin,now);
        require(deadline==origin+(n+1)*second/fps && deadline>now);
    }
    require(nextFrameDeadline(origin,origin+second+1234)==origin+31*second/fps);
    const auto compatible=canvas(3840,2160,1280,720);
    require(compatible.width==1280 && compatible.height==720);
    FrameHealth compatibilityHealth{compatibilityFps};
    for(int n=0;n<400;++n) {
        const auto now=origin+n*second/compatibilityFps;
        compatibilityHealth.observe(now-origin);
        require(nextFrameDeadline(origin,now+10000,compatibilityFps)==now+second/compatibilityFps);
    }
    require(compatibilityHealth.frames==400 && compatibilityHealth.late==0);
    const std::array<std::uint32_t,8> gray{
        0xffffffff,0xffffffff,0xff000000,0xff000000,
        0xffffffff,0xffffffff,0xff000000,0xff000000
    };
    std::array<std::uint8_t,12> nv12{};
    compatibilityNv12(gray.data(),nv12.data(),{4,2});
    require(nv12==std::array<std::uint8_t,12>{235,235,16,16,235,235,16,16,128,128,128,128});
    const std::array<std::uint32_t,8> colors{
        0xffff0000,0xffff0000,0xff0000ff,0xff0000ff,
        0xffff0000,0xffff0000,0xff0000ff,0xff0000ff
    };
    compatibilityNv12(colors.data(),nv12.data(),{4,2});
    require(nv12[8]<128 && nv12[9]>230 && nv12[10]>230 && nv12[11]<128);

    const auto trim=second/5, requested=10*second;
    const auto range=alignedAudioRange(trim,requested);
    require(range.first==9600 && range.count==480000 && range.end()==489600);
    for(const auto missing:{1,240,2400}) {
        const auto shorter=coveredRecordingDuration(trim,requested,range.end()-missing);
        require(shorter<requested && alignedAudioRange(trim,shorter).end()==range.end()-missing);
    }
    require(coveredRecordingDuration(trim,requested,range.end())==requested);
    require(coveredRecordingDuration(trim,requested,range.end()+480)==requested);
    rejected=false;
    try{coveredRecordingDuration(trim,requested,range.first);}catch(const std::runtime_error&){rejected=true;}
    require(rejected);
}
