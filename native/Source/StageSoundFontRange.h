#pragma once
#include <juce_core/juce_core.h>
#include <bitset>
#include <map>
namespace fengyin {
// Read only the zone tables. Never read sample data into another copy of the bank.
inline std::bitset<128> stageSoundFontNotes(const juce::File& file,int bank,int program)
{
    std::bitset<128> notes;
    auto input=file.createInputStream();if(!input)return {};
    auto tag=[&](){char t[5]{};return input->read(t,4)==4?juce::String::fromUTF8(t,4):juce::String();};
    if(tag()!="RIFF")return {};input->skipNextBytes(4);if(tag()!="sfbk")return {};
    std::map<juce::String,juce::MemoryBlock> tables;
    while(input->getPosition()+12<=input->getTotalLength()){
        const auto type=tag();const auto len=juce::uint32(input->readInt());
        const auto end=input->getPosition()+len;
        if(type!="LIST" || end>input->getTotalLength() || len<4)return {};
        if(tag()=="pdta")while(input->getPosition()+8<=end){
            const auto id=tag();const auto size=juce::uint32(input->readInt());const auto pos=input->getPosition();
            if(pos+size>end || size>4*1024*1024)return {};
            if(id=="phdr" || id=="inst" || id=="pbag" || id=="ibag" || id=="pgen" || id=="igen")
                if(input->readIntoMemoryBlock(tables[id],size)!=size)return {};
            input->setPosition(pos+size+(size&1));
        }
        input->setPosition(end+(len&1));
    }
    auto word=[&](const char* id,int offset)->int{
        auto& t=tables[id];if(offset<0 || size_t(offset+2)>t.getSize())return -1;
        return int(juce::ByteOrder::littleEndianShort(static_cast<const char*>(t.getData())+offset));
    };
    struct Range{int lo=0,hi=127;};
    auto zones=[&](bool instrument,int first,int last,auto visit){
        const char* bag=instrument?"ibag":"pbag";const char* gen=instrument?"igen":"pgen";
        if(first<0 || last<first || last>int(tables[bag].getSize()/4)-1)return;
        Range global;
        for(int i=first;i<last;++i){
            const int from=word(bag,i*4),to=word(bag,(i+1)*4);
            if(from<0 || to<from || to>int(tables[gen].getSize()/4))return;
            Range local=global;int source=-1;
            for(int j=from;j<to;++j){int op=word(gen,j*4),amount=word(gen,j*4+2);
                if(op==43)local={amount&255,amount>>8};
                if(op==(instrument?53:41))source=amount;
            }
            if(source>=0)visit(source,local);
            else if(i==first)global=local;
        }
    };
    for(int p=0;p+1<int(tables["phdr"].getSize()/38);++p){
        if(word("phdr",38*p+20)!=program || word("phdr",38*p+22)!=bank)continue;
        zones(false,word("phdr",38*p+24),word("phdr",38*(p+1)+24),[&](int ins,Range a){
            zones(true,word("inst",22*ins+20),word("inst",22*(ins+1)+20),[&](int,Range b){
                for(int k=juce::jmax(0,a.lo,b.lo);k<=juce::jmin(127,a.hi,b.hi);++k)notes.set(size_t(k));
            });
        });break;
    }
    return notes;
}
}

