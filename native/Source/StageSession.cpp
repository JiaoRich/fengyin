#include "StageSession.h"
#include <cmath>

namespace fengyin
{
void StageBank::prepare(juce::AudioIODevice* device)
{
    if (!device) return;
    rate = device->getCurrentSampleRate();
    capacity = juce::jmax(1, device->getCurrentBufferSizeSamples());
    sum.setSize(2, capacity); scratch.setSize(2, capacity);
    for (auto& group : groups) for (auto& layer : group->layers) if (layer) {
        layer->host.prepareStageDevice(device);
        layer->delay.setSize(2, int(std::ceil(rate * .05)) + 1);
        layer->delay.clear();
        layer->writePosition = 0;
    }
    if (reverb) {
        reverb->setPlayConfigDetails(2,2,rate,capacity);
        reverb->prepareToPlay(rate,capacity);
    }
}
void StageBank::stop()
{
    for (auto& group : groups) for (auto& layer : group->layers) if(layer) layer->host.stopStageDevice();
    if (reverb) reverb->releaseResources();
    capacity = 0;
}
void StageSession::install(std::shared_ptr<StageBank> next,int first,juce::AudioDeviceManager& devices)
{
    auto* device=devices.getCurrentAudioDevice();
    if (device) installOnDevice(std::move(next), first, *device, devices.getAudioCallbackLock());
}
void StageSession::installOnDevice(std::shared_ptr<StageBank> next, int first, juce::AudioIODevice& device,
                                   const juce::CriticalSection& callbackLock)
{
    if (!next || next->groups.empty()) return;
    next->prepare(&device);
    // Exercise each prepared instance before publishing the bank to the live callback.
    // Discard these blocks so warming an insert cannot leak audio into the performance.
    const juce::AudioIODeviceCallbackContext warmContext{};
    for(auto& group:next->groups)for(auto& layer:group->layers)if(layer){
        for(int block=0;block<4;++block){
            next->scratch.clear();
            layer->host.renderStageLayer(next->scratch.getArrayOfWritePointers(),next->capacity,warmContext);
        }
    }
    next->scratch.clear();
    {
        const juce::ScopedLock audio(callbackLock);
        const juce::SpinLock::ScopedLockType midi(input);
        live.swap(next);
        index.store(juce::jlimit(0,int(live->groups.size())-1,first));
        epoch.fetch_add(1);
        enabled.store(true);
    }
    if(next)next->stop();
}
std::shared_ptr<StageBank> StageSession::detachBank(juce::AudioDeviceManager& devices)
{
    std::shared_ptr<StageBank> old;
    {
        const juce::ScopedLock audio(devices.getAudioCallbackLock());
        const juce::SpinLock::ScopedLockType midi(input);
        old.swap(live);
        enabled.store(false);
        index.store(0);
        rangeWarning.store(-1);
    }
    return old;
}
void StageSession::clear(juce::AudioDeviceManager& devices)
{
    if (auto old=detachBank(devices)) old->stop();
}
void StageSession::deviceStarted(juce::AudioIODevice* device) { if(live) live->prepare(device); }
void StageSession::deviceStopped() { if(live) live->stop(); }
void StageSession::setMix(float value)
{
    if(!std::isfinite(value)) return;
    value = juce::jlimit(0.f,1.f,value);
    mix.store(value);
    if(live && live->mix) {
        live->mix->beginChangeGesture();live->mix->setValueNotifyingHost(value);live->mix->endChangeGesture();
    }
}
void StageSession::setTempo(int value)
{
    if(live) for(auto& group:live->groups)for(auto& layer:group->layers)if(layer)layer->host.setMusicTempoMode(value);
}
int StageSession::key() const noexcept { return live?live->groups[size_t(index.load())]->key.load():0; }
void StageSession::setKey(int value) {if(live)live->groups[size_t(index.load())]->key.store(PitchKey::normalise(value));}
void StageSession::selectLocked(int next)
{
    if(!live || next<0 || next>=int(live->groups.size()) || index.load()==next) return;
    eachLocked([](StageLayer& layer){layer.host.resetPerformance();layer.sounding.fill(-1);});
    index.store(next);
    epoch.fetch_add(1);
    eachLocked([this](StageLayer& layer){
        layer.host.resetPerformance();
        layer.host.breathChanged(breath);layer.host.pitchBendChanged(bend);layer.host.channelPressureChanged(pressure);
        for(size_t i=0;i<techniques.size();++i) if(techniques[i]!=0)layer.host.techniqueChanged(PerformanceTechnique(i),techniques[i]);
        if (automaticVibrato) layer.host.automaticVibratoChanged(vibratoInput, vibratoFade);
    });
}
void StageSession::select(int n) {const juce::SpinLock::ScopedLockType lock(input);selectLocked(n);}
void StageSession::step(int direction)
{
    const juce::SpinLock::ScopedLockType lock(input);
    if (live) {int n=int(live->groups.size());selectLocked((index.load()+direction+n)%n);}
}
bool StageSession::incomingNoteChannel(int channel) noexcept
{
    if (!followChannel.load()) return true;
    const juce::SpinLock::ScopedLockType lock(input);
    if (!live || channel < 1 || channel > int(live->groups.size())) return false;
    selectLocked(channel - 1);
    return true;
}
void StageSession::noteOn(int note,float velocity,double time) noexcept
{
    if(!juce::isPositiveAndBelow(note,128))return;
    const juce::SpinLock::ScopedLockType lock(input);
    if(!live)return;
    auto& group=*live->groups[size_t(index.load())];
    const int transposed=note+PitchKey::transposeFromTo(0,group.key.load());
    for(size_t i=0;i<group.layers.size();++i) if(auto* layer=group.layers[i].get()) {
        int offset=layer->octave.load();
        int pitch=transposed+offset;
        if (offset != 0 && (!juce::isPositiveAndBelow(pitch, 128)
                            || (layer->rangeKnown && !layer->playable.test(size_t(pitch))))) {
            if (layer->octave.compare_exchange_strong(offset, 0))
                rangeWarning.store(index.load()*3+int(i));
            pitch=transposed;
        }
        if(!juce::isPositiveAndBelow(pitch,128) || (layer->rangeKnown && !layer->playable.test(size_t(pitch))))continue;
        auto& previous=layer->sounding[size_t(note)];
        if(previous>=0)layer->host.noteOff(previous,time);
        previous=pitch;layer->host.noteOn(pitch,velocity,time);
    }
}
void StageSession::noteOff(int note,double time) noexcept
{
    if(!juce::isPositiveAndBelow(note,128))return;
    const juce::SpinLock::ScopedLockType lock(input);
    eachLocked([=](StageLayer& layer){auto& pitch=layer.sounding[size_t(note)];if(pitch>=0)layer.host.noteOff(pitch,time);pitch=-1;});
}
void StageSession::breathChanged(float v,double t) noexcept {const juce::SpinLock::ScopedLockType l(input);breath=v;eachLocked([=](StageLayer& x){x.host.breathChanged(v,t);});}
void StageSession::pitchBendChanged(float v,double t) noexcept {const juce::SpinLock::ScopedLockType l(input);bend=v;eachLocked([=](StageLayer& x){x.host.pitchBendChanged(v,t);});}
void StageSession::spareController(int cc,int value,double time) noexcept
{
    const juce::SpinLock::ScopedLockType lock(input);
    eachLocked([=](StageLayer& layer){layer.host.spareController(cc,value,time);});
}
void StageSession::channelPressureChanged(int v,double t) noexcept {const juce::SpinLock::ScopedLockType l(input);pressure=v;eachLocked([=](StageLayer& x){x.host.channelPressureChanged(v,t);});}
void StageSession::techniqueChanged(PerformanceTechnique role, float value) noexcept
{
    const juce::SpinLock::ScopedLockType lock(input);
    if (size_t(role) >= techniques.size()) return;
    if (role == PerformanceTechnique::vibrato) automaticVibrato = false;
    techniques[size_t(role)] = value;
    eachLocked([=](StageLayer& layer) { layer.host.techniqueChanged(role, value); });
}

void StageSession::automaticVibratoChanged(float inputValue, float fade) noexcept
{
    const juce::SpinLock::ScopedLockType lock(input);
    techniques[size_t(PerformanceTechnique::vibrato)] = 0.f;
    automaticVibrato = true;
    vibratoInput = inputValue;
    vibratoFade = fade;
    eachLocked([=](StageLayer& layer) { layer.host.automaticVibratoChanged(inputValue, fade); });
}
void StageSession::resetPerformance() noexcept
{
    const juce::SpinLock::ScopedLockType l(input);
    breath=bend=vibratoInput=vibratoFade=0;pressure=0;techniques.fill(0);automaticVibrato=false;
    eachLocked([](StageLayer& x){x.host.resetPerformance();x.sounding.fill(-1);});epoch.fetch_add(1);
}
bool StageSession::render(float* const* out,int channels,int samples,const juce::AudioIODeviceCallbackContext& context) noexcept
{
    if (!live) return false;
    for(int ch=0;ch<channels;++ch)if(out[ch])juce::FloatVectorOperations::clear(out[ch],samples);
    auto& bank=*live;
    if(bank.capacity<=0)return true;
    // Drivers may deliver shorter/longer last blocks. Subdivide without resizing.
    for(int offset=0;offset<samples;offset+=bank.capacity){
        const int count=juce::jmin(bank.capacity,samples-offset);
        juce::AudioBuffer<float> sum(bank.sum.getArrayOfWritePointers(),2,count);
        sum.clear();
        const int selectedIndex=index.load();const auto generation=epoch.load();
        for(auto& layer:bank.groups[size_t(selectedIndex)]->layers)if(layer){
            auto& v=*layer;
            if(v.lastRenderEpoch!=generation) {
                v.lastRenderEpoch=generation;v.delay.clear();v.writePosition=0;
            }
            bank.scratch.clear(0,count);
            v.host.renderStageLayer(bank.scratch.getArrayOfWritePointers(),count,context);
            const int size=v.delay.getNumSamples();
            const int distance=juce::jlimit(0,size-1,juce::roundToInt(bank.rate*.001*v.delayMs.load()));
            const float gain=v.gain.load();
            for(int ch=0;ch<2;++ch) {
                auto* ring=v.delay.getWritePointer(ch);
                auto* dest=sum.getWritePointer(ch);
                const auto* src=bank.scratch.getReadPointer(ch);
                int pos=v.writePosition,read=(pos+size-distance)%size;
                for(int n=0;n<count;++n){
                    ring[pos]=src[n];dest[n]+=ring[read]*gain;
                    if(++pos==size)pos=0;
                    if(++read==size)read=0;
                }
            }
            v.writePosition=(v.writePosition+count)%size;
        }
        if(bank.reverb)bank.reverb->processBlock(sum,bank.emptyMidi);
        for(int ch=0;ch<juce::jmin(2,channels);++ch)if(out[ch])
            juce::FloatVectorOperations::copy(out[ch]+offset,sum.getReadPointer(ch),count);
    }
    return true;
}
}
