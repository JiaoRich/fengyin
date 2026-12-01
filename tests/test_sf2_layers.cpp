#include "Sf2Voice.h"
#include <array>
#include <iostream>
int main(int argc,char** argv)
{
    if(argc!=2)return 2;
    fengyin::sf2::Voice voice(48000);
    voice.load(argv[1]);
    if(!voice.select(0,0))return 2;
    auto midi=[&](unsigned char status,unsigned char key,unsigned char value) {
        unsigned char bytes[]{status,key,value};
        voice.midi(bytes,3);
    };
    auto frequency=[&] {
        std::array<float,480> left{},right{};
        int crossings=0;float prev=0;
        for(int n=0;n<50;++n){
            voice.render(left.data(),right.data(),480);
            for(float sample:left){if(n>=25 && prev<=0 && sample>0)++crossings;prev=sample;}
        }
        return crossings*4;
    };
    for(auto [velocity,hz]:{std::pair{12,220}, {70,440},{118,880}}){
        voice.reset();midi(0x90,69,velocity);midi(0xb0,11,95);
        auto loud=frequency();
        midi(0xb0,11,28);
        auto quiet=frequency();
        std::cout<<velocity<<" -> "<<loud<<"/"<<quiet<<" Hz\n";
        if(std::abs(loud-hz)>8 || std::abs(quiet-hz)>8)return 1;
        midi(0xb0,11,0);frequency();if(frequency()!=0)return 1;
    }
    // A controller repeating the same attack still responds to breath on
    // later finger changes. Once the controller sends a new attack, respect it.
    voice.reset();
    for (int i=0;i<10;++i) {
        midi(0xb0,11,i<8?92:20);
        midi(0x90,69,70);
        const auto hz=frequency();
        if(i>=8 && std::abs(hz-220)>8)return 1;
        midi(0xb0,120,0);
    }
    midi(0x90,69,120);
    if(std::abs(frequency()-880)>8)return 1;
}
