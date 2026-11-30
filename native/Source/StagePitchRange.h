#pragma once
#include "SwamStateCompatibility.h"
#include "SoundPresetStore.h"
#include <bitset>
namespace fengyin {
inline std::bitset<128> stageDeclaredNotes(const SoundPreset& p){
    std::bitset<128> notes;
    if(p.pluginBrand=="swam"){
        auto xml=SwamStateCompatibility::read(p.instrumentState);if(!xml)return {};
        auto parts=juce::StringArray::fromTokens(xml->getStringAttribute("range"),",",{});
        if(parts.size()!=2 || !parts[0].containsOnly("0123456789") || !parts[1].containsOnly("0123456789"))return {};
        const int lo=parts[0].getIntValue(),hi=parts[1].getIntValue();
        if(lo<0 || hi>127 || lo>=hi || (lo==0 && hi==127))return {};
        // Some exported versions describe sounding rather than incoming pitch.
        // Accept the common interval until more keys are confirmed by the probe.
        std::map<juce::String,double> params;SwamStateCompatibility::params(*xml,params);
        const int transpose=juce::roundToInt(params["transpose"]);
        for(int k=lo;k<=hi;++k)if(k+transpose>=lo && k+transpose<=hi)notes.set(size_t(k));
    }else if(p.pluginBrand=="kong"){
        auto outer=juce::AudioProcessor::getXmlFromBinary(p.samplerState.getData(),int(p.samplerState.getSize()));
        auto* component=outer?outer->getChildByName("IComponent"):nullptr;juce::MemoryBlock bytes;
        if(!component || !bytes.fromBase64Encoding(component->getAllSubText()))return {};
        auto slots=juce::ValueTree::readFromData(bytes.getData(),bytes.getSize()).getChildWithName("PresetList");
        if(slots.getNumChildren()!=1)return {};
        auto ranges=slots.getChild(0).getProperty("NoteRanges");
        if(!ranges.isArray() || ranges.size()%2 || ranges.size()>65536)return {};
        for(int i=0;i<ranges.size();i+=2){const int lo=int(ranges[i]),hi=int(ranges[i+1]);
            if(lo<0 || hi>=128 || lo>hi)return {};
            for(int n=lo;n<=hi;++n)notes.set(size_t(n));
        }
    }
    return notes;
}
// Positive pitched-note evidence only. A quiet attack or a keyswitch alone
// never establishes the playable range. Runs on a disposable plugin instance.
class StagePitchProbe final: private juce::Timer,public std::enable_shared_from_this<StagePitchProbe>{
public:
    using Result=std::function<void(std::bitset<128>)>;
    static void start(std::unique_ptr<juce::AudioPluginInstance> instrument,const juce::MemoryBlock& state,
                      std::function<bool()> valid,Result done){
        auto probe=std::shared_ptr<StagePitchProbe>(new StagePitchProbe());
        probe->instance=std::move(instrument);probe->valid=std::move(valid);probe->done=std::move(done);
        probe->instance->setPlayConfigDetails(0,2,48000,256);probe->instance->prepareToPlay(48000,256);
        probe->instance->setStateInformation(state.getData(),int(state.getSize()));
        probe->hold=probe;probe->startTimer(1);
    }
private:
    std::shared_ptr<StagePitchProbe> hold;
    std::unique_ptr<juce::AudioPluginInstance> instance;
    std::function<bool()> valid;Result done;std::bitset<128> notes;
    juce::AudioBuffer<float> buffer{2,256};juce::MidiBuffer midi;std::array<float,4096> samples{};
    int note=0;
    bool pitched(int n){
        for(int b=0;b<40;++b){
            buffer.clear();midi.clear();
            if(b==0){
                midi.addEvent(juce::MidiMessage::allSoundOff(1),0);
                if(n)midi.addEvent(juce::MidiMessage::noteOff(1,n-1),0);
                for(int cc:{2,11})midi.addEvent(juce::MidiMessage::controllerEvent(1,cc,100),1);
                midi.addEvent(juce::MidiMessage::noteOn(1,n,.78f),2);
            }
            instance->processBlock(buffer,midi);
            if(b>=24)std::copy_n(buffer.getReadPointer(0),256,samples.data()+(b-24)*256);
        }
        // Compare pitched energy against adjacent semitones in two independent windows.
        for(int shift:{0,-12,12}){
            const double hz=juce::MidiMessage::getMidiNoteInHertz(juce::jlimit(0,127,n+shift));
            if(hz<40 || hz>9000)continue;
            bool both=true;
            for(int start:{0,2048}){
                auto strength=[&](double frequency){
                    const double coeff=2*std::cos(juce::MathConstants<double>::twoPi*frequency/48000.0);
                    double x=0,y=0;for(int j=0;j<2048;++j){
                        const double z=samples[size_t(start+j)]*window[size_t(j)]+coeff*x-y;y=x;x=z;}
                    return x*x+y*y-coeff*x*y;
                };
                const auto at=strength(hz);
                if(!(at>1e-4 && at>1.05*std::max(strength(hz*.943874),strength(hz*1.059463)))){both=false;break;}
            }
            if(both)return true;
        }
        return false;
    }
    std::array<double,2048> window{};
    StagePitchProbe(){for(size_t i=0;i<window.size();++i)window[i]=.5-.5*std::cos(juce::MathConstants<double>::twoPi*double(i)/2047.);}
    void timerCallback()override{
        if(valid() && note<128){if(pitched(note))notes.set(size_t(note));++note;return;}
        stopTimer();auto self=std::move(hold);instance->releaseResources();instance.reset();
        if(!valid())return;
        // Exclude isolated triggers. Retain supported endpoints next to a note.
        done(notes & ((notes<<1)|(notes>>1)));
    }
};
}
