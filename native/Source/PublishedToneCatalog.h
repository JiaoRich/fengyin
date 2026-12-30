#pragma once

#include <array>
#include <string_view>

namespace fengyin
{
enum class PublishedToneKind { swamStyle, swamPackage, kongProject, kongPackage, kontaktPackage, sf2Package };

// Built-in defaults apply at catalogue selection only. Imported and user-saved
// programs retain their own Mix, including zero. Keep original package bytes.
template<class Preset>
inline void applyPublishedReverbDefault(PublishedToneKind kind, Preset& preset)
{
    if (kind == PublishedToneKind::sf2Package) {
        preset.performanceReverb = true;
        preset.reverbMix = .2f;
    }
}

struct PublishedToneDefinition
{
    std::string_view id;
    std::string_view name;
    std::string_view instrumentKey;
    std::string_view styleId;
    PublishedToneKind kind;
    std::string_view assetName;
};

// The release catalogue is deliberately explicit. Installing another plug-in
// must never make an unreviewed tone appear in the customer-facing library.
inline constexpr std::array<PublishedToneDefinition, 70> publishedToneCatalog {{
    { "kontakt-kensa", "肯萨", "kontakt-kensa", "release", PublishedToneKind::kontaktPackage, "tone140-kontakt-kensa.fytonepack" },
    { "soprano-kenny", "原声高萨", "soprano-sax", "kenny", PublishedToneKind::swamPackage, "tone143-soprano-kenny.fytonepack" },
    { "soprano-pop", "明亮高萨", "soprano-sax", "pop-high", PublishedToneKind::swamPackage, "tone143-soprano-pop.fytonepack" },
    { "dj-source-02", "清韵高萨", "soprano-sax", "dj-source", PublishedToneKind::swamPackage, "dj-source-02.fytonepack" },
    { "dj-source-03", "悠扬高萨", "soprano-sax", "dj-source", PublishedToneKind::swamPackage, "dj-source-03.fytonepack" },
    { "alto-jazz", "爵士中萨", "alto-sax", "jazz", PublishedToneKind::swamPackage, "tone143-alto-jazz.fytonepack" },
    { "alto-deep", "深情中萨", "alto-sax", "deep", PublishedToneKind::swamPackage, "tone143-alto-deep.fytonepack" },
    { "alto-pop", "流行中萨", "alto-sax", "pop", PublishedToneKind::swamPackage, "tone143-alto-pop.fytonepack" },
    { "alto-silky", "浪漫中萨", "alto-sax", "release", PublishedToneKind::swamPackage, "tone137-alto-silky.fytonepack" },
    { "alto-breath-growl", "嘶吼中萨", "alto-sax", "release", PublishedToneKind::swamPackage, "tone143-alto-breath-growl.fytonepack" },
    { "alto-breathy", "气声中萨", "alto-sax", "release", PublishedToneKind::swamPackage, "tone143-alto-breathy.fytonepack" },
    { "dj-source-05", "明亮中萨", "alto-sax", "dj-source", PublishedToneKind::swamPackage, "dj-source-05.fytonepack" },
    { "dj-source-06", "温润中萨", "alto-sax", "dj-source", PublishedToneKind::swamPackage, "dj-source-06.fytonepack" },
    { "dj-source-07", "丝滑中萨", "alto-sax", "dj-source", PublishedToneKind::swamPackage, "dj-source-07.fytonepack" },
    { "dj-source-08", "都市中萨", "alto-sax", "dj-source", PublishedToneKind::swamPackage, "tone143-tone140-dj-source-08.fytonepack" },
    { "tenor-mellow", "醇厚次中萨", "tenor-sax", "mellow", PublishedToneKind::swamPackage, "tone143-tenor-mellow.fytonepack" },
    { "tenor-warm", "温暖次中萨", "tenor-sax", "warm", PublishedToneKind::swamPackage, "tone143-tenor-warm.fytonepack" },
    { "tenor-silky", "浪漫次中萨", "tenor-sax", "release", PublishedToneKind::swamPackage, "tone143-tone137-tenor-silky.fytonepack" },
    { "tenor-breath-growl", "嘶吼次中萨", "tenor-sax", "release", PublishedToneKind::swamPackage, "tone143-tenor-breath-growl.fytonepack" },
    { "dj-source-10", "原声次中萨", "tenor-sax", "dj-source", PublishedToneKind::swamPackage, "dj-source-10.fytonepack" },
    { "dj-source-13", "丝滑次中萨", "tenor-sax", "dj-source", PublishedToneKind::swamPackage, "dj-source-13.fytonepack" },
    { "dj-source-14", "醇韵次中萨", "tenor-sax", "dj-source", PublishedToneKind::swamPackage, "dj-source-14.fytonepack" },
    { "dj-source-15", "经典爵士次中萨", "tenor-sax", "dj-source", PublishedToneKind::swamPackage, "dj-source-15.fytonepack" },
    { "tenor-air-pocket", "经典气包次中萨", "tenor-sax", "air-pocket", PublishedToneKind::swamPackage, "tone143-tenor-air-pocket.fytonepack" },
    { "dj-source-16", "柔和气包次中萨", "tenor-sax", "dj-source", PublishedToneKind::swamPackage, "dj-source-16.fytonepack" },
    { "dj-source-18", "浓郁气包次中萨", "tenor-sax", "dj-source", PublishedToneKind::swamPackage, "dj-source-18.fytonepack" },
    { "dj-source-19", "浑厚低萨", "baritone-sax", "dj-source", PublishedToneKind::swamPackage, "dj-source-19.fytonepack" },
    { "dj-source-20", "丝滑低萨", "baritone-sax", "dj-source", PublishedToneKind::swamPackage, "dj-source-20.fytonepack" },
    { "trumpet", "小号1", "trumpet", "natural", PublishedToneKind::swamPackage, "tone140-trumpet.fytonepack" },
    { "trumpet-2", "小号2", "trumpet", "release", PublishedToneKind::swamPackage, "tone140-tone137-trumpet-2.fytonepack" },
    { "piccolo-trumpet", "高音小号", "piccolo-trumpet", "natural", PublishedToneKind::swamPackage, "tone140-piccolo-trumpet.fytonepack" },
    { "alto-trombone", "中音长号", "alto-trombone", "natural", PublishedToneKind::swamPackage, "alto-trombone.fytonepack" },
    { "bass-trombone", "低音长号", "bass-trombone", "natural", PublishedToneKind::swamPackage, "bass-trombone.fytonepack" },
    { "sf2-trombone", "长号2", "sf2-engine", "release", PublishedToneKind::sf2Package, "sf2-trombone.fytonepack" },
    { "flute", "长笛", "flute", "natural", PublishedToneKind::swamPackage, "flute.fytonepack" },
    { "piccolo", "短笛", "piccolo", "natural", PublishedToneKind::swamPackage, "piccolo.fytonepack" },
    { "sf2-whistle", "哨笛", "sf2-engine", "release", PublishedToneKind::sf2Package, "sf2-whistle.fytonepack" },
    { "sf2-ocarina", "陶笛", "sf2-engine", "release", PublishedToneKind::sf2Package, "sf2-ocarina.fytonepack" },
    { "kong-qudi-straight", "曲笛1", "container:kong-v3:winds", "release", PublishedToneKind::kongPackage, "tone143-tone137-kong-qudi-straight.fytonepack" },
    { "kong-qudi", "曲笛2*", "kong-dizi", "release", PublishedToneKind::kongPackage, "folk-qudi.fytonepack" },
    { "kong-bangdi", "梆笛*", "kong-dizi-2", "release", PublishedToneKind::kongPackage, "folk-bangdi.fytonepack" },
    { "sf2-panflute", "排箫", "sf2-engine", "release", PublishedToneKind::sf2Package, "sf2-panflute.fytonepack" },
    { "kong-nanxiao", "南箫", "kong-nanxiao", "release", PublishedToneKind::kongPackage, "tone137-kong-nanxiao.fytonepack" },
    { "kong-dongxiao", "洞箫", "container:kong-v3:winds", "release", PublishedToneKind::kongPackage, "tone137-kong-dongxiao.fytonepack" },
    { "sf2-beixiao", "北箫", "sf2-engine", "release", PublishedToneKind::sf2Package, "sf2-beixiao.fytonepack" },
    { "clarinet", "单簧管1", "clarinet", "natural", PublishedToneKind::swamPackage, "clarinet.fytonepack" },
    { "kong-clarinet-2", "单簧管2", "container:kong-v3:khka_woodwinds", "release", PublishedToneKind::kongPackage, "tone137-kong-clarinet-2.fytonepack" },
    { "oboe", "双簧管1", "oboe", "natural", PublishedToneKind::swamPackage, "oboe.fytonepack" },
    { "kong-oboe-2", "双簧管2", "container:kong-v3:khka_woodwinds", "release", PublishedToneKind::kongPackage, "tone137-kong-oboe-2.fytonepack" },
    { "violin-soft", "小提琴1", "violin", "natural", PublishedToneKind::swamPackage, "tone140-violin-soft.fytonepack" },
    { "kong-violin-2", "小提琴2", "container:kong-v3:khka_strings", "release", PublishedToneKind::kongPackage, "tone137-kong-violin-2.fytonepack" },
    { "dj-source-27", "小提琴3", "violin", "dj-source", PublishedToneKind::swamPackage, "tone140-dj-source-27.fytonepack" },
    { "cello", "大提琴1", "cello", "natural", PublishedToneKind::swamPackage, "cello.fytonepack" },
    { "dj-source-28", "大提琴2", "cello", "dj-source", PublishedToneKind::swamPackage, "dj-source-28.fytonepack" },
    { "sf2-accordion", "手风琴", "kontakt-accordion", "release", PublishedToneKind::kontaktPackage, "tone143-kontakt-accordion.fytonepack" },
    { "sf2-electronic-1", "电音1", "sf2-engine", "release", PublishedToneKind::sf2Package, "sf2-electronic-1.fytonepack" },
    { "sf2-electronic-2", "电音2", "sf2-engine", "release", PublishedToneKind::sf2Package, "sf2-electronic-2.fytonepack" },
    { "sf2-harmonica", "口琴", "sf2-engine", "release", PublishedToneKind::sf2Package, "sf2-harmonica.fytonepack" },
    { "dj-source-35", "马头琴", "cello", "dj-source", PublishedToneKind::swamPackage, "dj-source-35.fytonepack" },
    { "kong-erhu", "二胡1", "kong-erhu-2", "release", PublishedToneKind::kongPackage, "folk-erhu.fytonepack" },
    { "kong-erhu-new-2", "二胡2", "kong-erhu", "release", PublishedToneKind::kongPackage, "tone137-kong-erhu-new-2.fytonepack" },
    { "kong-jinghu", "京胡", "kong-jinghu", "release", PublishedToneKind::kongPackage, "folk-jinghu.fytonepack" },
    { "kong-hulusi-straight", "葫芦丝-直音", "kong-hulusi", "release", PublishedToneKind::kongPackage, "tone137-kong-hulusi-straight.fytonepack" },
    { "kong-hulusi-vibrato", "葫芦丝-颤音", "kong-hulusi", "release", PublishedToneKind::kongPackage, "tone137-kong-hulusi-vibrato.fytonepack" },
    { "kong-xun", "埙", "kong-xun", "release", PublishedToneKind::kongPackage, "tone137-kong-xun.fytonepack" },
    { "kong-suona-vibrato", "唢呐1", "kong-suona", "release", PublishedToneKind::kongPackage, "tone137-kong-suona-vibrato.fytonepack" },
    { "kong-suona", "唢呐2*", "kong-suona-2", "release", PublishedToneKind::kongPackage, "folk-suona.fytonepack" },
    { "kong-liuqin", "柳琴", "kong-liuqin", "release", PublishedToneKind::kongPackage, "folk-liuqin.fytonepack" },
    { "kong-sanxian", "三弦", "kong-sanxian", "release", PublishedToneKind::kongPackage, "folk-sanxian.fytonepack" },
    { "kong-pipa", "琵琶", "kong-pipa", "release", PublishedToneKind::kongPackage, "folk-pipa.fytonepack" },
}};
}
