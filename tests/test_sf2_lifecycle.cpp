#include "Sf2Processor.h"
#include <cassert>
#include <iostream>
using namespace fengyin::sf2;

#if JUCE_WINDOWS
int wmain(int argc,wchar_t** argv)
#else
int main(int argc,char** argv)
#endif
{
    if(argc!=3)return 2;
    juce::ScopedJuceInitialiser_GUI init;
    #if JUCE_WINDOWS
    const auto arg=[&](int i){return juce::String(argv[i]);};
#else
    const auto arg=[&](int i){return juce::String::fromUTF8(argv[i]);};
#endif
    const juce::File single(arg(1)),multi(arg(2));
    // Repair only from a verified matching source; deduplicate without touching
    // unrelated resources. Use a private test directory, never a user's bank.
    const auto resourceTest=juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("fy-sf2-resource-"+juce::Uuid().toString());
    juce::String resourceHash;
    assert(importResource(single,resourceHash,resourceTest).wasOk());
    const auto managed=resourceFile(resourceHash,resourceTest);
    const auto originalTime=managed.getLastModificationTime();
    assert(importResource(single,resourceHash,resourceTest).wasOk() && managed.getLastModificationTime()==originalTime);
    assert(managed.replaceWithText("damaged"));
    assert(importResource(single,resourceHash,resourceTest).wasOk() && juce::SHA256(managed).toHexString()==resourceHash);
    auto unrelated=resourceTest.getChildFile("keep.txt");unrelated.replaceWithText("keep");
    juce::MemoryBlock truncated;assert(single.loadFileAsData(truncated));truncated.setSize(truncated.getSize()-17);
    const auto broken=resourceTest.getChildFile("truncated.sf2");assert(broken.replaceWithData(truncated.getData(),truncated.getSize()));
    assert(validateFile(broken).failed() && importResource(broken,resourceHash,resourceTest).failed());
    assert(unrelated.loadFileAsString()=="keep");assert(resourceTest.deleteRecursively());
    // Legacy SF2 states retain original gain/bend; only absent new controls
    // receive the documented defaults. Invalid controls cannot load silently.
    State old;old.gain=.73f;old.bend=7;
    auto oldBytes=old.encode();auto oldXml=juce::AudioProcessor::getXmlFromBinary(oldBytes.getData(),int(oldBytes.getSize()));
    oldXml->removeAttribute("boostDb");oldXml->removeAttribute("dynamics");
    juce::AudioProcessor::copyXmlToBinary(*oldXml,oldBytes);
    auto migrated=State::decode(oldBytes.getData(),int(oldBytes.getSize()));
    assert(migrated && migrated->gain==.73f && migrated->bend==7 && migrated->boostDb==6 && migrated->dynamics==65);
    for(const auto* field:{"boostDb","dynamics"}) {
        oldXml->setAttribute(field,999.);juce::AudioProcessor::copyXmlToBinary(*oldXml,oldBytes);
        assert(!State::decode(oldBytes.getData(),int(oldBytes.getSize())));oldXml->removeAttribute(field);
    }
    Processor p;p.prepareToPlay(48000,128);
    juce::AudioBuffer<float> audio(2,128);juce::MidiBuffer midi;
    auto render=[&](int blocks=1){double energy=0;for(int i=0;i<blocks;++i){p.processBlock(audio,midi);
        for(int ch=0;ch<2;++ch)for(int n=0;n<128;++n){auto v=audio.getSample(ch,n);assert(std::isfinite(v));energy+=v*v;}}
        return energy;};
    auto send=[&](juce::MidiMessage message){midi.addEvent(message,0);render();};
    auto wait=[&](auto condition){auto deadline=juce::Time::getMillisecondCounterHiRes()+12000;
        while(!condition() && juce::Time::getMillisecondCounterHiRes()<deadline){render();juce::MessageManager::getInstance()->runDispatchLoopUntil(5);}
        if(!condition())std::cerr<<p.statusText()<<std::endl;assert(condition());};
    p.chooseFile(single);wait([&]{return p.snapshot().ready;});auto original=p.snapshot();
    send(juce::MidiMessage::controllerEvent(1,11,100));send(juce::MidiMessage::noteOn(1,69,juce::uint8(90)));
    assert(render(200)>0);
    p.chooseFile(multi);wait([&]{return p.availablePresets().isArray()&&p.availablePresets().getArray()->size()==2;});
    // Choosing a multi-preset file must not silently pick one or let the
    // tuner save the old voice under the new filename.
    wait([&]{return p.statusText().contains(juce::String::fromUTF8("请选择"));});
    assert(!p.snapshot().ready && render(200)>0);
    p.cancelLoad();assert(p.snapshot().ready && p.snapshot().hash==original.hash);
    assert(p.availablePresets().getArray()->size()==1);
    p.chooseFile(multi);wait([&]{return p.statusText().contains(juce::String::fromUTF8("请选择"));});
    p.choosePreset(0,1);wait([&]{return p.snapshot().prepared;});
    assert(!p.snapshot().ready && render(200)>0); // held phrase stays audible
    send(juce::MidiMessage::controllerEvent(1,11,0));send(juce::MidiMessage::noteOff(1,69));
    wait([&]{return p.snapshot().ready;});assert(p.snapshot().program==1 && p.snapshot().hash!=original.hash);
    auto setParameter=[&](int index,float value){auto* v=dynamic_cast<juce::RangedAudioParameter*>(p.getParameters()[index]);assert(v);v->setValueNotifyingHost(v->convertTo0to1(value));};
    assert(p.getParameters().size()==4);
    setParameter(0,1);setParameter(2,0);setParameter(3,0);
    send(juce::MidiMessage::controllerEvent(1,11,127));send(juce::MidiMessage::noteOn(1,69,juce::uint8(1)));
    render(80);const auto neutralEnergy=render(200);
    setParameter(2,6);render(80);const auto boostedEnergy=render(200);
    assert(boostedEnergy/neutralEnergy>3.9 && boostedEnergy/neutralEnergy<4.1);
    send(juce::MidiMessage::controllerEvent(1,11,64));render(80);const auto linearHalf=render(200);
    setParameter(3,65);render(80);const auto deeperHalf=render(200);
    assert(deeperHalf/linearHalf>.45 && deeperHalf/linearHalf<.47);
    std::cout<<"Processor gain energy ratio="<<boostedEnergy/neutralEnergy<<" dynamic half energy ratio="<<deeperHalf/linearHalf<<std::endl;
    assert(p.takeOutputPeak()>0 && p.takeOutputPeak()==0);
    send(juce::MidiMessage::controllerEvent(1,11,0));send(juce::MidiMessage::noteOff(1,69));render(80);assert(render(200)==0);

    setParameter(0,.73f);setParameter(1,7);setParameter(2,12);setParameter(3,80);
    auto saved=p.snapshot();std::cout<<"Saved controls gain="<<saved.gain<<" boost="<<saved.boostDb<<" dynamics="<<saved.dynamics<<std::endl;
    assert(std::abs(saved.gain-.73f)<1e-5f && std::abs(saved.boostDb-12)<1e-4f && std::abs(saved.dynamics-80)<1e-4f);
    assert(std::abs(p.getParameters()[0]->getValue()-.365f)<1e-6f); // existing automation range unchanged
    juce::TemporaryFile bad(".sf2");bad.getFile().replaceWithText("RIFF broken");
    p.chooseFile(bad.getFile());wait([&]{return p.snapshot().error.isNotEmpty();});
    assert(p.snapshot().hash==saved.hash);p.cancelLoad();
    for(int i=0;i<30;++i){p.chooseFile(single);p.cancelLoad();render(2);}
    wait([&]{return p.snapshot().ready;});assert(p.snapshot().hash==saved.hash);
    p.prepareToPlay(96000,128);wait([&]{return p.snapshot().ready && p.snapshot().error.isEmpty();});
    // A changed sample rate/restore starts neutral, no stuck breath or bend.
    assert(render(200)<1e-8);
    auto data=p.snapshot().encode();
    Processor restored;restored.prepareToPlay(48000,128);restored.setStateInformation(data.getData(),int(data.getSize()));
    auto deadline=juce::Time::getMillisecondCounterHiRes()+12000;
    while(!restored.snapshot().ready && juce::Time::getMillisecondCounterHiRes()<deadline){restored.processBlock(audio,midi);juce::MessageManager::getInstance()->runDispatchLoopUntil(5);}
    assert(restored.snapshot().ready && restored.snapshot().hash==saved.hash && restored.snapshot().program==1 && restored.snapshot().gain==saved.gain && std::abs(restored.snapshot().boostDb-12)<1e-4f && std::abs(restored.snapshot().dynamics-80)<1e-4f);
    midi.addEvent(juce::MidiMessage::noteOn(1,69,juce::uint8(90)),0);restored.processBlock(audio,midi);
    const auto neutralPeak=audio.getMagnitude(0,128);
    std::cout<<"Neutral cold-note peak="<<neutralPeak<<std::endl;
    assert(neutralPeak < .00001f); // SF2 attenuation floor, below -100 dBFS
    const auto pictures=juce::SystemStats::getEnvironmentVariable("FENGYIN_SF2_UI_EVIDENCE",{});
    if(pictures.isNotEmpty()) {
        const juce::File folder(pictures);assert(folder.createDirectory().wasOk());
        std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());
        for(const auto width:{420,560}) {
            editor->setSize(width,470);
            for(auto* child:editor->getChildren())if(child->isVisible())assert(editor->getLocalBounds().contains(child->getBounds()));
            auto output=folder.getChildFile("sf2-editor-"+juce::String(width)+".png").createOutputStream();
            assert(output && juce::PNGImageFormat().writeImageToStream(editor->createComponentSnapshot(editor->getLocalBounds()),*output));
        }
    }
    std::cout<<"SF2 lifecycle: multi-preset choice, held phrase, cancel/retry, invalid resource, repeated requests, sample-rate and neutral restore passed\n";
}
