// Opt-in only. Use a local, MIDI-glide-enabled IFW preset; no sample upload.
// Compare equal, legato octave transitions through the production input and graph.
static bool measureIfwGlide(fengyin::PluginHostEngine& host, const juce::File& out, int pass)
{
    using namespace fengyin;
    auto input=std::make_unique<MidiInputService>(false);
    input->setTechniqueContext("ifw-engine");
    input->setPerformanceSink(&host);
    struct Disconnect { MidiInputService& in; ~Disconnect(){in.setPerformanceSink(nullptr);} } disconnect{*input};
    auto send=[&](juce::MidiMessage msg){ MidiInputServiceTestAccess::send(*input,msg); };
    auto& graph=dynamic_cast<TechniqueProcessingGraph&>(PluginHostEngineTestAccess::graph(host));
    auto previous=graph.transformPerformanceMidi;
    int last=-1, count=0;
    graph.transformPerformanceMidi=[&](juce::MidiBuffer& midi,int block,double rate){
        if(previous)previous(midi,block,rate);
        for(auto e:midi)if(e.getMessage().isControllerOfType(5)){last=e.data[2];++count;}
    };
    bool ok=true;
    for (int v:{0,64,127}) {
        host.resetPerformance();
        juce::AudioBuffer<float> buf(2,128);
        juce::MemoryBlock samples;
        auto play=[&](int blocks,bool capture=false){
            for(int b=0;b<blocks;++b){
                buf.clear();host.renderStageLayer(buf.getArrayOfWritePointers(),128,{});
                if(capture)samples.append(buf.getReadPointer(0),128*sizeof(float));
            }
        };
        play(40);count=0;last=-1;
        input->studioLearn.store(-2);
        send(juce::MidiMessage::controllerEvent(1,5,v));
        play(4);
        const int expected=pass==0?v:int(std::lround(40*std::expm1(2*v/127.)/std::expm1(2.)));
        ok=ok && input->studioLearn.load()==5 && count==1 && last==expected;
        std::cout<<"CC5 "<<v<<" -> "<<last<<", expected "<<expected<<", count "<<count<<std::endl;
        send(juce::MidiMessage::controllerEvent(1,input->getBreathController(),105));
        send(juce::MidiMessage::noteOn(1,60,juce::uint8(95)));
        play(180,true);
        send(juce::MidiMessage::noteOn(1,72,juce::uint8(95)));play(4,true);
        send(juce::MidiMessage::noteOff(1,60));play(560,true);
        send(juce::MidiMessage::noteOff(1,72));
        send(juce::MidiMessage::controllerEvent(1,input->getBreathController(),0));play(320);
        auto* raw=static_cast<const float*>(samples.getData());
        double power=0;
        for(size_t i=0;i<samples.getSize()/sizeof(float);++i)power+=double(raw[i])*raw[i];
        ok=ok && std::isfinite(power) && power>.001;
        const auto file=out.getChildFile("pass"+juce::String(pass)+"-cc"+juce::String(v)+".f32");
        if(!file.replaceWithData(samples.getData(),samples.getSize()))ok=false;
    }
    graph.transformPerformanceMidi=previous;
    return ok;
}
