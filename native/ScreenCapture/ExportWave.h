#pragma once
#include "CapturePolicy.h"
#include "../ScreenRecorder/PcmWaveWriter.h"
#include <array>
#include <algorithm>
#include <cstring>
namespace fengyin::screen {
// Validate the finalized capture WAV and leave the reader at its first sample.
inline std::int64_t readCaptureWaveFrames(std::ifstream& in, const std::filesystem::path& source){
    std::array<unsigned char,44> h{};
    in.read(reinterpret_cast<char*>(h.data()),44);
    const auto u32=[&](int p){return std::uint32_t(h[p])|(std::uint32_t(h[p+1])<<8)|(std::uint32_t(h[p+2])<<16)|(std::uint32_t(h[p+3])<<24);};
    if(!in||std::memcmp(h.data(),"RIFF",4)||std::memcmp(h.data()+8,"WAVEfmt ",8)
       ||u32(16)!=16||h[20]!=1||h[21]!=0||h[22]!=2||h[23]!=0||u32(24)!=48000
       ||h[32]!=4||h[33]!=0||h[34]!=16||h[35]!=0||std::memcmp(h.data()+36,"data",4))
        throw std::runtime_error("Unexpected source WAV layout");
    const auto bytes=u32(40);
    if(bytes%4!=0 || std::filesystem::file_size(source)<44ULL+bytes)
        throw std::runtime_error("Incomplete capture WAV");
    return bytes/4;
}
inline std::int64_t coveredCaptureDuration(const std::filesystem::path& source,std::int64_t trim,std::int64_t duration){
    std::ifstream in(source,std::ios::binary);
    return coveredRecordingDuration(trim,duration,readCaptureWaveFrames(in,source));
}
// Copy exactly the same sample range used by the MP4 mux.
inline void exportWave(const std::filesystem::path& source,const std::filesystem::path& target,
                       std::int64_t trim,std::int64_t duration){
    if(std::filesystem::exists(target))throw std::runtime_error("WAV export destination exists");
    const auto range=alignedAudioRange(trim,duration);
    std::ifstream in(source,std::ios::binary);
    const auto frames=readCaptureWaveFrames(in,source);
    if(range.count<=0 || range.end()>frames)throw std::runtime_error("WAV does not cover video duration");
    in.seekg(44+range.first*4);PcmWaveWriter out(target);std::vector<std::int16_t> pcm(4800*2);
    for(auto remaining=range.count;remaining>0;){
        const auto n=std::min<std::int64_t>(remaining,4800);pcm.resize(std::size_t(n)*2);
        in.read(reinterpret_cast<char*>(pcm.data()),n*4);if(!in)throw std::runtime_error("WAV export read failed");
        out.append(pcm);remaining-=n;
    }
    out.close();
}
}
