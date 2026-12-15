#include "PracticeOutput.h"
#include <array>
#include <cmath>
#include <iostream>

int main() {
    fengyin::PracticeOutput output;
    output.prepare(48000);
    std::array<float,128> data{};
    float* channels[] {data.data()};
    data.fill(.1f);
    output.applyEQ(channels,1,128);
    if (data.front()!=.1f || data.back()!=.1f) return 1;
    output.setEqualizer(0,21,0);
    double accumulation=0;
    for(int block=0;block<400;++block) {
        for(int i=0;i<128;++i) data[i]=static_cast<float>(.1*std::sin(2*3.141592653589793*2000*(block*128+i)/48000));
        output.applyEQ(channels,1,128);
        if(block>=350) for(float value:data) accumulation+=value*value;
    }
    const auto gain=20*std::log10(std::sqrt(accumulation/6400)/(.1/std::sqrt(2.0)));
    if(std::abs(gain-2.1)>.06) return 2;
    output.setMetronome(true,120,2,40);
    std::array<int,3> onsets{};
    int next=0;
    for(int block=0;block<400;++block) {
        data.fill(0);
        output.mixMetronome(channels,1,128);
        for(int i=0;i<128 && next<3;++i) {
            const int frame=block*128+i;
            if(std::abs(data[i])>.0001 && (next==0 || frame-onsets[next-1]>12000)) onsets[next++]=frame;
        }
    }
    if(next!=3 || onsets[1]-onsets[0]!=24000 || onsets[2]-onsets[1]!=24000) return 3;
    output.setMetronome(false,120,2,40);
    data.fill(0);
    output.mixMetronome(channels,1,128);
    if (output.beat()!=0 || std::any_of(data.begin(),data.end(),[](auto value){return value!=0;})) return 4;
    std::cout << "Neutral EQ, 2.1 dB at 2 kHz, 120 BPM sample intervals and stop passed\n";
}
