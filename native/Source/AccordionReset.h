#pragma once
#include <juce_core/juce_core.h>
#include <string_view>

namespace fengyin
{
// Only inspect the saved Kontakt component, outside the audio callback.
// IE Accordion Combined uses the mod wheel for register dynamics. Its saved
// level must survive an unsolicited CC1 reset. Live CC1 remains routable.
inline bool isIeAccordionCombined(const juce::MemoryBlock& state)
{
    if (state.getSize() < 12) return false;
    const std::string_view data(static_cast<const char*>(state.getData()), state.getSize());
    if (data.substr(0, 4) != "VC2!") return false;
    const auto start = data.find("<IComponent>");
    if (start == data.npos) return false;
    const auto payload = data.substr(start + 12);
    const auto end = payload.find("</IComponent>");
    if (end == payload.npos) return false;
    const auto dot = payload.find('.');
    if (dot == payload.npos || dot == 0 || dot > 8 || dot >= end) return false;
    size_t bytes = 0;
    for (char c : payload.substr(0, dot))
    {
        if (c < '0' || c > '9') return false;
        bytes = bytes * 10 + size_t(c - '0');
    }
    if (!bytes || bytes > 64u * 1024u * 1024u || (bytes * 8 + 5) / 6 != end - dot - 1) return false;
    juce::MemoryBlock component;
    if (!component.fromBase64Encoding(juce::String::fromUTF8(payload.data(), int(end)))) return false;
    const std::string_view raw(static_cast<const char*>(component.getData()), component.getSize());
    for (auto i = raw.find("IE Accordi"); i != raw.npos; i = raw.find("IE Accordi", i + 10))
        if (raw.substr(i, 25).find("Combined") != raw.npos) return true;
    return false;
}
}
