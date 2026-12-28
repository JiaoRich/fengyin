#include "TonePackage.h"
#include <iostream>
#include <cassert>
using namespace fengyin;
int main(int argc,char** argv){
    assert(argc>1);
    juce::String json=R"([{"src":5,"dst":5,"mode":1,"enabled":true,"n":2,"min":0,"max":40,"points":[)";
    for(int i=0;i<128;++i)json<< (i?",0":"0");
    json<<"]}]";
    ToneCcMap map;
    assert(map.set(json));
    assert(!map.set(json.replace("\"dst\":5","\"dst\":120")));
    for(int i=0;i<128;++i){
        int packed=map.lookup(5,i);
        assert((packed>>8)==6 && (packed&127)==std::lround(40*std::expm1(2*i/127.)/std::expm1(2.)));
        for(int j=0;j<128;++j)if(j!=5)assert(!map.lookup(j,i));
    }
    juce::TemporaryFile tmp(".fytonepack");
    juce::TemporaryFile folder;
    const auto dir=folder.getFile();
    for(int i=1;i<argc;++i){
        juce::String err;
        auto src=TonePackage::read(juce::File::getCurrentWorkingDirectory().getChildFile(argv[i]),err);
        if(!src){std::cerr<<argv[i]<<": "<<err<<"\n";return 1;}
        assert(src->toneCcJson.isEmpty());
        src->id="roundtrip";
        src->toneCcJson=json;
        assert(SoundPresetStore(dir).save(*src));
        auto card=SoundPresetStore(dir).findById(src->id);
        assert(card && card->toneCcJson==json);
        assert(TonePackage::write(*card,tmp.getFile()));
        auto read=TonePackage::read(tmp.getFile(),err);
        assert(read && read->toneCcJson==json && read->instrumentState==src->instrumentState &&
          read->samplerState==src->samplerState && read->effects.size()==src->effects.size());
        for(size_t j=0;j<src->effects.size();++j)assert(read->effects[j].state==src->effects[j].state);
        assert(map.set(read->toneCcJson)&&map.lookup(5,127)==(6*256+40));
        assert(map.set({})&&!map.lookup(5,127));
    }
    dir.deleteRecursively();
    std::cout<<"passed "<<argc-1<<" packages\n";
}
