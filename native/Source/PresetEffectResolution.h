#pragma once
#include "EffectChainState.h"
#include "DjSourceRouting.h"

namespace fengyin {
struct PresetEffectResolution {
    bool success = true;
    juce::PluginDescription required;
    juce::String availableVersion;
};

inline bool isProR2Vst3(const juce::PluginDescription& plugin)
{
    return plugin.pluginFormatName == "VST3" && plugin.name == "Pro-R 2"
        && plugin.manufacturerName.trim().equalsIgnoreCase("FabFilter");
}

enum class ProR2Preference { fallback, version204, version201 };

inline ProR2Preference proR2Preference(const juce::PluginDescription& plugin)
{
    const auto version = isProR2Vst3(plugin) ? proR2Version(plugin.version) : std::nullopt;
    if (version && (*version)[1] == 0) {
        if ((*version)[2] == 1) return ProR2Preference::version201;
        if ((*version)[2] == 4) return ProR2Preference::version204;
    }
    return ProR2Preference::fallback;
}

inline const juce::PluginDescription* selectStageReverb(const juce::Array<juce::PluginDescription>& installed,
                                                       const juce::AudioPluginFormatManager& formats)
{
    const juce::PluginDescription* match = nullptr;
    auto bestPreference = ProR2Preference::fallback;
    for (const auto& candidate : installed) {
        if (candidate.name != "Pro-R 2" || !candidate.manufacturerName.containsIgnoreCase("FabFilter")
            || !formats.doesPluginStillExist(candidate)) continue;
        const auto preference = proR2Preference(candidate);
        if (preference == ProR2Preference::version201) return &candidate;
        if (!match || preference > bestPreference) {
            match = &candidate;
            bestPreference = preference;
        }
    }
    return match;
}

// Resolve metadata against the installed scan. Never transform opaque sound
// state, bypass flags, order or MIDI mappings. Unknown migrations stay blocked.
inline PresetEffectResolution resolvePresetEffects(EffectChainStates& effects,
    const juce::Array<juce::PluginDescription>& installed, bool allowProRMigration)
{
    for (auto& effect : effects) {
        PresetEffectResolution result;
        auto xml = juce::parseXML(effect.descriptionXml);
        const juce::PluginDescription* match = nullptr;
        if (xml && result.required.loadFromXml(*xml)) {
            const auto& required = result.required;
            const bool isProR2 = isProR2Vst3(required);
            const auto savedVersion = isProR2 ? proR2Version(required.version) : std::nullopt;
            const bool savedWith206 = savedVersion == std::array{2, 0, 6, 0};
            auto bestPreference = ProR2Preference::fallback;
            for (const auto& candidate : installed) {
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
                const auto preference = isProR2 ? proR2Preference(candidate) : ProR2Preference::fallback;
                const bool acceptsOlderProR2 = savedWith206 && preference != ProR2Preference::fallback;
                if (acceptsOlderProR2 || candidate.version == required.version || keySpaceForward
                    || (allowProRMigration && djEffectVersionCompatible(required, candidate))) {
                    if (!match || preference > bestPreference) {
                        match = &candidate;
                        bestPreference = preference;
                    }
                    if (!isProR2 || preference == ProR2Preference::version201) break;
                }
            }
        }
        if (!match) { result.success = false; return result; }
        effect.descriptionXml = match->createXml()->toString();
    }
    return {};
}
}
