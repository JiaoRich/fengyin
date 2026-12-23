#include "MidiInputService.h"
#include "KensaVibratoRange.h"
#include <cassert>
#include <cmath>
#include <vector>
#include <iostream>
#include "RealtimeMidiQueue.h"
#include "OrderedMidiQueue.h"
#include "MidiOnsetTrace.h"
#include "SimpleTechniquePolicy.h"
#include "KongDualSlotRouter.h"
#include <thread>
#include <memory>

namespace fengyin {
struct MidiInputServiceTestAccess {
    static void seedDeviceCache(MidiInputService& service) { service.availableDeviceCache={{"test-only stale USB", "test-only-stale-usb"}}; }
    static void useTestSettings(MidiInputService& service, const juce::File& folder) {
        juce::PropertiesFile::Options options;
        options.applicationName="ReconnectTests";options.filenameSuffix=".settings";
        options.folderName=folder.getFullPathName();options.osxLibrarySubFolder="Application Support";
        service.properties.setStorageParameters(options);
        assert(service.properties.getUserSettings()->getFile().getParentDirectory()==folder);
    }
    static void restoreDevice(MidiInputService& service, const juce::String& identifier,
                              const juce::String& name = "Test controller") {
        service.prepareDevice(name, identifier);
    }
    static void seedBreathPreference(MidiInputService& service, const juce::String& identifier,
                                     int cc, bool matched, int revision) {
        auto* settings=service.properties.getUserSettings();
        const auto key="breathCC."+juce::String::toHexString(identifier.hashCode64());
        settings->setValue(key,cc);settings->setValue(key+".matched",matched);
        if(revision<0)settings->removeValue(key+".profileRevision");
        else settings->setValue(key+".profileRevision",revision);
        settings->saveIfNeeded();
    }
    static int breathRevision(MidiInputService& service) {
        return service.properties.getUserSettings()->getIntValue(service.controllerSettingKey()+".profileRevision",-1);
    }
    static bool hasStoredBreath(MidiInputService& service) {
        return service.properties.getUserSettings()->containsKey(service.controllerSettingKey());
    }
    static juce::String deviceBindings(MidiInputService& service) {
        return service.properties.getUserSettings()->getValue(service.techniqueSettingKey());
    }
    static void seedLegacyTechniqueDefaults(MidiInputService& service, const juce::String& name,
                                            const juce::String& binding) {
        auto* settings = service.properties.getUserSettings();
        const auto role = juce::String(static_cast<int>(PerformanceTechnique::vibrato));
        settings->setValue("globalTechniqueV1." + role + ".mode", static_cast<int>(TechniqueControlMode::hardware));
        settings->setValue("technique.model.v3." + juce::String::toHexString(name.hashCode64()), binding);
        settings->saveIfNeeded();
    }
    static bool techniqueLearning(const MidiInputService& service) { return service.learningTechnique.load(); }
    static void wheelWhileMappingBusy(MidiInputService& service) {
        const juce::SpinLock::ScopedLockType lock(service.techniqueLock);
        service.handleIncomingMidiMessage(nullptr, juce::MidiMessage::pitchWheel(1, 16383));
    }
    static void send(MidiInputService& service, juce::MidiMessage message, double time) {
        message.setTimeStamp(time);
        service.handleIncomingMidiMessage(nullptr, message);
    }
    static void elapsed(MidiInputService& service,double ms) {service.latestNoteStartedMs.store(juce::Time::getMillisecondCounterHiRes()-ms);}
    static void sendWhileMappingBusy(MidiInputService& service,juce::MidiMessage message) {
        const juce::SpinLock::ScopedLockType lock(service.techniqueLock);
        service.handleIncomingMidiMessage(nullptr,message);
    }
};
}
struct Sink : fengyin::MidiPerformanceSink {
    struct Event { char type; float value; double time; };
    std::vector<Event> events;
    std::vector<int> onNotes, offNotes;
    bool vibratoRoute = false;
    bool hasVibratoRoute() const noexcept override { return vibratoRoute; }
    void noteOn(int n, float v, double t) noexcept override { onNotes.push_back(n); events.push_back({'N',v,t}); }
    void noteOff(int n, double t) noexcept override { offNotes.push_back(n); events.push_back({'O',0,t}); }
    void breathChanged(float v, double t) noexcept override { events.push_back({'B',v,t}); }
    void channelPressureChanged(int v,double t) noexcept override { events.push_back({'A',static_cast<float>(v),t}); }
    void pitchBendChanged(float v, double t) noexcept override { events.push_back({'P',v,t}); }
    void techniqueChanged(fengyin::PerformanceTechnique, float v) noexcept override { events.push_back({'T',v,0}); }
};
// Each fixture owns a bounded trace queue. Keep test fixture storage on the
// heap: MSVC can reserve all main() locals at entry even for disjoint scopes,
// exceeding its default 1 MiB stack before the first test can run. The actual
// service, callbacks, scoped lifetime and all assertions remain unchanged.
int main() {
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto reconnectSettings=juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getNonexistentChildFile("fengyin-reconnect-tests","",false);
    assert(reconnectSettings.createDirectory().wasOk());
    {
        using namespace fengyin;
        Sink sink;
        auto service = std::make_unique<MidiInputService>(false);
        service->setPerformanceSink(&sink);
        service->setTargetKey(2);
        service->setOctaveShift(4);
        MidiInputServiceTestAccess::send(*service, juce::MidiMessage::noteOn(1, 60, uint8_t(90)), 1.0);
        service->setOctaveShift(-4);
        MidiInputServiceTestAccess::send(*service, juce::MidiMessage::noteOff(1, 60), 2.0);
        assert(sink.onNotes.back() == 110 && sink.offNotes.back() == 110);
        MidiInputServiceTestAccess::send(*service, juce::MidiMessage::noteOn(1, 60, uint8_t(90)), 3.0);
        MidiInputServiceTestAccess::send(*service, juce::MidiMessage::noteOff(1, 60), 4.0);
        assert(sink.onNotes.back() == 14 && sink.offNotes.back() == 14);
        MidiInputServiceTestAccess::send(*service, juce::MidiMessage::noteOn(1, 20, uint8_t(90)), 5.0);
        assert(sink.onNotes.back() == 22 && service->getOctaveShift() == 0);
        assert(service->takeOctaveWarning() && !service->takeOctaveWarning());
    }
    {
        using namespace fengyin;
        using Match = GuidedBreathMatch;
        for (bool reverse : { false, true })
        {
            auto session = std::make_unique<Match>();
            session->observe(Match::Event::controller, 1, 74, 64, false, 10.);
            assert(session->result(10000., 2, true).phase == Match::Phase::waiting);
            session->observe(Match::Event::noteOn, 1, 60, 90, false, 20.);
            for (int i=0; i<6; ++i)
            {
                const auto t = 40. + 15. * i;
                session->observe(Match::Event::controller, 1, reverse ? 11 : 2, 20 + 8 * i, false, t);
                session->observe(Match::Event::controller, 1, reverse ? 2 : 11, 20 + 8 * i, false, t+1.);
            }
            assert(session->result(900., 2, true).controller == 2);
            assert(session->result(900., 11, true).controller == 11);
            for (int i=0; i<6; ++i)
                session->observe(Match::Event::controller, 1, 74, 15 + 10 * i, false, 150. + i);
            assert(session->result(900., 2, true).controller == 2);

            *session = {};
            session->observe(Match::Event::noteOn, 1, 60, 90, false, 20.);
            for (int i=0; i<6; ++i)
            {
                const auto t = 40. + 15. * i;
                session->observe(Match::Event::controller, 1, reverse ? 43 : 11, reverse ? i*17 : i+1, false, t);
                session->observe(Match::Event::controller, 1, reverse ? 11 : 43, reverse ? i+1 : i*17, false, t+1.);
            }
            assert(session->result(900., 2, true).controller == 11);
        }
        // USB EWI5000: simultaneous 14-bit volume, expression and breath.
        // Check fallback on BLE too, including independent auxiliary controls.
        for (bool usb : {true,false}) for (int primary : {2,11,7,74})
        {
            Match trial;
            trial.observe(Match::Event::noteOn,1,60,90,false,0.);
            for (int i=0;i<8;++i)
            {
                const double t=20.+i*30.;
                for (int cc : {7,11,2})
                {
                    if (primary==74 || (primary==7 && cc!=7) || (primary==11 && cc==2)) continue;
                    trial.observe(Match::Event::controller,1,cc,52-i*3,false,t);
                    trial.observe(Match::Event::controller,1,cc+32,(77+i*39)%128,false,t+1);
                }
                trial.observe(Match::Event::controller,1,1,10*i,false,t+2);
                trial.observe(Match::Event::controller,1,74,10*i,false,t+3);
                trial.observe(Match::Event::controller,2,2,10*i,false,t+4);
            }
            assert(trial.result(300.,11,usb).phase==Match::Phase::listening);
            assert(trial.result(900.,2,usb).controller==primary);
            assert(trial.result(900.,11,usb).controller==primary);
        }
        {
            Match trial;
            trial.observe(Match::Event::noteOn,1,60,90,false,0.);
            for(int i=0;i<6;++i) {
                trial.observe(Match::Event::controller,1,7,100,false,i*30.);
                trial.observe(Match::Event::bend,1,0,i*100,false,i*30.);
            }
            assert(trial.result(900.,2,true).controller==-1);
            for(int i=0;i<3;++i) trial.observe(Match::Event::controller,1,2,i+1,false,200.+i*35.);
            assert(trial.result(900.,2,true).controller==2);
        }
        auto service = std::make_unique<MidiInputService>(false);
        MidiInputServiceTestAccess::useTestSettings(*service, reconnectSettings);
        MidiInputServiceTestAccess::restoreDevice(*service, "usb-guided-test", "Sound Walker MIDI");
        Sink sink;
        service->setPerformanceSink(&sink);
        service->beginGuidedBreathMatch();
        const auto now = juce::Time::getMillisecondCounterHiRes();
        assert(service->pollGuidedBreathMatch(now+8000.).phase == Match::Phase::waiting);
        auto send = [&](juce::MidiMessage message){ MidiInputServiceTestAccess::send(*service,message,now*0.001); };
        send(juce::MidiMessage::noteOn(1,60,juce::uint8(95)));
        for (int value : {12,20,32,57,91}) send(juce::MidiMessage::controllerEvent(1,11,value));
        assert(service->pollGuidedBreathMatch(now+900.).controller == 11 && service->hasCompletedBreathMatch());
        assert(service->getSnapshot().lastNote == -1);
        send(juce::MidiMessage::noteOff(1,60));
        send(juce::MidiMessage::noteOn(1,62,juce::uint8(95)));
        assert(sink.onNotes == std::vector<int>({60,62}));
        send(juce::MidiMessage::noteOff(1,62));
        assert(service->breathMatchReport().contains("matched CC: 11"));
        service->beginGuidedBreathMatch();
        service->stopGuidedBreathMatch();
        assert(service->getBreathController() == 11 && service->hasCompletedBreathMatch());
        assert(service->breathMatchReport().contains("Result: cancelled"));
        MidiInputServiceTestAccess::restoreDevice(*service,"ewi5000-usb","EWI5000");
        service->beginGuidedBreathMatch();
        send(juce::MidiMessage::noteOn(1,60,juce::uint8(95)));
        for(int value : {52,51,50,44,30,17,8})
            for(int cc : {7,11,2}) {
                send(juce::MidiMessage::controllerEvent(1,cc,value));
                send(juce::MidiMessage::controllerEvent(1,cc+32,77));
            }
        assert(service->pollGuidedBreathMatch(now+1200.).controller==2);
        send(juce::MidiMessage::noteOff(1,60));
        MidiInputServiceTestAccess::restoreDevice(*service,"ewi5000-usb","EWI5000");
        assert(service->hasCompletedBreathMatch() && service->getBreathController()==2);
        send(juce::MidiMessage::noteOn(1,64,juce::uint8(90)));
        for(int v : {12,90,40,0}) {
            send(juce::MidiMessage::controllerEvent(1,2,v));
            assert(std::abs(service->getSnapshot().breath-v/127.f)<.01f);
        }
        send(juce::MidiMessage::noteOff(1,64));
        assert(sink.onNotes.back()==64 && sink.offNotes.back()==64);
        service->setPerformanceSink(nullptr);
    }
    // Real production receive, learning and restoration paths: a second breath
    // controller must never become a technique, in either message order.
    for (int primary : {2,11}) for(int companion : {primary+32,7}) for(bool reversed : {false,true}) {
        auto input=std::make_unique<fengyin::MidiInputService>(false);
        fengyin::MidiInputServiceTestAccess::useTestSettings(*input,reconnectSettings);
        input->attachExternal("family-"+juce::String(primary)+"-"+juce::String(companion)+"-"+juce::String(int(reversed)),"Test controller");
        input->setBreathController(primary);input->setTechniqueContext("alto-sax");Sink sink;input->setPerformanceSink(&sink);
        input->beginTechniqueLearn(fengyin::PerformanceTechnique::vibrato);
        for(int value:{75,84,96,105,115}) {
            const auto main=juce::MidiMessage::controllerEvent(1,primary,value);
            const auto other=juce::MidiMessage::controllerEvent(1,companion,companion==primary+32?100:value);
            input->acceptExternalMessage(reversed?other:main);input->acceptExternalMessage(reversed?main:other);
            juce::Thread::sleep(12);
        }
        juce::Thread::sleep(60);assert(!input->consumeTechniqueLearnResult().ready);
        // An independent CC1, even on another channel, remains learnable.
        input->acceptExternalMessage(juce::MidiMessage::controllerEvent(2,1,100));juce::Thread::sleep(30);
        const auto learned=input->consumeTechniqueLearnResult();assert(learned.ready&&learned.mapping.sourceNumber==1);
        input->acceptExternalMessage(juce::MidiMessage::controllerEvent(1,primary,0));
        input->acceptExternalMessage(juce::MidiMessage::controllerEvent(1,companion,0));
        assert(input->getSnapshot().rawBreath==0);input->setPerformanceSink(nullptr);
    }
    {
        struct RacingSink : fengyin::MidiPerformanceSink {
            std::atomic<bool> entered{false},release{false};std::atomic<int> calls{0};std::atomic<float> last{0};
            void noteOn(int,float,double) noexcept override {} void noteOff(int,double) noexcept override {}
            void pitchBendChanged(float,double) noexcept override {} void techniqueChanged(fengyin::PerformanceTechnique,float) noexcept override {}
            void breathChanged(float v,double) noexcept override {
                if(calls.fetch_add(1)==0){entered.store(true);while(!release.load())std::this_thread::yield();}
                last.store(v);
            }
        } sink;
        auto inputOwner = std::make_unique<fengyin::MidiInputService>(false); auto& input = *inputOwner;input.attachExternal("concurrent-sensitivity","Test controller");input.setPerformanceSink(&sink);
        std::thread incoming([&]{input.acceptExternalMessage(juce::MidiMessage::controllerEvent(1,2,64));});
        while(!sink.entered.load())std::this_thread::yield();
        std::atomic<bool> uiFinished{false};
        std::thread ui([&]{input.setBreathSensitivity(100,false);uiFinished.store(true);});
        const auto deadline=juce::Time::getMillisecondCounterHiRes()+100;
        while(!uiFinished.load()&&juce::Time::getMillisecondCounterHiRes()<deadline)std::this_thread::yield();
        sink.release.store(true);incoming.join();ui.join();
        assert(sink.last.load()==input.getSnapshot().breath&&input.getBreathSensitivity()==100);
        input.setPerformanceSink(nullptr);
    }
    {
        auto inputOwner = std::make_unique<fengyin::MidiInputService>(false); auto& input = *inputOwner;Sink sink;input.setPerformanceSink(&sink);
        fengyin::MidiInputServiceTestAccess::useTestSettings(input,reconnectSettings);
        input.attachExternal("sensitivity-a","Yamaha YDS-150");input.setBreathController(2);
        assert(input.getBreathSensitivity()==0);
        input.setTechniqueContext("alto-sax");
        fengyin::TechniqueMapping growl;growl.technique=fengyin::PerformanceTechnique::growl;
        growl.mode=fengyin::TechniqueControlMode::breath;input.setTechniqueMappings({growl});
        for(int strength:{-100,-50,0,50,100})
        {
            input.setBreathSensitivity(strength);
            for(int value=0;value<128;++value)
            {
                sink.events.clear();
                fengyin::MidiInputServiceTestAccess::send(input,juce::MidiMessage::controllerEvent(1,2,value),3.0);
                const auto raw=value/127.0f,effective=fengyin::BreathSensitivity::apply(raw,strength);
                const auto snapshot=input.getSnapshot();assert(snapshot.rawBreath==raw&&snapshot.breath==effective);
                assert(sink.events.size()==2&&sink.events[0].type=='B'&&sink.events[0].value==effective&&sink.events[0].time==3.0);
                assert(sink.events[1].type=='T'&&sink.events[1].value==raw); // Original growl signal, not amplified.
                sink.events.clear();
                fengyin::MidiInputServiceTestAccess::send(input,juce::MidiMessage::noteOn(1,64,juce::uint8(32)),3.1);
                assert(sink.events[0].type=='B'&&sink.events[0].value==effective);
                assert(sink.events[1].type=='N'&&std::abs(sink.events[1].value-32/127.0f)<1e-6f);
                fengyin::MidiInputServiceTestAccess::send(input,juce::MidiMessage::noteOff(1,64),3.2);
            }
        }
        input.acceptExternalMessage(juce::MidiMessage::controllerEvent(1,2,64));
        sink.events.clear();input.setBreathSensitivity(-100);
        assert(sink.events.size()==1&&sink.events[0].type=='B'); // Hold updates without reattacking or changing techniques.
        assert(sink.events[0].value==fengyin::BreathSensitivity::apply(64/127.0f,-100));
        input.attachExternal("sensitivity-b","Other controller");assert(input.getBreathSensitivity()==0);
        input.setBreathSensitivity(55);
        input.attachExternal("sensitivity-a","Yamaha YDS-150");assert(input.getBreathSensitivity()==-100&&input.getBreathController()==2);
        input.disconnect();assert(input.getSnapshot().rawBreath==0&&input.getSnapshot().breath==0&&input.getBreathSensitivity()==0);
        input.setBreathSensitivity(99);assert(input.getBreathSensitivity()==0);
        input.setPerformanceSink(nullptr);
    }
    {
        auto inputOwner = std::make_unique<fengyin::MidiInputService>(false); auto& input = *inputOwner;
        fengyin::MidiInputServiceTestAccess::useTestSettings(input,reconnectSettings);
        input.attachExternal("sensitivity-a","Yamaha YDS-150");assert(input.getBreathSensitivity()==-100);
        input.attachExternal("sensitivity-b","Other controller");assert(input.getBreathSensitivity()==55);
    }
    {
        auto inputOwner = std::make_unique<fengyin::MidiInputService>(false); auto& input = *inputOwner;Sink sink;input.setPerformanceSink(&sink);
        fengyin::MidiInputServiceTestAccess::useTestSettings(input,reconnectSettings);
        input.attachExternal("ble:pressure-test","Pressure controller");input.setBreathController(11);
        fengyin::TechniqueMapping mapping;mapping.technique=fengyin::PerformanceTechnique::portamento;
        mapping.mode=fengyin::TechniqueControlMode::hardware;mapping.sourceType=fengyin::TechniqueSourceType::channelPressure;
        input.setTechniqueMappings({mapping});
        for(int pressure:{0,20,64,100,127,0}) {
            const auto count=sink.events.size();
            fengyin::MidiInputServiceTestAccess::send(input,juce::MidiMessage::channelPressureChange(1,pressure),2.0);
            assert(sink.events.size()>count && sink.events[count].type=='A' && sink.events[count].value==pressure);
        }
        input.acceptExternalMessage(juce::MidiMessage::controllerEvent(1,11,100));
        input.acceptExternalMessage(juce::MidiMessage::noteOn(1,64,juce::uint8(80)));
        assert(input.getSnapshot().lastNote==64 && input.getSnapshot().breath>.7f);
        input.setPerformanceSink(nullptr);
    }

    {
        auto inputOwner = std::make_unique<fengyin::MidiInputService>(false); auto& input = *inputOwner; Sink sink;
        fengyin::MidiInputServiceTestAccess::useTestSettings(input,reconnectSettings);
        input.setPerformanceSink(&sink); input.suspendAutomaticConnection(true);
        input.attachExternal("ble:stable-id", "Bluetooth controller");
        input.setBreathController(11);
        assert(input.getSnapshot().deviceConnected && input.isExternalConnected());
        const auto generation=input.getConnectionGeneration();
        input.acceptExternalMessage(juce::MidiMessage::controllerEvent(1,11,100));
        input.acceptExternalMessage(juce::MidiMessage::noteOn(1,64,juce::uint8(100)));
        assert(input.getSnapshot().lastNote==64 && input.getSnapshot().breath>.7f);
        fengyin::MidiInputServiceTestAccess::seedDeviceCache(input);
        input.pollConnection(); // Refresh USB choices without replacing an open external input.
        for(const auto& device:input.getLastAvailableDevices())assert(device.identifier!="test-only-stale-usb");
        assert(input.getConnectionGeneration()==generation && input.isExternalConnected());
        input.disconnect();
        assert(!input.getSnapshot().deviceConnected && input.getSnapshot().lastNote==-1);
        assert(input.getSnapshot().breath==0 && input.getConnectionGeneration()!=generation);
        input.acceptExternalMessage(juce::MidiMessage::noteOn(1,65,juce::uint8(100)));
        assert(input.getSnapshot().lastNote==-1);
        input.pollConnection();
        assert(!input.getSnapshot().deviceConnected); // Manual disconnect stays disconnected.
        input.attachExternal("ble:stable-id", "Bluetooth controller");
        assert(input.getConnectionGeneration()!=generation);
        input.setPerformanceSink(nullptr);
    }
    const auto vibratoMapping = [](const fengyin::MidiInputService& service) {
        const auto mappings = service.getTechniqueMappings();
        const auto found = std::find_if(mappings.begin(), mappings.end(),
            [](const auto& mapping) { return mapping.technique == fengyin::PerformanceTechnique::vibrato; });
        assert(found != mappings.end());
        return *found;
    };
    // Real persisted preferences, isolated from the user's settings. Reconnection
    // restores breath/mouthpiece independently; motion must never replace breath.
    {
        auto inputOwner = std::make_unique<fengyin::MidiInputService>(false); auto& input = *inputOwner;
        fengyin::MidiInputServiceTestAccess::useTestSettings(input,reconnectSettings);
        fengyin::MidiInputServiceTestAccess::restoreDevice(input,"device-a");
        input.setBreathController(11);
        fengyin::TechniqueMapping mouth;
        mouth.technique=fengyin::PerformanceTechnique::vibrato;
        mouth.mode=fengyin::TechniqueControlMode::hardware;
        mouth.sourceType=fengyin::TechniqueSourceType::controller;mouth.sourceNumber=74;
        input.setTechniqueMappings({mouth});
        for(int cycle=0;cycle<50;++cycle) {
            const auto generation=input.getConnectionGeneration();
            input.disconnect();assert(input.getConnectionGeneration()!=generation);
            fengyin::MidiInputServiceTestAccess::restoreDevice(input,"device-a");
            assert(input.getBreathController()==11 && input.hasCompletedBreathMatch());
            for(int v:{0,30,65,90,127,0})
                fengyin::MidiInputServiceTestAccess::send(input,juce::MidiMessage::controllerEvent(1,26,v),1);
            assert(input.getBreathController()==11 && input.getSnapshot().breath==0);
            fengyin::MidiInputServiceTestAccess::send(input,juce::MidiMessage::controllerEvent(1,11,100),1);
            assert(std::abs(input.getSnapshot().breath-100.f/127)<.001f);
            const auto saved = vibratoMapping(input);
            assert(saved.sourceNumber == 74 && saved.mode == fengyin::TechniqueControlMode::hardware);
        }
        // A partial manual match interrupted by disconnect is discarded even
        // when the same device returns before the UI's next timer tick.
        input.beginBreathDetection();
        for(int v:{0,30,65,90})fengyin::MidiInputServiceTestAccess::send(input,juce::MidiMessage::controllerEvent(1,26,v),1);
        input.disconnect();
        fengyin::MidiInputServiceTestAccess::restoreDevice(input,"device-a");
        assert(input.finishBreathDetection(true)==-1 && input.getBreathController()==11);
        input.beginBreathDetection();
        for(int v:{0,30,65,90})fengyin::MidiInputServiceTestAccess::send(input,juce::MidiMessage::controllerEvent(1,26,v),1);
        assert(input.finishBreathDetection(false)==-1 && input.getBreathController()==11);
        // Explicit matching can still change the selected controller.
        input.beginBreathDetection();
        for(int v:{0,20,50,90,127,0})fengyin::MidiInputServiceTestAccess::send(input,juce::MidiMessage::controllerEvent(1,2,v),1);
        assert(input.finishBreathDetection(true)==2 && input.getBreathController()==2);
        assert(input.finishBreathDetection(true)==-1);
        input.setBreathController(11);
        input.disconnect();fengyin::MidiInputServiceTestAccess::restoreDevice(input,"device-b");
        assert(!input.hasCompletedBreathMatch() && input.getBreathController()==2);
        const auto secondDevice = vibratoMapping(input);
        assert(secondDevice.mode == fengyin::TechniqueControlMode::breath);
        assert(secondDevice.sourceType == fengyin::TechniqueSourceType::none);
        input.setTechniquePreference(fengyin::PerformanceTechnique::vibrato, fengyin::TechniqueControlMode::off, 0.42f);
        input.setBreathController(7);
        input.disconnect();fengyin::MidiInputServiceTestAccess::restoreDevice(input,"device-a");
        assert(input.hasCompletedBreathMatch() && input.getBreathController()==11);
        const auto returned = vibratoMapping(input);
        assert(returned.mode == fengyin::TechniqueControlMode::hardware && returned.sourceNumber == 74);
        input.disconnect();fengyin::MidiInputServiceTestAccess::restoreDevice(input,"device-b");
        assert(vibratoMapping(input).mode == fengyin::TechniqueControlMode::off);
        assert(std::abs(vibratoMapping(input).strength - 0.42f) < 1e-6f);
    }
    {
        auto restartedOwner = std::make_unique<fengyin::MidiInputService>(false); auto& restarted = *restartedOwner;
        fengyin::MidiInputServiceTestAccess::useTestSettings(restarted,reconnectSettings);
        fengyin::MidiInputServiceTestAccess::restoreDevice(restarted,"device-a");
        assert(restarted.getBreathController()==11 && restarted.hasCompletedBreathMatch());
        const auto restored = vibratoMapping(restarted);
        assert(restored.mode == fengyin::TechniqueControlMode::hardware && restored.sourceNumber == 74);
        assert(std::abs(restored.strength - 0.5f) < 0.0001f);
    }
    // Successful legacy choices survive. Provisional rows from failed or
    // abandoned matches are cleared without removing other device preferences.
    for(int revision : {-1,0,1}) for(int cc : {2,11,7}) for(bool matched : {false,true}) {
        const auto identifier="yamaha-saved-"+juce::String(revision)+"-"+juce::String(cc)+"-"+juce::String(int(matched));
        const int activeCC = matched ? cc : 11;
        {
            auto inputOwner = std::make_unique<fengyin::MidiInputService>(false); auto& input = *inputOwner;Sink sink;
            fengyin::MidiInputServiceTestAccess::useTestSettings(input,reconnectSettings);
            fengyin::MidiInputServiceTestAccess::seedBreathPreference(input,identifier,cc,matched,revision);
            input.setPerformanceSink(&sink);
            for(int cycle=0;cycle<3;++cycle) {
                input.disconnect();
                fengyin::MidiInputServiceTestAccess::restoreDevice(input,identifier,"Yamaha YDS-150");
                assert(input.getBreathController()==activeCC);
                assert(input.hasCompletedBreathMatch()==matched);
                assert(fengyin::MidiInputServiceTestAccess::breathRevision(input)==revision);
                input.setBreathSensitivity(23);
                assert(fengyin::MidiInputServiceTestAccess::hasStoredBreath(input)==matched);
                for(int value=0;value<=127;++value) {
                    fengyin::MidiInputServiceTestAccess::send(input,juce::MidiMessage::controllerEvent(1,activeCC,value),2.0);
                    assert(std::abs(input.getSnapshot().rawBreath-value/127.f)<1e-6f);
                }
            }
            input.setPerformanceSink(nullptr);
        }
        {
            auto restartedOwner = std::make_unique<fengyin::MidiInputService>(false); auto& restarted = *restartedOwner;
            fengyin::MidiInputServiceTestAccess::useTestSettings(restarted,reconnectSettings);
            fengyin::MidiInputServiceTestAccess::restoreDevice(restarted,identifier,"Yamaha YDS-150");
            assert(restarted.getBreathController()==activeCC);
            assert(restarted.hasCompletedBreathMatch()==matched);
            assert(restarted.getBreathSensitivity()==23);
        }
    }
    {
        auto freshOwner = std::make_unique<fengyin::MidiInputService>(false); auto& fresh = *freshOwner;
        fengyin::MidiInputServiceTestAccess::useTestSettings(fresh,reconnectSettings);
        fengyin::MidiInputServiceTestAccess::restoreDevice(fresh,"yamaha-no-history","Yamaha YDS-150");
        assert(!fresh.hasCompletedBreathMatch());
        assert(fengyin::MidiInputServiceTestAccess::breathRevision(fresh)==-1);
        fresh.beginBreathDetection();
        for(int value : {0,12,30,64,95,0})
            fengyin::MidiInputServiceTestAccess::send(fresh,juce::MidiMessage::controllerEvent(1,2,value),3.0);
        assert(fresh.finishBreathDetection(true)==2);
        fresh.disconnect();
        fengyin::MidiInputServiceTestAccess::restoreDevice(fresh,"yamaha-no-history","Yamaha YDS-150");
        assert(fresh.getBreathController()==2 && fresh.hasCompletedBreathMatch());
    }
    std::cout << "Yamaha: 18 saved-CC/revision/match combinations, reconnect/restart, all128 values and fresh CC2 matching passed\n";
    std::cout << "Reconnect: 50 saved-CC restores, motion isolation, cancelled/explicit matches, device separation and restart persistence passed\n";
    {
        using namespace fengyin;
        const auto settings = reconnectSettings.getChildFile("upgrade-and-rollback");
        assert(settings.createDirectory().wasOk());
        auto owner = std::make_unique<MidiInputService>(false);
        MidiInputServiceTestAccess::useTestSettings(*owner, settings);
        auto& input = *owner;
        const auto usb = "test-901-usb";
        const auto connectUsb = [&] {
            input.disconnect();
            MidiInputServiceTestAccess::restoreDevice(input, usb, "Sound Walker MIDI");
            input.setTechniqueContext("alto-sax");
        };
        const auto send = [&](const juce::MidiMessage& message) { MidiInputServiceTestAccess::send(input, message, 1.0); };
        const auto sweep = [&](int channel, int cc) {
            for (int value : { 5, 23, 48, 71, 103, 68, 31, 0 })
                send(juce::MidiMessage::controllerEvent(channel, cc, value));
        };
        connectUsb();
        TechniqueMapping vibrato;
        vibrato.technique = PerformanceTechnique::vibrato;
        vibrato.sourceType = TechniqueSourceType::controller;
        vibrato.sourceNumber = 11;
        vibrato.mode = TechniqueControlMode::off;
        vibrato.strength = 0.26f;
        input.setTechniqueMappings({vibrato});
        const auto legacy = MidiInputServiceTestAccess::deviceBindings(input);

        input.attachExternal("ble:test-901", "KAS-901 MIDI");
        auto wireless = vibrato;
        wireless.sourceNumber = 74;
        wireless.mode = TechniqueControlMode::hardware;
        input.setTechniqueMappings({wireless});
        input.setTechniquePreference(PerformanceTechnique::vibrato, TechniqueControlMode::hardware, wireless.strength);
        connectUsb();
        assert(vibratoMapping(input).mode == TechniqueControlMode::off);
        assert(MidiInputServiceTestAccess::deviceBindings(input) == legacy);
        input.setTechniquePreference(PerformanceTechnique::growl, TechniqueControlMode::off, 0.72f);
        assert(MidiInputServiceTestAccess::deviceBindings(input).startsWith(legacy + ";"));
        TechniqueMapping other;
        other.technique = PerformanceTechnique::mute;
        other.sourceType = TechniqueSourceType::note;
        other.sourceNumber = 36;
        other.mode = TechniqueControlMode::hardware;
        input.setTechniqueBinding(other);
        const auto saved = MidiInputServiceTestAccess::deviceBindings(input);
        assert(saved.startsWith(legacy + ";"));

        // Emulate a legacy profile already written by 1.2.1 with the active
        // global mode saved into the device record. The source must survive.
        vibrato.mode = TechniqueControlMode::hardware;
        input.setTechniqueMappings({vibrato, other});
        const auto affected = MidiInputServiceTestAccess::deviceBindings(input);
        connectUsb();
        assert(input.getBreathController() == 2 && !input.hasCompletedBreathMatch());
        sweep(1, 11);
        assert(input.getBreathController() == 2); // No unsolicited relearning.

        input.beginBreathDetection();
        sweep(1, 11);
        assert(input.finishBreathDetection(true) == -1); // No sustained note.
        input.beginBreathDetection();
        send(juce::MidiMessage::noteOn(1, 60, juce::uint8(90)));
        sweep(2, 11);
        for (int value : {0, 127, 0, 127, 0})
            send(juce::MidiMessage::controllerEvent(1, 11, value));
        send(juce::MidiMessage::allNotesOff(1));
        sweep(1, 11);
        assert(input.finishBreathDetection(true) == -1); // Wrong channel, binary and post-release data.

        input.beginBreathDetection();
        send(juce::MidiMessage::noteOn(1, 60, juce::uint8(90)));
        sweep(1, 11);
        sweep(1, 2);
        send(juce::MidiMessage::noteOff(1, 60));
        assert(input.finishBreathDetection(true) == 2); // Normal match retains priority.
        input.beginBreathDetection();
        send(juce::MidiMessage::noteOn(1, 60, juce::uint8(90)));
        sweep(1, 11);
        send(juce::MidiMessage::noteOff(1, 60));
        assert(input.finishBreathDetection(true) == 11 && input.hasCompletedBreathMatch());
        assert(MidiInputServiceTestAccess::deviceBindings(input) == affected);
        assert(vibratoMapping(input).sourceNumber == 11);
        connectUsb();
        send(juce::MidiMessage::controllerEvent(1, 11, 86));
        assert(std::abs(input.getSnapshot().breath - 86.0f / 127) < 1e-6f);

        input.attachExternal("ble:test-901", "KAS-901 MIDI");
        input.setTechniqueContext("alto-sax");
        input.beginBreathDetection();
        send(juce::MidiMessage::noteOn(1, 60, juce::uint8(90)));
        sweep(1, 74);
        assert(input.finishBreathDetection(true) == -1); // USB fallback does not affect BLE.
        input.beginBreathDetection();
        sweep(1, 11);
        assert(input.finishBreathDetection(true) == 11 && vibratoMapping(input).sourceNumber == 74);
    }
    {
        using namespace fengyin;
        auto input = std::make_unique<MidiInputService>(false);
        MidiInputServiceTestAccess::useTestSettings(*input, reconnectSettings);
        const juce::String name = "Akai EWI USB";
        MidiInputServiceTestAccess::restoreDevice(*input, "same-model-a", name);
        TechniqueMapping vibrato;
        vibrato.technique = PerformanceTechnique::vibrato;
        vibrato.sourceType = TechniqueSourceType::controller;
        vibrato.sourceNumber = 74;
        vibrato.mode = TechniqueControlMode::off;
        input->setTechniqueMappings({vibrato});
        const auto before = MidiInputServiceTestAccess::deviceBindings(*input);
        MidiInputServiceTestAccess::seedLegacyTechniqueDefaults(*input, name, before);

        Sink sink;
        input->setPerformanceSink(&sink);
        const auto positiveVibrato = [&] {
            return std::any_of(sink.events.begin(), sink.events.end(),
                [](const auto& event) { return event.type == 'T' && event.value > 0.0f; });
        };
        input->setTechniqueContext("unsupported");
        input->setTechniquePreference(PerformanceTechnique::vibrato, TechniqueControlMode::hardware, 0.63f);
        MidiInputServiceTestAccess::send(*input, juce::MidiMessage::controllerEvent(1, 74, 100), 1.0);
        assert(!positiveVibrato());
        input->setTechniqueContext("alto-sax");
        MidiInputServiceTestAccess::send(*input, juce::MidiMessage::controllerEvent(1, 74, 100), 1.0);
        assert(positiveVibrato());
        const auto binding = MidiInputServiceTestAccess::deviceBindings(*input);
        assert(binding != before && vibratoMapping(*input).sourceNumber == 74);

        input->beginTechniqueLearn(PerformanceTechnique::vibrato);
        input->disconnect();
        assert(!MidiInputServiceTestAccess::techniqueLearning(*input));
        MidiInputServiceTestAccess::restoreDevice(*input, "same-model-b", name);
        assert(vibratoMapping(*input).mode == TechniqueControlMode::breath);
        assert(vibratoMapping(*input).sourceType == TechniqueSourceType::none);
        input->setTechniquePreference(PerformanceTechnique::vibrato, TechniqueControlMode::off, 0.24f);
        input->setPerformanceSink(nullptr);

        auto reopened = std::make_unique<MidiInputService>(false);
        MidiInputServiceTestAccess::useTestSettings(*reopened, reconnectSettings);
        MidiInputServiceTestAccess::restoreDevice(*reopened, "same-model-a", name);
        assert(vibratoMapping(*reopened).mode == TechniqueControlMode::hardware);
        assert(std::abs(vibratoMapping(*reopened).strength - 0.63f) < 1e-6f);
        assert(MidiInputServiceTestAccess::deviceBindings(*reopened) == binding);
        reopened->disconnect();
        MidiInputServiceTestAccess::restoreDevice(*reopened, "same-model-b", name);
        assert(vibratoMapping(*reopened).mode == TechniqueControlMode::off);
        assert(std::abs(vibratoMapping(*reopened).strength - 0.24f) < 1e-6f);
    }
    assert(fengyin::kensaVibratoController(0)==0);
    assert(fengyin::kensaVibratoController(-1)==0);
    assert(fengyin::kensaVibratoController(1)==70);
    assert(fengyin::kensaVibratoRateController(4.5f)==69);
    assert(fengyin::kensaVibratoRateController(5.f)==85);
    assert(fengyin::kensaVibratoRateController(5.5f)==101);
    for(float hz:{4.5f,5.f,5.5f})assert(std::abs(fengyin::kensaNominalVibratoHz(fengyin::kensaVibratoRateController(hz))-hz)<.02);
    int previousKensa=0;
    for(int i=1;i<=10000;++i) {
        const auto cc=fengyin::kensaVibratoController(i/10000.f);
        assert(cc>=31 && cc<=70 && cc>=previousKensa);previousKensa=cc;
    }
    struct TraceLogger : juce::Logger {
        std::vector<juce::String> lines;
        void logMessage(const juce::String& s) override { lines.push_back(s); }
    } logger;
    {
        auto* old=juce::Logger::getCurrentLogger();juce::Logger::setCurrentLogger(&logger);
        fengyin::MidiOnsetTrace trace;trace.begin();
        // Idle controllers and synthetic keyswitches must not consume the
        // diagnostic budget before the user has begun a musical phrase.
        for(int i=0;i<3000;++i)trace.record(juce::MidiMessage::controllerEvent(1,2,0),1);
        trace.record(juce::MidiMessage::noteOn(1,24,static_cast<juce::uint8>(100)),1);
        trace.flush("test");assert(logger.lines.empty());
        trace.record(juce::MidiMessage::noteOn(1,60,static_cast<juce::uint8>(12)),2);
        trace.record(juce::MidiMessage::controllerEvent(1,1,100),3);
        trace.record(juce::MidiMessage::noteOff(1,60),4);trace.flush("test");
        assert(logger.lines.size()==3);juce::Logger::setCurrentLogger(old);
    }
    // Technique-generated Note On must never overtake the subsequent hardware
    // Note Off, even when the backend timestamp trails the local clock.
    {
        fengyin::OrderedMidiQueue<8> ordered;
        const std::uint8_t offOld[]{0x80,60,0}, onNew[]{0x91,60,90}, offNew[]{0x81,60,0};
        assert(ordered.push(offOld,3,10.01));
        assert(ordered.push(onNew,3,10.02));
        assert(ordered.push(offNew,3,10.00));
        fengyin::RealtimeMidiEvent e;
        assert(ordered.pop(e) && e.bytes[0]==0x80);
        assert(ordered.pop(e) && e.bytes[0]==0x91);
        assert(ordered.pop(e) && e.bytes[0]==0x81 && e.timestampSeconds==10.02);
        assert(!ordered.pop(e));
    }
    {
        fengyin::OrderedMidiQueue<4096> ordered;
        auto produce=[&](std::uint8_t channel){
            for(int i=0;i<1000;++i){const std::uint8_t bytes[]{channel,static_cast<std::uint8_t>(i%128),1};
                assert(ordered.push(bytes,3,20.0+i*.001));}
        };
        std::thread a(produce,0x90), b(produce,0x91);a.join();b.join();
        int counts[2]{};fengyin::RealtimeMidiEvent e;double time=0;
        while(ordered.pop(e)){const auto c=e.bytes[0]-0x90;assert(c<2);
            assert(e.bytes[1]==counts[c]%128);++counts[c];
            assert(e.timestampSeconds>=time);time=e.timestampSeconds;}
        assert(counts[0]==1000 && counts[1]==1000 && ordered.droppedCount()==0);
    }
    for(bool reverse:{false,true}){
        fengyin::ControllerDetector detector;
        for(int i=0;i<12;++i){
            if(reverse){detector.observe(34,(i*47)%128);detector.observe(2,20+i);}
            else{detector.observe(2,20+i);detector.observe(34,(i*47)%128);}}
        assert(detector.bestContinuousController()==2);
        detector.reset();for(int i=0;i<12;++i)detector.observe(34,i*10);
        assert(detector.bestContinuousController()==34); // A standalone CC34 is still a valid user input.
    }
    // A controller that later diverges from breath must not remain suppressed
    // as a permanently cached alias. Both message arrival orders are supported.
    for(bool reverse:{false,true}){
        fengyin::BreathControllerFamily family;family.reset(2);
        for(int i=1;i<=4;++i){double t=i*.1;
            if(reverse){family.observe(1,11,i*20,t);family.observe(1,2,i*20,t+.001);}
            else{family.observe(1,2,i*20,t);family.observe(1,11,i*20,t+.001);}}
        assert(family.protectedController(1,11));
        family.observe(1,2,90,1);family.observe(1,11,20,1.001);
        assert(!family.protectedController(1,11));
        assert(!family.protectedController(2,11));
    }
    // A 14-bit CC update occupies one queue slot, so contention/full capacity
    // can never deliver only its coarse half.
    {
        auto q=std::make_unique<fengyin::OrderedMidiQueue<2>>();
        const std::uint8_t pair[]{0xb0,2,50,0xb0,34,33}, note[]{0x90,60,1};
        assert(q->push(note,3,1)); assert(q->pushPair(pair,2));
        assert(!q->pushPair(pair,3));fengyin::RealtimeMidiEvent e;
        assert(q->pop(e)&&e.size==3);assert(q->pop(e)&&e.size==6);
        for(int i=0;i<6;++i)assert(e.bytes[i]==pair[i]);assert(!q->pop(e));
        assert(q->droppedCount()==1);
    }
    {
        auto q=std::make_unique<fengyin::OrderedMidiQueue<4096>>();
        auto paired=[&]{for(int i=0;i<1000;++i){const auto v=static_cast<std::uint8_t>(i%128);
            const std::uint8_t p[]{0xb0,2,v,0xb0,34,v};assert(q->pushPair(p,i));}};
        auto notes=[&]{for(int i=0;i<1000;++i){const std::uint8_t n[]{0x90,60,static_cast<std::uint8_t>(i%128)};assert(q->push(n,3,i));}};
        std::thread a(paired),b(notes);a.join();b.join();int pairs=0,ns=0;fengyin::RealtimeMidiEvent e;
        while(q->pop(e))if(e.size==6){assert(e.bytes[0]==0xb0&&e.bytes[3]==0xb0&&e.bytes[1]==2&&e.bytes[4]==34);
            assert(e.bytes[2]==pairs%128&&e.bytes[5]==pairs%128);++pairs;}
        else{assert(e.size==3&&e.bytes[2]==ns%128);++ns;}
        assert(pairs==1000&&ns==1000&&q->droppedCount()==0);
    }
    Sink sink;
    // Kensa mouthpiece CC/pressure drives the technique, never pitch bend.
    for(const auto source:{fengyin::TechniqueSourceType::controller,fengyin::TechniqueSourceType::channelPressure}) {
        Sink routed;auto inputOwner = std::make_unique<fengyin::MidiInputService>(false); auto& input = *inputOwner;input.setPerformanceSink(&routed);
        input.setTechniqueContext("kontakt-kensa");fengyin::TechniqueMapping mapping;
        mapping.technique=fengyin::PerformanceTechnique::vibrato;mapping.mode=fengyin::TechniqueControlMode::hardware;
        mapping.sourceType=source;mapping.sourceNumber=74;input.setTechniqueMappings({mapping});routed.events.clear();
        for(int value:{0,64,127,0})fengyin::MidiInputServiceTestAccess::send(input,
            source==fengyin::TechniqueSourceType::controller?juce::MidiMessage::controllerEvent(1,74,value):juce::MidiMessage::channelPressureChange(1,value),1);
        const auto rawCount=std::count_if(routed.events.begin(),routed.events.end(),[](const auto& e){return e.type=='A';});
        assert(rawCount==(source==fengyin::TechniqueSourceType::channelPressure?4:0));
        std::erase_if(routed.events,[](const auto& e){return e.type=='A';});
        assert(routed.events.size()==4);
        for(const auto& event:routed.events)assert(event.type=='T');
        assert(routed.events.front().value==0&&routed.events[2].value==1&&routed.events.back().value==0);
    }
    // A globally learned technique key must not become a musical note on
    // instruments that do not implement that role (e.g. the two xiao tones).
    for (const auto* key : {"kong-nanxiao", "kong-xiao"})
    for (const auto mode : {fengyin::TechniqueControlMode::hardware, fengyin::TechniqueControlMode::off,
                           fengyin::TechniqueControlMode::automatic})
    {
        Sink routed;
        auto inputOwner = std::make_unique<fengyin::MidiInputService>(false); auto& input = *inputOwner;
        input.setPerformanceSink(&routed);
        input.setTechniqueContext(key);
        fengyin::TechniqueMapping mapping;
        mapping.technique=fengyin::PerformanceTechnique::mute;
        mapping.mode=mode;
        mapping.sourceType=fengyin::TechniqueSourceType::note;
        mapping.sourceNumber=24;
        input.setTechniqueMappings({mapping});
        const auto sendKey=[&](juce::MidiMessage m){fengyin::MidiInputServiceTestAccess::send(input,m,1);};
        sendKey(juce::MidiMessage::noteOn(1,67,juce::uint8(95)));
        sendKey(juce::MidiMessage::noteOn(1,24,juce::uint8(100)));
        sendKey(juce::MidiMessage::noteOff(1,24));
        assert(routed.onNotes==std::vector<int>({67}));
        assert(routed.offNotes.empty());
        fengyin::MidiInputServiceTestAccess::sendWhileMappingBusy(input,juce::MidiMessage::noteOn(1,24,juce::uint8(100)));
        fengyin::MidiInputServiceTestAccess::sendWhileMappingBusy(input,juce::MidiMessage::noteOff(1,24));
        assert(routed.onNotes==std::vector<int>({67}) && routed.offNotes.empty());
        sendKey(juce::MidiMessage::noteOff(1,67));
        assert(routed.offNotes==std::vector<int>({67}));
        // A normal note already held when the mapping is changed still gets
        // its real NoteOff, rather than becoming a stuck voice.
        sendKey(juce::MidiMessage::noteOn(1,65,juce::uint8(80)));
        mapping.sourceNumber=65;input.setTechniqueMappings({mapping});
        sendKey(juce::MidiMessage::noteOff(1,65));
        assert(routed.offNotes.back()==65);
    }
    // Exercise a full Solo mapping and the real Qin slot switch with a held
    // note. A single MIDI release must still apply after a contended callback.
    {
        using Technique = fengyin::PerformanceTechnique;
        struct QinSink : Sink
        {
            fengyin::KongDualSlotRouter router;
            int activeChannel = 0;
            QinSink() { router.configure(true); }
            void receive(const juce::MidiMessage& message) noexcept
            {
                if (message.isNoteOn()) activeChannel = message.getChannel();
                if (message.isNoteOff() && activeChannel == message.getChannel()) activeChannel = 0;
            }
            void noteOn(int note, float velocity, double) noexcept override
            {
                router.route(juce::MidiMessage::noteOn(1, note, velocity), [this](const auto& message) { receive(message); });
            }
            void noteOff(int note, double) noexcept override
            {
                router.route(juce::MidiMessage::noteOff(1, note), [this](const auto& message) { receive(message); });
            }
            void techniqueChanged(Technique technique, float value) noexcept override
            {
                if (technique == Technique::flutter)
                    router.setTechnique(value > 0.5f, [this](const auto& message) { receive(message); });
            }
            void resetPerformance() noexcept override
            {
                router.reset([this](const auto& message) { receive(message); });
            }
        } qin;
        auto input = std::make_unique<fengyin::MidiInputService>(false);
        fengyin::MidiInputServiceTestAccess::useTestSettings(*input, reconnectSettings);
        input->attachExternal("solo-test", "Akai EWI Solo");
        input->setTechniqueContext("kong-pipa");
        input->setPerformanceSink(&qin);
        const auto cc = [&](int number, int value, int channel = 1) {
            input->acceptExternalMessage(juce::MidiMessage::controllerEvent(channel, number, value));
        };
        const auto installLearned = [&] {
            // UI polls after the bounded CC-family observation window.
            juce::Thread::sleep(30);
            auto learned = input->consumeTechniqueLearnResult();
            assert(learned.ready);
            learned.mapping.mode = fengyin::TechniqueControlMode::hardware;
            input->setTechniqueMappings({learned.mapping});
            return learned.mapping;
        };
        input->beginTechniqueLearn(Technique::mute);
        cc(65, 0);
        cc(5, 127);
        cc(65, 127);
        cc(5, 100);
        juce::Thread::sleep(55);
        assert(!input->consumeTechniqueLearnResult().ready);
        cc(65, 0);
        assert(installLearned().sourceNumber == 65);
        input->acceptExternalMessage(juce::MidiMessage::noteOn(1, 65, juce::uint8(90)));
        assert(qin.activeChannel == 1);
        for (int i = 0; i < 20; ++i)
        {
            cc(5, 127);
            assert(qin.activeChannel == 1);
            cc(65, 64);
            assert(qin.activeChannel == 2);
            cc(5, 100);
            fengyin::MidiInputServiceTestAccess::sendWhileMappingBusy(*input, juce::MidiMessage::controllerEvent(1, 65, 63));
            input->tickTechniqueAutomation();
            assert(qin.activeChannel == 1);
        }
        cc(65, 127);
        fengyin::MidiInputServiceTestAccess::sendWhileMappingBusy(*input, juce::MidiMessage::controllerEvent(1, 65, 0));
        cc(65, 127);
        input->tickTechniqueAutomation();
        assert(qin.activeChannel == 2);
        cc(65, 0);
        assert(qin.activeChannel == 1);
        cc(65, 127);
        assert(qin.activeChannel == 2);
        input->beginTechniqueLearn(Technique::mute);
        assert(qin.activeChannel == 1);
        cc(65, 0);
        input->cancelTechniqueLearn();
        assert(!input->consumeTechniqueLearnResult().ready);
        cc(65, 127);
        assert(qin.activeChannel == 2);
        cc(65, 0);
        assert(qin.activeChannel == 1);

        for (int number : {5, 104})
        {
            const int pressed = number == 5 ? 10 : 127;
            input->beginTechniqueLearn(Technique::mute);
            cc(number, pressed);
            cc(number, 100, 2); // A different channel cannot finish the pair.
            cc(number, pressed);
            assert(!input->consumeTechniqueLearnResult().ready);
            cc(number, 100);
            juce::Thread::sleep(55);
            const auto mapping = installLearned();
            assert(mapping.sourceNumber == number && mapping.ewiSoloGlidePressed == pressed
                   && mapping.ewiSoloGlideReleased == 100);
            cc(number, pressed);
            assert(qin.activeChannel == 2);
            cc(number, 50);
            assert(qin.activeChannel == 2);
            cc(number, 100);
            assert(qin.activeChannel == 1);
        }
        cc(104, 127);
        fengyin::MidiInputServiceTestAccess::sendWhileMappingBusy(*input, juce::MidiMessage::controllerEvent(1, 104, 100));
        input->setTechniqueContext("kong-liuqin");
        input->tickTechniqueAutomation();
        assert(qin.activeChannel == 1);

        // The calibrated pair is loaded again after reconnect. An unfinished
        // learning gesture is discarded when the device is detached.
        input->beginTechniqueLearn(Technique::mute);
        cc(5, 12);
        input->disconnect();
        input->attachExternal("solo-test", "EWI-SOLO");
        assert(!input->consumeTechniqueLearnResult().ready);
        input->acceptExternalMessage(juce::MidiMessage::noteOn(1, 67, juce::uint8(90)));
        cc(104, 127);
        assert(qin.activeChannel == 2);
        cc(104, 100);
        assert(qin.activeChannel == 1);
        cc(104, 127);
        assert(qin.activeChannel == 2);
        input->setBreathController(104);
        assert(qin.activeChannel == 1);
        cc(104, 127);
        assert(qin.activeChannel == 1 && input->getSnapshot().breath == 1);
        input->setBreathController(2);
        cc(104, 127);
        assert(qin.activeChannel == 2);
        cc(104, 100);
        assert(qin.activeChannel == 1);

        // A saved single-CC mapping from an older release keeps its threshold
        // and also gets the release handling without requiring a new mapping.
        auto legacy = input->getTechniqueMappings().getFirst();
        legacy.sourceNumber = 80;
        legacy.ewiSoloGlidePressed = legacy.ewiSoloGlideReleased = -1;
        input->setTechniqueMappings({legacy});
        cc(80, 127);
        assert(qin.activeChannel == 2);
        fengyin::MidiInputServiceTestAccess::sendWhileMappingBusy(*input, juce::MidiMessage::controllerEvent(1, 80, 0));
        input->tickTechniqueAutomation();
        assert(qin.activeChannel == 1);

        input->attachExternal("other-test", "EWI 5000");
        assert(!input->isEwiSolo());
        input->beginTechniqueLearn(Technique::mute);
        cc(5, 127);
        const auto ordinary = installLearned();
        assert(ordinary.sourceNumber == 5 && ordinary.ewiSoloGlidePressed == -1);
        input->setPerformanceSink(nullptr);
    }
    {
        auto defaultsOwner = std::make_unique<fengyin::MidiInputService>(false); auto& defaults = *defaultsOwner;
        const auto mappings=defaults.getTechniqueMappings();
        assert(mappings.size()==1 && mappings[0].technique==fengyin::PerformanceTechnique::vibrato);
        assert(mappings[0].mode==fengyin::TechniqueControlMode::breath);
    }
    {
        Sink pitchSink;
        auto pitchOwner = std::make_unique<fengyin::MidiInputService>(false); auto& pitch = *pitchOwner;
        fengyin::MidiInputServiceTestAccess::useTestSettings(pitch,reconnectSettings);
        pitch.setPerformanceSink(&pitchSink);
        const auto sendPitch = [&](juce::MidiMessage m) { fengyin::MidiInputServiceTestAccess::send(pitch, m, 1); };
        sendPitch(juce::MidiMessage::noteOn(1, 63, (juce::uint8)80));
        pitch.setTargetKey(3);
        assert(pitchSink.offNotes.empty()); // Switching doesn't cut the held note.
        sendPitch(juce::MidiMessage::noteOff(1, 63));
        sendPitch(juce::MidiMessage::noteOn(1, 65, (juce::uint8)80));
        assert(pitchSink.onNotes == std::vector<int>({63, 68}));
        assert(pitchSink.offNotes == std::vector<int>({63}));
        pitch.setTargetKey(-2);
        sendPitch(juce::MidiMessage::noteOff(1, 65));
        assert(pitchSink.offNotes.back() == 68);
        sendPitch(juce::MidiMessage::noteOn(1, 65, (juce::uint8)80));
        assert(pitchSink.onNotes.back() == 63);
    }
    auto serviceOwner = std::make_unique<fengyin::MidiInputService>(false); auto& service = *serviceOwner; // No user preferences read/written.
    fengyin::MidiInputServiceTestAccess::useTestSettings(service,reconnectSettings);
    service.setPerformanceSink(&sink);
    service.setTechniqueContext("kong-erhu");
    const auto send = [&](juce::MidiMessage m, double t) { fengyin::MidiInputServiceTestAccess::send(service,m,t); };
    const auto cc = [&](int v,double t) {send(juce::MidiMessage::controllerEvent(1,2,v),t);};
    const auto note = [&](int n,int v,double t) {send(juce::MidiMessage::noteOn(1,n,static_cast<juce::uint8>(v)),t);};
    // Each new phrase: quiet attack, rising breath while held, then second note.
    for(int phrase=0;phrase<3;++phrase) {
        sink.events.clear();double t=10.0+phrase*5;
        cc(0,t);note(60,12,t+.001);cc(100,t+.020);cc(127,t+.1);
        send(juce::MidiMessage::noteOff(1,60),t+1);note(62,96,t+1.001);
        assert(sink.events.size()==8);
        assert(sink.events[1].type=='B' && sink.events[1].value==0);
        assert(sink.events[2].type=='N' && std::abs(sink.events[2].value-12.f/127)<.001f);
        assert(sink.events[3].type=='B' && std::abs(sink.events[3].value-100.f/127)<.001f);
        assert(sink.events[4].type=='B' && sink.events[4].value==1);
        // Second note receives latest breath immediately before original velocity.
        assert(sink.events[5].type=='O');
        assert(sink.events[6].type=='B' && sink.events[6].value==1);
        assert(sink.events[7].type=='N' && std::abs(sink.events[7].value-96.f/127)<.001f);
        assert(sink.events[6].time==sink.events[7].time);
        send(juce::MidiMessage::noteOff(1,62),t+2);
    }
    sink.events.clear();
    cc(80,30);note(64,70,30.01);
    assert(sink.events.size()==3 && sink.events[1].type=='B');
    assert(std::abs(sink.events[1].value-80.f/127)<.001f);
    assert(std::abs(sink.events[2].value-70.f/127)<.001f);
    fengyin::TechniqueMapping mapping;
    mapping.technique = fengyin::PerformanceTechnique::vibrato;
    mapping.sourceType = fengyin::TechniqueSourceType::pitchWheel;
    mapping.mode = fengyin::TechniqueControlMode::hardware;
    mapping.strength = 1.0f;
    service.setTechniqueMappings({mapping});
    sink.events.clear();
    for (int cycle = 0; cycle < 100; ++cycle) {
        send(juce::MidiMessage::pitchWheel(1, 8192), 40);
        send(juce::MidiMessage::pitchWheel(1, 16383), 40.1);
        send(juce::MidiMessage::pitchWheel(1, 8192), 40.2);
        assert(sink.events[sink.events.size()-3].value == 0);
        assert(sink.events[sink.events.size()-2].value == 1);
        assert(sink.events.back().value == 0);
    }
    for (const auto& e : sink.events) assert(e.type == 'P'); // Old wheel mappings cannot steal pitch.
    sink.events.clear();
    fengyin::MidiInputServiceTestAccess::wheelWhileMappingBusy(service);
    assert(sink.events.size()==1 && sink.events[0].type=='P'); // Bend passes even during mapping contention.
    service.setTechniqueMappings({});
    sink.events.clear();
    send(juce::MidiMessage::pitchWheel(1, 16383), 41);
    assert(sink.events.size() == 1 && sink.events[0].type == 'P' && sink.events[0].value == 1);
    service.beginTechniqueLearn(fengyin::PerformanceTechnique::vibrato);
    send(juce::MidiMessage::pitchWheel(1,0),42);
    assert(!service.consumeTechniqueLearnResult().ready);
    assert(sink.events.back().type=='P' && sink.events.back().value==-1);
    service.cancelTechniqueLearn();
    service.setTechniqueContext("alto-sax");
    mapping.sourceType=fengyin::TechniqueSourceType::controller;
    mapping.sourceNumber=74;mapping.mode=fengyin::TechniqueControlMode::breath;
    service.setTechniqueMappings({mapping});
    note(70,80,43);cc(127,43.1);
    fengyin::MidiInputServiceTestAccess::elapsed(service,400);
    service.tickTechniqueAutomation();assert(sink.events.back().type=='T' && sink.events.back().value==0);
    fengyin::MidiInputServiceTestAccess::elapsed(service,525);
    service.tickTechniqueAutomation();assert(std::abs(sink.events.back().value-.5f)<.02f);
    fengyin::MidiInputServiceTestAccess::elapsed(service,1100);
    service.tickTechniqueAutomation();assert(sink.events.back().value==1);
    note(72,80,44);service.tickTechniqueAutomation();assert(sink.events.back().value==0);
    // Ending the preceding held note cannot restart/reset the new note timer.
    send(juce::MidiMessage::noteOff(1,70),44.1);
    fengyin::MidiInputServiceTestAccess::elapsed(service,1100);
    service.tickTechniqueAutomation();assert(sink.events.back().value==1);
    cc(0,44.2);service.tickTechniqueAutomation();assert(sink.events.back().value==0);
    // All three tempo choices retain the same original input-CC envelope:
    // zero during wait, half input halfway through fade, full input at its end.
    for (int mode=0;mode<3;++mode) {
        service.setMusicTempoMode(mode);
        const auto policy=fengyin::MusicTempoPolicy::forMode(mode);
        note(74+mode,80,45+mode);cc(127,45.1+mode);
        fengyin::MidiInputServiceTestAccess::elapsed(service,policy.waitMs-10);
        service.tickTechniqueAutomation();assert(sink.events.back().value==0);
        fengyin::MidiInputServiceTestAccess::elapsed(service,policy.waitMs+policy.fadeMs*.5);
        service.tickTechniqueAutomation();assert(std::abs(sink.events.back().value-.5f)<.02f);
        fengyin::MidiInputServiceTestAccess::elapsed(service,policy.waitMs+policy.fadeMs+10);
        service.tickTechniqueAutomation();assert(sink.events.back().value==1);
        cc(0,45.2+mode);service.tickTechniqueAutomation();assert(sink.events.back().value==0);
    }
    assert(fengyin::simpleGrowl("alto-sax") && !fengyin::simpleGrowl("soprano-sax"));
    // A verified sampler/secondary layer still receives the global automatic
    // envelope when the selected instrument family has no static role entry.
    service.setTechniqueContext("container:kong-v3:winds");
    note(70,80,49);cc(127,49.1);
    fengyin::MidiInputServiceTestAccess::elapsed(service,2000);
    sink.events.clear();
    service.tickTechniqueAutomation(); assert(sink.events.empty());
    sink.vibratoRoute = true;
    service.tickTechniqueAutomation(); assert(sink.events.back().type=='T' && sink.events.back().value==1);
    mapping.mode=fengyin::TechniqueControlMode::off;
    service.setTechniqueMappings({mapping});
    sink.events.clear();
    service.tickTechniqueAutomation(); assert(sink.events.empty());
    sink.vibratoRoute = false;
    assert(fengyin::simpleOther("kong-pipa")==fengyin::PerformanceTechnique::flutter);
    assert(fengyin::simpleOther("violin")==fengyin::PerformanceTechnique::tremolo);
    assert(fengyin::simpleOther("cello")==fengyin::PerformanceTechnique::tremolo);
    assert(fengyin::simpleVibrato("kong-erhu-2") && fengyin::simpleVibrato("kong-jinghu"));
    assert(!fengyin::simpleVibrato("kong-pipa"));
    for(const char* key:{"flute","piccolo","alto-flute","bass-flute","clarinet","bass-clarinet","oboe","english-horn","bassoon","contrabassoon","trumpet","piccolo-trumpet","alto-trombone","bass-trombone","horn-f","euphonium","bass-tuba"})
        assert(fengyin::simpleVibrato(key));
    assert(fengyin::simpleOther("kong-erhu-2")==fengyin::PerformanceTechnique::flutter);
    assert(fengyin::simpleOther("kong-matouqin")==fengyin::PerformanceTechnique::flutter);
    assert(fengyin::simpleOther("container:kong-v3:winds")==fengyin::PerformanceTechnique::flutter);
    assert(fengyin::simpleRoleSupported("container:kong-v3:winds",fengyin::PerformanceTechnique::mute));
    assert(fengyin::simpleOther("container:kontakt:woodwinds")==fengyin::PerformanceTechnique::count);
    assert(fengyin::automaticVibratoFade(600)==0 && fengyin::automaticVibratoFade(1000)==1);
    service.setPerformanceSink(nullptr);
    // Exercise the real JUCE collector after FengYin's realtime queue, including
    // a breath update and Note On sharing the exact timestamp.
    fengyin::RealtimeMidiQueue<32> queue;
    juce::MidiMessageCollector collector;
    collector.reset(48000);
    const double now=juce::Time::getMillisecondCounterHiRes()*.001;
    std::vector<juce::MidiMessage> expected{
        juce::MidiMessage::controllerEvent(1,1,0),
        juce::MidiMessage::noteOn(1,60,static_cast<juce::uint8>(12)),
        juce::MidiMessage::controllerEvent(1,1,100),
        juce::MidiMessage::controllerEvent(1,1,127),
        juce::MidiMessage::noteOff(1,60),
        juce::MidiMessage::noteOn(1,62,static_cast<juce::uint8>(96))};
    for(size_t i=0;i<expected.size();++i)
        assert(queue.push(expected[i].getRawData(),3,now+(i<2?0:i*.001)));
    fengyin::RealtimeMidiEvent event;
    while(queue.pop(event)) collector.addMessageToQueue(juce::MidiMessage(event.bytes.data(),event.size,event.timestampSeconds));
    juce::Thread::sleep(15);
    juce::MidiBuffer actual;
    collector.removeNextBlockOfMessages(actual,1024);
    size_t index=0;
    for(const auto metadata:actual) {
        assert(index<expected.size());
        const auto message=metadata.getMessage();
        assert(message.getRawDataSize()==3);
        for(int byte=0;byte<3;++byte) assert(message.getRawData()[byte]==expected[index].getRawData()[byte]);
        ++index;
    }
    assert(index==expected.size() && queue.droppedCount()==0);
    assert(reconnectSettings.deleteRecursively());
    std::cout << "Input service: 3 repeated phrases preserved; realtime queue + JUCE collector: all 6 events preserved in order\n";
}
