#include "PracticeOutput.h"
#include <array>
#include <cmath>
#include <iostream>
#include <vector>

static double measureEq(fengyin::PracticeOutput& output, double frequency) {
    std::array<float,128> data{};
    float* channels[]{data.data()};
    double inputEnergy=0;
    double outputEnergy=0;
    for (int block=0;block<400;++block) {
        for (int i=0;i<128;++i) {
            data[i]=static_cast<float>(.05*std::sin(2*3.141592653589793*frequency*(block*128+i)/48000));
            if (block>=350) inputEnergy+=data[i]*data[i];
        }
        output.applyEQ(channels,1,128);
        if (block>=350) for (float value:data) outputEnergy+=value*value;
    }
    return 10*std::log10(outputEnergy/inputEnergy);
}

// Poll the real click generator at the 30 Hz UI cadence. At maximum 6/8
// speed each subdivision is only about 83 ms, so a slow snapshot loses beats.
static bool checkBeatIndicators(int meter, int bpm, int subdivisions, int interval) {
    fengyin::PracticeOutput output;
    output.prepare(48000);
    output.setMetronome(true,bpm,meter,40);
    constexpr int uiInterval=1600;
    std::vector<int> dotFrames;
    int lastBeat=0;
    for (int frame=0;frame<2*subdivisions*interval;++frame) {
        float sample=0;
        float* channels[]{&sample};
        output.mixMetronome(channels,1,1);
        const int expected=1+8*meter+frame/interval%subdivisions;
        if (output.beat()!=expected) return false;
        if (frame%interval==12 && std::abs(sample)<.0001f) return false;
        if ((frame+1)%uiInterval==0 && output.beat()!=lastBeat) {
            lastBeat=output.beat();
            if (lastBeat!=1+8*meter+int(dotFrames.size())%subdivisions) return false;
            dotFrames.push_back(frame);
        }
    }
    if (dotFrames.size()!=size_t(2*subdivisions)) return false;
    for (size_t i=0;i<dotFrames.size();++i)
        if (dotFrames[i]-int(i)*interval >= uiInterval) return false;
    return true;
}

int main() {
    fengyin::PracticeOutput output;
    output.prepare(48000);
    std::array<float,128> data{};
    float* channels[] {data.data()};
    data.fill(.1f);
    output.applyEQ(channels,1,128);
    if (data.front()!=.1f || data.back()!=.1f) return 1;
    output.setEqualizer(0,21,0);
    const auto gain=measureEq(output,2000);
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
    if (!checkBeatIndicators(0,120,2,24000) || !checkBeatIndicators(1,120,3,24000)
        || !checkBeatIndicators(2,120,4,24000) || !checkBeatIndicators(3,240,6,4000)) return 5;

    // Test the plateaus of the two shelves and the center of the peaking band.
    const std::array<double,3> frequencies{22000,2000,12.5};
    for (size_t band=0;band<frequencies.size();++band) {
        for (int target : {-250,-200,-199,-120,119,120,199,200,250}) {
            std::array<int,3> levels{};
            levels[band]=target;
            output.setEqualizer(levels[0],levels[1],levels[2]);
            const auto measured=measureEq(output,frequencies[band]);
            const auto expected=std::clamp(target,-200,200)*.1;
            if (!std::isfinite(measured) || std::abs(measured-expected)>.4) {
                std::cerr << "EQ at " << frequencies[band] << " Hz expected " << expected
                          << " dB, measured " << measured << " dB\n";
                return 6;
            }
        }
    }
    output.setEqualizer(0,0,0);
    if (std::abs(measureEq(output,2000))>.001) return 7;
    std::cout << "EQ +/-20 dB, neutral restore, metronome sample intervals and beat indicators passed\n";
}
