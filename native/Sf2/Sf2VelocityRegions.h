#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace fengyin::sf2
{
// Index the SF2 preset/instrument zone graph once on the loader thread.
// Skip sample data; a restricted zone in another preset must not change
// the response of a single-layer preset in the same bank.
inline std::set<int> velocityRegionPresets(const std::string& path)
{
    using Bytes = std::vector<unsigned char>;
    auto u16=[](const unsigned char* p){return unsigned(p[0]) | unsigned(p[1])<<8;};
    auto u32=[&](const unsigned char* p){return uint32_t(u16(p)) | uint32_t(u16(p+2))<<16;};
    std::ifstream in(std::filesystem::u8path(path),std::ios::binary);
    in.seekg(0,std::ios::end);
    const auto end=std::streamoff(in.tellg());
    std::map<std::string,Bytes> tables;
    auto scan=[&](auto&& self,std::streamoff pos,std::streamoff limit,bool pdta)->void{
        std::array<unsigned char,8> h{};
        while(pos+8<=limit){
            in.seekg(pos);
            if(!in.read(reinterpret_cast<char*>(h.data()),8))return;
            const std::string id(reinterpret_cast<const char*>(h.data()),4);
            const auto size=u32(h.data()+4);
            pos+=8;
            if(size>limit-pos)return;
            if(!pdta && id=="LIST" && size>=4){
                char type[4];
                if(!in.read(type,4))return;
                if(std::string(type,4)=="pdta"){self(self,pos+4,pos+size,true);return;}
            }
            if(pdta && (id=="phdr"||id=="pbag"||id=="pgen"||id=="inst"||id=="ibag"||id=="igen")){
                if(size>4096u*1024u)return;
                auto& bytes=tables[id];bytes.resize(size);
                if(!in.read(reinterpret_cast<char*>(bytes.data()),size))return;
            }
            pos+=std::streamoff(size)+(size&1u);
        }
    };
    scan(scan,12,end,false);
    auto hasRange=[&](const Bytes& bags,const Bytes& gens,unsigned first,unsigned last,const std::vector<bool>& instruments){
        if(size_t(last)*4+2>bags.size())return false;
        for(unsigned bag=first;bag<last;++bag){
            auto begin=u16(&bags[4*bag]),stop=u16(&bags[4*(bag+1)]);
            if(size_t(stop)*4>gens.size())continue;
            for(auto g=begin;g<stop;++g){
                const auto* p=&gens[4*g];const auto op=u16(p);
                if(op==44&&(p[2]>1||p[3]<127))return true;
                if(op==41&&u16(p+2)<instruments.size()&&instruments[u16(p+2)])return true;
            }
        }
        return false;
    };
    const auto& inst=tables["inst"];const auto& presets=tables["phdr"];
    std::vector<bool> instruments;
    for(size_t i=0;i+44<=inst.size();i+=22)
        instruments.push_back(hasRange(tables["ibag"],tables["igen"],u16(&inst[i+20]),u16(&inst[i+42]),{}));
    std::set<int> result;
    for(size_t i=0;i+76<=presets.size();i+=38)
        if(hasRange(tables["pbag"],tables["pgen"],u16(&presets[i+24]),u16(&presets[i+62]),instruments))
            result.insert(int(u16(&presets[i+22]))*128+int(u16(&presets[i+20])));
    return result;
}
}
