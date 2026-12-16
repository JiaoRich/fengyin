#pragma once
#include "EffectChainState.h"
#include "DjSourceRouting.h"

namespace fengyin {
struct PresetEffectResolution {
    bool success = true;
    juce::PluginDescription required;
    juce::String availableVersion;
};

// Resolve metadata against the installed scan. Never transform opaque sound
// state, bypass flags, order or MIDI mappings. Unknown migrations stay blocked.
inline PresetEffectResolution resolvePresetEffects(EffectChainStates& effects,
    const juce::Array<juce::PluginDescription>& installed, bool allowProRMigration)
{
    for (auto& effect : effects) {
        PresetEffectResolution result;
        auto xml = juce::parseXML(effect.descriptionXml);
        bool matched = false;
        if (xml && result.required.loadFromXml(*xml))
            for (const auto& candidate : installed) {
                const auto& required = result.required;
                if (candidate.pluginFormatName != required.pluginFormatName
                    || candidate.uniqueId != required.uniqueId
                    || ! candidate.manufacturerName.trim().equalsIgnoreCase(required.manufacturerName.trim())) continue;
                // A reinstall can leave another cached entry for the same VST3 ID.
                // Ignore paths that the host can no longer open before comparing versions.
                if (candidate.pluginFormatName == "VST3") {
                    const auto file = juce::File::createFileWithoutCheckingPath(candidate.fileOrIdentifier);
                    if (!file.hasFileExtension(".vst3") || !file.exists()) continue;
                }
                result.availableVersion = candidate.version;
                const auto isVersion = [](const juce::String& value, const char* version) {
                    return value == version || value == juce::String(version) + ".0";
                };
                const bool keySpaceForward = required.name == "KeySpace" && candidate.name == "KeySpace"
                    && required.manufacturerName.trim().equalsIgnoreCase("KeySolutions")
                    && isVersion(required.version, "1.0.1") && isVersion(candidate.version, "1.0.4");
                if (candidate.version != required.version && !keySpaceForward
                    && !(allowProRMigration && djEffectVersionCompatible(required, candidate))) continue;
                effect.descriptionXml = candidate.createXml()->toString();
                matched = true;
                break;
            }
        if (!matched) { result.success = false; return result; }
    }
    return {};
}
}
