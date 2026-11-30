#pragma once
#include "StageSession.h"
namespace fengyin {
class StagePedal final:private juce::MidiInputCallback {
public:
    explicit StagePedal(StageSession& target):stage(target){}
    ~StagePedal() override { close(); }
    static juce::var devices(){
        juce::Array<juce::var> rows;
        for(const auto& device:juce::MidiInput::getAvailableDevices()){
            juce::DynamicObject::Ptr row=new juce::DynamicObject();row->setProperty("id",device.identifier);
            row->setProperty("name",device.name);rows.add(juce::var(row.get()));
        }
        return juce::var(rows);
    }
    bool open(const juce::String& device,int prev,int next){
        previous.store(prev);following.store(next);learn.store(0);
        if(port && port->getIdentifier()==device)return true;
        close();if(device.isEmpty())return true;
        port=juce::MidiInput::openDevice(device,this);
        if(!port)return false;
        port->start();return true;
    }
    void close(){if(port)port->stop();port.reset();pressed.fill(false);lastPc=-1;}
    std::atomic<int> learn{0}, learned{-1};
    void receive(const juce::MidiMessage& msg){
        int code=-1;
        if(msg.isController()){
            const int cc=msg.getControllerNumber();auto& latch=pressed[size_t((msg.getChannel()-1)*128+cc)];
            const bool down=msg.getControllerValue()>=64;
            if(!down){latch=false;return;}if(latch)return;latch=true;code=(msg.getChannel()-1)*256+cc;
        }else if(msg.isProgramChange()){
            code=(msg.getChannel()-1)*256+128+msg.getProgramChangeNumber();
            const auto now=juce::Time::getMillisecondCounter();if(code==lastPc && now-pcTime<80)return;
            lastPc=code;pcTime=now;
        }else return;
        const int direction=learn.exchange(0);
        if(direction){
            if(code==(direction<0?following.load():previous.load())){learned.store(8192);return;}
            (direction<0?previous:following).store(code);
            learned.store(code+(direction<0?4096:0));return;
        }
        if(!stage.active() || stage.followChannel.load())return;
        if(code==previous.load())stage.step(-1);else if(code==following.load())stage.step(1);
    }
private:
    StageSession& stage;std::unique_ptr<juce::MidiInput> port;
    std::atomic<int> previous{-1},following{-1};
    std::array<bool,2048> pressed{};int lastPc=-1;juce::uint32 pcTime=0;
    void handleIncomingMidiMessage(juce::MidiInput*,const juce::MidiMessage& m) override{receive(m);}
};
}
