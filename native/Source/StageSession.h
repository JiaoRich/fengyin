#pragma once
#include "PluginHostEngine.h"
#include "SoundPresetStore.h"
#include "PitchKey.h"
#include "StageSoundFontRange.h"

namespace fengyin
{
struct StageLayer {
    SoundPreset preset;
    juce::PluginDescription instrument;
    bool verifyMigration = false;
    MasterOutputService output;
    PluginHostEngine host;
    std::atomic<float> gain{1};
    std::atomic<int> octave{0}, delayMs{0};
    std::bitset<128> playable;
    void setSoundFontRange(const juce::File& f,int b,int p){playable=stageSoundFontNotes(f,b,p);rangeKnown=playable.any();}
    bool rangeKnown = false;
    std::array<int,128> sounding;
    juce::AudioBuffer<float> delay;
    int writePosition = 0;
    uint32_t lastRenderEpoch = 0;
    StageLayer() { sounding.fill(-1); host.makeStageLayer(); host.setMasterOutputService(&output); }
};
struct StageGroup {
    int bendSemitones=0; // Owned by the message thread.
    std::array<std::unique_ptr<StageLayer>,3> layers;
    std::atomic<int> key{0};
};
struct StageBank {
    juce::String id, layout;
    std::vector<std::unique_ptr<StageGroup>> groups;
    std::unique_ptr<juce::AudioPluginInstance> reverb;
    juce::AudioProcessorParameter* mix = nullptr;
    juce::MidiBuffer emptyMidi;
    juce::AudioBuffer<float> scratch, sum;
    double rate = 48000;
    int capacity = 0;
    void prepare(juce::AudioIODevice* device);
    void stop();
};
class StageSession final : public StageAudioSource, public MidiPerformanceSink
{
public:
    // Installation and removal are message-thread operations. The audio device
    // callback lock only covers pointer exchange; no third-party calls under it.
    void install(std::shared_ptr<StageBank>, int firstGroup, juce::AudioDeviceManager&);
    void installOnDevice(std::shared_ptr<StageBank>, int firstGroup, juce::AudioIODevice&, const juce::CriticalSection& callbackLock);
    void clear(juce::AudioDeviceManager&);
    std::shared_ptr<StageBank> detachBank(juce::AudioDeviceManager&);
    bool active() const noexcept {return enabled.load();}
    int selected() const noexcept {return index.load();}
    int key() const noexcept;
    void setKey(int);
    juce::String planId() const {return live ? live->id : juce::String();}
    std::shared_ptr<StageBank> current() const {return live;} // message thread
    void select(int);
    void step(int);
    std::atomic<bool> followChannel{true};
    std::atomic<int> rangeWarning{-1};
    void setTempo(int);
    void setMix(float);
    float getMix() const noexcept {return mix.load();}
    bool render(float* const*,int,int,const juce::AudioIODeviceCallbackContext&) noexcept override;
    void deviceStarted(juce::AudioIODevice*) override;
    void deviceStopped() override;
    bool usesGroupKeys() const noexcept override {return true;}
    bool incomingNoteChannel(int ch) noexcept override;
    void noteOn(int,float,double) noexcept override;
    void noteOff(int,double) noexcept override;
    void breathChanged(float,double) noexcept override;
    void pitchBendChanged(float,double) noexcept override;
    void channelPressureChanged(int,double) noexcept override;
    void spareController(int,int,double) noexcept override;
    void techniqueChanged(PerformanceTechnique,float) noexcept override;
    bool hasVibratoRoute() const noexcept override { return active(); } // Each playing layer checks its own route.
    void automaticVibratoChanged(float,float) noexcept override;
    void resetPerformance() noexcept override;
    void allSoundOff(double) noexcept override {resetPerformance();}
private:
    void selectLocked(int);
    template<class Fn> void eachLocked(Fn&& fn) {
        if(live) for(auto& layer:live->groups[size_t(index.load())]->layers) if(layer)fn(*layer);
    }
    juce::SpinLock input;
    std::shared_ptr<StageBank> live;
    std::atomic<bool> enabled{false};
    std::atomic<int> index{0};
    std::atomic<uint32_t> epoch{1};
    std::atomic<float> mix{.2f};
    float breath=0, bend=0, vibratoInput=0, vibratoFade=0;
    bool automaticVibrato = false;
    int pressure=0;
    std::array<float,size_t(PerformanceTechnique::count)> techniques{};
};
}
