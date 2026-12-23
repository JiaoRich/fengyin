#include "VideoCapture.h"
#include "TimedAudio.h"
#include "OfflineMux.h"
#include "ExportWave.h"
#include "../Source/RecordingLimits.h"
#include <fstream>
#include <iostream>
#include <vector>
#include <cmath>
using namespace fengyin::screen;

static void status(const std::filesystem::path& folder,const std::string& value){
    const auto temporary=folder/L"state.tmp",target=folder/L"state.txt";
    {std::ofstream out(temporary);out<<value;out.flush();if(!out)throw std::runtime_error("Cannot write session state");}
    if(!MoveFileExW(temporary.c_str(),target.c_str(),MOVEFILE_REPLACE_EXISTING))throw std::runtime_error("Cannot publish session state");
}
static ComPtr<ID3D11Texture2D> pattern(GpuVideo& gpu,int w,int h){
    std::vector<std::uint32_t> pixels(std::size_t(w)*h);
    for(int y=0;y<h;++y)std::fill_n(pixels.data()+std::size_t(y)*w,w,y<h/2?0xffff0000:0xff0000ff);
    D3D11_TEXTURE2D_DESC d{};d.Width=w;d.Height=h;d.MipLevels=1;d.ArraySize=1;
    d.Format=DXGI_FORMAT_B8G8R8A8_UNORM;d.SampleDesc.Count=1;d.BindFlags=D3D11_BIND_RENDER_TARGET|D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA data{pixels.data(),UINT(w*4),0};ComPtr<ID3D11Texture2D> texture;
    checked(gpu.getDevice()->CreateTexture2D(&d,&data,&texture));return texture;
}
static void record(HWND hwnd,const std::filesystem::path& folder,HANDLE parent,int maxSeconds,bool armed){
    if(!IsWindow(hwnd))throw std::runtime_error("FengYin window is unavailable");
    const auto monitor=MonitorFromWindow(hwnd,MONITOR_DEFAULTTONEAREST);MONITORINFO info{};info.cbSize=sizeof(info);
    if(!GetMonitorInfoW(monitor,&info))throw std::runtime_error("Cannot find target monitor");
    // Both backends record the physical or virtual monitor containing the window.
    const auto cancelled=[&]{return std::filesystem::exists(folder/L"stop")||WaitForSingleObject(parent,0)!=WAIT_TIMEOUT;};
    status(folder,"starting");
    std::int64_t heldStamp=0;
    const auto videoPath=folder/L"video.partial.mp4";
    auto video=prepareVideo(monitor,info.rcMonitor,videoPath,cancelled,heldStamp);
    if(!video){status(folder,"cancelled");return;}
    const auto startCompatibilityAfterFailure=[&](const std::string& error){
        auto failures=video->hardwareFailures+video->adapterName+": "+error;
        // No submitted frame yet. Drop only this session's empty video and
        // leave the timestamped audio running for the eventual alignment.
        video.reset();
        std::filesystem::remove(videoPath);
        video=prepareCompatibility(info.rcMonitor,videoPath,std::move(failures));
        heldStamp=qpc();
    };

    auto audio=std::make_unique<TimedAudio>();audio->start(folder/L"audio.wav");
    auto deadline=qpc()+5*second;
    while(!audio->firstQpc()){
        if(cancelled()){audio->stop();status(folder,"cancelled");return;}
        audio->checkError();
        if(qpc()>deadline)throw std::runtime_error("No timestamped speaker samples");
        Sleep(5);
    }
    std::int64_t beginQpc=0;
    if(armed){
        // Preview already has a usable frame. Keep it fresh without encoding
        // the announcement or performing compatibility readbacks during it.
        status(folder,"ready");const auto limit=GetTickCount64()+30000;
        while(!std::filesystem::exists(folder/L"begin")){
            audio->checkError();
            if(cancelled()){video->stopFrames();audio->stop();video->close();status(folder,"cancelled");return;}
            if(video->isHardware()){
                try {if(const auto frame=video->nextFrame())heldStamp=*frame;}
                catch(const winrt::hresult_error& error){startCompatibilityAfterFailure(winrt::to_string(error.message()));}
                catch(const std::exception& error){startCompatibilityAfterFailure(error.what());}
            }
            if(GetTickCount64()>limit)throw std::runtime_error("Recording preparation timed out");
            Sleep(5);
        }
        beginQpc=qpc();
    }
    std::int64_t origin=0,lastFrame=0,next=0;auto checkAt=GetTickCount64()+1000;
    std::int64_t maxNewFrameAge=0;
    std::uint64_t reusedFrames=0;
    std::int64_t maxAcquire=0,maxSubmit=0;
    const auto writeMetrics=[&]{
        std::ofstream report(folder/L"metrics.txt");
        report<<"backend="<<(video->isHardware()?"hardware":"compatibility")
              <<"\nadapter="<<video->adapterName<<"\nframeRate="<<video->frameRate()
              <<"\nhardwareAttempts="<<video->hardwareFailures
              <<"\nencoder="<<video->encoder()<<"\nframes="<<video->health().frames<<"\nlateIntervals="<<video->health().late
              <<"\nmaxFrameGap100ns="<<video->health().maxGap<<"\nreusedSurfaceFrames="<<reusedFrames
              <<"\nmaxNewFrameAge100ns="<<maxNewFrameAge<<"\nmaxAcquire100ns="<<maxAcquire
              <<"\nmaxSubmit100ns="<<maxSubmit<<"\nqualityWarning="<<video->health().degraded()
              <<"\nvideoFirstQpc="<<origin<<"\naudioFirstQpc="<<audio->firstQpc()
              <<"\naudioEndQpc="<<audio->endQpc()<<"\naudioFrames="<<audio->frames()
              <<"\naudioInterrupted="<<(audio->hasFailed() || audio->lostAudioAfter(origin))
              <<"\naudioClockDelta100ns="<<audio->endQpc()-audio->firstQpc()-std::int64_t(audio->frames())*second/audioRate
              <<"\n";
        report.flush();if(!report)throw std::runtime_error("Cannot save session metrics");
    };
    ULONGLONG nextStopCheck=0;bool requestedStop=false;
    const auto stop=[&]{
        const auto tick=GetTickCount64();
        if(tick>=nextStopCheck){nextStopCheck=tick+50;requestedStop=std::filesystem::exists(folder/L"stop")||WaitForSingleObject(parent,0)!=WAIT_TIMEOUT;}
        return requestedStop||(origin&&fengyin::recordingLimitReached(qpc()-origin,maxSeconds));
    };
    status(folder,"starting");
    try{
        while(!stop()){
            if(audio->hasFailed()) {
                if(!origin)audio->checkError();
                break; // Finish the usable capture if the output device drops out.
            }
            if(origin && qpc()<next){Sleep(1);continue;}
            std::int64_t time=0,submitted=0;
            try{
                const auto acquireStarted=qpc();
                const auto frame=video->nextFrame();
                const auto now=qpc();
                maxAcquire=std::max(maxAcquire,now-acquireStarted);
                // WGC only updates on desktop changes. Reuse its last
                // surface at the common pacing rate when the screen is still.
                if(frame){
                    heldStamp=*frame;
                    maxNewFrameAge=std::max(maxNewFrameAge,now-heldStamp);
                }else ++reusedFrames;
                time=origin?now:std::max({heldStamp,beginQpc,audio->firstQpc()});
                const auto submitStarted=qpc();
                video->submit(origin?time-origin:0);
                submitted=qpc();
                maxSubmit=std::max(maxSubmit,submitted-submitStarted);
            }catch(const winrt::hresult_error& error){
                if(origin||!video->isHardware())throw;
                startCompatibilityAfterFailure(winrt::to_string(error.message()));
                continue;
            }catch(const std::exception& error){
                if(origin||!video->isHardware())throw;
                startCompatibilityAfterFailure(error.what());
                continue;
            }
            if(!origin){origin=time;status(folder,"recording");}
            lastFrame=time;next=nextFrameDeadline(origin,submitted,video->frameRate());
            // WriteSample is documented to throttle/block its calling thread.
            // Time spent submitting a successful frame is not evidence that
            // WGC stopped. Pacing degradation is measured in FrameHealth and
            // reported on save; do not discard the recording for one slow call.
            if(GetTickCount64()>checkAt){MONITORINFO current{};current.cbSize=sizeof(current);
                if(!GetMonitorInfoW(monitor,&current)||!EqualRect(&info.rcMonitor,&current.rcMonitor))throw std::runtime_error("Display changed; recording stopped");
                if(std::filesystem::space(folder).available<256ULL*1024*1024)throw std::runtime_error("Low disk space; partial files retained");
                checkAt=GetTickCount64()+1000;
            }
        }
        video->stopFrames();
        if(!origin)throw std::runtime_error("Recording cancelled before first frame");
        const auto end=std::min(lastFrame+second/video->frameRate(),origin+std::int64_t(maxSeconds)*second),waitUntil=qpc()+second;
        const auto duration=end-origin,trim=origin-audio->firstQpc();
        const auto audioRange=alignedAudioRange(trim,duration);
        // Wait for the same samples that the mux will use after removing pre-roll.
        while(audio->frames()<std::uint64_t(audioRange.end())&&!audio->hasFailed()&&qpc()<waitUntil)Sleep(3);
        audio->stop();video->close();
        writeMetrics();
        std::ofstream alignment(folder/L"alignment.txt");alignment<<trim<<" "<<duration<<"\n";
        alignment.flush();if(!alignment)throw std::runtime_error("Cannot save alignment");
        status(folder,"captured; run --mux-session after returning to idle");
    }catch(...){
        // Cleanup must not replace the original capture/encoder error.
        try{audio->stop();}catch(...){}
        if(video){
            try{video->stopFrames();}catch(...){}
            try{video->close();}catch(...){}
            try{writeMetrics();}catch(...){}
        }
        throw;
    }
}
int wmain(int argc,wchar_t** argv){
    std::filesystem::path folder;
    try{
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        struct MediaRuntime{
            MediaRuntime(){winrt::init_apartment(winrt::apartment_type::multi_threaded);
                const auto hr=MFStartup(MF_VERSION);if(FAILED(hr)){winrt::uninit_apartment();checked(hr);}}
            ~MediaRuntime(){MFShutdown();winrt::uninit_apartment();}
        } runtime;
        if(argc==2&&std::wstring(argv[1])==L"--surface-buffer-selftest"){
            ComPtr<ID3D11Device> device;ComPtr<ID3D11DeviceContext> context;
            auto hr=D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                nullptr,0,D3D11_SDK_VERSION,&device,nullptr,&context);
            if(FAILED(hr))hr=D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_WARP,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                nullptr,0,D3D11_SDK_VERSION,&device,nullptr,&context);
            checked(hr);D3D11_TEXTURE2D_DESC desc{};desc.Width=64;desc.Height=64;desc.MipLevels=1;desc.ArraySize=1;
            desc.Format=DXGI_FORMAT_B8G8R8A8_UNORM;desc.SampleDesc.Count=1;desc.BindFlags=D3D11_BIND_RENDER_TARGET;
            ComPtr<ID3D11Texture2D> texture;checked(device->CreateTexture2D(&desc,nullptr,&texture));
            auto buffer=GpuVideo::surfaceBuffer(texture.Get());DWORD length=0;checked(buffer->GetCurrentLength(&length));
            if(length!=64*64*4)throw std::runtime_error("DXGI sample length contract failed");
            std::cout<<"DXGI surface sample length="<<length<<"; no CPU readback, not hardware encode acceptance\n";return 0;
        }
        if(argc==2&&std::wstring(argv[1])==L"--gpu-selftest"){
            GpuVideo gpu;gpu.initialise(1920,1080,true);auto texture=pattern(gpu,1920,1080);
            for(int i=0;i<120;++i)gpu.convert(texture.Get(),i%4);
            std::cout<<"GPU BGRA->NV12 conversion submitted; not hardware encoder acceptance\n";return 0;
        }
        if(argc==3&&std::wstring(argv[1])==L"--encode-selftest"){
            if(std::filesystem::exists(argv[2]))throw std::runtime_error("Output exists");
            GpuVideo gpu;gpu.initialise(1920,1080);gpu.open(argv[2]);auto texture=pattern(gpu,1920,1080);
            const auto start=GetTickCount64();
            for(int n=0;n<60;++n){while(GetTickCount64()-start<std::uint64_t(n*1000/30))Sleep(1);gpu.submit(texture.Get(),n*second/fps);}
            gpu.close();std::cout<<"Confirmed encoder: "<<gpu.encoder<<"\n";return 0;
        }
        if(argc==3&&std::wstring(argv[1])==L"--compatibility-selftest"){
            if(std::filesystem::exists(argv[2]))throw std::runtime_error("Output exists");
            const Size size{1280,720};
            std::vector<std::uint32_t> pixels(std::size_t(size.width)*size.height,0xffff0000);
            std::fill(pixels.begin()+pixels.size()/2,pixels.end(),0xff0000ff);
            CompatibilityVideo video;
            video.open(argv[2],size);
            for(int n=0;n<2*compatibilityFps;++n)video.submit(pixels.data(),n*second/compatibilityFps);
            video.close();
            return 0;
        }
        if(argc==7&&std::wstring(argv[1])==L"--mux-existing"){
            // CI/diagnostics only: independently generated fixtures, including
            // an explicit trim to exercise exact PCM sample alignment.
            const auto duration=std::stoll(argv[6]);
            mux(argv[2],argv[3],argv[4],std::stoll(argv[5]),duration,duration);return 0;
        }
        if(argc==3&&std::wstring(argv[1])==L"--mux-session"){
            folder=argv[2];std::ifstream alignment(folder/L"alignment.txt");std::int64_t trim=0,duration=0;
            if(!(alignment>>trim>>duration))throw std::runtime_error("Missing capture alignment");
            alignedAudioRange(trim,duration); // Reject invalid metadata even if the audio is unreadable.
            SetPriorityClass(GetCurrentProcess(),BELOW_NORMAL_PRIORITY_CLASS);
            status(folder,"finalizing");
            const auto video=folder/L"video.partial.mp4", source=folder/L"audio.wav";
            const auto output=folder/L"recording.mp4";
            std::int64_t covered=0;
            try{covered=coveredCaptureDuration(source,trim,duration);}
            catch(const std::exception& error){std::cerr<<"Capture WAV unavailable: "<<error.what()<<"\n";}
            if(!covered) {
                copyCapturedVideo(video,output);
                status(folder,"saved-video-only");
                return 0;
            }
            mux(video,source,output,trim,duration,covered);
            exportWave(source,folder/L"recording.wav",trim,covered);
            std::ifstream metrics(folder/L"metrics.txt");
            bool interrupted=false;
            for(std::string line;std::getline(metrics,line);)
                if(line=="audioInterrupted=1"){interrupted=true;break;}
            status(folder,interrupted || covered<duration?"saved-incomplete-audio":"saved");
            return 0;
        }
        if((argc!=5&&argc!=6&&argc!=7)||std::wstring(argv[1])!=L"--capture")throw std::runtime_error("Use --capture <HWND hex> <new session directory> <parent PID> [seconds] [--armed]");
        const bool armed=argc==7&&std::wstring(argv[6])==L"--armed";
        if(argc==7&&!armed)throw std::runtime_error("Unknown recording preparation mode");
        const int seconds=argc>=6?std::stoi(argv[5]):45;
        if(seconds<5||seconds>fengyin::recordingMaxSeconds)throw std::runtime_error("Capture duration must be between 5 and 1800 seconds");
        folder=argv[3];if(!std::filesystem::create_directory(folder)){
            for(const auto& entry:std::filesystem::directory_iterator(folder))
                if(entry.path().filename()!=L"fengyin-session-v2"||!entry.is_regular_file())throw std::runtime_error("Session directory must be new");
        }
        if(std::filesystem::space(folder).available<1024ULL*1024*1024)throw std::runtime_error("At least 1GB free space required");
        HANDLE parent=OpenProcess(SYNCHRONIZE,FALSE,DWORD(std::stoul(argv[4])));
        if(!parent)throw std::runtime_error("Parent process not found");
        struct Close{HANDLE h;~Close(){CloseHandle(h);}} handle{parent};
        SetPriorityClass(GetCurrentProcess(),BELOW_NORMAL_PRIORITY_CLASS);
        record(reinterpret_cast<HWND>(std::uintptr_t(std::stoull(argv[2],nullptr,16))),folder,parent,seconds,armed);
        return 0;
    }catch(const winrt::hresult_error& e){std::cerr<<winrt::to_string(e.message())<<" HRESULT="<<std::hex<<unsigned(e.code().value)<<"\n";
        if(!folder.empty()&&std::filesystem::exists(folder))try{status(folder,"failed: "+winrt::to_string(e.message()));}catch(...){}return 1;
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";
        if(!folder.empty()&&std::filesystem::exists(folder))try{status(folder,std::string("failed: ")+e.what());}catch(...){}return 1;
    }
}
