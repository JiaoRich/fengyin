#pragma once
#include <juce_core/juce_core.h>
#include <atomic>
#include <array>
#include <cmath>

namespace fengyin {
// The message thread compiles each 7-bit input to one packed (destination,value).
// MIDI and render callbacks never own JSON, locks or heap-backed snapshots.
class ToneCcMap {
    using Row = std::array<int,128>;
    using Table = std::array<Row,120>;
    std::array<std::atomic<int>,120*128> cells {};
    std::atomic<bool> active {false};
    juce::String document;
public:
    ToneCcMap() { for(auto& c: cells)c.store(0); }
    const juce::String& json() const { return document; }
    bool enabled() const noexcept {return active.load(std::memory_order_acquire);}
    int lookup(int src,int value) const noexcept {
        if(!enabled() || unsigned(src)>=120 || unsigned(value)>=128) return 0;
        return cells[size_t(src*128+value)].load(std::memory_order_relaxed);
    }
    bool routesTo(int dest) const noexcept {
        if(enabled()) for(int cc=0;cc<120;++cc)
            if((lookup(cc,0)>>8)==dest+1)return true;
        return false;
    }
    bool set(const juce::String& text) {
        if(text.isEmpty() || text=="[]"){active.store(false);document.clear();return true;}
        if(text.length()>512000)return false;
        const auto data=juce::JSON::parse(text);
        auto* rows=data.getArray();
        if(!rows || rows->size()>120)return false;
        auto next=std::make_unique<Table>();
        std::array<bool,120> seen{};
        bool any=false;
        for(const auto& r:*rows){
            for(auto k:{"src","dst","min","max","mode"})if(!r[k].isInt())return false;
            const int src=r["src"],dst=r["dst"],lo=r["min"],hi=r["max"],mode=r["mode"];
            if(unsigned(src)>=120 || unsigned(dst)>=120 || seen[size_t(src)] ||
               lo<0 || lo>hi || hi>127 || unsigned(mode)>3 || !r["enabled"].isBool())return false;
            seen[size_t(src)]=true;
            const auto number=[](const juce::var& v){return v.isInt()||v.isDouble();};
            const double n=r["n"];
            if(!number(r["n"]) || !std::isfinite(n) || std::abs(n)>6)return false;
            const auto* pts=r["points"].getArray();
            if(!pts || pts->size()!=128)return false;
            for(int i=0;i<128;++i){
                const auto& p=pts->getReference(i);
                if(!number(p)|| !std::isfinite(double(p)) || double(p)<0 || double(p)>1)return false;
                if(!bool(r["enabled"]))continue;
                const double x=i/127.;
                const double y=mode==3?double(p):mode==2?x*x*(3-2*x):
                    mode==1 && std::abs(n)>1.e-6?std::expm1(n*x)/std::expm1(n):x;
                const int v=int(std::lround(lo+(hi-lo)*y));
                (*next)[size_t(src)][size_t(i)]=((dst+1)<<8)|v;
                any=true;
            }
        }
        for(size_t i=0;i<cells.size();++i)
            cells[i].store((*next)[i/128][i%128],std::memory_order_relaxed);
        document=text;
        active.store(any,std::memory_order_release);
        return true;
    }
};
}
