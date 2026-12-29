#pragma once

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_data_structures/juce_data_structures.h>
#include <atomic>
#include <array>
#include <functional>
#include <memory>
#include <vector>

#include "DeviceProfile.h"
#include "ControllerDetector.h"
#include "GuidedBreathMatch.h"
#include "BreathControllerFamily.h"
#include "IntelligentTechniqueProcessor.h"
#include "MidiPerformanceSink.h"
#include "PitchKey.h"
#include "MidiOnsetTrace.h"
#include "MusicTempoPolicy.h"
#include "BreathSensitivity.h"
#include "EwiSoloGlide.h"

namespace fengyin
{
struct MidiSnapshot
{
    bool deviceConnected = false;
    int lastNote = -1;
    float velocity = 0.0f;
    float breath = 0.0f;
    float pitchBend = 0.0f;
    uint64_t messageCount = 0;
    float rawBreath = 0.0f;
    double lastMessageAgeMs = -1;
    uint64_t noteOnCount = 0, noteOffCount = 0, controllerCount = 0, sensingTimeouts = 0;
};

struct ExpressionSettings
{
    float threshold = 0.02f;
    float curve = 0.9f;
    float smoothing = 0.28f;
    float pitchSensitivity = 1.0f;
};

struct TechniqueLearnResult
{
    bool ready = false;
    TechniqueMapping mapping;
};

class MidiInputService final : private juce::MidiInputCallback
{
public:
    // One-shot observer. Never participate in the intelligent technique learner.
    std::atomic<int> studioLearn {-1}, studioMeter {-2};
    explicit MidiInputService(bool persistSettings = true);
    ~MidiInputService() override;

    std::vector<juce::MidiDeviceInfo> getAvailableDevices() const;
    const std::vector<juce::MidiDeviceInfo>& getLastAvailableDevices() const { return availableDeviceCache; }
    void reservePedal(const juce::String& id){excludedPedal=id;if(id.isNotEmpty() && connectedIdentifier==id)disconnect();}
    bool connect(const juce::String& identifier);
    void disconnect();
    void releaseLan(){ const juce::SpinLock::ScopedLockType lock(incomingMessageLock);clearStalledPerformance(); }
    void attachExternal(const juce::String& identifier, const juce::String& name);
    void acceptExternalMessage(const juce::MidiMessage&);
    bool isExternalConnected() const noexcept { return externalConnected; }
    void suspendAutomaticConnection(bool suspended) { automaticConnectionSuspended = suspended; }
    void refreshAndConnectFirstAvailable();
    void pollConnection();
    [[nodiscard]] MidiSnapshot getSnapshot() const noexcept;
    [[nodiscard]] juce::String getConnectedDeviceName() const;
    [[nodiscard]] juce::String getConnectedDeviceIdentifier() const;
    [[nodiscard]] uint64_t getConnectionGeneration() const noexcept { return connectionGeneration; }
    [[nodiscard]] bool hasCompletedBreathMatch();
    [[nodiscard]] DeviceProfile getActiveProfile() const;
    [[nodiscard]] bool isEwiSolo() const noexcept { return ewiSolo.load(std::memory_order_relaxed); }
    [[nodiscard]] int getBreathController() const noexcept { return breathController.load(std::memory_order_relaxed); }
    [[nodiscard]] ExpressionSettings getExpressionSettings() const;
    void setExpressionSettings(ExpressionSettings settings);
    void setBreathController(int controllerNumber);
    void setBreathSensitivity(int strength, bool persist = true);
    [[nodiscard]] int getBreathSensitivity() const noexcept { return breathSensitivity.load(std::memory_order_relaxed); }
    void setPerformanceSink(MidiPerformanceSink* sink) noexcept;
    void beginBreathDetection() noexcept;
    void cancelBreathDetection() noexcept;
    [[nodiscard]] int finishBreathDetection(bool markCompleted = false) noexcept;
    void beginGuidedBreathMatch();
    void stopGuidedBreathMatch();
    [[nodiscard]] GuidedBreathMatch::Result pollGuidedBreathMatch(double nowMs);
    [[nodiscard]] juce::String breathMatchReport();
    void setTargetKey(int pitchClass);
    void setMusicTempoMode(int mode);
    int getMusicTempoMode() const noexcept { return musicTempoMode.load(); }
    void setTransposeSemitones(int semitones); // Legacy API; equivalent pitch class from hardware C.
    void setOctaveShift(int octaves) noexcept { octaveShift.store(juce::jlimit(-4, 4, octaves)); }
    [[nodiscard]] int getOctaveShift() const noexcept { return octaveShift.load(); }
    bool takeOctaveWarning() noexcept { return octaveWarning.exchange(false); }
    [[nodiscard]] int getTargetKey() const noexcept { return targetKey.load(std::memory_order_relaxed); }
    [[nodiscard]] int getTransposeSemitones() const noexcept { return transposeSemitones.load(std::memory_order_relaxed); }
    void setGrowlSensitivity(int level);
    [[nodiscard]] int getGrowlSensitivity() const noexcept { return growlSensitivity.load(std::memory_order_relaxed); }
    void setTechniquePreference(PerformanceTechnique, TechniqueControlMode, float strength);
    void setTechniqueMappings(const juce::Array<TechniqueMapping>& mappings);
    void setTechniqueBinding(const TechniqueMapping& mapping);
    [[nodiscard]] juce::Array<TechniqueMapping> getTechniqueMappings() const;
    void setTechniqueContext(const juce::String& instrumentFamily);
    void tickTechniqueAutomation();
    [[nodiscard]] bool pitchMappingNeedsRemap() const noexcept { return pitchMappingRemap.load(); }
    void flushOnsetTrace() { onsetTrace.flush("input"); }
    void beginTechniqueLearn(PerformanceTechnique technique) noexcept;
    void cancelTechniqueLearn() noexcept;
    [[nodiscard]] TechniqueLearnResult consumeTechniqueLearnResult() noexcept;

private:
    friend struct MidiInputServiceTestAccess;
    MidiOnsetTrace onsetTrace;
    void handleIncomingMidiMessage(juce::MidiInput*, const juce::MidiMessage&) override;
    juce::String controllerSettingKey() const;
    [[nodiscard]] int storedMatchedBreathController();
    juce::String techniqueSettingKey() const;
    void savePreferences();
    void restoreBreathController();
    void prepareDevice(const juce::String& name, const juce::String& identifier);
    void saveTechniqueMappings();
    void loadTechniqueMappings();
    void refreshEwiSoloGlideGate() noexcept;
    void dispatchEwiSoloGlideState() noexcept;
    void updateBreathController(int controllerNumber) noexcept;
    bool handleTechniqueMessage(const juce::MidiMessage& message, MidiPerformanceSink* sink,
                                bool& mappedContinuousController);
    void observeBreathMatch(const juce::MidiMessage& message, bool consumed,
                            bool knownBreath, bool mappedContinuousController);
    void updateBreathDrivenTechniques(float mappedBreath, MidiPerformanceSink* sink, double nowMs);
    [[nodiscard]] PerformanceTechnique targetForRole(PerformanceTechnique role) const noexcept;
    static float techniqueMessageValue(const juce::MidiMessage& message) noexcept;
    void updateEffectiveTranspose();
    void releaseChannelNotes(int channel, bool immediately, double timestampSeconds);
    bool checkActiveSensing(double nowMs);
    void clearStalledPerformance();
    // Serialises actual delivery with a timer-triggered safety release. No I/O
    // or device close while held; the timer must never wait for a stuck callback.
    juce::SpinLock incomingMessageLock;
    std::atomic<double> lastMessageAtMs { -1 };
    bool activeSensingSeen = false;
    std::atomic<uint64_t> noteOnCount {0}, noteOffCount {0}, controllerCount {0}, sensingTimeouts {0};
    double nextPortRecoveryMs = 0;
    int portRecoveryAttempts = 0;
    juce::String failedPortIdentifier;

    juce::String excludedPedal;
    std::vector<juce::MidiDeviceInfo> availableDeviceCache;
    std::unique_ptr<juce::MidiInput> input;
    bool externalConnected = false, automaticConnectionSuspended = false;
    juce::String connectedName;
    juce::String connectedIdentifier;
    uint64_t connectionGeneration = 0; // Message-thread connection lifecycle, including same-ID reconnects.
    juce::ApplicationProperties properties;
    DeviceProfile activeProfile = DeviceProfileMatcher::match("");
    ControllerDetector controllerDetector;
    ControllerDetector mappedUsbBreathDetector;
    GuidedBreathMatch guidedBreathMatch;
    struct GuidedUsbPort
    {
        std::unique_ptr<juce::MidiInput> port;
        GuidedBreathMatch evidence;
    };
    std::vector<GuidedUsbPort> guidedUsbPorts;
    std::atomic<bool> guidedBreathActive { false };
    juce::String guidedDeviceName, guidedTransport, guidedOutcome;
    int guidedResultController = -1;
    std::bitset<128> trialNotesToRelease;
    int trialChannel = 0;
    static void observeGuidedBreathMatch(GuidedBreathMatch&, const juce::MidiMessage&, bool mapped, double now);
    void openGuidedUsbPorts();
    void closeGuidedUsbPorts();
    void releaseGuidedTrial() noexcept;
    std::bitset<128> breathMatchNotes;
    int breathMatchNoteChannel = 0;
    BreathControllerFamily breathFamily;
    juce::SpinLock breathFamilyLock;
    bool isBreathFamily(int channel, int cc, double now) noexcept;
    std::atomic<int> learnedSourceChannel {1};
    std::atomic<double> learnedSourceAt {0};
    juce::SpinLock detectorLock;
    std::atomic<bool> detectingBreath { false };
    std::atomic<MidiPerformanceSink*> performanceSink { nullptr };
    std::atomic<int> breathController { 2 };
    std::atomic<int> lastNote { -1 };
    std::atomic<float> velocity { 0.0f };
    std::atomic<float> breath { 0.0f };
    std::atomic<int> breathSensitivity { 0 };
    juce::SpinLock breathEventLock; // Serialize live UI response changes with CC/first-note expression delivery.
    std::atomic<float> pitchBend { 0.0f };
    std::atomic<float> pitchSensitivity { 1.0f };
    std::atomic<uint64_t> messageCount { 0 };
    std::atomic<int> transposeSemitones { 0 };
    std::atomic<int> octaveShift { 0 };
    std::atomic<bool> octaveWarning { false };
    std::atomic<int> targetKey { 0 };
    std::atomic<int> growlSensitivity { 1 };
    mutable juce::SpinLock noteMapLock;
    std::array<int, 128> activeOutputNotes {};
    std::array<uint16_t, 128> activeSourceChannels {};
    mutable juce::SpinLock techniqueLock;
    juce::Array<TechniqueMapping> techniqueMappings;
    std::array<std::atomic<uint64_t>, 2> techniqueNoteMasks {};
    void refreshTechniqueNoteMasks() noexcept;
    std::atomic<bool> ewiSolo { false };
    EwiSoloGlideGate ewiSoloGlideGate;
    juce::SpinLock ewiSoloLearnLock;
    EwiSoloGlideLearning ewiSoloGlideLearning;
    juce::String techniqueContext { "other" }; // Current family only; mappings remain global per device.
    std::array<float, static_cast<size_t>(PerformanceTechnique::count)> techniquePreviousInput {};
    std::array<bool, static_cast<size_t>(PerformanceTechnique::count)> techniqueToggleState {};
    std::array<float, static_cast<size_t>(PerformanceTechnique::count)> techniqueHardwareInput {};
    std::array<float, static_cast<size_t>(PerformanceTechnique::count)> techniqueBreathInput {};
    IntelligentTechniqueProcessor intelligentTechniques;
    int activeNoteCount = 0;
    std::atomic<bool> learningTechnique { false };
    std::atomic<int> learningTechniqueId { 0 };
    std::atomic<int> learnedSourceType { 0 };
    std::atomic<int> learnedSourceNumber { -1 };
    std::atomic<bool> learnedSourceReady { false };
    std::atomic<double> latestNoteStartedMs { -1.0 };
    std::atomic<int> musicTempoMode { 1 };
    std::atomic<bool> pitchMappingRemap { false };
};
}
