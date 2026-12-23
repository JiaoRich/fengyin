#include "../native/ScreenCapture/LoopbackTimeline.h"
#include "../native/ScreenCapture/PcmFrameQueue.h"
#include "../native/ScreenRecorder/PcmWaveWriter.h"
#include <thread>
#include <chrono>
#include <iostream>
using fengyin::screen::PcmFrameQueue;
void require(bool value){if(!value)throw std::runtime_error("PCM queue regression");}
std::int16_t value(std::uint64_t sample){return std::int16_t(int((sample*17)%30001)-15000);}
void fill(std::vector<std::int16_t>& block,std::uint64_t frame){
    for(std::size_t i=0;i<block.size();++i)block[i]=value(frame*2+i);
}
static void testLoopbackRecovery(){
    using fengyin::screen::LoopbackTimeline;
    constexpr std::int64_t start=100000000, dt=100000;
    LoopbackTimeline stream;
    PcmFrameQueue queue;
    std::vector<std::int16_t> samples(960);
    const auto packet=[&](std::uint64_t pos,std::int64_t time,int value,bool flag,bool bad=false){
        const auto plan=stream.packet(pos,bad?0:time,480,flag,bad,time+dt);
        std::fill(samples.begin(),samples.end(),static_cast<std::int16_t>(value));
        require(plan.enqueue(value?samples.data():nullptr,480,!value,
            [&](const std::int16_t* data,std::uint32_t n,bool silent){return queue.push(data,n,silent);}));
    };
    packet(10000,start,11,true,true); // bad startup stamp
    packet(10480,start+dt,22,true);   // advisory flag, contiguous samples
    packet(10960,start+2*dt,33,false,true);
    packet(11920,start+4*dt,44,true); // one missing packet
    packet(11920,start+4*dt,99,true); // exact duplicate
    packet(0,start+5*dt,55,true);     // counter reset, no lost data
    packet(480,start+6*dt,0,false);   // WASAPI silent packet with null pointer
    packet(960,start+7*dt,66,false);
    require(stream.origin==start && stream.frames==3840 && stream.endStamp()==start+8*dt);
    require(stream.inserted==480 && stream.duplicates==480 && stream.resets==1);
    require(stream.lostAudioAfter(start) && !stream.lostAudioAfter(start+4*dt));
    require(queue.available()==3840);
    for(int expected:{11,22,33,0,44,55,0,66}){
        require(queue.pop(samples.data(),480)==480);
        for(auto sample:samples)require(sample==expected);
    }
    LoopbackTimeline jitter;
    for(int i=0;i<180000;++i){
        const auto time=start+i*dt+((i%3)-1)*8000;
        const auto plan=jitter.packet(480ULL*i,time,480,i%7==0,i%101==1,time+dt);
        require(plan.gap==0 && plan.skip==0);
    }
    require(jitter.frames==180000LL*480);
    LoopbackTimeline noClock;
    noClock.packet(0,0,480,true,true,start+dt);
    auto recovered=noClock.packet(960,start+2*dt,480,true,false,start+3*dt);
    require(recovered.gap==480 && noClock.frames==1440);
    LoopbackTimeline partial;
    partial.packet(0,start,480,false,false,start+dt);
    auto overlap=partial.packet(240,start+dt/2,480,true,false,start+2*dt);
    require(overlap.skip==240 && partial.frames==720);
    auto reset=partial.packet(9999999999ULL,start+dt*3/2,480,true,false,start+3*dt);
    require(!reset.skip && !reset.gap && partial.frames==1200);
    auto gap=partial.packet(10000000479ULL,start+dt*7/2,480,true,false,start+5*dt);
    require(gap.gap==480 && !gap.skip);
    std::cout<<"Loopback timeline: 180000 packets, gaps, flags, bad timestamps, overlaps, reset and silence PASS\n";
}
int main(int argc,char** argv){
    testLoopbackRecovery();
    if(argc==2&&std::string(argv[1])=="--realtime-30min"){
        PcmFrameQueue queue;constexpr std::uint64_t target=48000ULL*1800;
        std::atomic<bool> overflow{false};const auto origin=std::chrono::steady_clock::now();
        const auto path=std::filesystem::temp_directory_path()/("fy-soak-"+std::to_string(origin.time_since_epoch().count())+".wav");
        std::thread producer([&]{std::vector<std::int16_t> block(256);
            for(std::uint64_t sent=0;sent<target;sent+=128){
                std::this_thread::sleep_until(origin+std::chrono::nanoseconds(sent*1000000000/48000));
                fill(block,sent);if(!queue.push(block.data(),128)){overflow=true;break;}
            }
        });
        std::uint64_t received=0;std::vector<std::int16_t> batch(9600);
        {PcmWaveWriter writer(path);
            while(received<target&&!overflow.load()){
                if(queue.available()<4800){std::this_thread::sleep_for(std::chrono::milliseconds(3));continue;}
                batch.resize(9600);const auto count=queue.pop(batch.data(),4800);batch.resize(count*2);
                for(std::size_t i=0;i<count*2;++i)require(batch[i]==value(received*2+i));
                writer.append(batch);received+=count;
            }writer.close();
        }
        producer.join();require(!overflow&&received==target);
        require(std::filesystem::file_size(path)==44+target*4);std::filesystem::remove(path);
        std::cout<<"REALTIME 30-minute PCM queue+disk PASS, frames="<<received<<", highWater="<<queue.highWaterFrames()<<"\n";return 0;
    }
    // Packet sizes must not determine buffering duration. Includes 1-frame
    // packets and real low-latency sizes that exhausted the old 64-packet queue.
    for(std::size_t packet:{1,64,128,256,480,2048}){
        PcmFrameQueue queue;std::vector<std::int16_t> block(packet*2),out(9600);
        std::uint64_t written=0,read=0;
        while(written<480000){
            block.resize(std::min<std::uint64_t>(packet,480000-written)*2);fill(block,written);
            require(queue.push(block.data(),block.size()/2));written+=block.size()/2;
        }
        require(queue.highWaterFrames()==480000);require(!queue.push(block.data(),1));
        while(auto frames=queue.pop(out.data(),4800)){
            for(std::size_t i=0;i<frames*2;++i)require(out[i]==value(read*2+i));read+=frames;
        }
        require(read==written&&queue.available()==0);
        // Wrap and silence, including a packet larger than the old 2048 limit.
        require(queue.push(nullptr,5000,true));out.resize(10000);
        require(queue.pop(out.data(),5000)==5000);
        for(auto sample:out)require(sample==0);
    }
    // Concurrent wrapping plus exact WAV roundtrip; consumer intentionally
    // stalls before draining. No data loss or reordered/duplicated samples.
    PcmFrameQueue queue;constexpr std::uint64_t frames=48000*30;
    const auto path=std::filesystem::temp_directory_path()/
        ("fy-pcm-queue-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".wav");
    std::thread producer([&]{
        std::vector<std::int16_t> block(256);std::uint64_t sent=0;
        while(sent<frames){fill(block,sent);if(queue.push(block.data(),128))sent+=128;else std::this_thread::yield();}
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(350));
    {
        PcmWaveWriter writer(path);std::vector<std::int16_t> batch(9600);std::uint64_t received=0;
        while(received<frames){
            batch.resize(9600);const auto count=queue.pop(batch.data(),4800);
            if(!count){std::this_thread::yield();continue;}
            for(std::size_t i=0;i<count*2;++i)require(batch[i]==value(received*2+i));
            batch.resize(count*2);writer.append(batch);received+=count;
        }
        writer.close();
    }
    producer.join();require(queue.available()==0);
    require(std::filesystem::file_size(path)==44+frames*4);
    std::ifstream wav(path,std::ios::binary);wav.seekg(44);
    for(std::uint64_t i=0;i<frames*2;++i){std::int16_t sample=0;wav.read(reinterpret_cast<char*>(&sample),2);require(sample==value(i));}
    require(bool(wav));wav.close();std::filesystem::remove(path);
    std::cout<<"PCM: fixed 10-second capacity, 6 packet sizes, wrap/silence, concurrent exact 30-second WAV passed\n";
}
