#pragma once
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <avrt.h>
#include <array>
#include <atomic>
#include <cstring>
#include <filesystem>
#include <future>
#include <mutex>
#include <thread>
#include <vector>
#include "GpuVideo.h"
#include "../ScreenRecorder/PcmWaveWriter.h"
#include "PcmFrameQueue.h"
#include "LoopbackTimeline.h"

namespace fengyin::screen {
// Screen-capture helper only: independent of the audio-only WAV recorder.
// Endpoint QPC comes from GetBuffer, not callback-arrival time. The same 48k,
// stereo, s16 format as the current verified release recorder is retained.
class TimedAudio {
    static constexpr std::size_t batchFrames=4800; // 100 ms writes, unchanged PCM
    PcmFrameQueue queue;
    LoopbackTimeline timeline;
    std::filesystem::path metricsPath;
    std::uint64_t maxWrite100ns=0,writeBatches=0;
    std::atomic<bool> stopping{false},producerDone{false},failed{false};
    std::thread producer,consumer;
    std::mutex errorMutex;std::string failure;
    std::atomic<std::int64_t> first{0},last{0};
    std::atomic<std::uint64_t> total{0};
    void fail(std::string message){std::lock_guard lock(errorMutex);if(failure.empty())failure=std::move(message);failed.store(true);stopping.store(true);}
public:
    std::int64_t firstQpc()const{return first.load();}
    std::int64_t endQpc()const{return last.load();}
    std::uint64_t frames()const{return total.load();}
    // Read only after stop() has joined the capture thread.
    bool lostAudioAfter(std::int64_t videoStart) const {
        return timeline.lostAudioAfter(videoStart);
    }
    bool hasFailed()const{return failed.load();}
    void checkError(){if(failed.load()){std::lock_guard lock(errorMutex);throw std::runtime_error(failure);}}
    void start(const std::filesystem::path& path){
        metricsPath=path.parent_path()/L"audio-metrics.txt";
        std::promise<void> ready;auto future=ready.get_future();
        consumer=std::thread([this,path]{
            try{
                PcmWaveWriter writer(path);std::vector<std::int16_t> pcm(batchFrames*2);
                for(;;){
                    const bool done=producerDone.load();
                    const auto available=queue.available();
                    if(done&&!available)break;
                    if(available<batchFrames&&!done){Sleep(3);continue;}
                    pcm.resize(batchFrames*2);
                    const auto frames=queue.pop(pcm.data(),batchFrames);pcm.resize(frames*2);
                    const auto started=qpc();writer.append(pcm);
                    maxWrite100ns=std::max(maxWrite100ns,std::uint64_t(qpc()-started));++writeBatches;
                }
                writer.close();
            }catch(const std::exception& e){fail(e.what());}
        });
        producer=std::thread([this,ready=std::move(ready)]()mutable{
            bool announced=false;HANDLE task=nullptr;
            try{
                winrt::init_apartment(winrt::apartment_type::multi_threaded);
                DWORD taskId=0;task=AvSetMmThreadCharacteristicsW(L"Audio",&taskId);
                ComPtr<IMMDeviceEnumerator> enumerator;ComPtr<IMMDevice> device;
                checked(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_ALL,IID_PPV_ARGS(&enumerator)));
                checked(enumerator->GetDefaultAudioEndpoint(eRender,eMultimedia,&device));
                const auto getId=[](IMMDevice* d){LPWSTR p=nullptr;checked(d->GetId(&p));std::wstring id=p;CoTaskMemFree(p);return id;};
                const auto endpoint=getId(device.Get());
                ComPtr<IAudioClient> capture,clock;
                checked(device->Activate(__uuidof(IAudioClient),CLSCTX_ALL,nullptr,reinterpret_cast<void**>(capture.GetAddressOf())));
                checked(device->Activate(__uuidof(IAudioClient),CLSCTX_ALL,nullptr,reinterpret_cast<void**>(clock.GetAddressOf())));
                WAVEFORMATEX format{WAVE_FORMAT_PCM,2,48000,192000,4,16,0};
                constexpr DWORD convert=AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM|AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
                checked(capture->Initialize(AUDCLNT_SHAREMODE_SHARED,AUDCLNT_STREAMFLAGS_LOOPBACK|convert,1000000,0,&format,nullptr));
                checked(clock->Initialize(AUDCLNT_SHAREMODE_SHARED,convert,1000000,0,&format,nullptr));
                ComPtr<IAudioCaptureClient> input;ComPtr<IAudioRenderClient> silent;
                checked(capture->GetService(IID_PPV_ARGS(&input)));checked(clock->GetService(IID_PPV_ARGS(&silent)));
                UINT32 bufferFrames=0;checked(clock->GetBufferSize(&bufferFrames));
                const auto feedSilence=[&]{UINT32 used=0;checked(clock->GetCurrentPadding(&used));if(used<bufferFrames){
                    BYTE* ignored=nullptr;checked(silent->GetBuffer(bufferFrames-used,&ignored));
                    checked(silent->ReleaseBuffer(bufferFrames-used,AUDCLNT_BUFFERFLAGS_SILENT));}};
                feedSilence();checked(clock->Start());checked(capture->Start());
                struct StopClients{IAudioClient* a;IAudioClient* b;~StopClients(){a->Stop();b->Stop();}} stop{capture.Get(),clock.Get()};
                ready.set_value();announced=true;
                auto nextCheck=GetTickCount64()+1000;
                while(!stopping.load()){
                    feedSilence();UINT32 available=0;checked(input->GetNextPacketSize(&available));
                    for(int packets=0;available&&packets<32;++packets){
                        BYTE* data=nullptr;UINT32 count=0;DWORD flags=0;UINT64 position=0,stamp=0;
                        checked(input->GetBuffer(&data,&count,&flags,&position,&stamp));
                        struct Release{IAudioCaptureClient* p;UINT32 n;bool active=true;
                            ~Release(){if(active)p->ReleaseBuffer(n);}
                            void now(){checked(p->ReleaseBuffer(n));active=false;}} release{input.Get(),count};
                        if(!count){release.now();break;}
                        const auto plan=timeline.packet(position,static_cast<std::int64_t>(stamp),count,
                            (flags&AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY)!=0,
                            (flags&AUDCLNT_BUFFERFLAGS_TIMESTAMP_ERROR)!=0,qpc());
                        const bool silence=(flags&AUDCLNT_BUFFERFLAGS_SILENT)!=0;
                        if(!silence&&!data)throw std::runtime_error("Missing audio packet");
                        if(!plan.enqueue(reinterpret_cast<const std::int16_t*>(data),count,silence,
                            [this](const std::int16_t* pcm, std::uint32_t n, bool zero){return queue.push(pcm,n,zero);}))
                            throw std::runtime_error("Audio disk queue exceeded 10 seconds; partial recording retained");
                        if(!first.load())first.store(timeline.origin);
                        last.store(timeline.endStamp());
                        total.store(static_cast<std::uint64_t>(timeline.frames));
                        // Release before asking for the next packet. Never wait
                        // for disk or video while an endpoint buffer is held.
                        release.now();checked(input->GetNextPacketSize(&available));
                    }
                    if(GetTickCount64()>=nextCheck){ComPtr<IMMDevice> current;
                        checked(enumerator->GetDefaultAudioEndpoint(eRender,eMultimedia,&current));
                        if(getId(current.Get())!=endpoint)throw std::runtime_error("Default output changed; recording stopped");
                        nextCheck=GetTickCount64()+1000;
                    }
                    Sleep(2);
                }
            }catch(const winrt::hresult_error& e){fail(winrt::to_string(e.message()));if(!announced)ready.set_exception(std::current_exception());}
             catch(const std::exception& e){fail(e.what());if(!announced)ready.set_exception(std::current_exception());}
            if(task)AvRevertMmThreadCharacteristics(task);
            winrt::uninit_apartment();producerDone.store(true);
        });
        future.get();
    }
    void stop(){
        stopping.store(true);if(producer.joinable())producer.join();if(consumer.joinable())consumer.join();
        if(!metricsPath.empty())try{
            std::ofstream report(metricsPath);
            report<<"queueCapacityFrames=480000\nqueueHighWaterFrames="<<queue.highWaterFrames()
                  <<"\nmaxWrite100ns="<<maxWrite100ns<<"\nwriteBatches="<<writeBatches
                  <<"\ndiscontinuityFlags="<<timeline.notices<<"\ninvalidTimestamps="<<timeline.invalidTimes
                  <<"\nmissingFrames="<<timeline.inserted<<"\noverlapFrames="<<timeline.duplicates
                  <<"\npositionResets="<<timeline.resets
                  <<"\naudioFrames="<<total.load()<<"\n";
        }catch(...){} // Diagnostics must never mask a capture/write error.
    }
    ~TimedAudio(){stop();}
};
}
