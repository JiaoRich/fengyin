#include "PluginHostEngine.h"
#include "StagePedal.h"
#include "PerformanceReverb.h"
#include "TonePackage.h"
#include "InstrumentDisplayName.h"
#include "MidiInputService.h"
#include "PublishedToneCatalog.h"
#include "PresetEffectResolution.h"
#include "../native/Sf2/Sf2State.h"
#include <cassert>
#include <iostream>

namespace sf2_test {
static void verifyPortableEffectResolution() {
 juce::PluginDescription saved;saved.name="KeySpace";saved.manufacturerName="KeySolutions";saved.pluginFormatName="VST3";saved.uniqueId=123;saved.version="1.0.1";saved.fileOrIdentifier="C:\\old\\KeySpace.vst3";
 const fengyin::EffectChainState original{saved.createXml()->toString(),juce::MemoryBlock("unchanged",9),true};
 const juce::TemporaryFile installedVst3(".vst3");
 assert(installedVst3.getFile().create().wasOk());
 auto candidate=saved;candidate.version="1.0.4";candidate.fileOrIdentifier=installedVst3.getFile().getFullPathName();
 auto check=[&](juce::PluginDescription installed,bool ok) {
    fengyin::EffectChainStates states{original};const auto result=fengyin::resolvePresetEffects(states,juce::Array<juce::PluginDescription>{installed},false);assert(result.success==ok);
    assert(states[0].state==original.state && states[0].bypassed);
    if(ok)assert(juce::parseXML(states[0].descriptionXml)->getStringAttribute("file")==installed.fileOrIdentifier);
 };
 check(candidate,true);auto wrong=candidate;wrong.version="1.0.5";check(wrong,false);
 wrong=candidate;wrong.uniqueId=124;check(wrong,false);wrong=candidate;wrong.manufacturerName="Other";check(wrong,false);
 candidate.version="1.0.0";check(candidate,false);candidate.version=saved.version;check(candidate,true);
 saved.name="Pro-R 2";saved.manufacturerName="FabFilter";saved.version="2.00";
 candidate=saved;candidate.version="2.06";candidate.fileOrIdentifier=installedVst3.getFile().getFullPathName();
 for(bool allowed:{false,true}) {
    fengyin::EffectChainStates states{{saved.createXml()->toString(),original.state,false}};
    assert(fengyin::resolvePresetEffects(states,juce::Array<juce::PluginDescription>{candidate},allowed).success==allowed);
 }
 const juce::TemporaryFile removedVst3(".vst3");
 auto stale=candidate;
 stale.fileOrIdentifier=removedVst3.getFile().getFullPathName();
 assert(!removedVst3.getFile().exists());
 saved.version=candidate.version;
 const fengyin::EffectChainState required{saved.createXml()->toString(),original.state,false};
 fengyin::EffectChainStates states{required};
 const auto missing=fengyin::resolvePresetEffects(states,juce::Array<juce::PluginDescription>{stale},true);
 assert(!missing.success && missing.availableVersion.isEmpty());
 assert(states[0].descriptionXml==required.descriptionXml);
 const auto moved=fengyin::resolvePresetEffects(states,juce::Array<juce::PluginDescription>{stale,candidate},true);
 assert(moved.success);
 assert(juce::parseXML(states[0].descriptionXml)->getStringAttribute("file")==candidate.fileOrIdentifier);
 assert(states[0].state==required.state && states[0].bypassed==required.bypassed);

 // Prefer Pro-R 2.01, then 2.04, for 2.06 VST3 states. Unrelated plug-ins and
 // arbitrary downgrades must retain the existing version checks.
 const juce::TemporaryFile otherVst3(".vst3");
 assert(otherVst3.getFile().create().wasOk());
 auto earlier = candidate;
 earlier.fileOrIdentifier = otherVst3.getFile().getFullPathName();
 saved.version = "2.0.6.0";
 candidate.version = saved.version;
 const fengyin::EffectChainState from206{saved.createXml()->toString(), original.state, true};
 auto resolve = [&](const juce::Array<juce::PluginDescription>& scan, bool allowForward,
                    const juce::PluginDescription* expected) {
    fengyin::EffectChainStates chain{from206};
    const auto result = fengyin::resolvePresetEffects(chain, scan, allowForward);
    assert(result.success == (expected != nullptr));
    assert(chain[0].state == from206.state && chain[0].bypassed == from206.bypassed);
    assert(chain[0].descriptionXml == (expected ? expected->createXml()->toString() : from206.descriptionXml));
 };
 for (const auto* version : {"2.01", "2.0.1", "2.0.1.0"}) {
    earlier.version = version;
    resolve({earlier}, true, &earlier);
    resolve({earlier}, false, &earlier);
    resolve({earlier, candidate}, true, &earlier);
    resolve({candidate, earlier}, true, &earlier);
    resolve({candidate, earlier}, false, &earlier);
 }
 stale.version = saved.version;
 resolve({stale, earlier}, true, &earlier);
 auto forward = candidate;
 forward.version = "2.0.7.0";
 resolve({earlier, forward}, true, &earlier);
 resolve({candidate}, true, &candidate);
 auto stale201 = earlier;
 stale201.fileOrIdentifier = stale.fileOrIdentifier;
 resolve({stale201, candidate}, true, &candidate);

 const juce::TemporaryFile proR204Vst3(".vst3");
 assert(proR204Vst3.getFile().create().wasOk());
 auto proR204 = candidate;
 proR204.fileOrIdentifier = proR204Vst3.getFile().getFullPathName();
 for (const auto* version : {"2.0.4", "2.04", "2.0.4.0"}) {
    proR204.version = version;
    resolve({proR204}, true, &proR204);
    resolve({proR204}, false, &proR204);
    resolve({candidate, proR204}, true, &proR204);
    resolve({proR204, candidate}, true, &proR204);
    resolve({proR204, candidate, earlier}, true, &earlier);
    resolve({earlier, candidate, proR204}, false, &earlier);
    resolve({stale201, candidate, proR204}, true, &proR204);
 }
 auto stale204 = proR204;
 stale204.fileOrIdentifier = stale.fileOrIdentifier;
 resolve({stale204, candidate}, true, &candidate);

 juce::AudioPluginFormatManager formats;
 juce::addDefaultFormatsToManager(formats);
 auto stageVersion = [&](const juce::Array<juce::PluginDescription>& scan) {
    const auto* selected = fengyin::selectStageReverb(scan, formats);
    return selected ? selected->version : juce::String{};
 };
 assert(stageVersion({candidate, earlier}) == earlier.version);
 assert(stageVersion({earlier, candidate}) == earlier.version);
 assert(stageVersion({stale201, candidate}) == candidate.version);
 assert(stageVersion({proR204}) == proR204.version);
 assert(stageVersion({candidate, proR204}) == proR204.version);
 assert(stageVersion({proR204, candidate}) == proR204.version);
 assert(stageVersion({candidate, proR204, earlier}) == earlier.version);
 assert(stageVersion({stale201, candidate, proR204}) == proR204.version);
 assert(stageVersion({stale204, candidate}) == candidate.version);
 assert(stageVersion({candidate}) == candidate.version);
 assert(stageVersion({stale201}).isEmpty());
 wrong = earlier; wrong.uniqueId++; resolve({wrong}, true, nullptr);
 wrong = earlier; wrong.manufacturerName = "Other"; resolve({wrong}, true, nullptr);
 wrong = earlier; wrong.name = "Pro-R"; resolve({wrong}, true, nullptr);
 wrong = earlier; wrong.pluginFormatName = "VST"; resolve({wrong}, true, nullptr);
 for (const auto* version : {"2.00", "2.05", "2.0.1-beta", "3.0.1.0"}) {
    earlier.version = version;
    resolve({earlier}, true, nullptr);
 }
}
// A newer official runtime must restore the actual saved knob values, not
// merely accept a nonempty state or render a default reverb preset.
static void assertKeySpaceParameters(const juce::MemoryBlock& saved,const juce::MemoryBlock& captured,double expectedMix=-1) {
 auto component=[](const juce::MemoryBlock& bytes) {
    auto outer=juce::AudioProcessor::getXmlFromBinary(bytes.getData(),int(bytes.getSize()));
    assert(outer && outer->hasTagName("VST3PluginState"));
    auto* child=outer->getChildByName("IComponent");assert(child);
    juce::MemoryBlock inner;assert(inner.fromBase64Encoding(child->getAllSubText()));
    auto xml=juce::AudioProcessor::getXmlFromBinary(inner.getData(),int(inner.getSize()));
    assert(xml && xml->hasTagName("KeyspaceParams"));return xml;
 };
 auto before=component(saved),after=component(captured);int checked=0;
 for(auto* param:before->getChildIterator()) {
    if(!param->hasTagName("PARAM")) {
        auto* restored=after->getChildByName(param->getTagName());
        assert(restored && param->isEquivalentTo(restored,true));continue;
    }
    const auto id=param->getStringAttribute("id");
    auto* restored=after->getChildByAttribute("id",id);assert(restored);
    const auto wanted=(id=="reverbMix" && expectedMix>=0)?expectedMix:param->getDoubleAttribute("value");
    const auto delta=std::abs(wanted-restored->getDoubleAttribute("value"));
    if(delta>1e-5)std::cerr<<"KeySpace parameter not restored: "<<id<<" delta="<<delta<<std::endl;
    assert(delta<=1e-5);++checked;
 }
 assert(checked>=10);std::cout<<"KeySpace saved parameters restored: "<<checked<<std::endl;
}
class GainEffect final:public juce::AudioPluginInstance {
public:
 GainEffect():AudioPluginInstance(BusesProperties().withInput("In",juce::AudioChannelSet::stereo(),true).withOutput("Out",juce::AudioChannelSet::stereo(),true)){}
 void fillInPluginDescription(juce::PluginDescription& d)const override{d.name="Test gain";d.pluginFormatName="SF2 test effect";}
 const juce::String getName()const override{return "Test gain";}
 void prepareToPlay(double,int)override{}void releaseResources()override{}
 void processBlock(juce::AudioBuffer<float>& b,juce::MidiBuffer&)override{b.applyGain(gain);}
 bool acceptsMidi()const override{return false;}bool producesMidi()const override{return false;}
 double getTailLengthSeconds()const override{return 0;}bool hasEditor()const override{return false;}
 juce::AudioProcessorEditor* createEditor()override{return nullptr;}
 int getNumPrograms()override{return 1;}int getCurrentProgram()override{return 0;}void setCurrentProgram(int)override{}
 const juce::String getProgramName(int)override{return {};}void changeProgramName(int,const juce::String&)override{}
 void getStateInformation(juce::MemoryBlock& b)override{b.replaceAll(&gain,sizeof(gain));}
 void setStateInformation(const void* b,int n)override{assert(n==sizeof(gain));std::memcpy(&gain,b,sizeof(gain));}
 float gain=1;
};
class GainFormat final:public juce::AudioPluginFormat {
public:
 juce::String getName()const override{return "SF2 test effect";}
 void findAllTypesForFile(juce::OwnedArray<juce::PluginDescription>&,const juce::String&)override{}
 bool fileMightContainThisPluginType(const juce::String&)override{return true;}
 juce::String getNameOfPluginFromIdentifier(const juce::String& s)override{return s;}
 bool pluginNeedsRescanning(const juce::PluginDescription&)override{return false;}
 bool doesPluginStillExist(const juce::PluginDescription&)override{return true;}
 bool canScanForPlugins()const override{return false;}bool isTrivialToScan()const override{return true;}
 juce::StringArray searchPathsForPlugins(const juce::FileSearchPath&,bool,bool)override{return {};}
 juce::FileSearchPath getDefaultLocationsToSearch()override{return {};}
 bool requiresUnblockedMessageThreadDuringCreation(const juce::PluginDescription&)const override{return false;}
 void createPluginInstance(const juce::PluginDescription& d,double,int,PluginCreationCallback callback)override{
  if(d.name=="Fail")callback(nullptr,"Deliberate effect failure");else callback(std::make_unique<GainEffect>(),{});
 }
};

class Device final : public juce::AudioIODevice {
public:
    Device():AudioIODevice("Reset probe","Test"){}
    juce::StringArray getOutputChannelNames()override{return {"L","R"};}
    juce::StringArray getInputChannelNames()override{return {};}
    juce::Array<double> getAvailableSampleRates()override{return {48000.};}
    juce::Array<int> getAvailableBufferSizes()override{return {128};}
    int getDefaultBufferSize()override{return 128;}
    juce::String open(const juce::BigInteger&,const juce::BigInteger&,double,int)override{return {};}
    void close()override{}bool isOpen()override{return true;}
    void start(juce::AudioIODeviceCallback*)override{}void stop()override{}bool isPlaying()override{return true;}
    juce::String getLastError()override{return {};}
    int getCurrentBufferSizeSamples()override{return 128;}double getCurrentSampleRate()override{return 48000;}
    int getCurrentBitDepth()override{return 32;}
    juce::BigInteger getActiveOutputChannels()const override{return juce::BigInteger(3);}
    juce::BigInteger getActiveInputChannels()const override{return {};}
    int getOutputLatencyInSamples()override{return 0;}int getInputLatencyInSamples()override{return 0;}
};
}
namespace fengyin {
struct Sf2HostTestAccess {
 static void assertIdle(const PluginHostEngine& host) {
    assert(host.lastBreathMidiValue.load()<=0);
    for(const auto& note:host.activeNotes)assert(!note.load());
 }
 static void addTestEffect(PluginHostEngine& host){host.formatManager.addFormat(std::make_unique<sf2_test::GainFormat>());}
 static juce::Array<juce::PluginDescription> scanInstalledEffects(PluginHostEngine& host) {
    juce::Array<juce::PluginDescription> result;
    for(auto* format:host.formatManager.getFormats()) {
        if(format->getName()!="VST3")continue;
        for(const auto& path:format->searchPathsForPlugins(format->getDefaultLocationsToSearch(),true,false)) {
            juce::OwnedArray<juce::PluginDescription> found;format->findAllTypesForFile(found,path);
            for(const auto* description:found) {
                result.add(*description);
                std::cout<<"Installed effect scan: "<<description->name<<" manufacturer="<<description->manufacturerName<<" version="<<description->version<<" uid="<<description->uniqueId<<std::endl;
            }
        }
    }
    return result;
 }
 static double render(PluginHostEngine& host,int blocks=200,double* peak=nullptr,juce::OutputStream* capture=nullptr) {
    double energy=0;juce::AudioBuffer<float> audio(2,128);juce::MidiBuffer midi;
    for(int b=0;b<blocks;++b) {
        // Use production collector/player so queued controller reset/order are exercised.
        const juce::AudioIODeviceCallbackContext context{};
        host.player.audioDeviceIOCallbackWithContext(nullptr,0,audio.getArrayOfWritePointers(),2,128,context);
        for(int ch=0;ch<2;++ch)for(int n=0;n<128;++n){const auto v=audio.getSample(ch,n);assert(std::isfinite(v));if(peak)*peak=std::max(*peak,double(std::abs(v)));if(b>blocks/2)energy+=v*v;}
        if(capture)for(int n=0;n<128;++n)for(int ch=0;ch<2;++ch)capture->writeFloat(audio.getSample(ch,n));
    }
    return energy;
 }
 static void prepare(PluginHostEngine& host) {
    static sf2_test::Device device;
    host.player.audioDeviceAboutToStart(&device);
 }
 // Diagnostic only: identical notes, CC11 and callback path for every package.
 // Float PCM keeps an over-range original measurable instead of clipping it
 // during integer WAV encoding. This never applies gain to production audio.
 static void measureLevels(PluginHostEngine& host,const juce::String& id,const sf2::State& saved) {
    const auto folder=juce::SystemStats::getEnvironmentVariable("FENGYIN_SF2_LEVELS_DIR",{});
    if(folder.isEmpty())return;
    const juce::File root(folder);assert(root.createDirectory().wasOk());
    juce::Array<juce::var> rows;
    auto stamp=[](){return juce::Time::getMillisecondCounterHiRes();};
    for(float breath:{.25f,.5f,.8f,1.f}) {
        const auto file=root.getChildFile(id+"-"+juce::String(juce::roundToInt(breath*100))+".f32");assert(file.deleteFile());
        auto stream=file.createOutputStream();assert(stream);double peak=0;
        for(int note:{60,67,74}) {
            host.resetPerformance();render(host,1125);
            host.breathChanged(breath,stamp());host.noteOn(note,.01f,stamp());
            render(host,750,&peak,stream.get());
        }
        stream->flush();juce::DynamicObject::Ptr row=new juce::DynamicObject;
        row->setProperty("breath",breath);row->setProperty("peak",peak);row->setProperty("pcm",file.getFileName());rows.add(juce::var(row.get()));
    }
    host.resetPerformance();render(host,1125);double sweepPeak=0;
    // Chromatic range plus realistic overlapping legato transitions at full
    // breath. Both source transients and the complete reverb tail are included.
    for(int note=48;note<=84;++note) {
        host.breathChanged(1,stamp());host.noteOn(note,.01f,stamp());
        if(note>48)host.noteOff(note-1,stamp());
        render(host,375,&sweepPeak);
    }
    host.resetPerformance();render(host,1875,&sweepPeak);assertIdle(host);
    double fullFaderPeak=0;
    if(host.masterOutputService) {
        host.masterOutputService->setGain(1);
        for(int note=48;note<=84;++note) {
            host.breathChanged(1,stamp());host.noteOn(note,.01f,stamp());if(note>48)host.noteOff(note-1,stamp());
            render(host,375,&fullFaderPeak);
        }
        host.resetPerformance();render(host,1875,&fullFaderPeak);host.masterOutputService->setGain(.8f);render(host,10);
    }
    juce::DynamicObject::Ptr result=new juce::DynamicObject;
    result->setProperty("id",id);result->setProperty("gain",saved.gain);result->setProperty("boostDb",saved.boostDb);result->setProperty("dynamics",saved.dynamics);
    result->setProperty("sampleRate",48000);result->setProperty("channels",2);result->setProperty("fader",.8);result->setProperty("levels",rows);result->setProperty("fullBreathChromaticLegatoPeak",sweepPeak);
    result->setProperty("fullBreathFullFaderPeak",fullFaderPeak);
    assert(root.getChildFile(id+".json").replaceWithText(juce::JSON::toString(juce::var(result.get()))));
    assert(std::isfinite(sweepPeak) && sweepPeak > 0);
    assert(std::isfinite(fullFaderPeak) && fullFaderPeak > 0);
    for (const auto& row : rows) {
        const auto peak = double(row.getProperty("peak", 0));
        assert(std::isfinite(peak) && peak > 0);
    }
 }
};
}

static void testStageSound(const juce::PluginDescription& description, const juce::MemoryBlock& state)
{
    using namespace fengyin;
    sf2_test::Device device;
    const juce::CriticalSection callbackLock;
    StageSession stage;
    StagePedal pedal(stage);
    auto bank = std::make_shared<StageBank>();
    for (int group = 0; group < 2; ++group) {
        auto voices = std::make_unique<StageGroup>();
        for (int slot = 0; slot < (group == 0 ? 3 : 1); ++slot) {
            auto layer = std::make_unique<StageLayer>();
            bool done = false, loaded = false;
            layer->host.loadAsync(description, 48000, 128, state, [&](bool ok, const juce::String&) { loaded = ok; done = true; });
            const auto until = juce::Time::getMillisecondCounterHiRes() + 45000;
            while (!done && juce::Time::getMillisecondCounterHiRes() < until)
                juce::MessageManager::getInstance()->runDispatchLoopUntil(5);
            assert(done && loaded);
            layer->playable.set();
            layer->rangeKnown = true;
            voices->layers[size_t(slot)] = std::move(layer);
        }
        bank->groups.push_back(std::move(voices));
    }
    const auto fxPath = juce::SystemStats::getEnvironmentVariable("FENGYIN_SF2_TEST_REVERB", {});
    if (fxPath.isNotEmpty()) {
        juce::VST3PluginFormat format;
        juce::OwnedArray<juce::PluginDescription> types;
        format.findAllTypesForFile(types, fxPath);
        assert(types.size() == 1);
        juce::String error;
        bank->reverb = format.createInstanceFromDescription(*types[0], 48000, 128, error);
        assert(bank->reverb);
        bank->mix = proR2MixParameter(*bank->reverb);
        assert(bank->mix);
    }
    auto* const sharedReverb = bank->reverb.get();
    stage.installOnDevice(bank, 0, device, callbackLock);
    stage.setMix(.2f);
    assert(!bank->mix || std::abs(bank->mix->getValue() - .2f) < 1e-5f);
    stage.setMix(0);
    auto& voices = bank->groups.front()->layers;
    voices[1]->octave.store(12);
    voices[2]->octave.store(-12);
    voices[2]->delayMs.store(32);
    auto energy = [&](int blocks) {
        juce::AudioBuffer<float> result(2, 128);
        double power = 0;
        for (int i = 0; i < blocks; ++i) {
            assert(stage.render(result.getArrayOfWritePointers(), 2, 128, {}));
            for (int ch = 0; ch < 2; ++ch) for (int n = 0; n < 128; ++n) {
                const auto sample = result.getSample(ch, n);
                assert(std::isfinite(sample));
                power += static_cast<double>(sample) * sample;
            }
        }
        return power;
    };
    assert(energy(4) < 1e-12); // Prewarming must not leave a sounding note.
    auto stamp = [] { return juce::Time::getMillisecondCounterHiRes() * .001; };
    assert(stage.incomingNoteChannel(1));
    stage.breathChanged(.8f, stamp());
    stage.noteOn(69, .8f, stamp());
    assert(voices[0]->sounding[69] == 69 && voices[1]->sounding[69] == 81 && voices[2]->sounding[69] == 57);
    assert(energy(50) > 1e-7);
    stage.noteOff(69, stamp());
    for (auto& layer : voices) assert(layer->sounding[69] == -1);
    stage.setKey(2);
    voices[1]->playable.reset(83);
    stage.noteOn(69, .8f, stamp());
    assert(voices[0]->sounding[69] == 71 && voices[1]->octave.load() == 0 && voices[1]->sounding[69] == 71);
    assert(stage.rangeWarning.load() == 1);
    assert(stage.incomingNoteChannel(2) && stage.selected() == 1);
    assert(!stage.incomingNoteChannel(3) && stage.selected() == 1);
    stage.noteOn(69, .8f, stamp());
    assert(energy(50) > 1e-7);
    stage.followChannel.store(false);
    assert(pedal.open({}, 64, 65));
    for (int group : {0, 1}) {
        pedal.receive(juce::MidiMessage::controllerEvent(1, 65, 127));
        assert(stage.selected() == group);
        pedal.receive(juce::MidiMessage::controllerEvent(1, 65, 100));
        pedal.receive(juce::MidiMessage::controllerEvent(1, 65, 0));
        assert(stage.selected() == group);
    }
    pedal.receive(juce::MidiMessage::controllerEvent(1, 64, 127));
    assert(stage.selected() == 0 && sharedReverb == stage.current()->reverb.get());
    stage.resetPerformance();
    energy(20);
    bank->stop();
    std::cout << "Stage SF2 real PCM, shared FX, 3 layers, key, octaves, CC pedal and channel switching passed" << std::endl;
}

void testSf2Host(const juce::String& pluginPath,const juce::File& source)
{
 sf2_test::verifyPortableEffectResolution();
 using namespace fengyin;
 auto host=std::make_unique<PluginHostEngine>();
 juce::VST3PluginFormat format;juce::OwnedArray<juce::PluginDescription> list;
 format.findAllTypesForFile(list,pluginPath);assert(list.size()==1);
 auto description=*list[0];assert(instrumentDisplayName(description)==juce::String::fromUTF8("sf2格式音源"));
 juce::String hash;auto result=sf2::importResource(source,hash);if(result.failed())std::cerr<<result.getErrorMessage()<<std::endl;assert(result.wasOk());
 sf2::State state;state.boostDb=9;state.dynamics=80;state.hash=hash;state.name=source.getFileName();state.bytes=source.getSize();state.bank=0;state.program=juce::SystemStats::getEnvironmentVariable("FENGYIN_SF2_TEST_PROGRAM","0").getIntValue();
 auto load=[&](const juce::MemoryBlock& bytes,bool expected,std::optional<PluginHostEngine::Sf2LoadOptions> options={}) {
    bool done=false,success=false;juce::String error;
    host->loadAsync(description,48000,128,bytes,[&](bool ok,const juce::String& message){success=ok;error=message;done=true;},false,false,options);
    const auto deadline=juce::Time::getMillisecondCounterHiRes()+45000;
    while(!done && juce::Time::getMillisecondCounterHiRes()<deadline)juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
    if(!done || success!=expected)std::cerr<<"load failed: "<<error<<" done="<<done<<std::endl;
    assert(done && success==expected);
 };
 const auto vstState=[](const sf2::State& state) {
    juce::XmlElement root("VST3PluginState");
    root.createNewChildElement("IComponent")->addTextElement(state.encode().toBase64Encoding());
    juce::MemoryBlock bytes;juce::AudioProcessor::copyXmlToBinary(root,bytes);return bytes;
 };
 testStageSound(description,vstState(state));
 load(vstState(state),true);
 auto* original=host->getPlugin();assert(original);
 assert(original->getParameters().size()>=4);
 assert(original->getParameters()[2]->getName(128)==juce::String::fromUTF8("输出增益"));
 assert(original->getParameters()[3]->getName(128)==juce::String::fromUTF8("气息动态"));
 // Real dynamic VST3 exposes normalised hosted parameters (not native
 // RangedAudioParameter objects), plus the wrapper's bypass parameter.
 original->getParameters()[2]->setValueNotifyingHost(.5f);
 original->getParameters()[3]->setValueNotifyingHost(.8f);
 Sf2HostTestAccess::prepare(*host);
 Sf2HostTestAccess::render(*host,5);
 auto captured=host->captureInstrumentState();auto decoded=sf2::State::decode(captured.getData(),int(captured.getSize()));
 assert(decoded && decoded->hasResource() && decoded->ready && decoded->bytes==state.bytes && std::abs(decoded->boostDb-9)<1e-4f && std::abs(decoded->dynamics-80)<1e-4f);
 auto stamp=[] {return juce::Time::getMillisecondCounterHiRes()*.001;};
 host->breathChanged(.8f,stamp());host->noteOn(69,.8f,stamp());
 const auto loud=Sf2HostTestAccess::render(*host);assert(loud>0.00001);
 host->noteOn(71,.8f,stamp());host->noteOff(69,stamp());host->breathChanged(.3f,stamp());
 const auto soft=Sf2HostTestAccess::render(*host);assert(soft<loud*.5 && soft>0);
 host->breathChanged(0,stamp());host->noteOff(71,stamp());assert(Sf2HostTestAccess::render(*host)<loud*.00001);
 // A wind controller can send a very low attack velocity before breath rises.
 // Exercise the real input service, collector, graph and dynamically loaded
 // VST3: the first note of EVERY phrase must follow later breath, not retain
 // the near-zero attack volume for its entire lifetime.
 {
    auto input=std::make_unique<MidiInputService>(false);
    input->attachExternal("sf2-response-test","Test wind controller");
    input->setBreathController(2);input->setPerformanceSink(host.get());
    auto send=[&](juce::MidiMessage m){m.setTimeStamp(stamp());input->acceptExternalMessage(m);};
    double reference=0;
    for(int velocity : {100,1,2,5,20,64,127,1}) {
        send(juce::MidiMessage::controllerEvent(1,2,0));
        send(juce::MidiMessage::noteOn(1,69,juce::uint8(velocity)));
        assert(Sf2HostTestAccess::render(*host,20)<1e-8);
        send(juce::MidiMessage::controllerEvent(1,2,100));
        const auto first=Sf2HostTestAccess::render(*host);
        if(!reference)reference=first;
        std::cout<<"SF2 full input first note: velocity="<<velocity<<" energy="<<first<<" ratio="<<first/reference<<std::endl;
        assert(first>reference*.95 && first<reference*1.05);
        send(juce::MidiMessage::noteOn(1,71,juce::uint8(100)));
        send(juce::MidiMessage::noteOff(1,69));
        send(juce::MidiMessage::controllerEvent(1,2,25));
        const auto weaker=Sf2HostTestAccess::render(*host);assert(weaker>0 && weaker<first*.5);
        send(juce::MidiMessage::controllerEvent(1,2,0));
        send(juce::MidiMessage::noteOff(1,71));
        assert(Sf2HostTestAccess::render(*host)<first*1e-8);
    }
    input->setPerformanceSink(nullptr);
 }
 captured=host->captureInstrumentState();decoded=sf2::State::decode(captured.getData(),int(captured.getSize()));assert(decoded&&decoded->ready);
 SoundPreset preset;preset.id=juce::Uuid().toString();preset.name="SF2 roundtrip";preset.pluginBrand="sf2";preset.instrumentKey="sf2-engine";
 preset.instrumentChineseName=juce::String::fromUTF8("测试笛");preset.pluginIdentifier=description.createIdentifierString();
 preset.instrumentDescriptionXml=description.createXml()->toString();preset.instrumentState=captured;
 juce::TemporaryFile pack(".fytonepack"),bundle(".zip");assert(TonePackage::write(preset,pack.getFile()));
 juce::String error;auto read=TonePackage::read(pack.getFile(),error);if(!read)std::cerr<<"package read: "<<error<<std::endl;assert(read && read->instrumentState==captured);
 assert(TonePackage::writeWithSf2(preset,bundle.getFile()));juce::ZipFile z(bundle.getFile());assert(z.getNumEntries()==3);
 assert(z.getIndexOfFileName(juce::String::fromUTF8("音色方案.fytonepack"))>=0);
 assert(z.getIndexOfFileName(juce::String::fromUTF8("使用说明.txt"))>=0);
 load(read->instrumentState,true);Sf2HostTestAccess::prepare(*host);Sf2HostTestAccess::render(*host,5);
 host->breathChanged(.8f,stamp());host->noteOn(69,.8f,stamp());const auto reloaded=Sf2HostTestAccess::render(*host);assert(std::abs(loud-reloaded)<loud*.01);
 host->resetPerformance();Sf2HostTestAccess::render(*host);
 original=host->getPlugin();auto invalid=state;invalid.hash=juce::String::repeatedString("0",64);
 load(vstState(invalid),false);assert(host->getPlugin()==original);
 host->breathChanged(.8f,stamp());host->noteOn(69,.8f,stamp());assert(Sf2HostTestAccess::render(*host)>0);
 host->resetPerformance();Sf2HostTestAccess::render(*host);
 // Actual SF2 VST3 + deterministic effect through production async graph transaction.
 Sf2HostTestAccess::addTestEffect(*host);
 juce::PluginDescription fx;fx.name="Test gain";fx.pluginFormatName="SF2 test effect";fx.uniqueId=98217;
 EffectChainState effect;effect.descriptionXml=fx.createXml()->toString();float half=.5f;effect.state.replaceAll(&half,sizeof(half));
 PluginHostEngine::Sf2LoadOptions options;options.effects={effect,effect};
 load(read->instrumentState,true,options);Sf2HostTestAccess::prepare(*host);Sf2HostTestAccess::render(*host,5);
 host->breathChanged(.8f,stamp());host->noteOn(69,.8f,stamp());const auto withEffects=Sf2HostTestAccess::render(*host);
 assert(std::abs(withEffects-loud/16)<loud*.001);
 assert(host->captureEffectChain().size()==2 && host->captureEffectChain()[0].state==effect.state);
 // A ready SF2 with a broken effect must retain the old whole chain and sound.
 host->resetPerformance();Sf2HostTestAccess::render(*host);original=host->getPlugin();
 fx.name="Fail";options.effects[1].descriptionXml=fx.createXml()->toString();load(read->instrumentState,false,options);
 assert(host->getPlugin()==original && host->captureEffectChain().size()==2);
 host->breathChanged(.8f,stamp());host->noteOn(69,.8f,stamp());assert(Sf2HostTestAccess::render(*host)>0);
 // Held phrase must remain audible while the ready candidate waits for release.
 bool done=false;host->loadAsync(description,48000,128,read->instrumentState,[&](bool ok,const juce::String&){assert(ok);done=true;});
 const auto waitUntil=juce::Time::getMillisecondCounterHiRes()+1800;
 while(juce::Time::getMillisecondCounterHiRes()<waitUntil){Sf2HostTestAccess::render(*host,1);juce::MessageManager::getInstance()->runDispatchLoopUntil(5);}
 assert(!done && host->getPlugin()==original && Sf2HostTestAccess::render(*host)>0);
 host->resetPerformance();Sf2HostTestAccess::render(*host);
 const auto deadline=juce::Time::getMillisecondCounterHiRes()+10000;
 while(!done && juce::Time::getMillisecondCounterHiRes()<deadline)juce::MessageManager::getInstance()->runDispatchLoopUntil(5);
 assert(done && host->captureEffectChain().empty());
 const auto reverbPath=juce::SystemStats::getEnvironmentVariable("FENGYIN_SF2_TEST_REVERB",{});
 if(reverbPath.isNotEmpty()) {
    juce::OwnedArray<juce::PluginDescription> reverbTypes;format.findAllTypesForFile(reverbTypes,reverbPath);
    assert(reverbTypes.size()==1);
    PluginHostEngine::Sf2LoadOptions realEffects;EffectChainState reverbState;
    reverbState.descriptionXml=reverbTypes[0]->createXml()->toString();realEffects.effects={reverbState};
    auto master=std::make_unique<MasterOutputService>();master->setSampleRate(48000);master->setReverbMix(0);
    host->setMasterOutputService(master.get());realEffects.performanceReverb=true;realEffects.reverbMix=.2f;
    load(read->instrumentState,true,realEffects);Sf2HostTestAccess::prepare(*host);Sf2HostTestAccess::render(*host,5);
    assert(host->performanceReverbAvailable());assert(std::abs(host->getPerformanceReverbMix()-.2f)<.00001f);
    host->breathChanged(.8f,stamp());host->noteOn(69,.8f,stamp());assert(Sf2HostTestAccess::render(*host)>0);
    assert(host->setPerformanceReverbMix(.35f));realEffects.reverbMix=.35f;realEffects.effects=host->captureEffectChain();
    assert(realEffects.effects.size()==1 && realEffects.effects[0].state.getSize()>0);
    host->resetPerformance();Sf2HostTestAccess::render(*host);
    load(read->instrumentState,true,realEffects);Sf2HostTestAccess::prepare(*host);Sf2HostTestAccess::render(*host,5);
    assert(std::abs(host->getPerformanceReverbMix()-.35f)<.00001f);
    host->breathChanged(.8f,stamp());host->noteOn(69,.8f,stamp());assert(Sf2HostTestAccess::render(*host)>0);
    host->resetPerformance();Sf2HostTestAccess::render(*host);Sf2HostTestAccess::assertIdle(*host);
    host->unload();host->setMasterOutputService(nullptr);
    std::cout<<"SF2 actual Pro-R2 complete chain, PCM, Mix and full effect-state reload passed\n";
 }
 host->unload();
 const auto submitted=juce::SystemStats::getEnvironmentVariable("FENGYIN_SF2_SUBMITTED",{});
 if(submitted.isNotEmpty()) {
    Sf2HostTestAccess::assertIdle(*host);
    const bool dryDiagnostic=juce::SystemStats::getEnvironmentVariable("FENGYIN_SF2_SUBMITTED_DRY_ONLY",{})=="1";
   #if JUCE_WINDOWS
    assert(!dryDiagnostic); // Windows release gate MUST instantiate every effect.
   #endif
    const auto root=juce::File(submitted);
    const auto installedEffects=dryDiagnostic?juce::Array<juce::PluginDescription>{}:Sf2HostTestAccess::scanInstalledEffects(*host);
    int count=0;
    for(const auto& tone:publishedToneCatalog) {
        if(tone.kind!=PublishedToneKind::sf2Package)continue;
        juce::String error;
        auto preset=TonePackage::read(root.getChildFile("assets/tone-packages/"+juce::String(tone.assetName.data())),error);
        if(!preset)std::cerr<<tone.id.data()<<": "<<error<<std::endl;
        assert(preset && preset->pluginBrand=="sf2");
        if(!dryDiagnostic) {
            const auto originalEffects=preset->effects;
            const auto resolution=resolvePresetEffects(preset->effects,installedEffects,preset->djSource.enabled||preset->performanceReverb);
            if(!resolution.success)std::cerr<<"Effect scan/version resolution failed: "<<resolution.required.name<<" found "<<resolution.availableVersion<<std::endl;
            assert(resolution.success);
            for(size_t i=0;i<preset->effects.size();++i)assert(preset->effects[i].state==originalEffects[i].state && preset->effects[i].bypassed==originalEffects[i].bypassed);
        }
        const auto expected=sf2::State::decode(preset->instrumentState.getData(),int(preset->instrumentState.getSize()));assert(expected);
        juce::String importedHash;
        assert(sf2::importResource(root.getChildFile("assets/sf2/"+expected->hash+".sf2"),importedHash).wasOk());
        assert(importedHash==expected->hash);
        std::unique_ptr<MasterOutputService> exactMaster;
        if(!dryDiagnostic) {
            exactMaster=std::make_unique<MasterOutputService>();exactMaster->setSampleRate(48000);
            ToneStyleSettings settings;
            settings.tone=preset->eqTone;settings.warmth=preset->warmth;settings.reverbMix=preset->reverbMix;
            settings.compressionThreshold=preset->compressionThreshold;settings.compressionRatio=preset->compressionRatio;
            settings.saturation=preset->saturation;settings.harshControl=preset->harshControl;
            settings.reverbRoomSize=preset->reverbRoomSize;settings.reverbDamping=preset->reverbDamping;settings.reverbWidth=preset->reverbWidth;
            settings.outputGain=preset->outputGain;settings.bass=preset->bass;settings.air=preset->air;
            exactMaster->setToneStyle(settings);host->setMasterOutputService(exactMaster.get());
        }
        // This is the same transactional options used by MainComponent::loadPreset:
        // the actual private VST3 and ALL of this exact package's serial effects.
        applyPublishedReverbDefault(tone.kind,*preset);
        PluginHostEngine::Sf2LoadOptions exact{preset->effects,preset->performanceReverb,preset->reverbMix};
        if(dryDiagnostic){exact.effects.clear();exact.performanceReverb=false;exact.reverbMix=0;}
        std::cout<<"Loading submitted package: "<<tone.id.data()<<" effects="<<exact.effects.size()<<std::endl;
        load(preset->instrumentState,true,exact);Sf2HostTestAccess::prepare(*host);Sf2HostTestAccess::render(*host,10);
        if(!dryDiagnostic){
            assert(host->performanceReverbAvailable());
            for(float value:{.2f,0.f,.8f,1.f,.2f}){
                assert(host->setPerformanceReverbMix(value));
                Sf2HostTestAccess::render(*host,3);assert(std::abs(host->getPerformanceReverbMix()-value)<.0002f);
            }
        }
        auto captured=host->captureInstrumentState();const auto actual=sf2::State::decode(captured.getData(),int(captured.getSize()));
        assert(actual && actual->ready && actual->hash==expected->hash && actual->bank==expected->bank && actual->program==expected->program);
        // A supported decimal 0.01 step can round by one float ULP during
        // VST3 normalise/snap/denormalise. Reject meaningful changes while
        // retaining the strict checks on every other submitted parameter.
        assert(std::abs(actual->gain-expected->gain)<1e-6f && actual->boostDb==expected->boostDb && actual->dynamics==expected->dynamics && actual->bend==expected->bend);
        auto effects=host->captureEffectChain();assert(effects.size()==(dryDiagnostic?0:preset->effects.size()));
        for(size_t i=0;i<effects.size();++i){
            assert(effects[i].bypassed==preset->effects[i].bypassed);assert(effects[i].state.getSize()>32);
            if(juce::parseXML(preset->effects[i].descriptionXml)->getStringAttribute("name")=="KeySpace")
                sf2_test::assertKeySpaceParameters(preset->effects[i].state,effects[i].state,.2);
        }
        double peak=0;host->breathChanged(.8f,stamp());host->noteOn(69,.01f,stamp());const auto first=Sf2HostTestAccess::render(*host,200,&peak);
        assert(first>1e-8);
        host->noteOn(71,.8f,stamp());host->noteOff(69,stamp());host->breathChanged(.25f,stamp());const auto tail=Sf2HostTestAccess::render(*host);
        // Effects can carry an audible tail; do not mistake reverb decay for a
        // broken CC11 curve. Direct SF2 scaling has dedicated isolated tests.
        assert(std::isfinite(tail));host->breathChanged(0,stamp());host->noteOff(71,stamp());Sf2HostTestAccess::render(*host,400);
        auto reloaded=*preset;reloaded.instrumentState=captured;reloaded.effects=effects;
        const auto copy=juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("fy149-chain-", ".fytonepack",false);
        assert(TonePackage::write(reloaded,copy));const auto roundtrip=TonePackage::read(copy,error);assert(roundtrip && roundtrip->instrumentState==captured);
        exact.effects=roundtrip->effects;host->resetPerformance();Sf2HostTestAccess::render(*host);
        load(roundtrip->instrumentState,true,exact);Sf2HostTestAccess::prepare(*host);Sf2HostTestAccess::render(*host,10);
        host->breathChanged(.8f,stamp());host->noteOn(69,.01f,stamp());assert(Sf2HostTestAccess::render(*host)>1e-8);
        Sf2HostTestAccess::measureLevels(*host,juce::String(tone.id.data()),*expected);
        host->resetPerformance();Sf2HostTestAccess::render(*host);host->unload();host->setMasterOutputService(nullptr);assert(copy.deleteFile());++count;
        std::cout<<tone.id.data()<<" exact submitted SF2, "<<(dryDiagnostic?"DRY instrument only (effects deliberately not tested)":"actual effects/state")<<", low-velocity first note, package export/reload and PCM passed energy="<<first<<" peak="<<peak<<std::endl;
    }
    assert(count==8); // Accordion now uses Kontakt. Legacy SF2 resources remain installed.
    if(!dryDiagnostic) {
        juce::String error;auto kensa=TonePackage::read(root.getChildFile("assets/tone-packages/kontakt-kensa.fytonepack"),error);assert(kensa);
        assert(resolvePresetEffects(kensa->effects,installedEffects,kensa->djSource.enabled||kensa->performanceReverb).success);
        // Effect-only compatibility check: the fixture supplies the source
        // audio. This is explicitly not a Kontakt/library listening test.
        auto kensaMaster=std::make_unique<MasterOutputService>();kensaMaster->setSampleRate(48000);
        ToneStyleSettings settings;
        settings.tone=kensa->eqTone;settings.warmth=kensa->warmth;settings.reverbMix=kensa->reverbMix;
        settings.compressionThreshold=kensa->compressionThreshold;settings.compressionRatio=kensa->compressionRatio;
        settings.saturation=kensa->saturation;settings.harshControl=kensa->harshControl;
        settings.reverbRoomSize=kensa->reverbRoomSize;settings.reverbDamping=kensa->reverbDamping;settings.reverbWidth=kensa->reverbWidth;
        settings.outputGain=kensa->outputGain;settings.bass=kensa->bass;settings.air=kensa->air;
        kensaMaster->setToneStyle(settings);host->setMasterOutputService(kensaMaster.get());
        PluginHostEngine::Sf2LoadOptions options{kensa->effects,kensa->performanceReverb,kensa->reverbMix};
        load(vstState(state),true,options);Sf2HostTestAccess::prepare(*host);
        assert(host->performanceReverbAvailable());assert(host->setPerformanceReverbMix(.8f));Sf2HostTestAccess::render(*host,8);
        const auto effects=host->captureEffectChain();assert(effects.size()==kensa->effects.size());int checked=0;
        for(size_t i=0;i<effects.size();++i) {
            assert(effects[i].bypassed==kensa->effects[i].bypassed);
            if(juce::parseXML(kensa->effects[i].descriptionXml)->getStringAttribute("name")=="KeySpace") {
                sf2_test::assertKeySpaceParameters(kensa->effects[i].state,effects[i].state,.8);++checked;
            }
        }
        assert(checked==1);host->breathChanged(.8f,stamp());host->noteOn(69,.8f,stamp());assert(Sf2HostTestAccess::render(*host)>1e-8);
        host->resetPerformance();Sf2HostTestAccess::render(*host);host->unload();host->setMasterOutputService(nullptr);
        std::cout<<"1130 Kensa effect-only exact saved values/bypass and fixture PCM passed; Kontakt is not tested here"<<std::endl;
    }
 }
 std::cout<<"SF2 real VST3/production host: legato CC11, zero, state/package/bundle, reload PCM and failed-candidate/whole-effect-chain retention and held-phrase commit passed\n";
}
