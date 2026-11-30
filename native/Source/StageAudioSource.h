#pragma once
#include <juce_audio_devices/juce_audio_devices.h>

namespace fengyin
{
// Called by the host's existing output callback, before the performance fader,
// accompaniment, meters and recording. A dormant bank leaves normal playback alone.
struct StageAudioSource {
    virtual ~StageAudioSource() = default;
    virtual bool render(float* const*, int, int, const juce::AudioIODeviceCallbackContext&) noexcept = 0;
    virtual void deviceStarted(juce::AudioIODevice*) = 0;
    virtual void deviceStopped() = 0;
};
}
