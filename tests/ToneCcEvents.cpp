#include "ToneCcFilter.h"
#include <cassert>
#include <iostream>
using namespace fengyin;
int main(){
    ToneCcMap cc;
    juce::String json=R"([{"src":5,"dst":5,"mode":1,"enabled":true,"n":2,"min":0,"max":40,"points":[)";
    for(int i=0;i<128;++i)json<<(i?",0":"0");
    json<<"]}]";
    juce::MidiBuffer buf,scratch;
    for(int i=0;i<128;i++){
        buf.addEvent(juce::MidiMessage::controllerEvent(3,5,i),i);
        buf.addEvent(juce::MidiMessage::controllerEvent(3,2,i),i);
        buf.addEvent(juce::MidiMessage::pitchWheel(3,i*100),i);
        buf.addEvent(juce::MidiMessage::noteOn(3,60,juce::uint8(80)),i);
        buf.addEvent(juce::MidiMessage::noteOff(3,60),i);
        buf.addEvent(juce::MidiMessage::allNotesOff(3),i);
    }
    auto original=buf;
    auto check=[&](int dst){
        assert(buf.getNumEvents()==original.getNumEvents());
        auto pos=original.begin();
        for(auto event:buf){
            auto before=*pos++;
            assert(event.samplePosition==before.samplePosition && event.numBytes==before.numBytes);
            if(dst>=0 && before.getMessage().isControllerOfType(5)){
                assert(event.getMessage().isControllerOfType(dst) && event.getMessage().getChannel()==3);
                assert(event.data[2]==int(std::round(40*std::expm1(2*before.data[2]/127.)/std::expm1(2.))));
            }else assert(std::memcmp(before.data,event.data,size_t(event.numBytes))==0);
        }
    };
    filterToneCc(buf,scratch,&cc,{});check(-1);
    assert(cc.set(json));filterToneCc(buf,scratch,&cc,{});check(5);
    buf=original;
    assert(cc.set(json.replace("\"dst\":5","\"dst\":11")));filterToneCc(buf,scratch,&cc,{});check(11);
    buf=original;
    assert(cc.set(json.replace("true","false")));filterToneCc(buf,scratch,&cc,{});check(-1);
    assert(cc.set(json));
    filterToneCc(buf,scratch,&cc,[](const auto& m){return m.isControllerOfType(5);});
    assert(buf.getNumEvents()==640);
    for(auto e:buf)assert(!e.getMessage().isControllerOfType(5));
    std::cout<<"passed CC5, remap, disable, channel, timestamp, pitch, breath, note, suppression\n";
}
