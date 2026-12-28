#pragma once
#include "ToneCcMap.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <functional>

namespace fengyin {
// After technique suppression, before destination tracing. Never feed the
// mapped result back into the lookup table, even when another row matches.
inline void filterToneCc(juce::MidiBuffer& messages, juce::MidiBuffer& filteredMidi,
                         const ToneCcMap* toneCc,
                         const std::function<bool(const juce::MidiMessage&)>& suppressTechniqueMidi)
{
    const bool map = toneCc && toneCc->enabled();
    if (suppressTechniqueMidi || map)
    {
        filteredMidi.clear();
        for (const auto metadata : messages)
        {
            if (suppressTechniqueMidi && suppressTechniqueMidi(metadata.getMessage())) continue;
            const auto* bytes = metadata.data;
            if (map && metadata.numBytes==3 && (bytes[0]&0xf0)==0xb0)
            {
                if (const auto route=toneCc->lookup(bytes[1],bytes[2]))
                {
                    const juce::uint8 mapped[]{bytes[0],juce::uint8((route>>8)-1),juce::uint8(route&127)};
                    filteredMidi.addEvent(mapped,3,metadata.samplePosition);
                    continue;
                }
            }
            filteredMidi.addEvent(bytes,metadata.numBytes,metadata.samplePosition);
        }
        messages.swapWith(filteredMidi);
    }
}
}
