#include "TonePackage.h"
#include "PerformanceReverb.h"
#include "PublishedToneCatalog.h"
#include "DjSourceRouting.h"
#include "PresetEffectResolution.h"
#include <cassert>
#include <cmath>
#include <iostream>

void testActualReverbHost(const juce::PluginDescription&,const juce::MemoryBlock&);
void testPerformanceReverbPlugin(const juce::String& path,const juce::String& outputDirectory)
{
    juce::VST3PluginFormat scanner;
    juce::OwnedArray<juce::PluginDescription> types;scanner.findAllTypesForFile(types,path);
    assert(types.size()>0);
    const auto& description=*types[0];
    assert(description.manufacturerName=="FabFilter" && description.name.containsIgnoreCase("Pro-R 2"));
    juce::AudioPluginFormatManager formats;formats.addFormat(std::make_unique<juce::VST3PluginFormat>());
    const juce::Array<juce::PluginDescription> scan{description};
    assert(fengyin::selectStageReverb(scan, formats) == &scan.getReference(0));
    juce::String error;auto p=formats.createPluginInstance(description,48000,128,error);
    assert(p);
    auto* mix=fengyin::proR2MixParameter(*p);
    for(auto* param:p->getParameters()) if(param->getName(128).containsIgnoreCase("mix"))
        std::cout<<param->getName(128)<<" text(0,.2,1)="<<param->getText(0,64)<<","<<param->getText(.2f,64)<<","<<param->getText(1,64)<<std::endl;
    assert(mix);
    const auto out=juce::File(outputDirectory);assert(out.createDirectory().wasOk());
    p->setPlayConfigDetails(2,2,48000,128);p->prepareToPlay(48000,128);
    const auto flush=[&](){juce::AudioBuffer<float> b(2,128);juce::MidiBuffer m;b.clear();p->processBlock(b,m);};
    const auto save=[&](const char* name){flush();
        juce::MemoryBlock state;p->getStateInformation(state);assert(state.getSize()>32);
        assert(out.getChildFile(name).replaceWithData(state.getData(),state.getSize()));
    };
    const auto checkChange=[&](float value){
        std::vector<float> before;for(auto* param:p->getParameters())before.push_back(param->getValue());
        mix->setValueNotifyingHost(value);
        assert(std::abs(mix->getValue()-value)<.0001f);
        size_t i=0;for(auto* param:p->getParameters()) {
            if(param!=mix)assert(std::abs(before[i]-param->getValue())<.00001f);++i;
        }
    };
    checkChange(.2f);save("default-20.juce-state");
    const auto root=juce::File(juce::String::fromUTF8(__FILE__)).getParentDirectory().getParentDirectory();
    juce::MemoryBlock state;assert(root.getChildFile("tests/fixtures/pror2-source-mix-baseline.juce-state").loadFileAsData(state));
    p->setStateInformation(state.getData(),static_cast<int>(state.getSize()));
    save("source-before.juce-state");checkChange(.2f);save("source-20.juce-state");
    std::vector<float> saved;for(auto* param:p->getParameters())saved.push_back(param->getValue());
    juce::MemoryBlock roundtrip;p->getStateInformation(roundtrip);
    checkChange(.8f);flush();p->setStateInformation(roundtrip.getData(),static_cast<int>(roundtrip.getSize()));
    size_t index=0;for(auto* param:p->getParameters())assert(std::abs(saved[index++]-param->getValue())<.00001f);
    assert(std::abs(mix->getValue()-.2f)<.00001f);
    juce::AudioBuffer<float> buffer(2,128);juce::MidiBuffer midi;
    for(float value:{0.f,.2f,.5f,1.f,.2f}) {
        checkChange(value);double energy=0;
        for(int block=0;block<750;++block) {
            for(int c=0;c<2;++c)for(int n=0;n<128;++n)buffer.setSample(c,n,.1f*std::sin(float(block*128+n)*.04f));
            p->processBlock(buffer,midi);
            for(int c=0;c<2;++c)for(int n=0;n<128;++n){const auto x=buffer.getSample(c,n);assert(std::isfinite(x));energy+=double(x)*x;}
        }
        assert(energy>1);std::cout<<"Mix "<<value<<" energy "<<energy<<std::endl;
    }
    assert(out.getChildFile("description.xml").replaceWithText(description.createXml()->toString()));
    // Test the audible insert of every published package, including chains
    // which have a second, intentionally bypassed reverb or a following insert.
    juce::OwnedArray<juce::PluginDescription> keyTypes;
    auto keyPath=juce::SystemStats::getEnvironmentVariable("FENGYIN_KEYSPACE_VST3",{});
    auto keyFile=juce::File(keyPath);
    if(keyFile.getParentDirectory().getParentDirectory().getFileName()=="Contents")
        keyFile=keyFile.getParentDirectory().getParentDirectory().getParentDirectory();
    scanner.findAllTypesForFile(keyTypes,keyFile.getFullPathName());
    assert(keyTypes.size() && fengyin::performanceReverbType(*keyTypes[0])==fengyin::PerformanceReverbType::keySpace);
    auto keyPlugin=formats.createPluginInstance(*keyTypes[0],48000,128,error);
    assert(keyPlugin);
    keyPlugin->setPlayConfigDetails(2,2,48000,128);keyPlugin->prepareToPlay(48000,128);
    int fabCount=0,keyCount=0;
    juce::Array<juce::var> results;
    for(const auto& tone:fengyin::publishedToneCatalog){
        std::cout << "Restoring factory reverb " << tone.id << std::endl;
        auto preset=fengyin::TonePackage::read(root.getChildFile("assets/tone-packages/"+juce::String(tone.assetName.data())),error);
        assert(preset);
        fengyin::applyPublishedReverbDefault(tone.kind,*preset);
        assert(preset->performanceReverb && std::abs(preset->reverbMix-.2f)<1e-5f);
        int targets=0;
        for(const auto& fx:preset->effects){
            auto xml=juce::parseXML(fx.descriptionXml);juce::PluginDescription required;
            assert(xml && required.loadFromXml(*xml));
            auto kind=fengyin::performanceReverbType(required);
            if(fx.bypassed || kind==fengyin::PerformanceReverbType::other)continue;
            ++targets;
            const bool isFab=kind==fengyin::PerformanceReverbType::proR2;
            const auto& installed = isFab ? description : *keyTypes[0];
            fengyin::EffectChainStates resolved{fx};
            assert(fengyin::resolvePresetEffects(resolved, {installed},
                   preset->djSource.enabled || preset->performanceReverb).success);
            assert(resolved[0].descriptionXml == installed.createXml()->toString());
            assert(resolved[0].state == fx.state && resolved[0].bypassed == fx.bypassed);
            auto& actual=isFab?*p:*keyPlugin;
            const auto& state = resolved[0].state;
            actual.setStateInformation(state.getData(),int(state.getSize()));
            auto* wet=fengyin::performanceMixParameter(required,actual);assert(wet);
            auto process=[&](){juce::AudioBuffer<float> data(2,128);data.clear();juce::MidiBuffer events;actual.processBlock(data,events);};
            process();
            for(float value:{.2f,0.f,.8f,1.f,.2f}){
                std::vector<float> original;
                for(auto* param:actual.getParameters())original.push_back(param->getValue());
                wet->setValueNotifyingHost(value);process();
                assert(std::abs(wet->getValue()-value)<.0002f);
                size_t j=0;for(auto* param:actual.getParameters()){
                    if(param!=wet && !param->isMetaParameter() && param->isAutomatable())
                        assert(std::abs(param->getValue()-original[j])<1e-5f);
                    ++j;
                }
            }
            auto response=[&](float wetValue){
                // Fresh plugin instance per measurement excludes previous tails.
                auto instance=formats.createPluginInstance(installed,48000,128,error);assert(instance);
                instance->setPlayConfigDetails(2,2,48000,128);instance->prepareToPlay(48000,128);
                instance->setStateInformation(state.getData(),int(state.getSize()));
                auto* param=fengyin::performanceMixParameter(required,*instance);assert(param);
                param->setValueNotifyingHost(wetValue);
                std::vector<float> signal;juce::MidiBuffer events;juce::AudioBuffer<float> audio(2,128);
                for(int block=0;block<200;++block){
                    audio.clear();
                    if(block>=8 && block<22)for(int n=0;n<128;++n)
                        for(int ch=0;ch<2;++ch)audio.setSample(ch,n,.2f*std::sin(float(128*block+n)*.071f));
                    instance->processBlock(audio,events);
                    auto* data=audio.getReadPointer(0);
                    signal.insert(signal.end(),data,data+128);
                }
                instance->releaseResources();return signal;
            };
            auto dry=response(0),room=response(.8f);
            double difference=0, dryEnergy=0, wetEnergy=0;
            for(size_t j=0;j<dry.size();++j){
                assert(std::isfinite(dry[j]) && std::isfinite(room[j]));
                difference+=std::pow(double(dry[j])-room[j],2);
                dryEnergy+=double(dry[j])*dry[j];
                wetEnergy+=double(room[j])*room[j];
            }
            assert(difference>1e-6 && dryEnergy>1e-6 && wetEnergy>1e-6);
            juce::DynamicObject::Ptr row=new juce::DynamicObject();
            row->setProperty("id",juce::String(tone.id.data()));row->setProperty("effect",required.name);row->setProperty("pcmDifference",difference);
            row->setProperty("installedVersion",installed.version);
            results.add(juce::var(row.get()));
            std::cout << "Verified " << tone.id << ", wet/dry PCM difference " << difference << std::endl;
            if(isFab)++fabCount;else ++keyCount;
        }
        assert(targets==1);
    }
    assert(fabCount==63 && keyCount==6 && results.size()==69);
    assert(out.getChildFile("all-69-reverb.json").replaceWithText(juce::JSON::toString(juce::var(results))));
    keyPlugin->releaseResources();
    p->releaseResources();
    testActualReverbHost(description,roundtrip);
    std::cout<<"Actual Pro-R2 production async host restore, immediate save, 0/20/80/100%, bypass and failed replacement PASS"<<std::endl;
    std::cout<<"Pro-R2 actual Mix/other-parameter preservation/full-state reload/finite processing PASS"<<std::endl;
}
