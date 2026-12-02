#include "PluginHostEngine.h"
#include "SoundPresetStore.h"
#include "PresetEffectResolution.h"
#include <windows.h>
#include <psapi.h>
#include <fstream>
#include <iostream>
#include <map>
#include <deque>
using namespace fengyin;
static double now(){ return juce::Time::getMillisecondCounterHiRes(); }
static void pump(int ms){ juce::MessageManager::getInstance()->runDispatchLoopUntil(ms); }
struct Memory { unsigned long long rss, priv, available, commitFree; };
static Memory memory(){
    PROCESS_MEMORY_COUNTERS_EX p{}; MEMORYSTATUSEX m{}; m.dwLength=sizeof(m);
    if(!GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&p),sizeof(p)) || !GlobalMemoryStatusEx(&m)) throw std::runtime_error("memory counters unavailable");
    return {p.WorkingSetSize>>20,p.PrivateUsage>>20,m.ullAvailPhys>>20,m.ullAvailPageFile>>20};
}
struct Audio final : juce::AudioIODeviceCallback {
    std::atomic<PluginHostEngine*> current{nullptr};
    std::atomic<double> onset{0};
    std::atomic<uint64_t> callbacks{0}, late{0};
    double deadline=0;
    void audioDeviceAboutToStart(juce::AudioIODevice* d) override { deadline=1000./d->getCurrentSampleRate(); }
    void audioDeviceStopped() override {}
    void audioDeviceIOCallbackWithContext(const float* const*,int,float* const* out,int channels,int n,const juce::AudioIODeviceCallbackContext& ctx) override {
        auto t=now();
        for(int i=0;i<channels;++i)if(out[i])juce::FloatVectorOperations::clear(out[i],n);
        if(auto* h=current.load();h && channels>=2 && out[0] && out[1]){
            h->renderStageLayer(out,n,ctx);
            for(int i=0;i<n;++i)if(std::max(std::abs(out[0][i]),std::abs(out[1][i]))>.001f){double waiting=-1;onset.compare_exchange_strong(waiting,t+i*deadline);break;}
            for(int i=0;i<2;++i)juce::FloatVectorOperations::multiply(out[i],.12f,n);
        }
        callbacks++; if(now()-t>n*deadline) late++;
    }
};
int main(){
    juce::ScopedJuceInitialiser_GUI gui;
    std::ofstream report("result.csv"); report<<"event,resident,preset,load_ms,signal_ms,rss_MiB,private_MiB,system_available_MiB,commit_available_MiB,callbacks,over_budget\n";
    Audio audio;
    auto log=[&](const char* event,size_t n,juce::String id,double load=0,double signal=-1){
        auto m=memory(); report<<event<<','<<n<<','<<id.toStdString()<<','<<load<<','<<signal<<','<<m.rss<<','<<m.priv<<','<<m.available<<','<<m.commitFree<<','<<audio.callbacks<<','<<audio.late<<std::endl;
        std::cout<<event<<" "<<n<<" "<<id.toStdString()<<std::endl;
    };
    auto dir=juce::File::getCurrentWorkingDirectory();
    auto cache=juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("FengYin/plugins.xml");
    auto xml=juce::parseXML(cache); if(!xml){log("missing_plugin_catalog",0,"");return 2;}
    juce::KnownPluginList catalog;catalog.recreateFromXml(*xml); auto installed=catalog.getTypes();
    std::map<juce::String,std::deque<juce::File>> banks;
    auto read=[](const juce::File& f){juce::ZipFile zip(f);int i=zip.getIndexOfFileName("tone.xml");if(i<0)throw std::runtime_error("missing tone.xml");
        std::unique_ptr<juce::InputStream> stream(zip.createStreamForEntry(i));auto x=juce::parseXML(stream->readEntireStreamAsString());if(!x)throw std::runtime_error("invalid XML");
        auto a=SoundPresetStore::fromXml(*x);if(a.size()!=1)throw std::runtime_error("invalid package");return a[0];};
    auto files=dir.getChildFile("presets").findChildFiles(juce::File::findFiles,false,"*.fytonepack");files.sort();
    if(files.size()!=69){log("wrong_package_count",0,"");return 2;}
    for(auto f:files)banks[read(f).pluginBrand].push_back(f);
    std::vector<std::unique_ptr<PluginHostEngine>> resident;
    juce::AudioDeviceManager dm;auto error=dm.initialiseWithDefaultDevices(0,2);auto* device=dm.getCurrentAudioDevice();
    if(error.isNotEmpty()||!device){log("no_stereo_output",0,"");return 2;}
    auto rate=device->getCurrentSampleRate();auto block=device->getCurrentBufferSizeSamples();
    std::ofstream("audio.txt")<<device->getTypeName()<<" "<<rate<<" Hz "<<block<<" samples\n";
    dm.addAudioCallback(&audio);log("baseline",0,"");
    auto sound=[&](PluginHostEngine& h){audio.current=&h;audio.onset=-1; pump(80);if(audio.onset.load()!=-1)return -2.;
        h.breathChanged(.75f);auto t=now();h.noteOn(69,.75f);pump(400);auto detected=audio.onset.load();h.noteOff(69);h.breathChanged(0);return detected>=t?detected-t:-1.;};
    for(int pass=0;pass<69;++pass)for(auto& entry:banks){
        if(entry.second.empty())continue;
        auto m=memory();if(m.available<1536||m.commitFree<1536){log("memory_guard",resident.size(),"");goto finish;}
        auto f=entry.second.front();entry.second.pop_front();auto p=read(f);auto id=f.getFileNameWithoutExtension();
        juce::PluginDescription saved,chosen;auto sx=juce::parseXML(p.instrumentDescriptionXml);if(sx)saved.loadFromXml(*sx);
        for(auto c:installed)if(c.createIdentifierString()==p.pluginIdentifier || (saved.uniqueId && saved.uniqueId==c.uniqueId && saved.pluginFormatName==c.pluginFormatName && saved.manufacturerName.equalsIgnoreCase(c.manufacturerName))){chosen=c;break;}
        if(chosen.name.isEmpty()||!resolvePresetEffects(p.effects,installed,p.djSource.enabled||p.performanceReverb).success){log("missing_plugin_or_effect",resident.size(),id);continue;}
        bool migrate=saved.version=="3.8.2"&&chosen.version=="3.9.4";
        if(p.pluginBrand=="swam" && saved.version!=chosen.version && !migrate){log("version_mismatch",resident.size(),id);continue;}
        log("begin",resident.size(),id);auto t=now();auto h=std::make_unique<PluginHostEngine>();h->makeStageLayer();h->prepareStageDevice(device);
        bool done=false,ok=false;auto cb=[&](bool success,const juce::String&){ok=success;done=true;};
        auto wait=[&]{auto start=now();while(!done){pump(10);if(now()-start>90000){log("timeout",resident.size(),id);std::_Exit(3);}}};
        auto& state=(p.containerInstrument||p.pluginBrand=="kong")?p.samplerState:p.instrumentState;
        if(state.getSize()==0){log("no_full_state",resident.size(),id);continue;}
        std::optional<PluginHostEngine::Sf2LoadOptions> sf;
        if(p.pluginBrand=="sf2")sf=PluginHostEngine::Sf2LoadOptions{p.effects,p.performanceReverb,p.reverbMix};
        h->loadAsync(chosen,rate,block,state,cb,migrate,p.djSource.enabled,sf);wait();
        if(ok && p.djSource.enabled)ok=h->configureDjSource(p.djSource);
        if(ok && !sf){h->setKongExpressionMode(p.pluginBrand=="kong");h->configureKongTechniqueProfile(p.instrumentKey,p.kongTechniques);
            h->configureKontaktControls(p.pluginBrand=="kontakt");if(p.pluginBrand=="swam"&&!p.djSource.enabled)h->applyStandardSwamExpressionCurve(false,p.swamBreathGrowl);
            h->configurePerformanceReverb(p.performanceReverb);done=false;h->restoreEffectChain(p.effects,rate,block,cb);wait();if(ok&&p.performanceReverb)h->setPerformanceReverbMix(p.reverbMix);}
        if(!ok){log("restore_failed",resident.size(),id);continue;}
        resident.push_back(std::move(h));auto load=now()-t;auto latency=sound(*resident.back());auto n=resident.size();log("loaded",n,id,load,latency);
        if(n==1||n==4||n==8||n==16||n==32||n==69){pump(30000);log("settled",n,id);log("revisit",n,"first",0,sound(*resident.front()));}
    }
finish:
    audio.current=nullptr;dm.removeAudioCallback(&audio);log("finished",resident.size(),"");return 0;
}
