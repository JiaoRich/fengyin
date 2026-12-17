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

inline bool isPreferredProR2(const juce::PluginDescription& plugin)
{
    if (!isProR2Vst3(plugin)) return false;
    const auto version = proR2Version(plugin.version);
    return version && (*version)[1] == 0 && (*version)[2] == 1;
}

inline const juce::PluginDescription* selectStageReverb(const juce::Array<juce::PluginDescription>& installed,
                                                       const juce::AudioPluginFormatManager& formats)
{
    const juce::PluginDescription* first = nullptr;
    for (const auto& candidate : installed) {
        if (candidate.name != "Pro-R 2" || !candidate.manufacturerName.containsIgnoreCase("FabFilter")
            || !formats.doesPluginStillExist(candidate)) continue;
        if (isPreferredProR2(candidate)) return &candidate;
        if (!first) first = &candidate;
    }
    return first;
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
            const bool preferProR201 = isProR2Vst3(required);
            const auto savedVersion = preferProR201 ? proR2Version(required.version) : std::nullopt;
            const bool accepts201For206 = savedVersion == std::array{2, 0, 6, 0};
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
                const bool preferred = preferProR201 && isPreferredProR2(candidate);
                if ((preferred && accepts201For206) || candidate.version == required.version || keySpaceForward
                    || (allowProRMigration && djEffectVersionCompatible(required, candidate))) {
                    if (!match || preferred) match = &candidate;
                    if (!preferProR201 || preferred) break;
                }
            }
        }
        if (!match) { result.success = false; return result; }
        effect.descriptionXml = match->createXml()->toString();
    }
    return {};
}
}
