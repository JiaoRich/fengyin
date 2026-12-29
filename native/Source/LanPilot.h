#pragma once
#include "MidiInputService.h"
#include <juce_core/juce_core.h>
#include <array>
#include <atomic>
#include <cmath>
#include <thread>

namespace fengyin {
// Private LAN only. All packet fields little endian, 16-byte header.
// Audio never calls a socket or takes the network thread's locks.
class LanPilot {
    using U = unsigned char;
    struct Block { std::array<U,976> data{}; int size=0; };
    std::array<Block,32> ring{};
    std::atomic<unsigned> head{0},tail{0};
    std::atomic<bool> live{false},quit{false};
    juce::DatagramSocket socket;
    std::thread worker;
    juce::String peer;
    int port=0;
    unsigned pin=0, audioSeq=0, received=0;
    MidiInputService* source=nullptr;
    double seen=0;
    static bool local(const juce::String& address) {
        auto ip=juce::IPAddress(address);
        auto a=ip.address[0],b=ip.address[1];
        return !ip.isIPv6 && (a==10 || (a==192 && b==168) || (a==172 && b>=16 && b<=31));
    }
    static unsigned read32(const U* b) {
        return unsigned(b[0]) | (unsigned(b[1])<<8) | (unsigned(b[2])<<16) | (unsigned(b[3])<<24);
    }
    static void put(U* p,unsigned x) { for(int i=0;i<4;++i)p[i]=U(x>>(8*i)); }
    void panic() { source->releaseLan(); }
    void drop() { live=false; port=0; received=0; panic(); }
    void process(U* b,int n,const juce::String& ip,int from) {
        if(n<16 || read32(b)!=0x31305946u || read32(b+4)!=pin) return;
        if(!port) {
            if(b[8]!=1 || n!=16 || !local(ip))return;
            peer=ip;port=from;received=0;live=true;
        }
        if(ip!=peer || from!=port)return;
        if(b[8]==1 && n==16) {
            seen=juce::Time::getMillisecondCounterHiRes();
            b[8]=4;b[9]=U(source->getBreathController());
            socket.write(ip,from,b,16);return;
        }
        if(b[8]==3 && n==16){drop();return;}
        if(b[8]!=2 || b[9]<1 || b[9]>24 || n!=16+3*b[9])return;
        unsigned last=read32(b+12);
        if(last<=received || last<b[9])return;
        unsigned first=last-b[9]+1;
        if(first>received+1)panic();
        for(int i=0;i<int(b[9]);++i){
            if(first+unsigned(i)<=received)continue;
            auto* a=b+16+3*i;
            const int kind=a[0]>>4;
            if((kind!=8 && kind!=9 && kind!=10 && kind!=11 && kind!=13 && kind!=14) || a[1]>127 || a[2]>127)continue;
            juce::MidiMessage msg(a,kind==13?2:3,juce::Time::getMillisecondCounterHiRes()*.001);
            source->acceptExternalMessage(msg);
        }
        received=last;
    }
    void run(){
        while(!quit.load()){
            if(port && juce::Time::getMillisecondCounterHiRes()-seen>650)drop();
            for(int i=0;i<32 && socket.waitUntilReady(true,i==0 && tail.load()==head.load()?1:0)>0;++i){
                U buf[128];juce::String ip;int from=0;
                int n=socket.read(buf,128,false,ip,from);
                if(n>0)process(buf,n,ip,from);
            }
            unsigned t=tail.load(),h=head.load();
            if(h-t>10)t=h-4;
            while(t!=h){
                const auto& slot=ring[t%ring.size()];
                if(port)socket.write(peer,port,slot.data.data(),slot.size);
                ++t;
            }
            tail.store(t);
        }
    }
public:
    bool start(MidiInputService& midi,const juce::String& ip,const juce::String& code){
        if(code.length()!=8 || !code.containsOnly("0123456789") || !local(ip)
           || !socket.bindToPort(39871,ip))return false;
        pin=unsigned(code.getIntValue());source=&midi;
        midi.attachExternal("lan:wind-pilot","Wind LAN C2");
        worker=std::thread([this]{run();});return true;
    }
    void stop(){quit=true;if(worker.joinable()){worker.join();drop();}}
    ~LanPilot(){stop();}
    void audio(float* const* out,int channels,int frames,double rate) noexcept {
        if(!live.load() || channels<1 || !out[0] || rate<8000 || rate>65535)return;
        const float* r=channels>1 && out[1]?out[1]:out[0];
        for(int base=0;base<frames;base+=240){
            unsigned h=head.load();++audioSeq;
            if(h-tail.load()>=ring.size())continue;
            auto& slot=ring[h%ring.size()];auto* b=slot.data.data();
            int count=juce::jmin(240,frames-base);
            put(b,0x31305946u);put(b+4,pin);b[8]=5;b[9]=U(count);
            b[10]=U(int(rate));b[11]=U(int(rate)>>8);put(b+12,audioSeq);
            for(int i=0;i<count;++i)for(int c=0;c<2;++c){
                float x=(c?r:out[0])[base+i];
                int v=std::isfinite(x)?int(juce::jlimit(-1.f,1.f,x)*32767.f):0;
                b[16+4*i+2*c]=U(v);b[17+4*i+2*c]=U(unsigned(v)>>8);
            }
            slot.size=16+4*count;head.store(h+1);
        }
        for(int c=0;c<channels;++c)if(out[c])juce::FloatVectorOperations::clear(out[c],frames);
    }
};
}
